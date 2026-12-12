/**
 * @file SerialPortControl_windows.cpp
 * @brief Win32 serial port control (COM path normalization, DTR/RTS, purge).
 */

/* ==== Application Includes ================================================ */
#include "SerialPortControl.h"

/* ==== System Includes ===================================================== */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

/* ==== Standard Library Includes =========================================== */
#include <cctype>

namespace vmxdeck::server_transport
{

/* ==== Public Function Implementations ===================================== */

std::string
normalizeSerialPortPath
(
    const std::string &port
)
{
    // Win32 CreateFile needs the \\.\ prefix for COM10 and above; adding it to
    // every COM port is harmless.
    if (port.size() >= 4U &&
        std::toupper(static_cast<unsigned char>(port[0])) == 'C' &&
        std::toupper(static_cast<unsigned char>(port[1])) == 'O' &&
        std::toupper(static_cast<unsigned char>(port[2])) == 'M' &&
        port.rfind("\\\\.\\", 0) != 0)
    {
        return "\\\\.\\" + port;
    }
    return port;
}

bool
isIgnorableSerialOptionError
(
    const asio::error_code &ec
)
{
    return !ec;
}

void
applyPlatformLineSettings
(
    asio::serial_port &serial
)
{
    // Assert DTR + RTS for USB CDC Virtual COM Ports (usbser.sys) and clear
    // stale RX bytes.
    HANDLE handle = serial.native_handle();
    (void)::EscapeCommFunction(handle, SETDTR);
    (void)::EscapeCommFunction(handle, SETRTS);
    (void)::PurgeComm(handle, PURGE_RXCLEAR);
}

void
deassertModemLines
(
    asio::serial_port &serial
)
{
    if (!serial.is_open())
    {
        return;
    }
    HANDLE handle = serial.native_handle();
    (void)::EscapeCommFunction(handle, CLRDTR);
    (void)::EscapeCommFunction(handle, CLRRTS);
}

} // namespace vmxdeck::server_transport
