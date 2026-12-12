/**
 * @file AppCoreTest.cpp
 * @brief Unit tests for `vmxdeck::app_core::AppCore`.
 */

/* ==== Library Includes ==================================================== */
#include "WebSocketTestClient.h"

#include <gtest/gtest.h>
#include <vmxdeck/app_core/AppCore.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <string>
#include <thread>

namespace
{

using namespace std::chrono_literals;
using vmxdeck::app_core::AppCore;
using vmxdeck::app_core::AppSettings;
using vmxdeck::host_service::SerialSourceState;
using vmxdeck::host_service::TcpSourceState;
using vmxdeck::host_service::WebSourceState;
using vmxdeck::local_mixer::LocalCommandStatus;
using vmxdeck::testing::httpGet;

/* ==== Forward Declarations ================================================ */

bool        waitUntil(const std::function<bool()> &done);
AppSettings tcpOnly();

/* ==== Static Function Implementations ===================================== */

bool
waitUntil
(
    const std::function<bool()> &done
)
{
    const auto deadline = std::chrono::steady_clock::now() + 3s;
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (done())
        {
            return true;
        }
        std::this_thread::sleep_for(5ms);
    }
    return false;
}

/** @brief TCP on an ephemeral loopback port, no serial. */
AppSettings
tcpOnly()
{
    AppSettings settings;
    settings.bSerialEnabled = false;
    settings.bTcpEnabled    = true;
    settings.tcpPort        = 0U;
    return settings;
}

} // namespace

/* ==== Tests =============================================================== */

TEST(
    AppCoreTest,
    AnEmptyHandleAnswersHarmlessly
)
{
    AppCore core;
    EXPECT_FALSE(core.isValid());
    EXPECT_FALSE(core.start({}));
    EXPECT_FALSE(core.isRunning());
    EXPECT_TRUE(core.mixerSnapshot().devices.empty());
    EXPECT_TRUE(core.takeMixerEvents().empty());
    EXPECT_EQ(
        core.setDeviceVolume("d", 0.5F), LocalCommandStatus::UnknownTarget
    );
    core.setWakeHandler(nullptr, nullptr);
    core.stop();
}

TEST(
    AppCoreTest,
    RunsTheMixerAndTheClientSources
)
{
    AppCore core = AppCore::create(true);
    ASSERT_TRUE(core.isValid());

    std::atomic<int> wakes{0};
    core.setWakeHandler(
        [](void *pContext)
        { static_cast<std::atomic<int> *>(pContext)->fetch_add(1); }, &wakes
    );
    ASSERT_TRUE(core.start(tcpOnly())) << core.lastError();
    EXPECT_TRUE(core.isRunning());
    EXPECT_GE(wakes.load(), 1);

    const auto mixer = core.mixerSnapshot();
    ASSERT_FALSE(mixer.devices.empty()) << "the mock mixer has devices";
    EXPECT_FALSE(core.takeMixerEvents().empty());

    const auto &device = mixer.devices.front();
    EXPECT_EQ(core.setDeviceVolume(device.id, 0.3F), LocalCommandStatus::Ok);
    EXPECT_TRUE(waitUntil(
        [&core, &device]
        {
            return std::ranges::any_of(
                core.mixerSnapshot().devices,
                [&device](const auto &d)
                {
                    return (d.id == device.id) && (d.volume > 0.29F) &&
                           (d.volume < 0.31F);
                }
            );
        }
    ));

    const auto clients = core.clientSnapshot();
    EXPECT_EQ(clients.tcp.state, TcpSourceState::Listening);
    EXPECT_EQ(clients.serial.state, SerialSourceState::Off);
    EXPECT_FALSE(core.takeClientEvents().empty());

    core.setPeakPeriodMs(20U);
    EXPECT_TRUE(waitUntil([&core] { return !core.takePeaks().empty(); }))
        << "the mock mixer's peaks animate";

    core.setWakeHandler(nullptr, nullptr);
    core.stop();
    EXPECT_FALSE(core.isRunning());
    EXPECT_EQ(core.clientSnapshot().tcp.state, TcpSourceState::Off);
}

TEST(
    AppCoreTest,
    AppliesSettingsAndReportsFailures
)
{
    AppCore core = AppCore::create(true);
    ASSERT_TRUE(core.isValid());
    ASSERT_TRUE(core.start(tcpOnly()));

    // Network clients off: the TCP source stops.
    auto settings        = tcpOnly();
    settings.bTcpEnabled = false;
    EXPECT_TRUE(core.applySettings(settings));
    EXPECT_EQ(core.clientSnapshot().tcp.state, TcpSourceState::Off);
    EXPECT_FALSE(core.settings().bTcpEnabled);

    // A bad bind address fails with a message for the user.
    settings.bTcpEnabled = true;
    settings.tcpBindHost = "not-an-address";
    EXPECT_FALSE(core.applySettings(settings));
    EXPECT_EQ(core.clientSnapshot().tcp.state, TcpSourceState::Error);
    EXPECT_NE(core.lastError().find("not-an-address"), std::string::npos);

    // Copies share one core.
    const AppCore copy =
        core; // NOLINT(performance-unnecessary-copy-initialization)
    EXPECT_TRUE(copy.isRunning());
    core.stop();
    EXPECT_FALSE(copy.isRunning());
}

TEST(
    AppCoreTest,
    TheWebMixerSwitchesOnAndOff
)
{
    AppCore core = AppCore::create(true);
    ASSERT_TRUE(core.isValid());
    EXPECT_FALSE(AppSettings{}.bWebEnabled) << "off by default";
    EXPECT_EQ(AppSettings{}.webBindHost, "0.0.0.0");
    EXPECT_EQ(AppSettings{}.webPort, 8080U);

    auto settings        = tcpOnly();
    settings.bWebEnabled = true;
    settings.webBindHost = "127.0.0.1";
    settings.webPort     = 0U;
    ASSERT_TRUE(core.start(settings)) << core.lastError();
    const auto web = core.clientSnapshot().web;
    ASSERT_EQ(web.state, WebSourceState::Listening);
    const auto port = static_cast<uint16_t>(
        std::stoi(web.endpoint.substr(web.endpoint.rfind(':') + 1U))
    );
    const auto page = httpGet(port, "/");
    EXPECT_EQ(page.status, 200) << "the embedded page";
    EXPECT_NE(page.body.find("VMX Deck"), std::string::npos);

    // Only the web source changes; TCP keeps listening.
    settings.bWebEnabled = false;
    EXPECT_TRUE(core.applySettings(settings));
    EXPECT_EQ(core.clientSnapshot().web.state, WebSourceState::Off);
    EXPECT_EQ(core.clientSnapshot().tcp.state, TcpSourceState::Listening);

    settings.bWebEnabled = true;
    settings.webBindHost = "not-an-address";
    EXPECT_FALSE(core.applySettings(settings));
    EXPECT_EQ(core.clientSnapshot().web.state, WebSourceState::Error);
    EXPECT_NE(core.lastError().find("not-an-address"), std::string::npos)
        << core.lastError();
    core.stop();
}
