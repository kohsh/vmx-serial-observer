/**
 * @file WebSocketTestClient.cpp
 * @brief A minimal WebSocket and HTTP client for host unit tests.
 */

/* ==== Application Includes ================================================ */
#include "WebSocketTestClient.h"

/* ==== Library Includes ==================================================== */
#include <asio.hpp>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <charconv>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace vmxdeck::testing
{

/* ==== Forward Declarations ================================================ */

namespace
{
std::string readHeaders(
    asio::ip::tcp::socket &socket,
    std::string           &rest,
    bool                   bUseRest = false
);
int         statusOf(const std::string &headers);
std::string headerValue(const std::string &headers, const std::string &name);
} // namespace

/* ==== Internal Types ====================================================== */

struct WebSocketTestClient::Impl
{
    asio::io_context      io;
    asio::ip::tcp::socket socket{io};
    std::thread           reader;

    std::mutex              mutex;
    std::condition_variable cv;
    std::vector<uint8_t>    pending; /**< Raw bytes not yet parsed. */
    std::vector<uint8_t>    payload; /**< Binary payloads, concatenated. */
    bool                    bClosed = false;

    void readLoop();
    void parseLocked();
};

/* ==== Public Function Implementations ===================================== */

HttpResponse
httpGet
(
    uint16_t           port,
    const std::string &path
)
{
    HttpResponse response;
    try
    {
        asio::io_context      io;
        asio::ip::tcp::socket socket(io);
        socket.connect({asio::ip::make_address("127.0.0.1"), port});
        const std::string request = "GET " + path +
                                    " HTTP/1.1\r\nHost: 127.0.0.1\r\n"
                                    "Connection: close\r\n\r\n";
        asio::write(socket, asio::buffer(request));
        std::string       body;
        const std::string headers = readHeaders(socket, body);
        response.status           = statusOf(headers);
        response.contentType      = headerValue(headers, "content-type");
        asio::error_code       ec;
        std::array<char, 4096> buf{};
        for (;;)
        {
            const size_t n = socket.read_some(asio::buffer(buf), ec);
            if (ec)
            {
                break;
            }
            body.append(buf.data(), n);
        }
        response.body = body;
    }
    catch (const std::exception &)
    {
        response.status = 0;
    }
    return response;
}

std::vector<HttpResponse>
httpGetKeepAlive
(
    uint16_t                        port,
    const std::vector<std::string> &paths
)
{
    std::vector<HttpResponse> responses;
    try
    {
        asio::io_context      io;
        asio::ip::tcp::socket socket(io);
        socket.connect({asio::ip::make_address("127.0.0.1"), port});
        std::string rest;
        for (const auto &path : paths)
        {
            const std::string request =
                "GET " + path + " HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n";
            asio::write(socket, asio::buffer(request));
            std::string       body    = std::move(rest);
            const std::string headers = readHeaders(socket, body, true);
            HttpResponse      response;
            response.status      = statusOf(headers);
            response.contentType = headerValue(headers, "content-type");
            const auto length    = headerValue(headers, "content-length");
            size_t     size      = 0U;
            (void)std::from_chars(
                length.data(), length.data() + length.size(), size
            );
            std::array<char, 4096> buf{};
            while (body.size() < size)
            {
                const size_t n = socket.read_some(asio::buffer(buf));
                body.append(buf.data(), n);
            }
            rest          = body.substr(size);
            response.body = body.substr(0U, size);
            responses.push_back(std::move(response));
        }
    }
    catch (const std::exception &)
    {
        responses.push_back({});
    }
    return responses;
}

WebSocketTestClient::WebSocketTestClient() : m_pImpl(std::make_unique<Impl>())
{
}

WebSocketTestClient::~WebSocketTestClient()
{
    close();
}

int
WebSocketTestClient::connect
(
    uint16_t port
)
{
    try
    {
        m_pImpl->socket.connect({asio::ip::make_address("127.0.0.1"), port});
        const std::string request =
            "GET /ws HTTP/1.1\r\nHost: 127.0.0.1:" + std::to_string(port) +
            "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
            "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
            "Sec-WebSocket-Version: 13\r\n\r\n";
        asio::write(m_pImpl->socket, asio::buffer(request));
        std::string rest;
        const int   status = statusOf(readHeaders(m_pImpl->socket, rest));
        if (status == 101)
        {
            {
                const std::scoped_lock lock(m_pImpl->mutex);
                m_pImpl->pending.assign(rest.begin(), rest.end());
                m_pImpl->parseLocked();
            }
            m_pImpl->reader = std::thread([this] { m_pImpl->readLoop(); });
        }
        return status;
    }
    catch (const std::exception &)
    {
        return 0;
    }
}

bool
WebSocketTestClient::sendBinary
(
    const std::vector<uint8_t> &payload
)
{
    std::vector<uint8_t> frame{0x82U}; // FIN + binary
    const size_t         len = payload.size();
    if (len < 126U)
    {
        frame.push_back(static_cast<uint8_t>(0x80U | len));
    }
    else
    {
        frame.push_back(0x80U | 126U);
        frame.push_back(static_cast<uint8_t>(len >> 8U));
        frame.push_back(static_cast<uint8_t>(len & 0xFFU));
    }
    const std::array<uint8_t, 4> mask{0x12U, 0x34U, 0x56U, 0x78U};
    frame.insert(frame.end(), mask.begin(), mask.end());
    for (size_t i = 0U; i < len; ++i)
    {
        frame.push_back(payload[i] ^ mask.at(i % 4U));
    }
    asio::error_code ec;
    asio::write(m_pImpl->socket, asio::buffer(frame), ec);
    return !ec;
}

bool
WebSocketTestClient::waitBytes
(
    size_t                    count,
    std::chrono::milliseconds timeout
)
{
    std::unique_lock lock(m_pImpl->mutex);
    return m_pImpl->cv.wait_for(
        lock, timeout,
        [this, count] { return m_pImpl->payload.size() >= count; }
    );
}

bool
WebSocketTestClient::waitClosed
(
    std::chrono::milliseconds timeout
)
{
    std::unique_lock lock(m_pImpl->mutex);
    return m_pImpl->cv.wait_for(
        lock, timeout, [this] { return m_pImpl->bClosed; }
    );
}

std::vector<uint8_t>
WebSocketTestClient::received()
{
    const std::scoped_lock lock(m_pImpl->mutex);
    return m_pImpl->payload;
}

void
WebSocketTestClient::close()
{
    asio::error_code ec;
    if (m_pImpl->socket.is_open())
    {
        const std::array<uint8_t, 6> closeFrame{0x88U, 0x80U, 0U, 0U, 0U, 0U};
        asio::write(m_pImpl->socket, asio::buffer(closeFrame), ec);
        // Shutting down wakes the reader; the socket is closed only once
        // it has finished with it.
        m_pImpl->socket.shutdown(asio::ip::tcp::socket::shutdown_both, ec);
    }
    if (m_pImpl->reader.joinable())
    {
        m_pImpl->reader.join();
    }
    m_pImpl->socket.close(ec);
}

/* ==== Private Function Implementations ==================================== */

void
WebSocketTestClient::Impl::readLoop()
{
    std::array<uint8_t, 4096> buf{};
    for (;;)
    {
        asio::error_code       ec;
        const size_t           n = socket.read_some(asio::buffer(buf), ec);
        const std::scoped_lock lock(mutex);
        if (ec)
        {
            bClosed = true;
            cv.notify_all();
            return;
        }
        pending.insert(
            pending.end(), buf.begin(),
            buf.begin() + static_cast<std::ptrdiff_t>(n)
        );
        parseLocked();
        cv.notify_all();
    }
}

void
WebSocketTestClient::Impl::parseLocked()
{
    for (;;)
    {
        if (pending.size() < 2U)
        {
            return;
        }
        const uint8_t opcode = pending[0] & 0x0FU;
        size_t        len    = pending[1] & 0x7FU;
        size_t        at     = 2U;
        if (len == 126U)
        {
            if (pending.size() < 4U)
            {
                return;
            }
            len = (static_cast<size_t>(pending[2]) << 8U) | pending[3];
            at  = 4U;
        }
        else if (len == 127U)
        {
            if (pending.size() < 10U)
            {
                return;
            }
            len = 0U;
            for (size_t i = 0U; i < 8U; ++i)
            {
                len = (len << 8U) | pending[2U + i];
            }
            at = 10U;
        }
        if (pending.size() < at + len)
        {
            return;
        }
        if ((opcode == 0x2U) || (opcode == 0x0U))
        {
            payload.insert(
                payload.end(),
                pending.begin() + static_cast<std::ptrdiff_t>(at),
                pending.begin() + static_cast<std::ptrdiff_t>(at + len)
            );
        }
        else if (opcode == 0x8U)
        {
            bClosed = true;
        }
        pending.erase(
            pending.begin(),
            pending.begin() + static_cast<std::ptrdiff_t>(at + len)
        );
    }
}

/* ==== Static Function Implementations ===================================== */

namespace
{

/** @brief Reads up to the blank line; what follows it goes in @p rest.
 *         With @p bUseRest, @p rest holds bytes already read. */
std::string
readHeaders
(
    asio::ip::tcp::socket &socket,
    std::string           &rest,
    bool                   bUseRest
)
{
    std::string            data = bUseRest ? std::move(rest) : std::string();
    std::array<char, 1024> buf{};
    for (;;)
    {
        const auto end = data.find("\r\n\r\n");
        if (end != std::string::npos)
        {
            rest = data.substr(end + 4U);
            return data.substr(0U, end + 2U);
        }
        asio::error_code ec;
        const size_t     n = socket.read_some(asio::buffer(buf), ec);
        if (ec)
        {
            return data;
        }
        data.append(buf.data(), n);
    }
}

int
statusOf
(
    const std::string &headers
)
{
    // "HTTP/1.1 101 Switching Protocols"
    const auto space = headers.find(' ');
    if (space == std::string::npos)
    {
        return 0;
    }
    int status = 0;
    (void)std::from_chars(
        headers.data() + space + 1U, headers.data() + headers.size(), status
    );
    return status;
}

std::string
headerValue
(
    const std::string &headers,
    const std::string &name
)
{
    std::string lower = headers;
    for (auto &c : lower)
    {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    const auto at = lower.find("\r\n" + name + ":");
    if (at == std::string::npos)
    {
        return {};
    }
    const auto start = headers.find_first_not_of(' ', at + name.size() + 3U);
    const auto end   = headers.find("\r\n", start);
    return headers.substr(start, end - start);
}

} // namespace

} // namespace vmxdeck::testing
