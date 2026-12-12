/**
 * @file TcpListener.h
 * @ingroup vmxdeck_server_transport
 * @brief Multi-client TCP listener handing out one transport per connection.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmxdeck/server_transport/ITransport.h>

/* ==== Standard Library Includes =========================================== */
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace vmxdeck::server_transport
{

/** @brief Where and how many clients a `TcpListener` accepts. */
struct TcpListenerConfig
{
    std::string bindHost = "127.0.0.1"; /**< Address to listen on; `0.0.0.0`
                                             serves the local network. */
    uint16_t port = 0U; /**< Port; 0 picks an ephemeral one (`boundPort()`). */
    size_t   maxConnections = 8U; /**< Live connections allowed at once; extra
                                       clients are accepted and closed. */
};

/**
 * @brief Accepts any number of TCP clients (up to a cap) and hands each one
 *        out as its own `ITransport`.
 *
 * Each accepted transport is single-use: the accept handler typically sets its
 * callbacks, wraps it in a `vmxdeck::server::ServerSession` and starts it. When
 * the client leaves, the transport reports `onDisconnected` and is done; the
 * next client gets a new transport. `stop()` stops listening and disconnects
 * every connection it handed out, so switching network clients off drops them.
 *
 * The accept handler runs on the listener's own thread and must not call
 * `stop()` or destroy the listener.
 */
class TcpListener
{
  public:
    /** @brief Receives each newly accepted connection (not yet started). */
    using AcceptHandler = std::function<void(std::shared_ptr<ITransport>)>;

    explicit TcpListener(TcpListenerConfig config);
    ~TcpListener();

    TcpListener(const TcpListener &)            = delete;
    TcpListener &operator=(const TcpListener &) = delete;
    TcpListener(TcpListener &&)                 = delete;
    TcpListener &operator=(TcpListener &&)      = delete;

    /** @brief Sets the handler for new connections (set before `start()`). */
    void setAcceptHandler(AcceptHandler handler);

    /**
     * @brief Binds and starts accepting.
     * @return False if the address is invalid or the port cannot be bound.
     */
    bool start();

    /**
     * @brief Stops accepting and disconnects every live connection, each of
     *        which reports `onDisconnected`. `start()` may be called again.
     */
    void stop();

    /** @brief True between a successful `start()` and `stop()`. */
    [[nodiscard]] bool isListening() const;

    /** @brief The bound port (0 before `start()`). */
    [[nodiscard]] uint16_t boundPort() const;

    /** @brief `tcp://<bind host>:<port>`. */
    [[nodiscard]] std::string endpointDescription() const;

    /** @brief Connections handed out that have not ended yet. */
    [[nodiscard]] size_t connectionCount() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> m_pImpl;
};

} // namespace vmxdeck::server_transport
