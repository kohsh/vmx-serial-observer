/**
 * @file TestClientOptionsTest.cpp
 * @brief Unit tests for `server_test_client` command-line parsing
 *        (`vmxdeck::server_test_client::parseTestClientOptions`,
 *        `vmxdeck::server_test_client::parseHostPort`).
 */

/* ==== Application Includes ================================================ */
#include "TestClientOptions.h"

/* ==== Library Includes ==================================================== */
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <cstdint>
#include <initializer_list>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

/* ==== Static Function Implementations ===================================== */

namespace
{

struct ParseOutcome
{
    vmxdeck::server_test_client::TestClientOptionsParseResult result;
    std::string                                               out;
    std::string                                               err;
};

ParseOutcome
parse
(
    std::initializer_list<const char *> args
)
{
    std::vector<const char *> argv{"server_test_client"};
    argv.insert(argv.end(), args.begin(), args.end());
    std::ostringstream out;
    std::ostringstream err;
    auto result = vmxdeck::server_test_client::parseTestClientOptions(
        static_cast<int>(argv.size()), argv.data(), out, err
    );
    return {.result = std::move(result), .out = out.str(), .err = err.str()};
}

} // namespace

/* ==== Public Function Implementations ===================================== */

TEST(
    TestClientOptionsTest,
    DefaultsUseLocalTcpEndpoint
)
{
    const auto outcome = parse({});
    ASSERT_TRUE(outcome.result.options.has_value());
    const auto &opts = *outcome.result.options;
    EXPECT_EQ(opts.tcpHost, "127.0.0.1");
    EXPECT_EQ(opts.tcpPort, 9000U);
    EXPECT_TRUE(opts.serialPort.empty());
    EXPECT_EQ(opts.baudRate, 115200U);
    EXPECT_EQ(opts.peakSamplingPeriodMs, 125U);
    EXPECT_EQ(opts.pingIntervalMs, 1000U);
    EXPECT_EQ(opts.heartbeatTimeoutMs, 3500U);
    EXPECT_FALSE(opts.bHeadless);
    EXPECT_FALSE(opts.bNoReconnect);
    EXPECT_FALSE(opts.bLogPeaks);
}

TEST(
    TestClientOptionsTest,
    ParsesEveryOption
)
{
    const auto tcp = parse(
        {
            "--tcp",
            "localhost:4242",
            "-p",
            "50",
            "--pingInterval",
            "250",
            "--heartbeatTimeout",
            "0",
            "--headless",
            "--no-reconnect",
            "--log-peaks",
        }
    );
    ASSERT_TRUE(tcp.result.options.has_value());
    EXPECT_EQ(tcp.result.options->tcpHost, "localhost");
    EXPECT_EQ(tcp.result.options->tcpPort, 4242U);
    EXPECT_EQ(tcp.result.options->peakSamplingPeriodMs, 50U);
    EXPECT_EQ(tcp.result.options->pingIntervalMs, 250U);
    EXPECT_EQ(tcp.result.options->heartbeatTimeoutMs, 0U);
    EXPECT_TRUE(tcp.result.options->bHeadless);
    EXPECT_TRUE(tcp.result.options->bNoReconnect);
    EXPECT_TRUE(tcp.result.options->bLogPeaks);

    const auto serial = parse({"-s", "/dev/ttys004", "-b", "9600"});
    ASSERT_TRUE(serial.result.options.has_value());
    EXPECT_EQ(serial.result.options->serialPort, "/dev/ttys004");
    EXPECT_EQ(serial.result.options->baudRate, 9600U);
}

TEST(
    TestClientOptionsTest,
    RejectsInvalidTcpEndpoint
)
{
    for (const char *pSpec :
         {"9000", "host:", ":9000", "host:0", "host:65536", "host:abc"})
    {
        const auto outcome = parse({"--tcp", pSpec});
        EXPECT_FALSE(outcome.result.options.has_value()) << pSpec;
        EXPECT_NE(outcome.result.exitCode, 0) << pSpec;
        EXPECT_NE(outcome.err.find("Invalid --tcp endpoint"), std::string::npos)
            << pSpec;
    }
}

TEST(
    TestClientOptionsTest,
    TcpAndSerialAreMutuallyExclusive
)
{
    const auto outcome = parse({"--tcp", "127.0.0.1:9000", "-s", "COM4"});
    EXPECT_FALSE(outcome.result.options.has_value());
    EXPECT_NE(outcome.result.exitCode, 0);
    EXPECT_NE(outcome.err.find("excludes"), std::string::npos);
}

TEST(
    TestClientOptionsTest,
    HelpPrintsUsageAndExitsSuccessfully
)
{
    const auto outcome = parse({"--help"});
    EXPECT_FALSE(outcome.result.options.has_value());
    EXPECT_EQ(outcome.result.exitCode, 0);
    EXPECT_NE(outcome.out.find("--headless"), std::string::npos);
}

TEST(
    TestClientOptionsTest,
    ParseHostPortSplitsAtLastColon
)
{
    std::string host;
    uint16_t    port = 0U;
    ASSERT_TRUE(
        vmxdeck::server_test_client::parseHostPort("::1:65535", host, port)
    );
    EXPECT_EQ(host, "::1");
    EXPECT_EQ(port, 65535U);
}
