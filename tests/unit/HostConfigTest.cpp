/**
 * @file HostConfigTest.cpp
 * @brief Unit tests for `vmxdeck::server::makeClientHostConfig()`.
 */

/* ==== Application Includes ================================================ */
#include "HostConfig.h"
#include "ServerOptions.h"

/* ==== Library Includes ==================================================== */
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <string>

namespace
{

using namespace std::chrono_literals;
using vmxdeck::server::makeClientHostConfig;
using vmxdeck::server::ServerOptions;

} // namespace

/* ==== Tests =============================================================== */

TEST(
    HostConfigTest,
    DefaultsServeAutoDetectedSerialOnly
)
{
    const auto cfg = makeClientHostConfig(ServerOptions{}, {});
    EXPECT_TRUE(cfg.serial.bEnabled);
    EXPECT_TRUE(cfg.serial.port.empty()) << "auto-detect";
    EXPECT_EQ(cfg.serial.baudRate, 115200U);
    EXPECT_FALSE(cfg.tcp.bEnabled);
    EXPECT_FALSE(cfg.web.bEnabled);
    EXPECT_EQ(cfg.web.bindHost, "0.0.0.0");
    EXPECT_EQ(cfg.web.port, 8080U);
    ASSERT_TRUE(cfg.web.assets) << "the embedded page";
    EXPECT_TRUE(cfg.web.assets("/index.html").has_value());
    EXPECT_EQ(cfg.defaultPeakPeriod, 125ms);
    EXPECT_EQ(cfg.heartbeatTimeout, 3000ms);
    EXPECT_FALSE(cfg.logCallback) << "no sink given";
}

TEST(
    HostConfigTest,
    MapsEveryOption
)
{
    ServerOptions opts;
    opts.bServeTcp            = true;
    opts.bServeSerial         = true;
    opts.bindAddr             = "0.0.0.0";
    opts.tcpPort              = 9100U;
    opts.maxClients           = 3U;
    opts.serialPort           = "/dev/ttyACM0";
    opts.baudRate             = 9600U;
    opts.peakSamplingPeriodMs = 50U;
    opts.heartbeatTimeoutMs   = 0U;
    opts.bServeWeb            = true;
    opts.webPort              = 8181U;
    opts.webBindAddr          = "127.0.0.1";

    std::string logged;
    const auto  cfg = makeClientHostConfig(
        opts, [&logged](const std::string &line) { logged = line; }
    );
    EXPECT_TRUE(cfg.serial.bEnabled);
    EXPECT_EQ(cfg.serial.port, "/dev/ttyACM0");
    EXPECT_EQ(cfg.serial.baudRate, 9600U);
    EXPECT_TRUE(cfg.tcp.bEnabled);
    EXPECT_EQ(cfg.tcp.bindHost, "0.0.0.0");
    EXPECT_EQ(cfg.tcp.port, 9100U);
    EXPECT_EQ(cfg.tcp.maxConnections, 3U);
    EXPECT_TRUE(cfg.web.bEnabled);
    EXPECT_EQ(cfg.web.bindHost, "127.0.0.1");
    EXPECT_EQ(cfg.web.port, 8181U);
    EXPECT_EQ(cfg.web.maxConnections, 3U);
    EXPECT_EQ(cfg.defaultPeakPeriod, 50ms);
    EXPECT_EQ(cfg.heartbeatTimeout, 0ms);
    ASSERT_TRUE(cfg.logCallback);
    cfg.logCallback("hello");
    EXPECT_EQ(logged, "hello");

    opts.bServeSerial = false;
    EXPECT_FALSE(makeClientHostConfig(opts, {}).serial.bEnabled);
}
