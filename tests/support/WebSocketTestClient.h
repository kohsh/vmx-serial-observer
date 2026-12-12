/**
 * @file WebSocketTestClient.h
 * @brief A minimal WebSocket and HTTP client for host unit tests.
 *
 * Just enough of RFC 6455 to talk to `vmxdeck::web_service::WebListener`:
 * the upgrade request, masked binary frames out, and server frames in,
 * read on a background thread. Blocking, loopback only.
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace vmxdeck::testing
{

/** @brief One HTTP response. */
struct HttpResponse
{
    int         status = 0; /**< 0 if the request failed. */
    std::string contentType;
    std::string body;
};

/** @brief GETs @p path from 127.0.0.1:@p port. */
HttpResponse httpGet(uint16_t port, const std::string &path);

/** @brief GETs each of @p paths in turn over one keep-alive connection. */
std::vector<HttpResponse>
httpGetKeepAlive(uint16_t port, const std::vector<std::string> &paths);

/** @brief A WebSocket client on 127.0.0.1. */
class WebSocketTestClient
{
  public:
    WebSocketTestClient();
    ~WebSocketTestClient();

    WebSocketTestClient(const WebSocketTestClient &)            = delete;
    WebSocketTestClient &operator=(const WebSocketTestClient &) = delete;
    WebSocketTestClient(WebSocketTestClient &&)                 = delete;
    WebSocketTestClient &operator=(WebSocketTestClient &&)      = delete;

    /**
     * @brief Connects and upgrades `/ws`.
     * @return The HTTP status of the upgrade: 101 on success.
     */
    int connect(uint16_t port);

    /** @brief Sends one binary message. */
    bool sendBinary(const std::vector<uint8_t> &payload);

    /** @brief Waits until @p count payload bytes have arrived in total. */
    bool waitBytes(
        size_t                    count,
        std::chrono::milliseconds timeout = std::chrono::seconds(3)
    );

    /** @brief Waits for the server to close the connection. */
    bool
    waitClosed(std::chrono::milliseconds timeout = std::chrono::seconds(3));

    /** @brief Every binary payload byte received so far. */
    std::vector<uint8_t> received();

    /** @brief Sends a close frame and closes the socket. */
    void close();

  private:
    struct Impl;
    std::unique_ptr<Impl> m_pImpl;
};

} // namespace vmxdeck::testing
