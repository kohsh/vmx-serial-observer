/**
 * @file ServerSessionStats.h
 * @ingroup vmxdeck_server
 * @brief `vmxdeck::server::ServerSessionStats`, on its own so status types can
 *        carry it without the session's threading headers (which C++/CLI
 *        code cannot include).
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <cstdint>

namespace vmxdeck::server
{

/** @brief Snapshot of cumulative frame and command telemetry for
 * ServerSession. */
struct ServerSessionStats
{
    uint32_t framesRx   = 0U; /**< Total CRC-verified frames decoded from
                                   clients. */
    uint32_t framesTx   = 0U; /**< Total frames transmitted to clients. */
    uint32_t crcErrors  = 0U; /**< Incoming frames rejected for CRC mismatch. */
    uint32_t cobsErrors = 0U; /**< Incoming frames rejected for invalid COBS
                                   encoding. */
    uint32_t snapshotsSent   = 0U; /**< Full device/session snapshots sent. */
    uint32_t commandsHandled = 0U; /**< Client control commands processed. */
};

} // namespace vmxdeck::server
