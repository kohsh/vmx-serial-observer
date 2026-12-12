/**
 * @file PortListing.h
 * @ingroup vmxdeck_server
 * @brief `server --list-ports`: the serial ports and their VMX Deck match scores.
 */
#pragma once

namespace vmxdeck::server
{

/**
 * @brief Prints every detected serial port with its VMX Deck match score
 *        (`vmxdeck::host_service::vmxDeckDeviceCriteria()`), marking the best one.
 */
void listSerialPorts();

} // namespace vmxdeck::server
