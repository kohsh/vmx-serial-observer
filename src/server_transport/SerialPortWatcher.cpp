/**
 * @file SerialPortWatcher.cpp
 * @ingroup vmxdeck_server_transport
 * @brief Polling serial port watcher.
 */

/* ==== Application Includes ================================================ */
#include <vmxdeck/server_transport/SerialPortWatcher.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <condition_variable>
#include <map>
#include <mutex>
#include <thread>
#include <utility>

namespace vmxdeck::server_transport
{

/* ==== Internal Types ====================================================== */

struct SerialPortWatcher::Impl
{
    SerialPortWatcherConfig config;

    /** Serialises start() and stop(). */
    std::mutex lifecycleMutex;

    mutable std::mutex                    mutex;
    std::condition_variable               cv;
    bool                                  bRunning  = false;
    bool                                  bStopping = false;
    Callbacks                             callbacks;
    std::map<std::string, SerialPortInfo> present;
    std::thread                           thread;

    explicit Impl(
        SerialPortWatcherConfig cfg
    )
    : config(std::move(cfg))
    {
    }

    /** @brief The matching ports right now, keyed by path. */
    std::map<std::string, SerialPortInfo> scan() const;
    /** @brief Scans once and reports the differences. */
    void poll();
    void run();
};

/* ==== Public Function Implementations ===================================== */

SerialPortWatcher::SerialPortWatcher
(
    SerialPortWatcherConfig config
)
: m_pImpl(std::make_unique<Impl>(std::move(config)))
{
}

SerialPortWatcher::~SerialPortWatcher()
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
SerialPortWatcher::setCallbacks
(
    Callbacks callbacks
)
{
    const std::scoped_lock lock(m_pImpl->mutex);
    m_pImpl->callbacks = std::move(callbacks);
}

void
SerialPortWatcher::start()
{
    const std::scoped_lock lifecycle(m_pImpl->lifecycleMutex);
    {
        const std::scoped_lock lock(m_pImpl->mutex);
        if (m_pImpl->bRunning)
        {
            return;
        }
        m_pImpl->bRunning  = true;
        m_pImpl->bStopping = false;
    }
    m_pImpl->poll();
    if (m_pImpl->config.fixedPort.empty())
    {
        m_pImpl->thread = std::thread([this] { m_pImpl->run(); });
    }
}

void
SerialPortWatcher::stop()
{
    const std::scoped_lock lifecycle(m_pImpl->lifecycleMutex);
    {
        const std::scoped_lock lock(m_pImpl->mutex);
        if (!m_pImpl->bRunning)
        {
            return;
        }
        m_pImpl->bStopping = true;
    }
    m_pImpl->cv.notify_all();
    if (m_pImpl->thread.joinable())
    {
        m_pImpl->thread.join();
    }
    const std::scoped_lock lock(m_pImpl->mutex);
    m_pImpl->present.clear();
    m_pImpl->bRunning = false;
}

bool
SerialPortWatcher::isRunning() const
{
    const std::scoped_lock lock(m_pImpl->mutex);
    return m_pImpl->bRunning;
}

std::vector<SerialPortInfo>
SerialPortWatcher::ports() const
{
    const std::scoped_lock      lock(m_pImpl->mutex);
    std::vector<SerialPortInfo> out;
    out.reserve(m_pImpl->present.size());
    for (const auto &[path, info] : m_pImpl->present)
    {
        out.push_back(info);
    }
    return out;
}

/* ==== Private Function Implementations ==================================== */

std::map<std::string, SerialPortInfo>
SerialPortWatcher::Impl::scan() const
{
    std::map<std::string, SerialPortInfo> found;
    if (!config.fixedPort.empty())
    {
        found.emplace(
            config.fixedPort, SerialPortInfo{
                                  .port         = config.fixedPort,
                                  .manufacturer = {},
                                  .product      = {},
                                  .serialNumber = {},
                              }
        );
        return found;
    }
    const auto ports =
        config.enumerator ? config.enumerator() : enumerateSerialPorts();
    for (const auto &info : ports)
    {
        if (scoreSerialPort(info, config.criteria) > 0)
        {
            found.emplace(info.port, info);
        }
    }
    return found;
}

void
SerialPortWatcher::Impl::poll()
{
    const auto found = scan();

    std::vector<SerialPortInfo> added;
    std::vector<SerialPortInfo> removed;
    Callbacks                   cb;
    {
        const std::scoped_lock lock(mutex);
        for (const auto &[path, info] : present)
        {
            if (!found.contains(path))
            {
                removed.push_back(info);
            }
        }
        for (const auto &[path, info] : found)
        {
            if (!present.contains(path))
            {
                added.push_back(info);
            }
        }
        present = found;
        cb      = callbacks;
    }

    for (const auto &info : removed)
    {
        if (cb.onPortRemoved)
        {
            cb.onPortRemoved(info);
        }
    }
    for (const auto &info : added)
    {
        if (cb.onPortAdded)
        {
            cb.onPortAdded(info);
        }
    }
}

void
SerialPortWatcher::Impl::run()
{
    while (true)
    {
        {
            std::unique_lock lock(mutex);
            if (cv.wait_for(
                    lock, config.pollInterval, [this] { return bStopping; }
                ))
            {
                return;
            }
        }
        poll();
    }
}

} // namespace vmxdeck::server_transport
