/**
 * @file ServerOptionsTest.cpp
 * @brief Unit tests for `server` command-line parsing
 *        (`vmxdeck::server::parseServerOptions`).
 */

/* ==== Application Includes ================================================ */
#include "ServerOptions.h"

/* ==== Library Includes ==================================================== */
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <initializer_list>
#include <sstream>
#include <string>
#include <vector>

/* ==== Static Function Implementations ===================================== */

namespace
{

struct ParseOutcome
{
    vmxdeck::server::ServerOptionsParseResult result;
    std::string                               out;
    std::string                               err;
};

ParseOutcome
parse
(
    std::initializer_list<const char *> args
)
{
    std::vector<const char *> argv{"server"};
    argv.insert(argv.end(), args.begin(), args.end());
    std::ostringstream out;
    std::ostringstream err;
    auto               result = vmxdeck::server::parseServerOptions(
        static_cast<int>(argv.size()), argv.data(), out, err
    );
    return {.result = std::move(result), .out = out.str(), .err = err.str()};
}

} // namespace

/* ==== Public Function Implementations ===================================== */

TEST(
    ServerOptionsTest,
    DefaultsSelectAutoSerial
)
{
    const auto outcome = parse({});
    ASSERT_TRUE(outcome.result.options.has_value());
    const auto &opts = *outcome.result.options;
    EXPECT_FALSE(opts.bServeTcp);
    EXPECT_TRUE(opts.bServeSerial);
    EXPECT_EQ(opts.maxClients, 8U);
    EXPECT_EQ(opts.bindAddr, "127.0.0.1");
    EXPECT_EQ(opts.tcpPort, 9000U);
    EXPECT_TRUE(opts.serialPort.empty());
    EXPECT_EQ(opts.baudRate, 115200U);
    EXPECT_EQ(opts.peakSamplingPeriodMs, 125U);
    EXPECT_EQ(opts.heartbeatTimeoutMs, 3000U);
    EXPECT_FALSE(opts.bMockMixer);
    EXPECT_FALSE(opts.bListPorts);
    EXPECT_FALSE(opts.bVerbose);
    EXPECT_FALSE(opts.bQuiet);
    EXPECT_FALSE(opts.bServeWeb) << "the web mixer is off by default";
    EXPECT_EQ(opts.webPort, 8080U);
    EXPECT_EQ(opts.webBindAddr, "0.0.0.0");
}

TEST(
    ServerOptionsTest,
    TcpModeWithAllOptions
)
{
    const auto outcome = parse(
        {
            "--tcp",
            "0",
            "--bind",
            "0.0.0.0",
            "-p",
            "50",
            "--heartbeatTimeout",
            "0",
            "--mock-mixer",
            "--max-clients",
            "3",
            "-v",
            "-q",
        }
    );
    ASSERT_TRUE(outcome.result.options.has_value());
    const auto &opts = *outcome.result.options;
    EXPECT_TRUE(opts.bServeTcp);
    EXPECT_FALSE(opts.bServeSerial);
    EXPECT_EQ(opts.maxClients, 3U);
    EXPECT_EQ(opts.tcpPort, 0U);
    EXPECT_EQ(opts.bindAddr, "0.0.0.0");
    EXPECT_EQ(opts.peakSamplingPeriodMs, 50U);
    EXPECT_EQ(opts.heartbeatTimeoutMs, 0U);
    EXPECT_TRUE(opts.bMockMixer);
    EXPECT_TRUE(opts.bVerbose);
    EXPECT_TRUE(opts.bQuiet);
}

TEST(
    ServerOptionsTest,
    SerialPortAndAutoDetect
)
{
    const auto explicitPort = parse({"--serial", "/dev/ttyACM0", "-b", "9600"});
    ASSERT_TRUE(explicitPort.result.options.has_value());
    EXPECT_TRUE(explicitPort.result.options->bServeSerial);
    EXPECT_FALSE(explicitPort.result.options->bServeTcp);
    EXPECT_EQ(explicitPort.result.options->serialPort, "/dev/ttyACM0");
    EXPECT_EQ(explicitPort.result.options->baudRate, 9600U);

    const auto autoPort = parse({"-s", "auto"});
    ASSERT_TRUE(autoPort.result.options.has_value());
    EXPECT_TRUE(autoPort.result.options->bServeSerial);
    EXPECT_TRUE(autoPort.result.options->serialPort.empty())
        << "'auto' means auto-detect";

    const auto listPorts = parse({"--list-ports"});
    ASSERT_TRUE(listPorts.result.options.has_value());
    EXPECT_TRUE(listPorts.result.options->bListPorts);
}

TEST(
    ServerOptionsTest,
    TcpAndSerialCombine
)
{
    const auto outcome = parse({"--tcp", "9000", "--serial", "COM3"});
    ASSERT_TRUE(outcome.result.options.has_value());
    EXPECT_TRUE(outcome.result.options->bServeTcp);
    EXPECT_TRUE(outcome.result.options->bServeSerial);
    EXPECT_EQ(outcome.result.options->serialPort, "COM3");

    const auto bothAuto = parse({"--tcp", "0", "--serial", "auto"});
    ASSERT_TRUE(bothAuto.result.options.has_value());
    EXPECT_TRUE(bothAuto.result.options->bServeSerial);
    EXPECT_TRUE(bothAuto.result.options->serialPort.empty());
}

TEST(
    ServerOptionsTest,
    WebAddsToTheOtherSources
)
{
    const auto bare = parse({"--web"});
    ASSERT_TRUE(bare.result.options.has_value());
    EXPECT_TRUE(bare.result.options->bServeWeb);
    EXPECT_EQ(bare.result.options->webPort, 8080U) << "the default port";
    EXPECT_TRUE(bare.result.options->bServeSerial)
        << "serial stays the default";
    EXPECT_FALSE(bare.result.options->bServeTcp);

    const auto withPort =
        parse({"--web", "0", "--web-bind", "127.0.0.1", "--tcp", "9000"});
    ASSERT_TRUE(withPort.result.options.has_value());
    EXPECT_TRUE(withPort.result.options->bServeWeb);
    EXPECT_EQ(withPort.result.options->webPort, 0U);
    EXPECT_EQ(withPort.result.options->webBindAddr, "127.0.0.1");
    EXPECT_TRUE(withPort.result.options->bServeTcp);
    EXPECT_FALSE(withPort.result.options->bServeSerial);

    const auto badPort = parse({"--web", "not-a-port"});
    EXPECT_FALSE(badPort.result.options.has_value());
}

TEST(
    ServerOptionsTest,
    RejectsUnknownAndMalformedArguments
)
{
    const auto unknown = parse({"--no-such-flag"});
    EXPECT_FALSE(unknown.result.options.has_value());
    EXPECT_NE(unknown.result.exitCode, 0);

    const auto badPort = parse({"--tcp", "not-a-number"});
    EXPECT_FALSE(badPort.result.options.has_value());
    EXPECT_NE(badPort.result.exitCode, 0);
}

TEST(
    ServerOptionsTest,
    HelpPrintsUsageAndExitsSuccessfully
)
{
    const auto outcome = parse({"--help"});
    EXPECT_FALSE(outcome.result.options.has_value());
    EXPECT_EQ(outcome.result.exitCode, 0);
    EXPECT_NE(outcome.out.find("--mock-mixer"), std::string::npos);
    EXPECT_NE(outcome.out.find("--list-ports"), std::string::npos);
}
