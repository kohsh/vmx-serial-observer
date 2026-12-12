/**
 * @file BridgeSocket_posix.cpp
 * @brief BSD sockets implementation of the `RenodeBridgeClient` socket
 *        operations.
 */

/* ==== Application Includes ================================================ */
#include "BridgeSocket.h"

/* ==== System Includes ===================================================== */
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace vmxdeck::client_front_panel_sim::bridge_socket
{

/* ==== Forward Declarations ================================================ */

namespace
{

int toNative(SocketHandle sock);

} // namespace

/* ==== Public Function Implementations ===================================== */

void
initSocketLibrary()
{
}

SocketHandle
openTcpSocket()
{
    const int sock = ::socket(AF_INET, SOCK_STREAM, 0);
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
    pollfd pfd{
        .fd      = toNative(sock),
        .events  = POLLIN,
        .revents = 0,
    };
    return ::poll(&pfd, 1, timeoutMs);
}

std::ptrdiff_t
receiveSome
(
    SocketHandle sock,
    uint8_t     *pBuf,
    size_t       len
)
{
    return ::recv(toNative(sock), pBuf, len, 0);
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
        const ssize_t n = ::send(toNative(sock), pBuf + sent, len - sent, 0);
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
        (void)::shutdown(toNative(sock), SHUT_RDWR);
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
        (void)::close(toNative(sock));
    }
}

/* ==== Static Function Implementations ===================================== */

namespace
{

int
toNative
(
    SocketHandle sock
)
{
    return static_cast<int>(sock);
}

} // namespace

} // namespace vmxdeck::client_front_panel_sim::bridge_socket
