/**
 * @file SerialTransport.cpp
 * @brief Cross-platform Standalone Asio serial/UART and POSIX PTY transport
 * implementation.
 */

/* ========================================================================== */
/* Application Includes                                                       */
/* ========================================================================== */
#include <vso/server_transport/SerialTransport.h>

/* ========================================================================== */
/* Library Includes                                                           */
/* ========================================================================== */
#include <asio.hpp>

/* ========================================================================== */
/* System Includes                                                            */
/* ========================================================================== */
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <sys/ioctl.h>
#include <termios.h>
#endif

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <array>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

namespace vso::server_transport
{

/* ========================================================================== */
/* Internal Types                                                             */
/* ========================================================================== */

namespace
{

constexpr size_t kReadBufferSize  = 1024U;
constexpr size_t kMaxQueuedWrites = 512U;

} // namespace

struct SerialTransport::Impl
{
    SerialConfig config;
    std::string  normalizedPort;

    mutable std::mutex portMutex;
    std::string        activePort;

    asio::io_context io;
    std::optional<asio::executor_work_guard<asio::io_context::executor_type>>
                                         workGuard;
    asio::serial_port                    serial{io};
    asio::steady_timer                   reconnectTimer{io};
    std::array<uint8_t, kReadBufferSize> readBuf{};
    std::deque<std::vector<uint8_t>>     writeQueue;
    bool                                 bWriteInFlight = false;

    std::atomic<bool> bRunning{false};
    std::atomic<bool> bStopping{false};
    std::atomic<bool> bConnected{false};

    mutable std::mutex      flushMutex;
    std::condition_variable flushCv;
    size_t                  pendingWrites = 0U;

    using WriteKickFn = void (*)(Impl *);

    mutable std::mutex cbMutex;
    TransportCallbacks callbacks;
    std::thread        ioThread;
    WriteKickFn        pKickWrite = &Impl::kickWrite;

    explicit Impl(SerialConfig cfg);

