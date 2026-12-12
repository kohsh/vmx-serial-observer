/**
 * @file LocalMixerObserverTest.cpp
 * @brief Unit tests for `vmxdeck::local_mixer::LocalMixerObserver`.
 */

/* ==== Application Includes ================================================ */
#include "FakeVmx.h"

/* ==== Library Includes ==================================================== */
#include <gtest/gtest.h>
#include <vmxdeck/local_mixer/LocalMixerObserver.h>
#include <vmxdeck/mixer_host/MixerHost.h>
#include <vmxdeck/server/VmxBridge.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace
{

using namespace std::chrono_literals;
using vmxdeck::local_mixer::LocalCommandStatus;
using vmxdeck::local_mixer::LocalControlCapability;
using vmxdeck::local_mixer::LocalMixerEvent;
using vmxdeck::local_mixer::LocalMixerEventKind;
using vmxdeck::local_mixer::LocalMixerObserver;
using vmxdeck::local_mixer::LocalPeak;
using vmxdeck::local_mixer::LocalPeakTarget;
using vmxdeck::mixer_host::MixerHost;
using vmxdeck::testing::FakeAudioDevice;
using vmxdeck::testing::FakeAudioSession;
using vmxdeck::testing::FakeVolumeMixer;
using Capability = vmx::AudioSession::ControlCapability;

/** @brief A name longer than the wire protocol's name field. */
constexpr std::string_view kLongName =
    "A Very Long Application Name That The Wire Protocol Would Truncate";

/* ==== Internal Types ====================================================== */

/** @brief A fake mixer with two devices and three sessions. */
struct Fixture
{
    std::shared_ptr<FakeVolumeMixer> pMixer =
        std::make_shared<FakeVolumeMixer>();
    std::shared_ptr<FakeAudioDevice> pSpeakers =
        std::make_shared<FakeAudioDevice>("Speakers", true, 0.5F, false);
    std::shared_ptr<FakeAudioDevice> pHeadphones =
        std::make_shared<FakeAudioDevice>("Headphones", false, 1.0F, true);
    std::shared_ptr<FakeAudioSession> pMusic =
        std::make_shared<FakeAudioSession>(
            std::string(kLongName),
            4242U,
            0.5F,
            false,
            Capability::Full
        );
    std::shared_ptr<FakeAudioSession> pRestricted =
        std::make_shared<FakeAudioSession>(
            "Restricted",
            5555U,
            1.0F,
            false,
            Capability::Unsupported
        );
    std::shared_ptr<FakeAudioSession> pChrome =
        std::make_shared<FakeAudioSession>("Chrome", 2002U, 0.25F, true);
    std::shared_ptr<MixerHost> pHost;

    Fixture()
    {
        pSpeakers->addFakeSession("s1", pMusic);
        pSpeakers->addFakeSession("s2", pRestricted);
        pHeadphones->addFakeSession("s3", pChrome);
        pMixer->addFakeDevice("d1", pSpeakers);
        pMixer->addFakeDevice("d2", pHeadphones);
        pHost = std::make_shared<MixerHost>(pMixer);
    }
};

/* ==== Forward Declarations ================================================ */

std::vector<LocalMixerEvent> collectEventsUntil(
    LocalMixerObserver                                              &observer,
    const std::function<bool(const std::vector<LocalMixerEvent> &)> &done
);
bool hasEvent(
    const std::vector<LocalMixerEvent> &events,
    LocalMixerEventKind                 kind,
    const std::string                  &id
);
std::vector<LocalPeak> collectPeaksUntil(
    LocalMixerObserver                                        &observer,
    const std::function<bool(const std::vector<LocalPeak> &)> &done
);

/* ==== Static Function Implementations ===================================== */

/** @brief Drains events until @p done holds (or 2 s pass). */
std::vector<LocalMixerEvent>
collectEventsUntil
(
    LocalMixerObserver                                              &observer,
    const std::function<bool(const std::vector<LocalMixerEvent> &)> &done
)
{
    std::vector<LocalMixerEvent> all;
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    while (std::chrono::steady_clock::now() < deadline)
    {
        auto batch = observer.takeEvents();
        all.insert(all.end(), batch.begin(), batch.end());
        if (done(all))
        {
            break;
        }
        std::this_thread::sleep_for(2ms);
    }
    return all;
}

/** @brief True if an event of @p kind names device or session @p id. */
bool
hasEvent
(
    const std::vector<LocalMixerEvent> &events,
    LocalMixerEventKind                 kind,
    const std::string                  &id
)
{
    return std::ranges::any_of(
        events,
        [kind, &id](const LocalMixerEvent &e)
        {
            return (e.kind == kind) &&
                   ((e.device.id == id) || (e.session.id == id));
        }
    );
}

/** @brief Drains peaks until @p done holds (or 2 s pass). */
std::vector<LocalPeak>
collectPeaksUntil
(
    LocalMixerObserver                                        &observer,
    const std::function<bool(const std::vector<LocalPeak> &)> &done
)
{
    std::vector<LocalPeak> all;
    const auto             deadline = std::chrono::steady_clock::now() + 2s;
    while (std::chrono::steady_clock::now() < deadline)
    {
        auto batch = observer.takePeaks();
        all.insert(all.end(), batch.begin(), batch.end());
        if (done(all))
        {
            break;
        }
        std::this_thread::sleep_for(2ms);
    }
    return all;
}

} // namespace

