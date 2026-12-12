/**
 * @file TcpClientTransport.cpp
 * @brief Standalone Asio TCP client transport with auto-reconnect and manual
 * drop/reconnect.
 */

/* ==== Application Includes ================================================ */
#include <vmxdeck/server_transport/TcpClientTransport.h>

#include "TcpStreamSession.h"

/* ==== Library Includes ==================================================== */
#include <asio.hpp>

/* ==== Standard Library Includes =========================================== */
#include <utility>

namespace vmxdeck::server_transport
{

/* ==== Internal Types ====================================================== */

struct TcpClientTransport::Impl
{
    std::string               host;
    uint16_t                  port           = 0U;
    bool                      bAutoReconnect = false;
    std::chrono::milliseconds reconnectInterval =
        std::chrono::milliseconds(500);

    // Declared first so it outlives the resolver and timer bound to its
    // io_context.
    TcpStreamSession        session{"server disconnected"};
    asio::ip::tcp::resolver resolver{session.io()};
    asio::steady_timer      reconnectTimer{session.io()};
    bool                    bManualPause = false;

    Impl(
        std::string               h,
        uint16_t                  p,
        bool                      bReconnect,
        std::chrono::milliseconds interval
    );

    void cancelPendingConnect();
    void scheduleReconnect();
    void handleDisconnect(const std::string &reason, bool bAllowReconnect);
    void onConnectComplete(const asio::error_code &connEc);
    void doConnect();
};

/* ==== Public Function Implementations ===================================== */

TcpClientTransport::TcpClientTransport
(
    std::string               host,
    uint16_t                  port,
    bool                      bAutoReconnect,
    std::chrono::milliseconds reconnectInterval
)
: m_pImpl(
      std::make_unique<Impl>(
          std::move(host),
          port,
          bAutoReconnect,
          reconnectInterval
      )
  )
{
}

TcpClientTransport::~TcpClientTransport()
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
TcpClientTransport::setCallbacks
(
    TransportCallbacks callbacks
)
{
    m_pImpl->session.setCallbacks(std::move(callbacks));
}

bool
TcpClientTransport::start()
{
    if (m_pImpl->session.isRunning())
    {
        return true;
    }

    m_pImpl->session.prepareStart();
    m_pImpl->bManualPause = false;

    asio::post(m_pImpl->session.io(), [this] { m_pImpl->doConnect(); });
    m_pImpl->session.launchIoThread();
    return true;
}

void
TcpClientTransport::stop()
{
    m_pImpl->session.stop([this] { m_pImpl->cancelPendingConnect(); });
}

bool
TcpClientTransport::send
(
    std::span<const uint8_t> data
)
{
    return m_pImpl->session.send(data);
}

bool
TcpClientTransport::isConnected() const
{
    return m_pImpl->session.isConnected();
}

std::string
TcpClientTransport::endpointDescription() const
{
    return "tcp://" + m_pImpl->host + ":" + std::to_string(m_pImpl->port);
}

void
TcpClientTransport::disconnect()
{
    if (!m_pImpl->session.isRunning())
    {
        return;
    }

    asio::post(
        m_pImpl->session.io(),
        [this]
        {
            m_pImpl->bManualPause = true;
            m_pImpl->cancelPendingConnect();
            m_pImpl->handleDisconnect("manual disconnect", false);
        }
    );
}

void
TcpClientTransport::reconnect()
{
    if (!m_pImpl->session.isRunning())
    {
        return;
    }

    asio::post(
        m_pImpl->session.io(),
        [this]
        {
            m_pImpl->bManualPause = false;
            m_pImpl->reconnectTimer.cancel();
            if (m_pImpl->session.isConnected())
            {
                m_pImpl->handleDisconnect("reconnecting", false);
            }
            m_pImpl->doConnect();
        }
    );
}

/* ==== Private Function Implementations ==================================== */

TcpClientTransport::Impl::Impl
(
    std::string               h,
    uint16_t                  p,
    bool                      bReconnect,
    std::chrono::milliseconds interval
)
: host(std::move(h)), port(p), bAutoReconnect(bReconnect),
  reconnectInterval(interval)
{
    session.setLinkLostHandler([this](const std::string &reason)
                               { handleDisconnect(reason, !bManualPause); });
}

void
TcpClientTransport::Impl::cancelPendingConnect()
{
    resolver.cancel();
    reconnectTimer.cancel();
}

void
TcpClientTransport::Impl::scheduleReconnect()
{
    if (session.isStopping() || !bAutoReconnect || bManualPause)
    {
        return;
    }

    reconnectTimer.expires_after(reconnectInterval);
    reconnectTimer.async_wait(
        [this](const asio::error_code &ec)
        {
            if (ec || session.isStopping() || bManualPause)
            {
                return;
            }
            doConnect();
        }
    );
}

void
TcpClientTransport::Impl::handleDisconnect
(
    const std::string &reason,
    bool               bAllowReconnect
)
{
    (void)session.closeConnection(reason);

    if (bAllowReconnect)
    {
        scheduleReconnect();
    }
}

void
TcpClientTransport::Impl::onConnectComplete
(
    const asio::error_code &connEc
)
{
    if (session.isStopping() || bManualPause)
    {
        asio::error_code closeEc;
        session.socket().close(closeEc);
        return;
    }

    if (connEc)
    {
        asio::error_code closeEc;
        session.socket().close(closeEc);
        if (bAutoReconnect)
        {
            scheduleReconnect();
        }
        else
        {
            const auto cb = session.copyCallbacks();
            if (cb.onDisconnected)
            {
                cb.onDisconnected(connEc.message());
            }
        }
        return;
    }

    session.attachConnectedSocket();
}

void
TcpClientTransport::Impl::doConnect()
{
    if (session.isStopping() || session.isConnected())
    {
        return;
    }

    // Fast path for IP literals (e.g. "127.0.0.1", "::1") — avoids DNS/mDNS
    // lookup and calls socket.async_connect directly without building an
    // endpoint vector.
    asio::error_code addrEc;
    const auto       addr = asio::ip::make_address(host, addrEc);
    if (!addrEc)
    {
        const asio::ip::tcp::endpoint ep(addr, port);
        session.socket().async_connect(
            ep, [this](const asio::error_code &connEc)
            { onConnectComplete(connEc); }
        );
        return;
    }

    resolver.async_resolve(
        host, std::to_string(port),
        [this](
            const asio::error_code                      &ec,
            const asio::ip::tcp::resolver::results_type &results
        )
        {
            if (session.isStopping() || bManualPause)
            {
                return;
            }

            if (ec)
            {
                scheduleReconnect();
                return;
            }

            asio::async_connect(
                session.socket(), results,
                [this](
                    const asio::error_code &connEc,
                    const asio::ip::tcp::endpoint & /*ep*/
                ) { onConnectComplete(connEc); }
            );
        }
    );
}

} // namespace vmxdeck::server_transport
