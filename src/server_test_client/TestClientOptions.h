/**
 * @file TestClientOptions.h
 * @ingroup vmxdeck_server_test_client
 * @brief `server_test_client` command-line options and their parser.
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <cstdint>
#include <iosfwd>
#include <optional>
#include <string>

namespace vmxdeck::server_test_client
{

/** @brief Parsed `server_test_client` options (defaults match `--help`). */
struct TestClientOptions
{
    std::string tcpHost = "127.0.0.1"; /**< Host part of `--tcp`. */
    uint16_t    tcpPort = 9000U;       /**< Port part of `--tcp`. */
    std::string serialPort; /**< `--serial`; when set, TCP is not used. */
    uint32_t    baudRate             = 115200U; /**< `--baud`. */
    uint16_t    peakSamplingPeriodMs = 125U;    /**< `--peakSamplingPeriod`. */
    uint32_t    pingIntervalMs       = 1000U;   /**< `--pingInterval`. */
    uint32_t    heartbeatTimeoutMs   = 3500U;   /**< `--heartbeatTimeout`. */
    bool        bHeadless            = false;   /**< `--headless`. */
    bool        bNoReconnect         = false;   /**< `--no-reconnect`. */
    bool        bLogPeaks            = false;   /**< `--log-peaks`. */
};

/**
 * @brief Outcome of `parseTestClientOptions()`: either options to run with,
 *        or an exit code to return straight away (after `--help`, a usage
 *        error or an invalid `--tcp` endpoint).
 */
struct TestClientOptionsParseResult
{
    std::optional<TestClientOptions> options; /**< Set when the client runs. */
    int exitCode = 0; /**< Used when `options` is empty. */
};

/**
 * @brief Splits `host:port` at the last colon.
 * @return False if either part is empty or the port is not 1..65535.
 */
bool
parseHostPort(const std::string &spec, std::string &outHost, uint16_t &outPort);

/**
 * @brief Parses the `server_test_client` command line.
 *
 * `--tcp` and `--serial` are mutually exclusive. Without `--serial`, the
 * `--tcp` endpoint (default `127.0.0.1:9000`) must be a valid `host:port`.
 *
 * @param argc   Argument count, as passed to `main`.
 * @param ppArgv Argument vector, as passed to `main`.
 * @param out    Stream for `--help` output.
 * @param err    Stream for usage errors.
 */
TestClientOptionsParseResult parseTestClientOptions(
    int                argc,
    const char *const *ppArgv,
    std::ostream      &out,
    std::ostream      &err
);

} // namespace vmxdeck::server_test_client
