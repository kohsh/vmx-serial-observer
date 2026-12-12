/**
 * @file TestSocket_windows.cpp
 * @brief Winsock implementation of `TestSocket`.
 */

/* ==== Application Includes ================================================ */
#include "TestSocket.h"

/* ==== System Includes ===================================================== */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>

/* ==== Standard Library Includes =========================================== */
#include <cstddef>
#include <utility>

namespace vmxdeck::test_support
{

/* ==== Forward Declarations ================================================ */

namespace
{

using NativeSocket = SOCKET;

NativeSocket toNative(std::intptr_t handle);
void         ensureWinsock();

} // namespace

/* ==== Public Function Implementations ===================================== */

TestSocket
TestSocket::listenLoopback
(
    uint16_t &port
)
{
    ensureWinsock();
    TestSocket listener(
        static_cast<std::intptr_t>(::socket(AF_INET, SOCK_STREAM, 0))
    );
    if (!listener.isValid())
    {
        return {};
    }
    const NativeSocket s = toNative(listener.m_handle);

    sockaddr_in bindAddr{};
    bindAddr.sin_family      = AF_INET;
    bindAddr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    bindAddr.sin_port        = 0U;
    if ((::bind(s, reinterpret_cast<sockaddr *>(&bindAddr), sizeof(bindAddr)) !=
         0) ||
        (::listen(s, 1) != 0))
    {
        return {};
    }

    sockaddr_in boundAddr{};
    int         boundLen = sizeof(boundAddr);
    if (::getsockname(s, reinterpret_cast<sockaddr *>(&boundAddr), &boundLen) !=
        0)
    {
        return {};
    }

    port = ntohs(boundAddr.sin_port);
    if (port == 0U)
    {
        return {};
    }
    return listener;
}

TestSocket::TestSocket
(
    std::intptr_t handle
)
: m_handle(handle)
{
}

TestSocket::~TestSocket()
{
    close();
}

TestSocket::TestSocket
(
    TestSocket &&other
) noexcept
: m_handle(std::exchange(other.m_handle, -1))
{
}

TestSocket &
TestSocket::operator=
(
    TestSocket &&other
) noexcept
{
    if (this != &other)
    {
        close();
        m_handle = std::exchange(other.m_handle, -1);
    }
    return *this;
}

bool
TestSocket::isValid() const
{
    return toNative(m_handle) != INVALID_SOCKET;
}

TestSocket
TestSocket::accept() const
{
    return TestSocket(
        static_cast<std::intptr_t>(
            ::accept(toNative(m_handle), nullptr, nullptr)
        )
    );
}

bool
TestSocket::sendAll
(
    std::span<const uint8_t> data
) const
{
    const NativeSocket s    = toNative(m_handle);
    size_t             sent = 0U;
    while (sent < data.size())
    {
        const int n = ::send(
            s, reinterpret_cast<const char *>(data.data() + sent),
            static_cast<int>(data.size() - sent), 0
        );
        if (n <= 0)
        {
            return false;
        }
        sent += static_cast<size_t>(n);
    }
    return true;
}

bool
TestSocket::recvExact
(
    std::span<uint8_t> buf
) const
{
    const NativeSocket s   = toNative(m_handle);
    size_t             got = 0U;
    while (got < buf.size())
    {
        const int n = ::recv(
            s, reinterpret_cast<char *>(buf.data() + got),
            static_cast<int>(buf.size() - got), 0
        );
        if (n <= 0)
        {
            return false;
        }
        got += static_cast<size_t>(n);
    }
    return true;
}

void
TestSocket::close()
{
    if (isValid())
    {
        (void)::closesocket(toNative(m_handle));
    }
    m_handle = -1;
}

/* ==== Static Function Implementations ===================================== */

namespace
{

NativeSocket
toNative
(
    std::intptr_t handle
)
{
    return static_cast<NativeSocket>(handle);
}

void
ensureWinsock()
{
    static const bool bStarted = []
    {
        WSADATA wsa{};
        return ::WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
    }();
    (void)bStarted;
}

} // namespace

} // namespace vmxdeck::test_support