/* ==== Tests =============================================================== */

TEST(
    LocalMixerObserverTest,
    StartAnnouncesEverythingWithFullRecords
)
{
    const Fixture      f;
    LocalMixerObserver observer(f.pHost);
    EXPECT_FALSE(observer.isRunning());
    EXPECT_TRUE(observer.snapshot().devices.empty());

    observer.start();
    EXPECT_TRUE(observer.isRunning());
    const auto events = observer.takeEvents();
    ASSERT_EQ(events.size(), 5U); // 2 devices + 3 sessions
    EXPECT_EQ(events.front().kind, LocalMixerEventKind::DeviceAdded);

    const auto snap = observer.snapshot();
    ASSERT_EQ(snap.devices.size(), 2U);
    ASSERT_EQ(snap.sessions.size(), 3U);
    EXPECT_EQ(snap.devices[0].id, "d1");
    EXPECT_EQ(snap.devices[0].name, "Speakers");
    EXPECT_TRUE(snap.devices[0].bIsDefault);
    EXPECT_FLOAT_EQ(snap.devices[0].volume, 0.5F);
    EXPECT_TRUE(snap.devices[1].bIsMuted);

    const auto &music = snap.sessions[0];
    EXPECT_EQ(music.deviceId, "d1");
    EXPECT_EQ(music.id, "s1");
    EXPECT_EQ(music.name, kLongName) << "names are not truncated";
    EXPECT_EQ(music.processId, 4242U);
    EXPECT_EQ(music.controlCapability, LocalControlCapability::Full);
    EXPECT_EQ(
        snap.sessions[1].controlCapability, LocalControlCapability::Unsupported
    );
    EXPECT_EQ(snap.sessions[2].deviceId, "d2");
    observer.stop();
}

TEST(
    LocalMixerObserverTest,
    MixerChangesArriveInOrder
)
{
    const Fixture      f;
    LocalMixerObserver observer(f.pHost);
    observer.start();
    (void)observer.takeEvents();

    f.pSpeakers->emitVolume(0.25F);
    f.pMusic->emitMute(true);
    f.pMusic->emitName("Renamed");
    const auto events = collectEventsUntil(
        observer, [](const auto &all) { return all.size() >= 3U; }
    );
    ASSERT_EQ(events.size(), 3U);
    EXPECT_EQ(events[0].kind, LocalMixerEventKind::DeviceUpdated);
    EXPECT_FLOAT_EQ(events[0].device.volume, 0.25F);
    EXPECT_EQ(events[0].device.name, "Speakers") << "the full record is sent";
    EXPECT_EQ(events[1].kind, LocalMixerEventKind::SessionUpdated);
    EXPECT_TRUE(events[1].session.bIsMuted);
    EXPECT_EQ(events[2].session.name, "Renamed");
    EXPECT_TRUE(events[2].session.bIsMuted);
    observer.stop();
}

