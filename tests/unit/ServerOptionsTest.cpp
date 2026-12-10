/**
 * @file ServerOptionsTest.cpp
 * @brief Unit tests for `server` command-line parsing
 *        (`vso::server::parseServerOptions`).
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
    vso::server::ServerOptionsParseResult result;
    std::string                           out;
    std::string                           err;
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
    auto               result = vso::server::parseServerOptions(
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
    EXPECT_EQ(opts.transportMode, vso::server::TransportMode::AutoSerial);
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
            "-v",
            "-q",
        }
    );
    ASSERT_TRUE(outcome.result.options.has_value());
    const auto &opts = *outcome.result.options;
    EXPECT_EQ(opts.transportMode, vso::server::TransportMode::Tcp);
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
    SerialPortAndAutoSerialModes
)
{
    const auto explicitPort = parse({"--serial", "/dev/ttyACM0", "-b", "9600"});
    ASSERT_TRUE(explicitPort.result.options.has_value());
    EXPECT_EQ(
        explicitPort.result.options->transportMode,
        vso::server::TransportMode::SerialPort
    );
    EXPECT_EQ(explicitPort.result.options->serialPort, "/dev/ttyACM0");
    EXPECT_EQ(explicitPort.result.options->baudRate, 9600U);

    const auto autoPort = parse({"-s", "auto"});
    ASSERT_TRUE(autoPort.result.options.has_value());
    EXPECT_EQ(
        autoPort.result.options->transportMode,
        vso::server::TransportMode::AutoSerial
    );

    const auto listPorts = parse({"--list-ports"});
    ASSERT_TRUE(listPorts.result.options.has_value());
    EXPECT_TRUE(listPorts.result.options->bListPorts);
}

TEST(
    ServerOptionsTest,
    TcpAndSerialAreMutuallyExclusive
)
{
    const auto outcome = parse({"--tcp", "9000", "--serial", "COM3"});
    EXPECT_FALSE(outcome.result.options.has_value());
    EXPECT_NE(outcome.result.exitCode, 0);
    EXPECT_NE(outcome.err.find("excludes"), std::string::npos);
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