    [[nodiscard]] bool               usesDynamicResolver() const;
    void                             setActivePort(std::string port);
    [[nodiscard]] std::string        getActivePort() const;
    [[nodiscard]] TransportCallbacks copyCallbacks() const;
    void                             clearPendingWritesAndNotify();
    void                             decrementPendingWrite();
    void                             deassertModemLines();
    void                             closeAllOnIoThread();
    void                             scheduleReconnect();
    void        handleDisconnect(const std::string &reason);
    bool        configurePort();
    void        tryOpen();
    void        doRead();
    void        doWrite();
    static void kickWrite(Impl *pSelf);
};

/* ========================================================================== */
/* Forward Declarations                                                       */
/* ========================================================================== */

namespace
{

std::string normalizeSerialPortPath(const std::string &port);
bool        isIgnorableSerialOptionError(const asio::error_code &ec);

} // namespace

/* ========================================================================== */
/* Public Function Implementations                                            */
/* ========================================================================== */

SerialTransport::SerialTransport(SerialConfig config)
    : m_pImpl(std::make_unique<Impl>(std::move(config)))
{
}

SerialTransport::~SerialTransport()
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

void SerialTransport::setCallbacks(TransportCallbacks callbacks)
{
    const std::scoped_lock lock(m_pImpl->cbMutex);
    m_pImpl->callbacks = std::move(callbacks);
}

bool SerialTransport::start()
{
    if (m_pImpl->bRunning.load(std::memory_order_acquire))
    {
        return true;
    }

    if (m_pImpl->config.port.empty() && !m_pImpl->config.portResolver)
    {
        return false;
    }

    m_pImpl->io.restart();
    m_pImpl->workGuard.emplace(asio::make_work_guard(m_pImpl->io));
    m_pImpl->bStopping.store(false, std::memory_order_release);
    m_pImpl->bRunning.store(true, std::memory_order_release);

    asio::post(m_pImpl->io, [this] { m_pImpl->tryOpen(); });
    m_pImpl->ioThread = std::thread([this] { m_pImpl->io.run(); });
    return true;
}

void SerialTransport::stop()
{
    if (!m_pImpl->bRunning.load(std::memory_order_acquire))
    {
        if (m_pImpl->ioThread.joinable() &&
            (std::this_thread::get_id() != m_pImpl->ioThread.get_id()))
        {
            m_pImpl->ioThread.join();
        }
        return;
    }

    m_pImpl->bStopping.store(true, std::memory_order_release);

    if (m_pImpl->ioThread.joinable() &&
        (std::this_thread::get_id() == m_pImpl->ioThread.get_id()))
    {
        m_pImpl->closeAllOnIoThread();
        m_pImpl->bRunning.store(false, std::memory_order_release);
        return;
    }

    asio::post(m_pImpl->io, [this] { m_pImpl->closeAllOnIoThread(); });

    if (m_pImpl->ioThread.joinable())
    {
        m_pImpl->ioThread.join();
    }

    m_pImpl->bRunning.store(false, std::memory_order_release);
}

bool SerialTransport::send(std::span<const uint8_t> data)
{
    if (!m_pImpl->bRunning.load(std::memory_order_acquire) ||
        m_pImpl->bStopping.load(std::memory_order_acquire) ||
        !m_pImpl->bConnected.load(std::memory_order_acquire))
    {
        return false;
    }

    if (data.empty())
    {
        return true;
    }

    {
        const std::scoped_lock lock(m_pImpl->flushMutex);
        m_pImpl->pendingWrites++;
    }

    std::vector<uint8_t> payload(data.begin(), data.end());
    asio::post(m_pImpl->io,
               [this, bytes = std::move(payload)]() mutable
               {
                   if (m_pImpl->bStopping.load(std::memory_order_acquire) ||
                       !m_pImpl->bConnected.load(std::memory_order_acquire))
                   {
                       m_pImpl->decrementPendingWrite();
                       return;
                   }
                   if (m_pImpl->writeQueue.size() >= kMaxQueuedWrites)
                   {
                       m_pImpl->decrementPendingWrite();
                       return;
                   }
                   m_pImpl->writeQueue.push_back(std::move(bytes));
                   m_pImpl->doWrite();
               });

    return true;
}

void SerialTransport::flush(std::chrono::milliseconds timeout)
{
    if (!m_pImpl->bRunning.load(std::memory_order_acquire) ||
        !m_pImpl->bConnected.load(std::memory_order_acquire))
    {
        return;
    }
    if (m_pImpl->ioThread.joinable() &&
        (std::this_thread::get_id() == m_pImpl->ioThread.get_id()))
    {
        return;
    }

    std::unique_lock<std::mutex> lock(m_pImpl->flushMutex);
    (void)m_pImpl->flushCv.wait_for(
        lock, timeout,
        [this]
        {
            return (m_pImpl->pendingWrites == 0U) ||
                   m_pImpl->bStopping.load(std::memory_order_acquire) ||
                   !m_pImpl->bConnected.load(std::memory_order_acquire);
        });
}

bool SerialTransport::isConnected() const
{
    return m_pImpl->bConnected.load(std::memory_order_acquire);
}

std::string SerialTransport::endpointDescription() const
{
    return "serial://" + m_pImpl->getActivePort() + "@" +
           std::to_string(m_pImpl->config.baudRate);
}

/* ========================================================================== */
/* Private Function Implementations                                           */
/* ========================================================================== */

SerialTransport::Impl::Impl(SerialConfig cfg)
    : config(std::move(cfg)),
      normalizedPort(normalizeSerialPortPath(config.port)),
      activePort(config.port.empty() ? "auto" : config.port)
{
}

bool SerialTransport::Impl::usesDynamicResolver() const
{
    return static_cast<bool>(config.portResolver) &&
           (config.port.empty() || config.port == "auto");
}

void SerialTransport::Impl::setActivePort(std::string port)
{
    const std::scoped_lock lock(portMutex);
    activePort = std::move(port);
}

std::string SerialTransport::Impl::getActivePort() const
{
    const std::scoped_lock lock(portMutex);
    return activePort;
}

TransportCallbacks SerialTransport::Impl::copyCallbacks() const
{
    const std::scoped_lock lock(cbMutex);
    return callbacks;
}

void SerialTransport::Impl::clearPendingWritesAndNotify()
{
    {
        const std::scoped_lock lock(flushMutex);
        pendingWrites = 0U;
    }
    flushCv.notify_all();
}

void SerialTransport::Impl::decrementPendingWrite()
{
    bool bEmpty = false;
    {
        const std::scoped_lock lock(flushMutex);
        if (pendingWrites > 0U)
        {
            pendingWrites--;
        }
        bEmpty = (pendingWrites == 0U);
    }
    if (bEmpty)
    {
        flushCv.notify_all();
    }
}

void SerialTransport::Impl::deassertModemLines()
{
    if (!serial.is_open())
    {
        return;
    }
#ifdef _WIN32
    HANDLE handle = serial.native_handle();
    (void)::EscapeCommFunction(handle, CLRDTR);
    (void)::EscapeCommFunction(handle, CLRRTS);
#else
    const int fd        = serial.native_handle();
    int       modemBits = TIOCM_DTR | TIOCM_RTS;
    (void)::ioctl(fd, TIOCMBIC, &modemBits);
#endif
}

void SerialTransport::Impl::closeAllOnIoThread()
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
    bWriteInFlight = false;
    bConnected.store(false, std::memory_order_release);
    clearPendingWritesAndNotify();
    workGuard.reset();
}

