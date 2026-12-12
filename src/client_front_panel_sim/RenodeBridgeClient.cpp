/**
 * @file RenodeBridgeClient.cpp
 * @brief Cross-platform loopback TCP bridge client implementation for Renode
 * `VmxDeckFrontPanel`.
 * @ingroup vmxdeck_client_front_panel_sim
 */

/* ==== Application Includes ================================================ */
#include <vmxdeck/client_front_panel_sim/RenodeBridgeClient.h>

#include "BridgeSocket.h"

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <cstddef>

namespace vmxdeck::client_front_panel_sim
{

/* ==== Internal Types ====================================================== */

namespace
{

namespace sock = bridge_socket;

} // namespace

/* ==== Public Function Implementations ===================================== */

RenodeBridgeClient::RenodeBridgeClient
(
    std::string host,
    uint16_t    port
)
: m_host(std::move(host)), m_port(port), m_sock(sock::kInvalidSocket)
{
    sock::initSocketLibrary();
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

void
RenodeBridgeClient::start()
{
    if (m_bRunning.exchange(true))
    {
        return;
    }
    m_rxThread = std::thread(&RenodeBridgeClient::rxLoop, this);
}

void
RenodeBridgeClient::stop()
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
        sock::shutdownSocket(m_sock);
    }

    if (m_rxThread.joinable())
    {
        m_rxThread.join();
    }
}

bool
RenodeBridgeClient::sendEncoder
(
    uint8_t encId,
    int8_t  detents
)
{
    if (detents == 0)
    {
        return false;
    }
    return sendRaw(encodeEncoderCmd(encId, detents));
}

bool
RenodeBridgeClient::sendButton
(
    uint8_t btnId,
    bool    bPressed
)
{
    return sendRaw(encodeButtonCmd(btnId, bPressed));
}

bool
RenodeBridgeClient::sendCommand
(
    const PanelCommand &cmd
)
{
    if (cmd.kind == PanelCommand::Kind::Encoder)
    {
        return sendEncoder(cmd.id, cmd.value);
    }
    return sendButton(cmd.id, cmd.value != 0);
}

bool
RenodeBridgeClient::consumeFrame
(
    PanelSnapshot &out
)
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

PanelSnapshot
RenodeBridgeClient::snapshot() const
{
    const std::scoped_lock lock(m_stateMutex);
    return m_state;
}

bool
RenodeBridgeClient::isConnected() const
{
    const std::scoped_lock lock(m_stateMutex);
    return m_state.bConnected;
}

uint64_t
RenodeBridgeClient::frameCount() const
{
    const std::scoped_lock lock(m_stateMutex);
    return m_state.frameCount;
}

/* ==== Private Function Implementations ==================================== */

bool
RenodeBridgeClient::sendRaw
(
    const std::array<uint8_t, kCommandPacketSize> &cmd
)
{
    const std::scoped_lock lock(m_txMutex);
    if (m_sock == sock::kInvalidSocket)
    {
        return false;
    }
    return sock::sendAll(m_sock, cmd.data(), cmd.size());
}

void
RenodeBridgeClient::sleepInterruptibleMs
(
    int totalMs
) const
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

void
RenodeBridgeClient::rxLoop()
{
    FrameStreamParser    parser;
    std::vector<uint8_t> chunk(16384U, 0U);

    while (m_bRunning.load())
    {
        const sock::SocketHandle conn = sock::openTcpSocket();
        if (conn == sock::kInvalidSocket)
        {
            sleepInterruptibleMs(200);
            continue;
        }

        if (!sock::connectTcp(conn, m_host, m_port))
        {
            sock::closeSocket(conn);
            {
                const std::scoped_lock lock(m_stateMutex);
                m_state.bConnected = false;
            }
            sleepInterruptibleMs(100);
            continue;
        }

        sock::setNoDelay(conn);

        parser.reset();

        {
            const std::scoped_lock lock(m_txMutex);
            m_sock = conn;
        }
        {
            const std::scoped_lock lock(m_stateMutex);
            m_state.bConnected = true;
        }

        while (m_bRunning.load())
        {
            // 50 ms poll keeps stop() responsive.
            const int sel = sock::waitReadable(conn, 50);
            if (sel < 0)
            {
                break;
            }
            if (sel == 0)
            {
                continue;
            }

            const std::ptrdiff_t n =
                sock::receiveSome(conn, chunk.data(), chunk.size());
            if (n <= 0)
            {
                break;
            }

            (void)parser.feed(
                chunk.data(), static_cast<size_t>(n),
                [this](const PanelFrame &frame)
                {
                    const std::scoped_lock lock(m_stateMutex);
                    m_state.bLedOn       = frame.header.bLedOn;
                    m_state.backlightPct = frame.header.backlightPct;
                    m_state.framebuffer  = frame.pixels;
                    ++m_state.frameCount;
                    m_bFbDirty = true;
                }
            );
        }

        {
            const std::scoped_lock lock(m_txMutex);
            m_sock = sock::kInvalidSocket;
        }
        sock::closeSocket(conn);

        {
            const std::scoped_lock lock(m_stateMutex);
            m_state.bConnected = false;
        }
    }
}

} // namespace vmxdeck::client_front_panel_sim
