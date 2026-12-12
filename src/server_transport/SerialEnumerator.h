/**
 * @file SerialEnumerator.h
 * @ingroup vmxdeck_server_transport
 * @brief Private per-platform serial port enumeration entry point.
 *
 * Exactly one implementation is compiled in, chosen by CMake:
 * `SerialEnumerator_windows.cpp` (SetupAPI), `SerialEnumerator_macos.cpp`
 * (IOKit) or `SerialEnumerator_linux.cpp` (sysfs). Platform headers are only
 * included by those files.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmxdeck/server_transport/SerialDiscovery.h>

/* ==== Standard Library Includes =========================================== */
#include <vector>

namespace vmxdeck::server_transport
{

/**
 * @brief Enumerates the serial ports visible through the host OS's native
 *        API, in no particular order.
 *
 * `enumerateSerialPorts()` wraps this and sorts the result.
 */
std::vector<SerialPortInfo> enumeratePlatformSerialPorts();

} // namespace vmxdeck::server_transport
