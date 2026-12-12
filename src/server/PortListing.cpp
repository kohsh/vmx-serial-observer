/**
 * @file PortListing.cpp
 * @ingroup vmxdeck_server
 * @brief `server --list-ports`: the serial ports and their VMX Deck match scores.
 */

/* ==== Application Includes ================================================ */
#include "PortListing.h"

/* ==== Library Includes ==================================================== */
#include <fmt/core.h>
#include <vmxdeck/host_service/ClientHost.h>
#include <vmxdeck/server_transport/SerialDiscovery.h>

namespace vmxdeck::server
{

/* ==== Public Function Implementations ===================================== */

void
listSerialPorts()
{
    const auto ports    = vmxdeck::server_transport::enumerateSerialPorts();
    const auto criteria = vmxdeck::host_service::vmxDeckDeviceCriteria();
    const auto best =
        vmxdeck::server_transport::findBestSerialPort(ports, criteria);
    if (ports.empty())
    {
        fmt::print("No serial ports detected.\n");
        return;
    }
    for (const auto &port : ports)
    {
        const int score =
            vmxdeck::server_transport::scoreSerialPort(port, criteria);
        const bool bIsBest = best.has_value() && (best->port == port.port);
        fmt::print(
            "{}  score={:<3}{}\n",
            vmxdeck::server_transport::formatSerialPortInfo(port), score,
            bIsBest ? "  <-- auto-select" : ""
        );
    }
}

} // namespace vmxdeck::server