TEST(
    LocalMixerObserverTest,
    DevicesAndSessionsComeAndGo
)
{
    const Fixture      f;
    LocalMixerObserver observer(f.pHost);
    observer.start();
    (void)observer.takeEvents();

    f.pSpeakers->addFakeSession(
        "s4", std::make_shared<FakeAudioSession>("Game", 777U, 0.6F, false)
    );
    auto events = collectEventsUntil(
        observer, [](const auto &all)
        { return hasEvent(all, LocalMixerEventKind::SessionAdded, "s4"); }
    );
    EXPECT_TRUE(hasEvent(events, LocalMixerEventKind::SessionAdded, "s4"));

    f.pSpeakers->removeFakeSession("s2");
    events = collectEventsUntil(
        observer, [](const auto &all)
        { return hasEvent(all, LocalMixerEventKind::SessionRemoved, "s2"); }
    );
    EXPECT_TRUE(hasEvent(events, LocalMixerEventKind::SessionRemoved, "s2"));

    const auto pHdmi =
        std::make_shared<FakeAudioDevice>("HDMI", false, 0.9F, false);
    pHdmi->addFakeSession(
        "s5", std::make_shared<FakeAudioSession>("Video", 888U, 1.0F, false)
    );
    f.pMixer->addFakeDevice("d3", pHdmi);
    events = collectEventsUntil(
        observer, [](const auto &all)
        { return hasEvent(all, LocalMixerEventKind::SessionAdded, "s5"); }
    );
    EXPECT_TRUE(hasEvent(events, LocalMixerEventKind::DeviceAdded, "d3"));

    f.pMixer->removeFakeDevice("d3");
    events = collectEventsUntil(
        observer, [](const auto &all)
        { return hasEvent(all, LocalMixerEventKind::DeviceRemoved, "d3"); }
    );
    ASSERT_GE(events.size(), 2U);
    EXPECT_TRUE(hasEvent(events, LocalMixerEventKind::SessionRemoved, "s5"))
        << "a removed device's sessions are removed first";

    const auto snap = observer.snapshot();
    EXPECT_EQ(snap.devices.size(), 2U);
    EXPECT_EQ(snap.sessions.size(), 3U); // s1, s3, s4
    observer.stop();
}

TEST(
    LocalMixerObserverTest,
    CommandsReportTheirOutcome
)
{
    const Fixture      f;
    LocalMixerObserver observer(f.pHost);
    observer.start();
    (void)observer.takeEvents();

    EXPECT_EQ(observer.setDeviceVolume("d1", 1.5F), LocalCommandStatus::Ok);
    EXPECT_FLOAT_EQ(f.pSpeakers->getVolume(), 1.0F) << "volume is clamped";
    EXPECT_EQ(observer.setDeviceMute("d2", false), LocalCommandStatus::Ok);
    EXPECT_FALSE(f.pHeadphones->isMuted());
    EXPECT_EQ(
        observer.setSessionVolume("d1", "s1", 0.75F), LocalCommandStatus::Ok
    );
    EXPECT_FLOAT_EQ(f.pMusic->getVolume(), 0.75F);
    EXPECT_EQ(
        observer.setSessionMute("d2", "s3", false), LocalCommandStatus::Ok
    );

    EXPECT_EQ(
        observer.setDeviceVolume("nope", 0.5F),
        LocalCommandStatus::UnknownTarget
    );
    EXPECT_EQ(
        observer.setSessionMute("d2", "s1", true),
        LocalCommandStatus::UnknownTarget
    ) << "sessions are keyed by device too";
    EXPECT_EQ(
        observer.setSessionVolume("d1", "s2", 0.5F),
        LocalCommandStatus::NotControllable
    );
    EXPECT_EQ(
        observer.setDeviceVolume("d1", std::numeric_limits<float>::quiet_NaN()),
        LocalCommandStatus::InvalidValue
    );
    f.pSpeakers->setFailBackend(true);
    EXPECT_EQ(
        observer.setDeviceVolume("d1", 0.2F), LocalCommandStatus::BackendFailed
    );
    f.pSpeakers->setFailBackend(false);

    const auto events = collectEventsUntil(
        observer, [](const auto &all) { return all.size() >= 4U; }
    );
    EXPECT_TRUE(hasEvent(events, LocalMixerEventKind::DeviceUpdated, "d1"));
    EXPECT_TRUE(hasEvent(events, LocalMixerEventKind::SessionUpdated, "s1"));
    observer.stop();
    EXPECT_EQ(
        observer.setDeviceVolume("d1", 0.5F), LocalCommandStatus::UnknownTarget
    ) << "nothing is controllable while stopped";
}

