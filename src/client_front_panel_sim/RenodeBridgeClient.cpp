/**
 * @file RenodeBridgeClient.cpp
 * @brief Cross-platform loopback TCP bridge client implementation for Renode
 * `VsoFrontPanel`.
 * @ingroup vso_client_front_panel_sim
 */

/* ========================================================================== */
/* Application Includes                                                       */
/* ========================================================================== */
#include <vso/client_front_panel_sim/RenodeBridgeClient.h>

/* ========================================================================== */
/* System Includes                                                            */
/* ========================================================================== */
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <chrono>
#include <cstring>

namespace vso::client_front_panel_sim
{

/* ========================================================================== */
/* Internal Types                                                             */
/* ========================================================================== */

namespace
{

#ifdef _WIN32
using NativeSocket                          = SOCKET;
constexpr NativeSocket kInvalidNativeSocket = INVALID_SOCKET;
#else
using NativeSocket                          = int;
constexpr NativeSocket kInvalidNativeSocket = -1;
#endif

} // namespace

/* ========================================================================== */
/* Forward Declarations                                                       */
/* ========================================================================== */

namespace
{

void ensureWinsock();
void shutdownNativeSocket(NativeSocket sock);
void closeNativeSocket(NativeSocket sock);
bool sendAll(NativeSocket sock, const uint8_t *pBuf, size_t len);

} // namespace

/* ========================================================================== */
/* Public Function Implementations                                            */
/* ========================================================================== */

RenodeBridgeClient::RenodeBridgeClient(std::string host, uint16_t port)
    : m_host(std::move(host)), m_port(port),
      m_sock(static_cast<SocketHandle>(kInvalidNativeSocket))
{
    ensureWinsock();
}

RenodeBridgeClient::~RenodeBridgeClient()
{
    try
    {
        stop();
    }
    catch (...) // NOLINT(bugprone-empty-catch)
    {
        // Destructor must never propagate exceptions.
    }
}

void RenodeBridgeClient::start()
{
    if (m_bRunning.exchange(true))
    {
        return;
    }
    m_rxThread = std::thread(&RenodeBridgeClient::rxLoop, this);
}

void RenodeBridgeClient::stop()
{
    if (!m_bRunning.exchange(false))
    {
        if (m_rxThread.joinable())
        {
            m_rxThread.join();
        }
        return;
    }

    {
        const std::scoped_lock lock(m_txMutex);
        shutdownNativeSocket(static_cast<NativeSocket>(m_sock));
    }

    if (m_rxThread.joinable())
    {
        m_rxThread.join();
    }
}

bool RenodeBridgeClient::sendEncoder(uint8_t encId, int8_t detents)
{
    if (detents == 0)
    {
        return false;
    }
    return sendRaw(encodeEncoderCmd(encId, detents));
}

bool RenodeBridgeClient::sendButton(uint8_t btnId, bool bPressed)
{
    return sendRaw(encodeButtonCmd(btnId, bPressed));
}

bool RenodeBridgeClient::sendCommand(const PanelCommand &cmd)
{
    if (cmd.kind == PanelCommand::Kind::Encoder)
    {
        return sendEncoder(cmd.id, cmd.value);
    }
    return sendButton(cmd.id, cmd.value != 0);
}

bool RenodeBridgeClient::consumeFrame(PanelSnapshot &out)
{
    const std::scoped_lock lock(m_stateMutex);
    out.bConnected   = m_state.bConnected;
    out.bLedOn       = m_state.bLedOn;
    out.backlightPct = m_state.backlightPct;
    out.frameCount   = m_state.frameCount;
    if (!m_bFbDirty)
    {
        return false;
    }
    out.framebuffer = m_state.framebuffer;
    m_bFbDirty      = false;
    return true;
}

PanelSnapshot RenodeBridgeClient::snapshot() const
{
    const std::scoped_lock lock(m_stateMutex);
    return m_state;
}

bool RenodeBridgeClient::isConnected() const
{
    const std::scoped_lock lock(m_stateMutex);
    return m_state.bConnected;
}

uint64_t RenodeBridgeClient::frameCount() const
{
    const std::scoped_lock lock(m_stateMutex);
    return m_state.frameCount;
}

/* ========================================================================== */
/* Private Function Implementations                                           */
/* ========================================================================== */

bool RenodeBridgeClient::sendRaw(
    const std::array<uint8_t, kCommandPacketSize> &cmd)
{
    const std::scoped_lock lock(m_txMutex);
    const auto             sock = static_cast<NativeSocket>(m_sock);
    if (sock == kInvalidNativeSocket)
    {
        return false;
    }
    return sendAll(sock, cmd.data(), cmd.size());
}

void RenodeBridgeClient::sleepInterruptibleMs(int totalMs) const
{
    constexpr int kStepMs = 20;
    int           slept   = 0;
    while (slept < totalMs && m_bRunning.load())
    {
        const int slice =
            (totalMs - slept < kStepMs) ? (totalMs - slept) : kStepMs;
        std::this_thread::sleep_for(std::chrono::milliseconds(slice));
        slept += slice;
    }
}

void RenodeBridgeClient::rxLoop()
{
    FrameStreamParser    parser;
    std::vector<uint8_t> chunk(16384U, 0U);

    while (m_bRunning.load())
    {
        const NativeSocket sock = ::socket(AF_INET, SOCK_STREAM, 0);
        if (sock == kInvalidNativeSocket)
        {
            sleepInterruptibleMs(200);
            continue;
        }

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port   = htons(m_port);
        if (::inet_pton(AF_INET, m_host.c_str(), &addr.sin_addr) != 1 ||
            ::connect(sock, reinterpret_cast<sockaddr *>(&addr),
                      sizeof(addr)) != 0)
        {
            closeNativeSocket(sock);
            {
                const std::scoped_lock lock(m_stateMutex);
                m_state.bConnected = false;
            }
            sleepInterruptibleMs(100);
            continue;
        }

        const int one = 1;
        (void)::setsockopt(sock, IPPROTO_TCP, TCP_NODELAY,
                           reinterpret_cast<const char *>(&one), sizeof(one));

        parser.reset();

        {
            const std::scoped_lock lock(m_txMutex);
            m_sock = static_cast<SocketHandle>(sock);
        }
        {
            const std::scoped_lock lock(m_stateMutex);
            m_state.bConnected = true;
        }

        while (m_bRunning.load())
        {
#ifdef _WIN32
            fd_set readfds;
            FD_ZERO(&readfds);
            FD_SET(sock, &readfds);

            timeval tv{};
            tv.tv_sec     = 0;
            tv.tv_usec    = 50000; // 50 ms poll keeps stop() responsive.
            const int sel = ::select(0, &readfds, nullptr, nullptr, &tv);
#else
            pollfd pfd{
                .fd      = sock,
                .events  = POLLIN,
                .revents = 0,
            };
            const int sel = ::poll(&pfd, 1, 50);
#endif
            if (sel < 0)
            {
                break;
            }
            if (sel == 0)
            {
                continue;
            }

#ifdef _WIN32
            const int n = ::recv(sock, reinterpret_cast<char *>(chunk.data()),
                                 static_cast<int>(chunk.size()), 0);
#else
            const ssize_t n = ::recv(sock, chunk.data(), chunk.size(), 0);
#endif
            if (n <= 0)
            {
                break;
            }

            (void)parser.feed(chunk.data(), static_cast<size_t>(n),
                              [this](const PanelFrame &frame)
                              {
                                  const std::scoped_lock lock(m_stateMutex);
                                  m_state.bLedOn = frame.header.bLedOn;
                                  m_state.backlightPct =
                                      frame.header.backlightPct;
                                  m_state.framebuffer = frame.pixels;
                                  ++m_state.frameCount;
                                  m_bFbDirty = true;
                              });
        }

        {
            const std::scoped_lock lock(m_txMutex);
            m_sock = static_cast<SocketHandle>(kInvalidNativeSocket);
        }
        closeNativeSocket(sock);

        {
            const std::scoped_lock lock(m_stateMutex);
            m_state.bConnected = false;
        }
    }
}

/* ========================================================================== */
/* Static Function Implementations                                            */
/* ========================================================================== */

namespace
{

#ifdef _WIN32
void ensureWinsock()
{
    static std::once_flag once;
    std::call_once(once,
                   []
                   {
                       WSADATA wsa{};
                       (void)WSAStartup(MAKEWORD(2, 2), &wsa);
                   });
}

void shutdownNativeSocket(NativeSocket sock)
{
    if (sock != kInvalidNativeSocket)
    {
        (void)::shutdown(sock, SD_BOTH);
    }
}

void closeNativeSocket(NativeSocket sock)
{
    if (sock != kInvalidNativeSocket)
    {
        (void)::closesocket(sock);
    }
}
#else
void ensureWinsock()
{
}

void shutdownNativeSocket(NativeSocket sock)
{
    if (sock != kInvalidNativeSocket)
    {
        (void)::shutdown(sock, SHUT_RDWR);
    }
}

void closeNativeSocket(NativeSocket sock)
{
    if (sock != kInvalidNativeSocket)
    {
        (void)::close(sock);
    }
}
#endif

bool sendAll(NativeSocket sock, const uint8_t *pBuf, size_t len)
{
    size_t sent = 0U;
    while (sent < len)
    {
#ifdef _WIN32
        const int n = ::send(sock, reinterpret_cast<const char *>(pBuf + sent),
                             static_cast<int>(len - sent), 0);
#else
        const ssize_t n = ::send(sock, pBuf + sent, len - sent, 0);
#endif
        if (n <= 0)
        {
            return false;
        }
        sent += static_cast<size_t>(n);
    }
    return true;
}

} // namespace

} // namespace vso::client_front_panel_sim
