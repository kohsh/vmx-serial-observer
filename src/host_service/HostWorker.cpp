/**
 * @file HostWorker.cpp
 * @ingroup vmxdeck_host_service
 * @brief The single thread that creates and destroys a `ClientHost`'s
 *        sources and clients.
 */

/* ==== Application Includes ================================================ */
#include "HostWorker.h"

/* ==== Standard Library Includes =========================================== */
#include <future>
#include <utility>

namespace vmxdeck::host_service
{

/* ==== Public Function Implementations ===================================== */

HostWorker::HostWorker() : m_thread([this] { loop(); })
{
}

HostWorker::~HostWorker()
{
    try
    {
        shutdown();
    }
    catch (...) // NOLINT(bugprone-empty-catch)
    {
        // Destructor must never propagate exceptions.
    }
}

void
HostWorker::post
(
    std::function<void()> task
)
{
    {
        const std::scoped_lock lock(m_mutex);
        if (m_bShutdown)
        {
            return;
        }
        m_tasks.push_back(std::move(task));
    }
    m_cv.notify_one();
}

void
HostWorker::run
(
    const std::function<void()> &task
)
{
    std::promise<void> done;
    auto               finished = done.get_future();
    bool               bQueued  = false;
    {
        // Checked and queued under one lock, so shutdown() cannot drop it.
        const std::scoped_lock lock(m_mutex);
        if (!m_bShutdown && (std::this_thread::get_id() != m_thread.get_id()))
        {
            m_tasks.emplace_back(
                [&task, &done]
                {
                    try
                    {
                        task();
                        done.set_value();
                    }
                    catch (...)
                    {
                        done.set_exception(std::current_exception());
                    }
                }
            );
            bQueued = true;
        }
    }
    if (!bQueued)
    {
        task();
        return;
    }
    m_cv.notify_one();
    finished.get();
}

void
HostWorker::shutdown()
{
    {
        const std::scoped_lock lock(m_mutex);
        if (m_bShutdown)
        {
            return;
        }
        m_bShutdown = true;
    }
    m_cv.notify_one();
    if (m_thread.joinable() &&
        (std::this_thread::get_id() != m_thread.get_id()))
    {
        m_thread.join();
    }
}

/* ==== Private Function Implementations ==================================== */

void
HostWorker::loop()
{
    while (true)
    {
        std::function<void()> task;
        {
            std::unique_lock lock(m_mutex);
            m_cv.wait(lock, [this] { return m_bShutdown || !m_tasks.empty(); });
            if (m_tasks.empty())
            {
                return; // shut down and drained
            }
            task = std::move(m_tasks.front());
            m_tasks.pop_front();
        }
        try
        {
            task();
        }
        catch (...) // NOLINT(bugprone-empty-catch)
        {
            // A failing task must not end the thread the host relies on.
        }
    }
}

} // namespace vmxdeck::host_service