TEST(
    LocalMixerObserverTest,
    PeaksFollowThePeakPeriodAndKeepTheLatestLevel
)
{
    const Fixture      f;
    LocalMixerObserver observer(f.pHost);
    observer.setPeakPeriod(20ms);
    EXPECT_EQ(f.pMixer->lastPeakSamplingPeriod(), 0ms) << "not before start";

    observer.start();
    EXPECT_EQ(f.pMixer->lastPeakSamplingPeriod(), 20ms);

    f.pSpeakers->emitPeak(0.2F);
    f.pSpeakers->emitPeak(0.4F);
    f.pMusic->emitPeak(0.1F);
    const auto peaks = collectPeaksUntil(
        observer,
        [](const auto &all)
        {
            return std::ranges::any_of(
                       all,
                       [](const LocalPeak &p)
                       {
                           return (p.deviceId == "d1") && p.sessionId.empty() &&
                                  (p.level == 0.4F);
                       }
                   ) &&
                   std::ranges::any_of(
                       all, [](const LocalPeak &p)
                       { return p.target == LocalPeakTarget::Session; }
                   );
        }
    );
    const auto music = std::ranges::find_if(
        peaks, [](const LocalPeak &p) { return p.sessionId == "s1"; }
    );
    ASSERT_NE(music, peaks.end());
    EXPECT_EQ(music->deviceId, "d1");
    EXPECT_FLOAT_EQ(music->level, 0.1F);

    observer.setPeakPeriod(0ms);
    EXPECT_EQ(f.pMixer->lastPeakSamplingPeriod(), 0ms);
    observer.setPeakPeriod(30ms);
    observer.stop();
    EXPECT_EQ(f.pMixer->lastPeakSamplingPeriod(), 0ms);
    observer.start();
    EXPECT_EQ(f.pMixer->lastPeakSamplingPeriod(), 30ms)
        << "the period is kept across stop and start";
    observer.stop();
}

TEST(
    LocalMixerObserverTest,
    WakesOncePerBatch
)
{
    const Fixture      f;
    LocalMixerObserver observer(f.pHost);
    std::atomic<int>   wakes{0};
    observer.setWakeCallback([&wakes] { wakes.fetch_add(1); });
    observer.start();
    EXPECT_EQ(wakes.load(), 1) << "the start-up announcements wake once";

    f.pSpeakers->emitVolume(0.1F);
    f.pSpeakers->emitVolume(0.2F);
    f.pSpeakers->emitVolume(0.3F);
    // The start-up events have not been taken, so these can't wake again.
    std::this_thread::sleep_for(50ms);
    EXPECT_EQ(wakes.load(), 1) << "no new wake until the events are taken";

    // Draining re-arms the wake. (How many more fire while draining depends
    // on how the volume events split into batches, so it isn't checked.)
    (void)collectEventsUntil(
        observer, [](const auto &all) { return all.size() >= 8U; }
    );
    (void)observer.takeEvents();
    const int beforeNext = wakes.load();
    f.pSpeakers->emitVolume(0.4F);
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    while ((wakes.load() == beforeNext) &&
           (std::chrono::steady_clock::now() < deadline))
    {
        std::this_thread::sleep_for(2ms);
    }
    EXPECT_EQ(wakes.load(), beforeNext + 1);
    observer.setWakeCallback(nullptr);
    observer.stop();
}

TEST(
    LocalMixerObserverTest,
    UndrainedEventsCollapseIntoOneResync
)
{
    const Fixture      f;
    LocalMixerObserver observer(f.pHost);
    observer.start();
    (void)observer.takeEvents();

    const size_t overflow = LocalMixerObserver::kMaxQueuedEvents + 10U;
    for (size_t i = 0U; i < overflow; ++i)
    {
        // 0.00 to 0.49, never the 0.99 end marker below.
        f.pSpeakers->emitVolume(static_cast<float>(i % 50U) / 100.0F);
    }
    f.pSpeakers->emitVolume(0.99F);
    // Let vmx deliver everything before draining.
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    while ((observer.snapshot().devices[0].volume != 0.99F) &&
           (std::chrono::steady_clock::now() < deadline))
    {
        std::this_thread::sleep_for(2ms);
    }
    const auto events = observer.takeEvents();
    ASSERT_EQ(events.size(), 1U);
    EXPECT_EQ(events[0].kind, LocalMixerEventKind::Resync);
    EXPECT_FLOAT_EQ(observer.snapshot().devices[0].volume, 0.99F);

    f.pSpeakers->emitVolume(0.5F);
    const auto after = collectEventsUntil(
        observer, [](const auto &all) { return !all.empty(); }
    );
    ASSERT_EQ(after.size(), 1U);
    EXPECT_EQ(after[0].kind, LocalMixerEventKind::DeviceUpdated)
        << "normal events resume after the resync is taken";
    observer.stop();
}

