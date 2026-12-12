/**
 * @file SerialPortControl.h
 * @ingroup vmxdeck_server_transport
 * @brief Private per-platform serial port control used by `SerialTransport`.
 *
 * Exactly one implementation is compiled in, chosen by CMake:
 * `SerialPortControl_windows.cpp` (Win32 comm functions) or
 * `SerialPortControl_posix.cpp` (termios / ioctl on macOS and Linux).
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <asio.hpp>

/* ==== Standard Library Includes =========================================== */
#include <string>

namespace vmxdeck::server_transport
{

/**
 * @brief Returns @p port in the form the OS open call expects (e.g. Windows
 *        `COM10` becomes `\\.\COM10`; POSIX paths are unchanged).
 */
std::string normalizeSerialPortPath(const std::string &port);

/**
 * @brief True when @p ec is success or an option error that virtual ports
 *        legitimately report (e.g. ENOTTY/EINVAL/ENOTSUP on POSIX PTYs).
 */
bool isIgnorableSerialOptionError(const asio::error_code &ec);

/**
 * @brief Applies platform line settings after the portable Asio options:
 *        raw mode (POSIX), assert DTR + RTS for USB CDC, drop stale RX bytes.
 */
void applyPlatformLineSettings(asio::serial_port &serial);

/**
 * @brief Drops DTR + RTS so a USB CDC device sees the host disconnect.
 *        No-op if @p serial isn't open.
 */
void deassertModemLines(asio::serial_port &serial);

} // namespace vmxdeck::server_transport
