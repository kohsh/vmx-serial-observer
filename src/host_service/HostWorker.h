/**
 * @file HostWorker.h
 * @ingroup vmxdeck_host_service
 * @brief The single thread that creates and destroys a `ClientHost`'s
 *        sources and clients.
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

namespace vmxdeck::host_service
{

/**
 * @brief A task queue with one thread.
 *
 * Transport, listener and watcher callbacks `post()` their work here instead
 * of acting on their own threads, where stopping a session would join the
 * very thread it runs on.
 */
class HostWorker
{
  public:
    HostWorker();
    ~HostWorker();

    HostWorker(const HostWorker &)            = delete;
    HostWorker &operator=(const HostWorker &) = delete;
    HostWorker(HostWorker &&)                 = delete;
    HostWorker &operator=(HostWorker &&)      = delete;

    /** @brief Queues @p task; dropped after `shutdown()`. */
    void post(std::function<void()> task);

    /**
     * @brief Runs @p task on the worker and waits for it (inline when called
     *        on the worker, or after `shutdown()`).
     */
    void run(const std::function<void()> &task);

    /** @brief Finishes the queued tasks, then ends the thread. Idempotent. */
    void shutdown();

  private:
    void loop();

    std::mutex                        m_mutex;
    std::condition_variable           m_cv;
    std::deque<std::function<void()>> m_tasks;
    bool                              m_bShutdown = false;
    std::thread                       m_thread;
};

} // namespace vmxdeck::host_service
