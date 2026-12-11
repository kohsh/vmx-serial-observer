/**
 * @file PortListing.cpp
 * @ingroup vso_server
 * @brief `server --list-ports`: the serial ports and their VSO match scores.
 */

/* ==== Application Includes ================================================ */
#include "PortListing.h"

/* ==== Library Includes ==================================================== */
#include <fmt/core.h>
#include <vso/host_service/ClientHost.h>
#include <vso/server_transport/SerialDiscovery.h>

namespace vso::server
{

/* ==== Public Function Implementations ===================================== */

void
listSerialPorts()
{
    const auto ports    = vso::server_transport::enumerateSerialPorts();
    const auto criteria = vso::host_service::vsoDeviceCriteria();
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

} // namespace vso::server
