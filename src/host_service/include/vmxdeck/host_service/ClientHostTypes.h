/**
 * @file ClientHostTypes.h
 * @ingroup vmxdeck_host_service
 * @brief Configuration types of `vmxdeck::host_service::ClientHost` (and, through
 *        `ClientHostStatus.h`, its status types).
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmxdeck/host_service/ClientHostStatus.h>
#include <vmxdeck/server_transport/SerialDiscovery.h>
#include <vmxdeck/web_service/WebListener.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace vmxdeck::host_service
{

/* ==== Configuration ======================================================= */

/** @brief The serial client source. */
struct SerialSourceConfig
{
    bool bEnabled = false; /**< Serve VMX Deck devices over serial. */
    /** @brief A fixed port path; empty serves every port that identifies
     *         itself as a VMX Deck device (USB strings in `usb_identity.h`). */
    std::string port;
    uint32_t    baudRate = 115200U; /**< Baud rate for every serial port. */
    /** @brief How often the port list is re-read for plugged devices. */
    std::chrono::milliseconds pollInterval = std::chrono::milliseconds(500);
    /** @brief Port lister; empty means the OS's. Tests replace it. */
    std::function<std::vector<vmxdeck::server_transport::SerialPortInfo>()>
        enumerator;
};

/** @brief The TCP client source. */
struct TcpSourceConfig
{
    bool        bEnabled = false;       /**< Serve clients over TCP. */
    std::string bindHost = "127.0.0.1"; /**< `0.0.0.0` serves the network. */
    uint16_t    port     = 0U;          /**< 0 picks an ephemeral port. */
    size_t      maxConnections = 8U;    /**< Live TCP clients allowed. */
};

/** @brief The web source: the mixer page over HTTP, clients over WebSocket. */
struct WebSourceConfig
{
    bool        bEnabled       = false;     /**< Serve the page and `/ws`. */
    std::string bindHost       = "0.0.0.0"; /**< The local network by default;
                                           `127.0.0.1` keeps it on this host. */
    uint16_t    port           = 0U;        /**< 0 picks an ephemeral port. */
    size_t      maxConnections = 8U; /**< Live WebSocket clients allowed. */
    /** @brief The page's files; unset serves only `/ws`. */
    vmxdeck::web_service::WebAssetLookup assets;
};

/** @brief Everything a `ClientHost` serves, and how. */
struct ClientHostConfig
{
    SerialSourceConfig serial; /**< Serial source (off by default). */
    TcpSourceConfig    tcp;    /**< TCP source (off by default). */
    WebSourceConfig    web;    /**< Web source (off by default). */
    /** @brief Peak period used when a client asks for 0. */
    std::chrono::milliseconds defaultPeakPeriod =
        std::chrono::milliseconds(125);
    /** @brief Client inactivity timeout (`0ms` disables it). */
    std::chrono::milliseconds heartbeatTimeout =
        std::chrono::milliseconds(3000);
    /** @brief Optional sink for the host's and every session's log lines.
     *         Called from several threads; must be thread-safe. */
    std::function<void(const std::string &)> logCallback;
};

} // namespace vmxdeck::host_service
