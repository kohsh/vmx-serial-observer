/**
 * @file MixerHostTest.cpp
 * @brief Unit tests for `vmxdeck::mixer_host::MixerHost` and
 *        `vmxdeck::mixer_host::PeakRateRequest`.
 */

/* ==== Application Includes ================================================ */
#include "FakeVmx.h"

/* ==== Library Includes ==================================================== */
#include <gtest/gtest.h>
#include <vmxdeck/mixer_host/MixerHost.h>
#include <vmxdeck/mixer_host/PeakRateRequest.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <memory>
#include <optional>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace
{

using namespace std::chrono_literals;
using vmxdeck::mixer_host::MixerHost;
using vmxdeck::mixer_host::PeakRateRequest;
using vmxdeck::testing::FakeVolumeMixer;

} // namespace

/* ==== Tests =============================================================== */

TEST(
    MixerHostTest,
    StartsWithSamplingOffAndRejectsANullMixer
)
{
    const auto pMixer = std::make_shared<FakeVolumeMixer>();
    pMixer->setPeakSamplingPeriod(50ms);
    const MixerHost host(pMixer);
    EXPECT_EQ(host.mixer(), pMixer);
    EXPECT_EQ(host.activePeakPeriod(), 0ms);
    EXPECT_EQ(pMixer->lastPeakSamplingPeriod(), 0ms);
    EXPECT_THROW(MixerHost(nullptr), std::invalid_argument);
}

TEST(
    MixerHostTest,
    SingleRequestDrivesTheMixer
)
{
    const auto pMixer = std::make_shared<FakeVolumeMixer>();
    MixerHost  host(pMixer);
    {
        auto request = host.requestPeakPeriod(40ms);
        EXPECT_TRUE(request.isActive());
        EXPECT_EQ(request.period(), 40ms);
        EXPECT_EQ(pMixer->lastPeakSamplingPeriod(), 40ms);

        request.update(25ms);
        EXPECT_EQ(pMixer->lastPeakSamplingPeriod(), 25ms);

        request.update(0ms);
        EXPECT_EQ(pMixer->lastPeakSamplingPeriod(), 0ms);
        EXPECT_TRUE(request.isActive()) << "a 0 ms request stays registered";

        request.update(30ms);
        EXPECT_EQ(host.activePeakPeriod(), 30ms);
    }
    EXPECT_EQ(pMixer->lastPeakSamplingPeriod(), 0ms)
        << "destroying the last request stops sampling";
}

TEST(
    MixerHostTest,
    ShortestNonZeroRequestWins
)
{
    const auto pMixer = std::make_shared<FakeVolumeMixer>();
    MixerHost  host(pMixer);

    auto slow = host.requestPeakPeriod(100ms);
    auto none = host.requestPeakPeriod(0ms);
    auto fast = host.requestPeakPeriod(20ms);
    EXPECT_EQ(host.activePeakPeriod(), 20ms);

    fast.reset();
    EXPECT_FALSE(fast.isActive());
    EXPECT_EQ(fast.period(), 0ms);
    EXPECT_EQ(host.activePeakPeriod(), 100ms)
        << "withdrawing the fastest falls back to the next";

    none.update(10ms);
    EXPECT_EQ(host.activePeakPeriod(), 10ms);
    slow.reset();
    none.reset();
    EXPECT_EQ(host.activePeakPeriod(), 0ms);
    EXPECT_EQ(pMixer->lastPeakSamplingPeriod(), 0ms);
}

TEST(
    MixerHostTest,
    OnlyCallsTheMixerWhenTheEffectivePeriodChanges
)
{
    const auto pMixer = std::make_shared<FakeVolumeMixer>();
    MixerHost  host(pMixer);
    const int  initial = pMixer->peakSamplingSetCount(); // the reset to 0

    auto a = host.requestPeakPeriod(50ms); // 0 -> 50
    auto b = host.requestPeakPeriod(80ms); // still 50
    b.update(60ms);                        // still 50
    auto c = host.requestPeakPeriod(0ms);  // still 50
    c.reset();                             // still 50
    b.reset();                             // still 50
    EXPECT_EQ(pMixer->peakSamplingSetCount(), initial + 1);

    a.reset(); // 50 -> 0
    EXPECT_EQ(pMixer->peakSamplingSetCount(), initial + 2);
}

TEST(
    MixerHostTest,
    MovedRequestsKeepTheirRegistration
)
{
    const auto pMixer = std::make_shared<FakeVolumeMixer>();
    MixerHost  host(pMixer);

    auto            first = host.requestPeakPeriod(40ms);
    PeakRateRequest moved(std::move(first));
    // NOLINTNEXTLINE(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
    EXPECT_FALSE(first.isActive());
    EXPECT_TRUE(moved.isActive());
    EXPECT_EQ(host.activePeakPeriod(), 40ms);

    // NOLINTNEXTLINE(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
    first.update(5ms);
    EXPECT_EQ(host.activePeakPeriod(), 40ms) << "a moved-from request is inert";

    PeakRateRequest assigned;
    EXPECT_FALSE(assigned.isActive());
    auto other = host.requestPeakPeriod(15ms);
    assigned   = std::move(moved);
    EXPECT_EQ(host.activePeakPeriod(), 15ms);
    other = std::move(assigned); // withdraws the 15 ms request
    EXPECT_EQ(host.activePeakPeriod(), 40ms);
    other.reset();
    EXPECT_EQ(host.activePeakPeriod(), 0ms);
}

TEST(
    MixerHostTest,
    RequestsMayOutliveTheHost
)
{
    const auto                     pMixer = std::make_shared<FakeVolumeMixer>();
    std::optional<PeakRateRequest> request;
    {
        MixerHost host(pMixer);
        request.emplace(host.requestPeakPeriod(30ms));
        EXPECT_TRUE(request->isActive());
    }
    EXPECT_FALSE(request->isActive());
    request->update(10ms); // must not crash or reach the mixer
    EXPECT_EQ(pMixer->lastPeakSamplingPeriod(), 30ms);
    request.reset();
}

TEST(
    MixerHostTest,
    ConcurrentRequestsSettleToZero
)
{
    const auto pMixer = std::make_shared<FakeVolumeMixer>();
    MixerHost  host(pMixer);

    std::vector<std::thread> threads;
    threads.reserve(8U);
    for (int t = 0; t < 8; ++t)
    {
        threads.emplace_back(
            [&host, t]
            {
                for (int i = 0; i < 200; ++i)
                {
                    auto request = host.requestPeakPeriod(
                        std::chrono::milliseconds(t + 1)
                    );
                    request.update(std::chrono::milliseconds(i % 7));
                }
            }
        );
    }
    for (auto &thread : threads)
    {
        thread.join();
    }
    EXPECT_EQ(host.activePeakPeriod(), 0ms);
    EXPECT_EQ(pMixer->lastPeakSamplingPeriod(), 0ms);
}
