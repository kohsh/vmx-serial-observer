/**
 * @file WebListener.h
 * @brief Serves the web mixer page over HTTP and wire clients over
 *        WebSocket.
 *
 * @defgroup vmxdeck_web_service Web Service (C++20)
 * @brief `vmxdeck::web_service::WebListener`: the browser's way in. Each
 *        WebSocket on `/ws` carries the same byte stream as a serial port
 *        or a TCP socket, so it is handed out as a
 *        `vmxdeck::server_transport::ITransport` like any other client.
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmxdeck/server_transport/ITransport.h>

/* ==== Standard Library Includes =========================================== */
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace vmxdeck::web_service
{

/** @brief A file the page needs, with its MIME type. */
struct WebAsset
{
    std::string_view body; /**< The file's bytes (must outlive the listener). */
    std::string_view contentType; /**< e.g. `text/html; charset=utf-8`. */
};

/** @brief Finds the asset for a request path (`/` asks for `/index.html`). */
using WebAssetLookup =
    std::function<std::optional<WebAsset>(std::string_view path)>;

/** @brief Where to listen and what to serve. */
struct WebListenerConfig
{
    std::string bindHost =
        "127.0.0.1";    /**< `0.0.0.0` serves the local network. */
    uint16_t port = 0U; /**< Port; 0 picks an ephemeral one (`boundPort()`). */
    size_t   maxConnections = 8U; /**< Live WebSockets allowed at once;
                                          extra ones are refused (503). */
    WebAssetLookup assets;        /**< The page; unset serves only `/ws`. */
};

/**
 * @brief An HTTP server for the page and a WebSocket endpoint (`/ws`) for
 *        wire clients, on Crow.
 *
 * Binary WebSocket messages carry the wire protocol's COBS frames, in
 * either direction, split anywhere. Accepted connections are handed to the
 * accept handler unstarted, like `vmxdeck::server_transport::TcpListener`'s.
 */
class WebListener
{
  public:
    /** @brief Receives each new WebSocket connection. */
    using AcceptHandler = std::function<
        void(std::shared_ptr<vmxdeck::server_transport::ITransport>)>;

    explicit WebListener(WebListenerConfig config);
    ~WebListener();

    WebListener(const WebListener &)            = delete;
    WebListener &operator=(const WebListener &) = delete;
    WebListener(WebListener &&)                 = delete;
    WebListener &operator=(WebListener &&)      = delete;

    /** @brief Sets the handler; call before `start()`. */
    void setAcceptHandler(AcceptHandler handler);

    /**
     * @brief Binds and starts serving.
     * @return False if it could not listen (see `lastError()`).
     */
    bool start();

    /** @brief Disconnects every client ("server stopped listening") and
     *         stops serving. `start()` may be called again. */
    void stop();

    /** @brief True while serving. */
    [[nodiscard]] bool isListening() const;

    /** @brief The bound port (0 when not listening). */
    [[nodiscard]] uint16_t boundPort() const;

    /** @brief `http://<bindHost>:<port>`. */
    [[nodiscard]] std::string endpointDescription() const;

    /** @brief Why the last `start()` failed. */
    [[nodiscard]] std::string lastError() const;

    /** @brief Live WebSocket connections. */
    [[nodiscard]] size_t connectionCount() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> m_pImpl;
};

} // namespace vmxdeck::web_service

/** @} */
