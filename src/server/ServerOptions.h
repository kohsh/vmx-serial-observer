/**
 * @file ServerOptions.h
 * @ingroup vso_server
 * @brief `server` command-line options and their parser.
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <cstdint>
#include <iosfwd>
#include <optional>
#include <string>

namespace vso::server
{

/** @brief Which transport `server` should listen on. */
enum class TransportMode : std::uint8_t
{
    Tcp,        /**< `--tcp <port>`: single-client TCP listener. */
    SerialPort, /**< `--serial <path>`: one explicit serial device. */
    AutoSerial, /**< Default, or `--serial auto`: auto-detect a VSO device. */
};

/** @brief Parsed `server` command-line options (defaults match `--help`). */
struct ServerOptions
{
    TransportMode transportMode = TransportMode::AutoSerial;
    std::string   bindAddr      = "127.0.0.1";    /**< `--bind`. */
    uint16_t      tcpPort       = 9000U;          /**< `--tcp`. */
    std::string   serialPort;                     /**< `--serial` path. */
    uint32_t      baudRate             = 115200U; /**< `--baud`. */
    uint16_t      peakSamplingPeriodMs = 125U;  /**< `--peakSamplingPeriod`. */
    uint32_t      heartbeatTimeoutMs   = 3000U; /**< `--heartbeatTimeout`. */
    bool          bMockMixer           = false; /**< `--mock-mixer`. */
    bool          bListPorts           = false; /**< `--list-ports`. */
    bool          bVerbose             = false; /**< `--verbose`. */
    bool          bQuiet               = false; /**< `--quiet`. */
};

/**
 * @brief Outcome of `parseServerOptions()`: either options to run with, or an
 *        exit code to return straight away (after `--help`, or a usage error).
 */
struct ServerOptionsParseResult
{
    std::optional<ServerOptions> options; /**< Set when `server` should run. */
    int exitCode = 0;                     /**< Used when `options` is empty. */
};

/**
 * @brief Parses the `server` command line.
 *
 * `--tcp` and `--serial` are mutually exclusive. With neither, or with
 * `--serial auto`, the transport mode is `TransportMode::AutoSerial`.
 *
 * @param argc  Argument count, as passed to `main`.
 * @param ppArgv Argument vector, as passed to `main`.
 * @param out   Stream for `--help` output.
 * @param err   Stream for usage errors.
 */
ServerOptionsParseResult parseServerOptions(
    int                argc,
    const char *const *ppArgv,
    std::ostream      &out,
    std::ostream      &err
);

} // namespace vso::server