TEST(
    LocalMixerObserverTest,
    StopEmptiesTheModelAndStartReseeds
)
{
    const Fixture      f;
    LocalMixerObserver observer(f.pHost);
    observer.start();
    observer.stop();
    EXPECT_TRUE(observer.takeEvents().empty());
    EXPECT_TRUE(observer.snapshot().devices.empty());

    f.pSpeakers->emitVolume(0.33F); // not observed while stopped
    std::this_thread::sleep_for(20ms);
    EXPECT_TRUE(observer.takeEvents().empty());

    observer.start();
    EXPECT_EQ(observer.takeEvents().size(), 5U);
    EXPECT_FLOAT_EQ(observer.snapshot().devices[0].volume, 0.33F);
    observer.stop();
    EXPECT_THROW(LocalMixerObserver(nullptr), std::invalid_argument);
}

TEST(
    LocalMixerObserverTest,
    RunsBesideAWireBridgeOnTheSameHost
)
{
    const Fixture              f;
    LocalMixerObserver         observer(f.pHost);
    vmxdeck::server::VmxBridge bridge(f.pHost);
    std::atomic<int>           bridgeUpdates{0};
    bridge.setEventCallback(
        [&bridgeUpdates](const vmxDeckMessage_t &msg)
        {
            if (msg.header.msgType == VMXDECK_MSG_DEVICE_UPDATED)
            {
                bridgeUpdates.fetch_add(1);
            }
        }
    );
    observer.start();
    bridge.start();
    (void)observer.takeEvents();

    // A change made from the UI reaches the wire client too.
    EXPECT_EQ(observer.setDeviceVolume("d1", 0.1F), LocalCommandStatus::Ok);
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    while ((bridgeUpdates.load() == 0) &&
           (std::chrono::steady_clock::now() < deadline))
    {
        std::this_thread::sleep_for(2ms);
    }
    EXPECT_GE(bridgeUpdates.load(), 1);
    EXPECT_FALSE(collectEventsUntil(
                     observer, [](const auto &all) { return !all.empty(); }
    ).empty());

    // Peak demand is shared: the bridge leaving keeps the UI's meters.
    observer.setPeakPeriod(40ms);
    bridge.setActivePeakSamplingPeriod(10ms);
    EXPECT_EQ(f.pMixer->lastPeakSamplingPeriod(), 10ms);
    bridge.setEventCallback(nullptr);
    bridge.stop();
    EXPECT_EQ(f.pMixer->lastPeakSamplingPeriod(), 40ms);
    observer.stop();
    EXPECT_EQ(f.pMixer->lastPeakSamplingPeriod(), 0ms);
}

TEST(
    LocalMixerObserverTest,
    ClearingTheWakeCallbackWaitsForACallInFlight
)
{
    const Fixture      f;
    LocalMixerObserver observer(f.pHost);
    std::atomic<bool>  bInside{false};
    std::atomic<bool>  bFinished{false};
    observer.setWakeCallback(
        [&]
        {
            bInside = true;
            std::this_thread::sleep_for(50ms);
            bFinished = true;
        }
    );
    observer.start(); // wakes on this thread
    EXPECT_TRUE(bFinished.load());
    (void)observer.takeEvents();
    bInside   = false;
    bFinished = false;

    f.pSpeakers->emitVolume(0.7F); // wakes on vmx's thread
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    while (!bInside.load() && (std::chrono::steady_clock::now() < deadline))
    {
        std::this_thread::sleep_for(1ms);
    }
    ASSERT_TRUE(bInside.load());
    observer.setWakeCallback(nullptr);
    EXPECT_TRUE(bFinished.load()) << "setWakeCallback returned mid-call";
    observer.stop();
}
