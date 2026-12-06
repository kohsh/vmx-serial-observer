/**
 * @file SerialTransport.cpp
 * @brief Cross-platform Standalone Asio serial/UART and POSIX PTY transport implementation.
 */
#include <vso/server_transport/SerialTransport.h>

#include <asio.hpp>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <cerrno>
#include <sys/ioctl.h>
#include <termios.h>
#endif

#include <array>
#include <atomic>
#include <cctype>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

namespace vso::server_transport
{

namespace
{
constexpr size_t kReadBufferSize  = 1024u;
constexpr size_t kMaxQueuedWrites = 512u;

/**
 * @brief Prefixes Windows COM port names (including COM10+) with `\\.\` for Win32 CreateFile.
 */
std::string normalizeSerialPortPath(const std::string &port)
{
#if defined(_WIN32)
    if (port.size() >= 4u &&
        std::toupper(static_cast<unsigned char>(port[0])) == 'C' &&
        std::toupper(static_cast<unsigned char>(port[1])) == 'O' &&
        std::toupper(static_cast<unsigned char>(port[2])) == 'M' &&
        port.rfind("\\\\.\\", 0) != 0)
    {
        return "\\\\.\\" + port;
    }
#endif
    return port;
}

/**
 * @brief Returns true when a serial option error is expected on virtual PTYs (ENOTTY/EINVAL/ENOTSUP).
 */
bool isIgnorableSerialOptionError(const asio::error_code &ec)
{
    if (!ec)
    {
        return true;
    }
#if !defined(_WIN32)
    const int val = ec.value();
    if (val == ENOTTY || val == EINVAL || val == ENOTSUP)
    {
        return true;
    }
#endif
    return false;
}

} // namespace

struct SerialTransport::Impl
{
    SerialConfig config;
    std::string  normalizedPort;

    mutable std::mutex portMutex;
    std::string        activePort;

    asio::io_context io;
    std::optional<asio::executor_work_guard<asio::io_context::executor_type>> workGuard;
    asio::serial_port                    serial{io};
    asio::steady_timer                   reconnectTimer{io};
    std::array<uint8_t, kReadBufferSize> readBuf{};
    std::deque<std::vector<uint8_t>>     writeQueue;
    bool                                 writeInFlight = false;

    std::atomic<bool> running{false};
    std::atomic<bool> stopping{false};
    std::atomic<bool> connected{false};

    mutable std::mutex      flushMutex;
    std::condition_variable flushCv;
    size_t                  pendingWrites = 0u;

    mutable std::mutex cbMutex;
    TransportCallbacks callbacks;
    std::thread        ioThread;

    explicit Impl(SerialConfig cfg)
        : config(std::move(cfg))
        , normalizedPort(normalizeSerialPortPath(config.port))
        , activePort(config.port.empty() ? "auto" : config.port)
    {
    }

    bool usesDynamicResolver() const
    {
        return static_cast<bool>(config.portResolver) &&
               (config.port.empty() || config.port == "auto");
    }

    void setActivePort(std::string port)
    {
        std::lock_guard<std::mutex> lock(portMutex);
        activePort = std::move(port);
    }

    std::string getActivePort() const
    {
        std::lock_guard<std::mutex> lock(portMutex);
        return activePort;
    }

    TransportCallbacks copyCallbacks() const
    {
        std::lock_guard<std::mutex> lock(cbMutex);
        return callbacks;
    }

    void clearPendingWritesAndNotify()
    {
        {
            std::lock_guard<std::mutex> lock(flushMutex);
            pendingWrites = 0u;
        }
        flushCv.notify_all();
    }

    void decrementPendingWrite()
    {
        bool empty = false;
        {
            std::lock_guard<std::mutex> lock(flushMutex);
            if (pendingWrites > 0u)
            {
                pendingWrites--;
            }
            empty = (pendingWrites == 0u);
        }
        if (empty)
        {
            flushCv.notify_all();
        }
    }

    void deassertModemLines()
    {
        if (!serial.is_open())
        {
            return;
        }
#if defined(_WIN32)
        HANDLE h = serial.native_handle();
        (void)::EscapeCommFunction(h, CLRDTR);
        (void)::EscapeCommFunction(h, CLRRTS);
#else
        const int fd = serial.native_handle();
        int modemBits = TIOCM_DTR | TIOCM_RTS;
        (void)::ioctl(fd, TIOCMBIC, &modemBits);
#endif
    }

    void closeAllOnIoThread()
    {
        asio::error_code ec;
        reconnectTimer.cancel();
        if (serial.is_open())
        {
            deassertModemLines();
            serial.cancel(ec);
            serial.close(ec);
        }
        writeQueue.clear();
        writeInFlight = false;
        connected.store(false, std::memory_order_release);
        clearPendingWritesAndNotify();
        workGuard.reset();
    }

    void scheduleReconnect()
    {
        if (stopping.load(std::memory_order_acquire) || !config.autoReconnect)
        {
            return;
        }

        reconnectTimer.expires_after(config.reconnectInterval);
        reconnectTimer.async_wait(
            [this](const asio::error_code &ec)
            {
                if (ec || stopping.load(std::memory_order_acquire))
                {
                    return;
                }
                tryOpen();
            });
    }

