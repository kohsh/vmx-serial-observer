/**
 * @file TransportFactory.h
 * @ingroup vso_server
 * @brief Builds the `server` transport from its options, including VSO
 *        serial auto-detection.
 */
#pragma once

/* ==== Application Includes ================================================ */
#include "ServerOptions.h"

/* ==== Library Includes ==================================================== */
#include <vso/server_transport/ITransport.h>
#include <vso/server_transport/SerialDiscovery.h>

/* ==== Standard Library Includes =========================================== */
#include <memory>
#include <mutex>

namespace vso::server
{

/**
 * @brief USB identity a VSO client advertises, built from
 *        `<vso/wire_protocol/usb_identity.h>`.
 */
vso::server_transport::SerialMatchCriteria vsoDeviceCriteria();

/**
 * @brief Prints every detected serial port with its VSO match score and marks
 *        the one auto-detection would pick (`server --list-ports`).
 */
void listSerialPorts();

/**
 * @brief Creates the transport selected by @p opts.
 *
 * - `TransportMode::Tcp`: `TcpServerTransport` on `bindAddr:tcpPort`.
 * - `TransportMode::SerialPort`: `SerialTransport` on `serialPort`, with
 *   auto-reconnect.
 * - `TransportMode::AutoSerial`: `SerialTransport` that re-runs VSO device
 *   detection on every (re)connect and logs detection changes unless
 *   `bQuiet`.
 *
 * @param opts     Parsed options.
 * @param logMutex Serializes the auto-detect log lines; must outlive the
 *                 returned transport.
 */
std::shared_ptr<vso::server_transport::ITransport>
createTransport(const ServerOptions &opts, std::mutex &logMutex);

} // namespace vso::server
