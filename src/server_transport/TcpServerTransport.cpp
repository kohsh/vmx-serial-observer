/**
 * @file TcpServerTransport.cpp
 * @brief Single-client Standalone Asio TCP server transport implementation.
 */

/* ==== Application Includes ================================================ */
#include <vmxdeck/server_transport/TcpServerTransport.h>

#include "TcpStreamSession.h"

/* ==== Library Includes ==================================================== */
#include <asio.hpp>

/* ==== Standard Library Includes =========================================== */
#include <atomic>
#include <utility>

namespace vmxdeck::server_transport
{

/* ==== Internal Types ====================================================== */

struct TcpServerTransport::Impl
{
    std::string bindHost;
    uint16_t    requestedPort = 0U;

    // Declared first so it outlives the acceptor bound to its io_context.
    TcpStreamSession        session{"client disconnected"};
    asio::ip::tcp::acceptor acceptor{session.io()};
    std::atomic<uint16_t>   boundPort{0U};

    Impl(std::string host, uint16_t port);

    void closeAcceptor();
    void doAccept();
};

/* ==== Public Function Implementations ===================================== */

TcpServerTransport::TcpServerTransport
(
    std::string bindHost,
    uint16_t    port
)
: m_pImpl(std::make_unique<Impl>(std::move(bindHost), port))
{
}

TcpServerTransport::~TcpServerTransport()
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
TcpServerTransport::setCallbacks
(
    TransportCallbacks callbacks
)
{
    m_pImpl->session.setCallbacks(std::move(callbacks));
}

bool
TcpServerTransport::start()
{
    if (m_pImpl->session.isRunning())
    {
        return true;
    }

    asio::error_code ec;
    const auto       addr = asio::ip::make_address(m_pImpl->bindHost, ec);
    if (ec)
    {
        return false;
    }

    const asio::ip::tcp::endpoint ep(addr, m_pImpl->requestedPort);

    m_pImpl->session.prepareStart();

    m_pImpl->acceptor.open(ep.protocol(), ec);
    if (ec)
    {
        return false;
    }

    m_pImpl->acceptor.set_option(asio::socket_base::reuse_address(true), ec);
    m_pImpl->acceptor.bind(ep, ec);
    if (!ec)
    {
        m_pImpl->acceptor.listen(asio::socket_base::max_listen_connections, ec);
    }
    if (ec)
    {
        m_pImpl->closeAcceptor();
        return false;
    }

    m_pImpl->boundPort.store(
        m_pImpl->acceptor.local_endpoint().port(), std::memory_order_release
    );

    m_pImpl->doAccept();
    m_pImpl->session.launchIoThread();
    return true;
}

void
TcpServerTransport::stop()
{
    m_pImpl->session.stop([this] { m_pImpl->closeAcceptor(); });
}

bool
TcpServerTransport::send
(
    std::span<const uint8_t> data
)
{
    return m_pImpl->session.send(data);
}

void
TcpServerTransport::flush
(
    std::chrono::milliseconds timeout
)
{
    m_pImpl->session.flush(timeout);
}

bool
TcpServerTransport::isConnected() const
{
    return m_pImpl->session.isConnected();
}

std::string
TcpServerTransport::endpointDescription() const
{
    uint16_t port = m_pImpl->boundPort.load(std::memory_order_acquire);
    if (port == 0U)
    {
        port = m_pImpl->requestedPort;
    }
    return "tcp://" + m_pImpl->bindHost + ":" + std::to_string(port);
}

uint16_t
TcpServerTransport::boundPort() const
{
    return m_pImpl->boundPort.load(std::memory_order_acquire);
}

/* ==== Private Function Implementations ==================================== */

TcpServerTransport::Impl::Impl
(
    std::string host,
    uint16_t    port
)
: bindHost(std::move(host)), requestedPort(port)
{
    session.setLinkLostHandler([this](const std::string &reason)
                               { (void)session.closeConnection(reason); });
}

void
TcpServerTransport::Impl::closeAcceptor()
{
    asio::error_code ec;
    if (acceptor.is_open())
    {
        acceptor.cancel(ec);
        acceptor.close(ec);
    }
}

void
TcpServerTransport::Impl::doAccept()
{
    if (session.isStopping() || !acceptor.is_open())
    {
        return;
    }

    acceptor.async_accept(
        [this](const asio::error_code &ec, asio::ip::tcp::socket incoming)
        {
            if (session.isStopping())
            {
                return;
            }

            if (!ec)
            {
                if (session.isConnected())
                {
                    // Single-client transport: reject extra simultaneous
                    // connections cleanly.
                    asio::error_code closeEc;
                    incoming.close(closeEc);
                }
                else
                {
                    session.socket() = std::move(incoming);
                    session.attachConnectedSocket();
                }
            }

            doAccept();
        }
    );
}

} // namespace vmxdeck::server_transport
