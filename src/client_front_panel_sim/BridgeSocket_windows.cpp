/**
 * @file BridgeSocket_windows.cpp
 * @brief Winsock implementation of the `RenodeBridgeClient` socket
 *        operations.
 */

/* ==== Application Includes ================================================ */
#include "BridgeSocket.h"

/* ==== System Includes ===================================================== */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>

/* ==== Standard Library Includes =========================================== */
#include <mutex>

namespace vmxdeck::client_front_panel_sim::bridge_socket
{

/* ==== Forward Declarations ================================================ */

namespace
{

SOCKET toNative(SocketHandle sock);

} // namespace

/* ==== Public Function Implementations ===================================== */

void
initSocketLibrary()
{
    static std::once_flag once;
    std::call_once(
        once,
        []
        {
            WSADATA wsa{};
            (void)WSAStartup(MAKEWORD(2, 2), &wsa);
        }
    );
}

SocketHandle
openTcpSocket()
{
    const SOCKET sock = ::socket(AF_INET, SOCK_STREAM, 0);
    return static_cast<SocketHandle>(sock);
}

bool
connectTcp
(
    SocketHandle       sock,
    const std::string &host,
    uint16_t           port
)
{
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port   = htons(port);
    return (::inet_pton(AF_INET, host.c_str(), &addr.sin_addr) == 1) &&
           (::connect(
                toNative(sock), reinterpret_cast<sockaddr *>(&addr),
                sizeof(addr)
            ) == 0);
}

void
setNoDelay
(
    SocketHandle sock
)
{
    const int one = 1;
    (void)::setsockopt(
        toNative(sock), IPPROTO_TCP, TCP_NODELAY,
        reinterpret_cast<const char *>(&one), sizeof(one)
    );
}

int
waitReadable
(
    SocketHandle sock,
    int          timeoutMs
)
{
    fd_set readfds;
    FD_ZERO(&readfds);
    FD_SET(toNative(sock), &readfds);

    timeval tv{};
    tv.tv_sec  = timeoutMs / 1000;
    tv.tv_usec = (timeoutMs % 1000) * 1000;
    return ::select(0, &readfds, nullptr, nullptr, &tv);
}

std::ptrdiff_t
receiveSome
(
    SocketHandle sock,
    uint8_t     *pBuf,
    size_t       len
)
{
    return ::recv(
        toNative(sock), reinterpret_cast<char *>(pBuf), static_cast<int>(len), 0
    );
}

bool
sendAll
(
    SocketHandle   sock,
    const uint8_t *pBuf,
    size_t         len
)
{
    size_t sent = 0U;
    while (sent < len)
    {
        const int n = ::send(
            toNative(sock), reinterpret_cast<const char *>(pBuf + sent),
            static_cast<int>(len - sent), 0
        );
        if (n <= 0)
        {
            return false;
        }
        sent += static_cast<size_t>(n);
    }
    return true;
}

void
shutdownSocket
(
    SocketHandle sock
)
{
    if (sock != kInvalidSocket)
    {
        (void)::shutdown(toNative(sock), SD_BOTH);
    }
}

void
closeSocket
(
    SocketHandle sock
)
{
    if (sock != kInvalidSocket)
    {
        (void)::closesocket(toNative(sock));
    }
}

/* ==== Static Function Implementations ===================================== */

namespace
{

SOCKET
toNative
(
    SocketHandle sock
)
{
    return static_cast<SOCKET>(sock);
}

} // namespace

} // namespace vmxdeck::client_front_panel_sim::bridge_socket
