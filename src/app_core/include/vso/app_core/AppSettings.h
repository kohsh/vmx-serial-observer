/**
 * @file AppSettings.h
 * @ingroup vso_app_core
 * @brief The settings a host app applies to its `vso::app_core::AppCore`.
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <cstdint>
#include <string>

namespace vso::app_core
{

/**
 * @brief Which client sources run, and where.
 *
 * Plain values only, so Swift and C++/CLI can build one directly.
 */
struct AppSettings
{
    bool        bSerialEnabled = true; /**< Serve VSO devices over serial. */
    std::string serialPort;            /**< Fixed port; empty auto-detects. */
    uint32_t    serialBaudRate = 115200U; /**< Serial baud rate. */
    bool        bTcpEnabled    = false;   /**< Serve wire clients over TCP. */
    std::string tcpBindHost    = "127.0.0.1"; /**< TCP bind address. */
    uint16_t    tcpPort        = 9000U;       /**< TCP port (0: ephemeral). */
    uint32_t    maxTcpClients  = 8U;          /**< Live TCP clients allowed;
                                                   also the web mixer's cap. */
    bool        bWebEnabled    = false; /**< Serve the web mixer page and its
                                             browsers (HTTP + WebSocket). */
    std::string webBindHost    = "0.0.0.0"; /**< Web bind address: the local
                                                 network by default. */
    uint16_t    webPort        = 8080U;     /**< Web port (0: ephemeral). */
};

} // namespace vso::app_core
