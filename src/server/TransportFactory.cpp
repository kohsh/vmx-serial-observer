/**
 * @file TransportFactory.cpp
 * @brief `server` transport construction and VSO serial auto-detection.
 */

/* ==== Application Includes ================================================ */
#include "TransportFactory.h"

#include "Logging.h"

/* ==== Library Includes ==================================================== */
#include <fmt/core.h>
#include <vso/server_transport/SerialTransport.h>
#include <vso/server_transport/TcpServerTransport.h>
#include <vso/wire_protocol/usb_identity.h>

/* ==== Standard Library Includes =========================================== */
#include <optional>
#include <string>
#include <utility>

namespace vso::server
{

/* ==== Forward Declarations ================================================ */

namespace
{

std::shared_ptr<vso::server_transport::ITransport>
createAutoSerialTransport(uint32_t baudRate, std::mutex &logMutex, bool bQuiet);

} // namespace

/* ==== Public Function Implementations ===================================== */

vso::server_transport::SerialMatchCriteria
vsoDeviceCriteria()
{
    return {
        .manufacturer = VSO_USB_MANUFACTURER_STR,
        .product      = VSO_USB_PRODUCT_STR,
        .serialPrefix = VSO_USB_SERIAL_PREFIX_STR,
    };
}

void
listSerialPorts()
{
    const auto ports    = vso::server_transport::enumerateSerialPorts();
    const auto criteria = vsoDeviceCriteria();
    const auto best =
        vso::server_transport::findBestSerialPort(ports, criteria);
    if (ports.empty())
    {
        fmt::print("No serial ports detected.\n");
        return;
    }
    for (const auto &port : ports)
    {
        const int score =
            vso::server_transport::scoreSerialPort(port, criteria);
        const bool bIsBest = best.has_value() && (best->port == port.port);
        fmt::print(
            "{}  score={:<3}{}\n",
            vso::server_transport::formatSerialPortInfo(port), score,
            bIsBest ? "  <-- auto-select" : ""
        );
    }
}

std::shared_ptr<vso::server_transport::ITransport>
createTransport
(
    const ServerOptions &opts,
    std::mutex          &logMutex
)
{
    switch (opts.transportMode)
    {
        case TransportMode::Tcp:
            return std::make_shared<vso::server_transport::TcpServerTransport>(
                opts.bindAddr, opts.tcpPort
            );
        case TransportMode::SerialPort:
        {
            vso::server_transport::SerialConfig cfg;
            cfg.port           = opts.serialPort;
            cfg.baudRate       = opts.baudRate;
            cfg.bAutoReconnect = true;
            return std::make_shared<vso::server_transport::SerialTransport>(
                std::move(cfg)
            );
        }
        case TransportMode::AutoSerial:
        default:
            return createAutoSerialTransport(
                opts.baudRate, logMutex, opts.bQuiet
            );
    }
}

/* ==== Static Function Implementations ===================================== */

namespace
{

std::shared_ptr<vso::server_transport::ITransport>
createAutoSerialTransport
(
    uint32_t    baudRate,
    std::mutex &logMutex,
    bool        bQuiet
)
{
    const auto pLastLoggedPort = std::make_shared<std::string>();
    const auto pWarnedWaiting  = std::make_shared<bool>(false);

    vso::server_transport::SerialConfig cfg;
    cfg.port           = "auto";
    cfg.baudRate       = baudRate;
    cfg.bAutoReconnect = true;
    cfg.portResolver   = [&logMutex, bQuiet, pLastLoggedPort,
                          pWarnedWaiting]() -> std::optional<std::string>
    {
        const auto detected =
            vso::server_transport::detectSerialPort(vsoDeviceCriteria());
        if (!detected.has_value())
        {
            if (!bQuiet && !(*pWarnedWaiting))
            {
                *pWarnedWaiting = true;
                pLastLoggedPort->clear();
                logServerLine(
                    logMutex, "Waiting for VSO USB-C / serial device..."
                );
            }
            return std::nullopt;
        }
        *pWarnedWaiting = false;
        if (*pLastLoggedPort != detected->port)
        {
            *pLastLoggedPort = detected->port;
            if (!bQuiet)
            {
                logServerLine(
                    logMutex,
                    "Auto-detected VSO device: " +
                        vso::server_transport::formatSerialPortInfo(*detected)
                );
            }
        }
        return detected->port;
    };
    return std::make_shared<vso::server_transport::SerialTransport>(
        std::move(cfg)
    );
}

} // namespace

} // namespace vso::server