    void handleDisconnect(const std::string &reason)
    {
        const bool wasConnected = connected.exchange(false, std::memory_order_acq_rel);

        asio::error_code ec;
        if (serial.is_open())
        {
            serial.cancel(ec);
            serial.close(ec);
        }

        writeQueue.clear();
        writeInFlight = false;
        clearPendingWritesAndNotify();

        if (wasConnected && !stopping.load(std::memory_order_acquire))
        {
            auto cb = copyCallbacks();
            if (cb.onDisconnected)
            {
                cb.onDisconnected(reason);
            }
        }

        scheduleReconnect();
    }

    bool configurePort()
    {
        asio::error_code ec;

        serial.set_option(asio::serial_port_base::character_size(8u), ec);
        if (!isIgnorableSerialOptionError(ec))
        {
            return false;
        }

        serial.set_option(asio::serial_port_base::parity(asio::serial_port_base::parity::none), ec);
        if (!isIgnorableSerialOptionError(ec))
        {
            return false;
        }

        serial.set_option(asio::serial_port_base::stop_bits(asio::serial_port_base::stop_bits::one), ec);
        if (!isIgnorableSerialOptionError(ec))
        {
            return false;
        }

        serial.set_option(asio::serial_port_base::flow_control(asio::serial_port_base::flow_control::none), ec);
        if (!isIgnorableSerialOptionError(ec))
        {
            return false;
        }

        serial.set_option(asio::serial_port_base::baud_rate(config.baudRate), ec);
        if (!isIgnorableSerialOptionError(ec))
        {
            return false;
        }

#if defined(_WIN32)
        // Assert DTR + RTS for USB CDC Virtual COM Ports (usbser.sys) and clear stale RX bytes.
        HANDLE h = serial.native_handle();
        (void)::EscapeCommFunction(h, SETDTR);
        (void)::EscapeCommFunction(h, SETRTS);
        (void)::PurgeComm(h, PURGE_RXCLEAR);
#else
        // Ensure raw binary mode on POSIX TTYs/PTYs, enable HUPCL so OS drops DTR even on
        // SIGKILL/crash, assert DTR/RTS for USB CDC, and flush stale RX bytes.
        const int fd = serial.native_handle();
        struct termios tio{};
        if (::tcgetattr(fd, &tio) == 0)
        {
            ::cfmakeraw(&tio);
            tio.c_cflag |= HUPCL;
            (void)::tcsetattr(fd, TCSANOW, &tio);
        }
        int modemBits = TIOCM_DTR | TIOCM_RTS;
        (void)::ioctl(fd, TIOCMBIS, &modemBits);
        (void)::tcflush(fd, TCIFLUSH);
#endif

        return true;
    }

    void tryOpen()
    {
        if (stopping.load(std::memory_order_acquire) || connected.load(std::memory_order_acquire))
        {
            return;
        }

        std::string targetPort = normalizedPort;
        if (usesDynamicResolver())
        {
            const auto resolved = config.portResolver();
            if (!resolved.has_value() || resolved->empty())
            {
                setActivePort("auto");
                if (config.autoReconnect)
                {
                    scheduleReconnect();
                }
                else
                {
                    auto cb = copyCallbacks();
                    if (cb.onDisconnected)
                    {
                        cb.onDisconnected("no VSO serial device found");
                    }
                }
                return;
            }
            setActivePort(*resolved);
            targetPort = normalizeSerialPortPath(*resolved);
        }

        asio::error_code ec;
        serial.open(targetPort, ec);
        if (ec)
        {
            if (config.autoReconnect)
            {
                scheduleReconnect();
            }
            else
            {
                auto cb = copyCallbacks();
                if (cb.onDisconnected)
                {
                    cb.onDisconnected(ec.message());
                }
            }
            return;
        }

        if (!configurePort())
        {
            asio::error_code closeEc;
            serial.close(closeEc);
            scheduleReconnect();
            return;
        }

        writeQueue.clear();
        writeInFlight = false;
        connected.store(true, std::memory_order_release);

        auto cb = copyCallbacks();
        if (cb.onConnected)
        {
            cb.onConnected();
        }

        if (!stopping.load(std::memory_order_acquire) && connected.load(std::memory_order_acquire))
        {
            doRead();
        }
    }

    void doRead()
    {
        if (stopping.load(std::memory_order_acquire) || !connected.load(std::memory_order_acquire))
        {
            return;
        }

        serial.async_read_some(
            asio::buffer(readBuf),
            [this](const asio::error_code &ec, size_t bytesTransferred)
            {
                if (stopping.load(std::memory_order_acquire))
                {
                    return;
                }

                if (ec)
                {
                    handleDisconnect(ec == asio::error::eof ? "serial peer closed" : ec.message());
                    return;
                }

                if (bytesTransferred > 0u)
                {
                    auto cb = copyCallbacks();
                    if (cb.onBytesReceived)
                    {
                        cb.onBytesReceived(std::span<const uint8_t>(readBuf.data(), bytesTransferred));
                    }
                }

                doRead();
            });
    }

