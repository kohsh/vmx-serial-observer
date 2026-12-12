/**
 * @file TcpStreamSession.h
 * @ingroup vmxdeck_server_transport
 * @brief Private connected-socket engine shared by `TcpServerTransport` and
 *        `TcpClientTransport`.
 *
 * Not part of the public `vmxdeck::server_transport` interface: only the two TCP
 * transport implementation files include it, which keeps Asio out of every
 * public header.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmxdeck/server_transport/ITransport.h>

#include <asio.hpp>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <vector>

namespace vmxdeck::server_transport
{

/**
 * @brief Owns the I/O thread and one TCP socket, and runs everything that
 *        happens once that socket is connected.
 *
 * The two TCP transports differ only in how a socket becomes connected
 * (`TcpServerTransport` accepts, `TcpClientTransport` dials out and
 * reconnects). Everything else is identical and lives here: the
 * `io_context` thread, the async read loop into
 * `TransportCallbacks::onBytesReceived`, the serialized write queue with
 * flush accounting, connect/disconnect notifications and orderly shutdown.
 *
 * Unless stated otherwise, members that touch the socket or write queue must
 * run on the I/O thread.
 */
class TcpStreamSession
{
  public:
    /** @brief Invoked on the I/O thread when a read or write fails. */
    using LinkLostFn = std::function<void(const std::string &reason)>;

    /**
     * @param eofReason Disconnect reason reported when the peer closes the
     *                  connection cleanly (e.g. `"client disconnected"`).
     */
    explicit TcpStreamSession(std::string eofReason);
    ~TcpStreamSession() = default;

    TcpStreamSession(const TcpStreamSession &)            = delete;
    TcpStreamSession &operator=(const TcpStreamSession &) = delete;

    /** @brief The session's I/O context, for role-specific Asio objects. */
    asio::io_context &io();

    /** @brief The session's socket, for the role to accept or connect into. */
    asio::ip::tcp::socket &socket();

    /** @brief Replaces the registered callbacks. Thread-safe. */
    void setCallbacks(TransportCallbacks callbacks);

    /** @brief Returns a snapshot of the registered callbacks. Thread-safe. */
    [[nodiscard]] TransportCallbacks copyCallbacks() const;

    /**
     * @brief Sets the role's handler for a failed read or write. It is
     *        expected to call `closeConnection()` and may then reconnect.
     */
    void setLinkLostHandler(LinkLostFn handler);

    /** @brief Resets the I/O context for a new run and clears the stop flag. */
    void prepareStart();

    /** @brief Marks the session running and starts the I/O thread. */
    void launchIoThread();

    /**
     * @brief Stops the session and joins the I/O thread. Idempotent.
     *
     * @param cancelRole Runs on the I/O thread before the socket is closed, so
     *                   the role can cancel its acceptor, resolver or timers.
     */
    void stop(const std::function<void()> &cancelRole);

    /** @brief Queues @p data for transmission. Thread-safe. */
    bool send(std::span<const uint8_t> data);

    /**
     * @brief Waits up to @p timeout for queued writes to reach the OS.
     *        Returns immediately on the I/O thread. Thread-safe.
     */
    void flush(std::chrono::milliseconds timeout);

    /** @brief True between `launchIoThread()` and `stop()`. Thread-safe. */
    [[nodiscard]] bool isRunning() const;

    /** @brief True once `stop()` has begun. Thread-safe. */
    [[nodiscard]] bool isStopping() const;

    /** @brief True while a peer is connected. Thread-safe. */
    [[nodiscard]] bool isConnected() const;

    /**
     * @brief Call once `socket()` holds a newly connected peer: sets
     *        `TCP_NODELAY`, fires `onConnected` and starts the read loop.
     */
    void attachConnectedSocket();

    /**
     * @brief Closes the socket and drops queued writes. Fires
     *        `onDisconnected(reason)` if a peer was connected and the session
     *        isn't stopping.
     * @return Whether a peer was connected.
     */
    bool closeConnection(const std::string &reason);

  private:
    static constexpr size_t kReadBufferSize  = 1024U;
    static constexpr size_t kMaxQueuedWrites = 512U;

    using WriteKickFn = void (*)(TcpStreamSession *);

    void        closeAllOnIoThread();
    void        clearPendingWritesAndNotify();
    void        decrementPendingWrite();
    void        resetWriteQueue();
    void        doRead();
    void        doWrite();
    static void kickWrite(TcpStreamSession *pSelf);

    std::string m_eofReason;

    asio::io_context m_io;
    std::optional<asio::executor_work_guard<asio::io_context::executor_type>>
                                         m_workGuard;
    asio::ip::tcp::socket                m_socket{m_io};
    std::array<uint8_t, kReadBufferSize> m_readBuf{};
    std::deque<std::vector<uint8_t>>     m_writeQueue;
    bool                                 m_bWriteInFlight = false;
    WriteKickFn                          m_pKickWrite     = &kickWrite;

    std::atomic<bool> m_bRunning{false};
    std::atomic<bool> m_bStopping{false};
    std::atomic<bool> m_bConnected{false};

    mutable std::mutex      m_flushMutex;
    std::condition_variable m_flushCv;
    size_t                  m_pendingWrites = 0U;

    mutable std::mutex m_cbMutex;
    TransportCallbacks m_callbacks;
    LinkLostFn         m_onLinkLost;
    std::thread        m_ioThread;
};

} // namespace vmxdeck::server_transport