void SerialTransport::Impl::scheduleReconnect()
{
    if (bStopping.load(std::memory_order_acquire) || !config.bAutoReconnect)
    {
        return;
    }

    reconnectTimer.expires_after(config.reconnectInterval);
    reconnectTimer.async_wait(
        [this](const asio::error_code &ec)
        {
            if (ec || bStopping.load(std::memory_order_acquire))
            {
                return;
            }
            tryOpen();
        });
}

void SerialTransport::Impl::handleDisconnect(const std::string &reason)
{
    const bool bWasConnected =
        bConnected.exchange(false, std::memory_order_acq_rel);

    asio::error_code ec;
    if (serial.is_open())
    {
        serial.cancel(ec);
        serial.close(ec);
    }

    writeQueue.clear();
    bWriteInFlight = false;
    clearPendingWritesAndNotify();

    if (bWasConnected && !bStopping.load(std::memory_order_acquire))
    {
        const auto cb = copyCallbacks();
        if (cb.onDisconnected)
        {
            cb.onDisconnected(reason);
        }
    }

    scheduleReconnect();
}

bool SerialTransport::Impl::configurePort()
{
    asio::error_code ec;

    serial.set_option(asio::serial_port_base::character_size(8U), ec);
    if (!isIgnorableSerialOptionError(ec))
    {
        return false;
    }

    serial.set_option(
        asio::serial_port_base::parity(asio::serial_port_base::parity::none),
        ec);
    if (!isIgnorableSerialOptionError(ec))
    {
        return false;
    }

    serial.set_option(asio::serial_port_base::stop_bits(
                          asio::serial_port_base::stop_bits::one),
                      ec);
    if (!isIgnorableSerialOptionError(ec))
    {
        return false;
    }

    serial.set_option(asio::serial_port_base::flow_control(
                          asio::serial_port_base::flow_control::none),
                      ec);
    if (!isIgnorableSerialOptionError(ec))
    {
        return false;
    }

    serial.set_option(asio::serial_port_base::baud_rate(config.baudRate), ec);
    if (!isIgnorableSerialOptionError(ec))
    {
        return false;
    }

#ifdef _WIN32
    // Assert DTR + RTS for USB CDC Virtual COM Ports (usbser.sys) and clear
    // stale RX bytes.
    HANDLE handle = serial.native_handle();
    (void)::EscapeCommFunction(handle, SETDTR);
    (void)::EscapeCommFunction(handle, SETRTS);
    (void)::PurgeComm(handle, PURGE_RXCLEAR);
#else
    // Ensure raw binary mode on POSIX TTYs/PTYs, enable HUPCL so OS drops DTR
    // even on SIGKILL/crash, assert DTR/RTS for USB CDC, and flush stale RX
    // bytes.
    const int      fd = serial.native_handle();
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

void SerialTransport::Impl::tryOpen()
{
    if (bStopping.load(std::memory_order_acquire) ||
        bConnected.load(std::memory_order_acquire))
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
            if (config.bAutoReconnect)
            {
                scheduleReconnect();
            }
            else
            {
                const auto cb = copyCallbacks();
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
        if (config.bAutoReconnect)
        {
            scheduleReconnect();
        }
        else
        {
            const auto cb = copyCallbacks();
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
    bWriteInFlight = false;
    bConnected.store(true, std::memory_order_release);

    const auto cb = copyCallbacks();
    if (cb.onConnected)
    {
        cb.onConnected();
    }

    if (!bStopping.load(std::memory_order_acquire) &&
        bConnected.load(std::memory_order_acquire))
    {
        doRead();
    }
}

void SerialTransport::Impl::doRead()
{
    if (bStopping.load(std::memory_order_acquire) ||
        !bConnected.load(std::memory_order_acquire))
    {
        return;
    }

    serial.async_read_some(
        asio::buffer(readBuf),
        [this](const asio::error_code &ec, size_t bytesTransferred)
        {
            if (bStopping.load(std::memory_order_acquire))
            {
                return;
            }

            if (ec)
            {
                handleDisconnect(ec == asio::error::eof ? "serial peer closed"
                                                        : ec.message());
                return;
            }

            if (bytesTransferred > 0U)
            {
                const auto cb = copyCallbacks();
                if (cb.onBytesReceived)
                {
                    cb.onBytesReceived(std::span<const uint8_t>(
                        readBuf.data(), bytesTransferred));
                }
            }

            doRead();
        });
}

void SerialTransport::Impl::doWrite()
{
    if (bStopping.load(std::memory_order_acquire) ||
        !bConnected.load(std::memory_order_acquire) || bWriteInFlight ||
        writeQueue.empty())
    {
        return;
    }

    bWriteInFlight = true;
    const auto pActiveBuf =
        std::make_shared<std::vector<uint8_t>>(std::move(writeQueue.front()));
    writeQueue.pop_front();

    asio::async_write(serial, asio::buffer(*pActiveBuf),
                      [this, pActiveBuf](const asio::error_code &ec,
                                         size_t /*bytesTransferred*/)
                      {
                          bWriteInFlight = false;
                          decrementPendingWrite();

                          if (bStopping.load(std::memory_order_acquire))
                          {
                              return;
                          }

                          if (ec)
                          {
                              handleDisconnect(ec.message());
                              return;
                          }

                          if (pKickWrite != nullptr)
                          {
                              pKickWrite(this);
                          }
                      });
}

void SerialTransport::Impl::kickWrite(Impl *pSelf)
{
    pSelf->doWrite();
}

/* ========================================================================== */
/* Static Function Implementations                                            */
/* ========================================================================== */

namespace
{

/**
 * @brief Prefixes Windows COM port names (including COM10+) with `\\.\` for
 * Win32 CreateFile.
 */
std::string normalizeSerialPortPath(const std::string &port)
{
#ifdef _WIN32
    if (port.size() >= 4U &&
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
 * @brief Returns true when a serial option error is expected on virtual PTYs
 * (ENOTTY/EINVAL/ENOTSUP).
 */
bool isIgnorableSerialOptionError(const asio::error_code &ec)
{
    if (!ec)
    {
        return true;
    }
#ifndef _WIN32
    const int val = ec.value();
    return (val == ENOTTY) || (val == EINVAL) || (val == ENOTSUP);
#else
    return false;
#endif
}

} // namespace

} // namespace vso::server_transport
