/**
 * @file PortListing.h
 * @ingroup vso_server
 * @brief `server --list-ports`: the serial ports and their VSO match scores.
 */
#pragma once

namespace vso::server
{

/**
 * @brief Prints every detected serial port with its VSO match score
 *        (`vso::host_service::vsoDeviceCriteria()`), marking the best one.
 */
void listSerialPorts();

} // namespace vso::server