    void doWrite()
    {
        if (stopping.load(std::memory_order_acquire) ||
            !connected.load(std::memory_order_acquire) ||
            writeInFlight ||
            writeQueue.empty())
        {
            return;
        }

        writeInFlight = true;
        auto activeBuf = std::make_shared<std::vector<uint8_t>>(std::move(writeQueue.front()));
        writeQueue.pop_front();

        asio::async_write(
            serial,
            asio::buffer(*activeBuf),
            [this, activeBuf](const asio::error_code &ec, size_t /*bytesTransferred*/)
            {
                writeInFlight = false;
                decrementPendingWrite();

                if (stopping.load(std::memory_order_acquire))
                {
                    return;
                }

                if (ec)
                {
                    handleDisconnect(ec.message());
                    return;
                }

                doWrite();
            });
    }
};

SerialTransport::SerialTransport(SerialConfig config)
    : m_impl(std::make_unique<Impl>(std::move(config)))
{
}

SerialTransport::~SerialTransport()
{
    stop();
}

void
SerialTransport::setCallbacks(TransportCallbacks callbacks)
{
    std::lock_guard<std::mutex> lock(m_impl->cbMutex);
    m_impl->callbacks = std::move(callbacks);
}

bool
SerialTransport::start()
{
    if (m_impl->running.load(std::memory_order_acquire))
    {
        return true;
    }

    if (m_impl->config.port.empty() && !m_impl->config.portResolver)
    {
        return false;
    }

    m_impl->io.restart();
    m_impl->workGuard.emplace(asio::make_work_guard(m_impl->io));
    m_impl->stopping.store(false, std::memory_order_release);
    m_impl->running.store(true, std::memory_order_release);

    asio::post(m_impl->io, [this]() { m_impl->tryOpen(); });
    m_impl->ioThread = std::thread([this]() { m_impl->io.run(); });
    return true;
}

void
SerialTransport::stop()
{
    if (!m_impl->running.load(std::memory_order_acquire))
    {
        if (m_impl->ioThread.joinable() && (std::this_thread::get_id() != m_impl->ioThread.get_id()))
        {
            m_impl->ioThread.join();
        }
        return;
    }

    m_impl->stopping.store(true, std::memory_order_release);

    if (m_impl->ioThread.joinable() && (std::this_thread::get_id() == m_impl->ioThread.get_id()))
    {
        m_impl->closeAllOnIoThread();
        m_impl->running.store(false, std::memory_order_release);
        return;
    }

    asio::post(m_impl->io, [this]() { m_impl->closeAllOnIoThread(); });

    if (m_impl->ioThread.joinable())
    {
        m_impl->ioThread.join();
    }

    m_impl->running.store(false, std::memory_order_release);
}

bool
SerialTransport::send(std::span<const uint8_t> data)
{
    if (!m_impl->running.load(std::memory_order_acquire) ||
        m_impl->stopping.load(std::memory_order_acquire) ||
        !m_impl->connected.load(std::memory_order_acquire))
    {
        return false;
    }

    if (data.empty())
    {
        return true;
    }

    {
        std::lock_guard<std::mutex> lock(m_impl->flushMutex);
        m_impl->pendingWrites++;
    }

    std::vector<uint8_t> payload(data.begin(), data.end());
    asio::post(
        m_impl->io,
        [this, bytes = std::move(payload)]() mutable
        {
            if (m_impl->stopping.load(std::memory_order_acquire) ||
                !m_impl->connected.load(std::memory_order_acquire))
            {
                m_impl->decrementPendingWrite();
                return;
            }
            if (m_impl->writeQueue.size() >= kMaxQueuedWrites)
            {
                m_impl->decrementPendingWrite();
                return;
            }
            m_impl->writeQueue.push_back(std::move(bytes));
            m_impl->doWrite();
        });

    return true;
}

void
SerialTransport::flush(std::chrono::milliseconds timeout)
{
    if (!m_impl->running.load(std::memory_order_acquire) ||
        !m_impl->connected.load(std::memory_order_acquire))
    {
        return;
    }
    if (m_impl->ioThread.joinable() && (std::this_thread::get_id() == m_impl->ioThread.get_id()))
    {
        return;
    }

    std::unique_lock<std::mutex> lock(m_impl->flushMutex);
    (void)m_impl->flushCv.wait_for(
        lock,
        timeout,
        [this]()
        {
            return (m_impl->pendingWrites == 0u) ||
                   m_impl->stopping.load(std::memory_order_acquire) ||
                   !m_impl->connected.load(std::memory_order_acquire);
        });
}

bool
SerialTransport::isConnected() const
{
    return m_impl->connected.load(std::memory_order_acquire);
}

std::string
SerialTransport::endpointDescription() const
{
    return "serial://" + m_impl->getActivePort() + "@" + std::to_string(m_impl->config.baudRate);
}

} // namespace vso::server_transport
