/**
 * @file SerialPortControl_posix.cpp
 * @brief POSIX (macOS / Linux) serial port control via termios and modem
 *        ioctls.
 */

/* ==== Application Includes ================================================ */
#include "SerialPortControl.h"

/* ==== System Includes ===================================================== */
#include <sys/ioctl.h>
#include <termios.h>

/* ==== Standard Library Includes =========================================== */
#include <cerrno>

namespace vmxdeck::server_transport
{

/* ==== Public Function Implementations ===================================== */

std::string
normalizeSerialPortPath
(
    const std::string &port
)
{
    return port;
}

bool
isIgnorableSerialOptionError
(
    const asio::error_code &ec
)
{
    if (!ec)
    {
        return true;
    }
    const int val = ec.value();
    return (val == ENOTTY) || (val == EINVAL) || (val == ENOTSUP);
}

void
applyPlatformLineSettings
(
    asio::serial_port &serial
)
{
    // Ensure raw binary mode on TTYs/PTYs, enable HUPCL so the OS drops DTR
    // even on SIGKILL/crash, assert DTR/RTS for USB CDC, and flush stale RX
    // bytes.
    const int      fd = serial.native_handle();
    struct termios tio{};
    if (::tcgetattr(fd, &tio) == 0)
    {
        ::cfmakeraw(&tio);
        tio.c_cflag |= HUPCL;
        (void)::tcsetattr(fd, TCSANOW, &tio);
    }
    int modemBits = TIOCM_DTR | TIOCM_RTS;
    (void)::ioctl(fd, TIOCMBIS, &modemBits);
    (void)::tcflush(fd, TCIFLUSH);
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
    const int fd        = serial.native_handle();
    int       modemBits = TIOCM_DTR | TIOCM_RTS;
    (void)::ioctl(fd, TIOCMBIC, &modemBits);
}

} // namespace vmxdeck::server_transport
