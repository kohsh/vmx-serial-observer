/**
 * @file ServerOptions.h
 * @ingroup vmxdeck_server
 * @brief `server` command-line options and their parser.
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <cstdint>
#include <iosfwd>
#include <optional>
#include <string>

namespace vmxdeck::server
{

/** @brief Options for one run of `server`. */
struct ServerOptions
{
    bool        bServeTcp    = false; /**< `--tcp` given: serve TCP clients. */
    bool        bServeSerial = true;  /**< `--serial` given, or neither
                                           `--tcp` nor `--serial`. */
    std::string bindAddr     = "127.0.0.1"; /**< `--bind`. */
    uint16_t    tcpPort      = 9000U;       /**< `--tcp`. */
    uint32_t    maxClients   = 8U;          /**< `--max-clients` (TCP). */
    bool        bServeWeb    = false;       /**< `--web` given: serve the web
                                              mixer page and browsers. */
    uint16_t    webPort      = 8080U;       /**< `--web` port. */
    std::string webBindAddr  = "0.0.0.0";   /**< `--web-bind`: the local
                                              network by default. */
    std::string serialPort; /**< `--serial` path; empty for auto-detect. */
    uint32_t    baudRate             = 115200U; /**< `--baud`. */
    uint16_t    peakSamplingPeriodMs = 125U;    /**< `--peakSamplingPeriod`. */
    uint32_t    heartbeatTimeoutMs   = 3000U;   /**< `--heartbeatTimeout`. */
    bool        bMockMixer           = false;   /**< `--mock-mixer`. */
    bool        bListPorts           = false;   /**< `--list-ports`. */
    bool        bVerbose             = false;   /**< `--verbose`. */
    bool        bQuiet               = false;   /**< `--quiet`. */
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
 * `--tcp` and `--serial` may be given together to serve both. With
 * neither, `server` auto-detects VMX Deck devices over serial, as it does for
 * `--serial auto` (which leaves `ServerOptions::serialPort` empty).
 * `--web` adds the web mixer to either, on its own port (8080 unless one is
 * given after it).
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

} // namespace vmxdeck::server
