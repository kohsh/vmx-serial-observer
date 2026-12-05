/**
 * @file RenodeBridgeClient.cpp
 * @brief Cross-platform loopback TCP bridge client implementation for Renode `VsoFrontPanel`.
 * @ingroup vso_client_front_panel_sim
 */

#include <vso/client_front_panel_sim/RenodeBridgeClient.h>

#include <chrono>
#include <cstring>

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
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace vso::client_front_panel_sim
{

namespace
{

#ifdef _WIN32
using NativeSocket = SOCKET;
constexpr NativeSocket kInvalidNativeSocket = INVALID_SOCKET;

void ensureWinsock()
{
    static std::once_flag once;
    std::call_once(once, []() {
        WSADATA wsa{};
        (void)WSAStartup(MAKEWORD(2, 2), &wsa);
    });
}

void shutdownNativeSocket(NativeSocket s)
{
    if (s != kInvalidNativeSocket)
    {
        (void)::shutdown(s, SD_BOTH);
    }
}

void closeNativeSocket(NativeSocket s)
{
    if (s != kInvalidNativeSocket)
    {
        (void)::closesocket(s);
    }
}
#else
using NativeSocket = int;
constexpr NativeSocket kInvalidNativeSocket = -1;

void ensureWinsock() {}

void shutdownNativeSocket(NativeSocket s)
{
    if (s != kInvalidNativeSocket)
    {
        (void)::shutdown(s, SHUT_RDWR);
    }
}

void closeNativeSocket(NativeSocket s)
{
    if (s != kInvalidNativeSocket)
    {
        (void)::close(s);
    }
}
#endif

bool sendAll(NativeSocket sock, const uint8_t *buf, size_t len)
{
    size_t sent = 0u;
    while (sent < len)
    {
#ifdef _WIN32
        const int n = ::send(
            sock,
            reinterpret_cast<const char *>(buf + sent),
            static_cast<int>(len - sent),
            0);
#else
        const ssize_t n = ::send(sock, buf + sent, len - sent, 0);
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

RenodeBridgeClient::RenodeBridgeClient(std::string host, uint16_t port)
    : host_(std::move(host))
    , port_(port)
    , sock_(static_cast<SocketHandle>(kInvalidNativeSocket))
{
    ensureWinsock();
}

RenodeBridgeClient::~RenodeBridgeClient()
{
    stop();
}

void RenodeBridgeClient::start()
{
    if (running_.exchange(true))
    {
        return;
    }
    rx_thread_ = std::thread(&RenodeBridgeClient::rxLoop, this);
}

void RenodeBridgeClient::stop()
{
    if (!running_.exchange(false))
    {
        if (rx_thread_.joinable())
        {
            rx_thread_.join();
        }
        return;
    }

    {
        std::lock_guard<std::mutex> lk(tx_mtx_);
        shutdownNativeSocket(static_cast<NativeSocket>(sock_));
    }

    if (rx_thread_.joinable())
    {
        rx_thread_.join();
    }
}

bool RenodeBridgeClient::sendEncoder(uint8_t enc_id, int8_t detents)
{
    if (detents == 0)
    {
        return false;
    }
    return sendRaw(encodeEncoderCmd(enc_id, detents));
}

bool RenodeBridgeClient::sendButton(uint8_t btn_id, bool pressed)
{
    return sendRaw(encodeButtonCmd(btn_id, pressed));
}

bool RenodeBridgeClient::sendCommand(const PanelCommand &cmd)
{
    if (cmd.kind == PanelCommand::Kind::Encoder)
    {
        return sendEncoder(cmd.id, cmd.value);
    }
    return sendButton(cmd.id, cmd.value != 0);
}

bool RenodeBridgeClient::sendRaw(const std::array<uint8_t, kCommandPacketSize> &cmd)
{
    std::lock_guard<std::mutex> lk(tx_mtx_);
    const NativeSocket s = static_cast<NativeSocket>(sock_);
    if (s == kInvalidNativeSocket)
    {
        return false;
    }
    return sendAll(s, cmd.data(), cmd.size());
}

bool RenodeBridgeClient::consumeFrame(PanelSnapshot &out)
{
    std::lock_guard<std::mutex> lk(state_mtx_);
    out.connected     = state_.connected;
    out.led_on        = state_.led_on;
    out.backlight_pct = state_.backlight_pct;
    out.frame_count   = state_.frame_count;
    if (!fb_dirty_)
    {
        return false;
    }
    out.framebuffer = state_.framebuffer;
    fb_dirty_       = false;
    return true;
}

PanelSnapshot RenodeBridgeClient::snapshot() const
{
    std::lock_guard<std::mutex> lk(state_mtx_);
    return state_;
}

bool RenodeBridgeClient::isConnected() const
{
    std::lock_guard<std::mutex> lk(state_mtx_);
    return state_.connected;
}

uint64_t RenodeBridgeClient::frameCount() const
{
    std::lock_guard<std::mutex> lk(state_mtx_);
    return state_.frame_count;
}

void RenodeBridgeClient::sleepInterruptibleMs(int total_ms) const
{
    constexpr int kStepMs = 20;
    int           slept   = 0;
    while (slept < total_ms && running_.load())
    {
        const int slice = (total_ms - slept < kStepMs) ? (total_ms - slept) : kStepMs;
        std::this_thread::sleep_for(std::chrono::milliseconds(slice));
        slept += slice;
    }
}

void RenodeBridgeClient::rxLoop()
{
    FrameStreamParser    parser;
    std::vector<uint8_t> chunk(16384u, 0u);

    while (running_.load())
    {
        const NativeSocket s = ::socket(AF_INET, SOCK_STREAM, 0);
        if (s == kInvalidNativeSocket)
        {
            sleepInterruptibleMs(200);
            continue;
        }

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port   = htons(port_);
        if (::inet_pton(AF_INET, host_.c_str(), &addr.sin_addr) != 1 ||
            ::connect(s, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0)
        {
            closeNativeSocket(s);
            {
                std::lock_guard<std::mutex> lk(state_mtx_);
                state_.connected = false;
            }
            sleepInterruptibleMs(100);
            continue;
        }

        int one = 1;
        (void)::setsockopt(
            s,
            IPPROTO_TCP,
            TCP_NODELAY,
            reinterpret_cast<const char *>(&one),
            sizeof(one));

        parser.reset();

        {
            std::lock_guard<std::mutex> lk(tx_mtx_);
            sock_ = static_cast<SocketHandle>(s);
        }
        {
            std::lock_guard<std::mutex> lk(state_mtx_);
            state_.connected = true;
        }

        while (running_.load())
        {
            fd_set readfds;
            FD_ZERO(&readfds);
            FD_SET(s, &readfds);

            timeval tv{};
            tv.tv_sec  = 0;
            tv.tv_usec = 50000; // 50 ms poll keeps stop() responsive on all OSes.

#ifdef _WIN32
            const int sel = ::select(0, &readfds, nullptr, nullptr, &tv);
#else
            const int sel = ::select(s + 1, &readfds, nullptr, nullptr, &tv);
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
            const int n = ::recv(
                s,
                reinterpret_cast<char *>(chunk.data()),
                static_cast<int>(chunk.size()),
                0);
#else
            const ssize_t n = ::recv(s, chunk.data(), chunk.size(), 0);
#endif
            if (n <= 0)
            {
                break;
            }

            (void)parser.feed(chunk.data(), static_cast<size_t>(n), [this](const PanelFrame &frame) {
                std::lock_guard<std::mutex> lk(state_mtx_);
                state_.led_on        = frame.header.led_on;
                state_.backlight_pct = frame.header.backlight_pct;
                state_.framebuffer   = frame.pixels;
                ++state_.frame_count;
                fb_dirty_ = true;
            });
        }

        {
            std::lock_guard<std::mutex> lk(tx_mtx_);
            sock_ = static_cast<SocketHandle>(kInvalidNativeSocket);
        }
        closeNativeSocket(s);

        {
            std::lock_guard<std::mutex> lk(state_mtx_);
            state_.connected = false;
        }
    }
}

} // namespace vso::client_front_panel_sim
