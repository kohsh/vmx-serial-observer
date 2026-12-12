/**
 * @file VmxBridgeSharingTest.cpp
 * @brief Several `vmxdeck::server::VmxBridge`s observing one shared
 *        `vmxdeck::mixer_host::MixerHost`, as the multi-client host runs them.
 */

/* ==== Application Includes ================================================ */
#include "FakeVmx.h"

/* ==== Library Includes ==================================================== */
#include <gtest/gtest.h>
#include <vmxdeck/mixer_host/MixerHost.h>
#include <vmxdeck/server/VmxBridge.h>
#include <vmxdeck/wire_protocol/vmx_serial_if.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace
{

using namespace std::chrono_literals;
using vmxdeck::mixer_host::MixerHost;
using vmxdeck::server::VmxBridge;
using vmxdeck::testing::FakeAudioDevice;
using vmxdeck::testing::FakeVolumeMixer;

/* ==== Internal Types ====================================================== */

/** @brief Collects one bridge's live delta messages. */
class EventSink
{
  public:
    void attach(
        VmxBridge &bridge
    )
    {
        bridge.setEventCallback(
            [this](const vmxDeckMessage_t &msg)
            {
                {
                    const std::scoped_lock lock(m_mutex);
                    m_types.push_back(msg.header.msgType);
                }
                m_cv.notify_all();
            }
        );
    }

    [[nodiscard]] bool waitFor(
        uint8_t type
    )
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        return m_cv.wait_for(
            lock, 2s, [this, type]
            { return std::ranges::find(m_types, type) != m_types.end(); }
        );
    }

  private:
    std::mutex              m_mutex;
    std::condition_variable m_cv;
    std::vector<uint8_t>    m_types;
};

/* ==== Forward Declarations ================================================ */

size_t drainedPeakEntries(VmxBridge &bridge);

/* ==== Static Function Implementations ===================================== */

/** @brief Waits up to 2 s for the bridge to have peak entries to drain. */
size_t
drainedPeakEntries
(
    VmxBridge &bridge
)
{
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    while (std::chrono::steady_clock::now() < deadline)
    {
        size_t count = 0U;
        for (const auto &batch : bridge.drainPeakBatches())
        {
            count += batch.body.peakBatch.count;
        }
        if (count > 0U)
        {
            return count;
        }
        std::this_thread::sleep_for(5ms);
    }
    return 0U;
}

} // namespace

/* ==== Tests =============================================================== */

TEST(
    VmxBridgeSharingTest,
    BridgesOnOneHostEachSeeEveryChange
)
{
    const auto pMixer = std::make_shared<FakeVolumeMixer>();
    const auto pSpeakers =
        std::make_shared<FakeAudioDevice>("Speakers", true, 0.5F, false);
    pMixer->addFakeDevice("d1", pSpeakers);
    const auto pHost = std::make_shared<MixerHost>(pMixer);

    VmxBridge first(pHost);
    VmxBridge second(pHost);
    EventSink firstSink;
    EventSink secondSink;
    firstSink.attach(first);
    secondSink.attach(second);
    first.start();
    second.start();

    EXPECT_EQ(first.buildSnapshot(1U).size(), second.buildSnapshot(1U).size());

    pSpeakers->emitVolume(0.25F);
    EXPECT_TRUE(firstSink.waitFor(VMXDECK_MSG_DEVICE_UPDATED));
    EXPECT_TRUE(secondSink.waitFor(VMXDECK_MSG_DEVICE_UPDATED));

    first.setEventCallback(nullptr);
    second.setEventCallback(nullptr);
    first.stop();
    second.stop();
}

TEST(
    VmxBridgeSharingTest,
    StoppingOneBridgeKeepsTheOthersPeaksRunning
)
{
    const auto pMixer = std::make_shared<FakeVolumeMixer>();
    const auto pSpeakers =
        std::make_shared<FakeAudioDevice>("Speakers", true, 0.5F, false);
    pMixer->addFakeDevice("d1", pSpeakers);
    const auto pHost = std::make_shared<MixerHost>(pMixer);

    VmxBridge staying(pHost);
    VmxBridge leaving(pHost);
    staying.start();
    leaving.start();
    staying.setActivePeakSamplingPeriod(50ms);
    leaving.setActivePeakSamplingPeriod(20ms);
    EXPECT_EQ(pMixer->lastPeakSamplingPeriod(), 20ms)
        << "the mixer runs at the shortest requested period";

    leaving.stop();
    EXPECT_EQ(pMixer->lastPeakSamplingPeriod(), 50ms)
        << "one bridge stopping must not switch the others' peaks off";

    pSpeakers->emitPeak(0.5F);
    EXPECT_EQ(drainedPeakEntries(staying), 1U);

    staying.stop();
    EXPECT_EQ(pMixer->lastPeakSamplingPeriod(), 0ms);
}

TEST(
    VmxBridgeSharingTest,
    SetPeakPeriodCommandOnlyChangesItsOwnRequest
)
{
    const auto pMixer = std::make_shared<FakeVolumeMixer>();
    const auto pHost  = std::make_shared<MixerHost>(pMixer);

    VmxBridge first(pHost);
    VmxBridge second(pHost);
    first.start();
    second.start();
    first.setActivePeakSamplingPeriod(40ms);

    vmxDeckMessage_t cmd{};
    cmd.header.msgType              = VMXDECK_MSG_SET_PEAK_PERIOD;
    cmd.body.setPeakPeriod.periodMs = 0U;
    EXPECT_EQ(second.executeCommand(cmd), VMXDECK_STATUS_OK);
    EXPECT_EQ(pMixer->lastPeakSamplingPeriod(), 40ms)
        << "a client asking for no peaks must not stop another's";

    cmd.body.setPeakPeriod.periodMs = 10U;
    EXPECT_EQ(second.executeCommand(cmd), VMXDECK_STATUS_OK);
    EXPECT_EQ(pMixer->lastPeakSamplingPeriod(), 10ms);

    first.stop();
    second.stop();
    EXPECT_EQ(pMixer->lastPeakSamplingPeriod(), 0ms);
}
