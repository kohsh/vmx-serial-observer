/**
 * @file EndpointRecorder.h
 * @brief Transport callback recorder for host unit tests: counts connects and
 *        disconnects and collects received bytes, with waits on each.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmxdeck/server_transport/ITransport.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <span>
#include <string>
#include <vector>

namespace vmxdeck::testing
{

/* ==== Types =============================================================== */

/** @brief Records one transport endpoint's callbacks for assertions. */
struct EndpointRecorder
{
    std::mutex              mutex;
    std::condition_variable cv;
    int                     connectCount    = 0;
    int                     disconnectCount = 0;
    std::string             lastDisconnectReason;
    std::vector<uint8_t>    received;
    size_t                  receiveChunks = 0U;

    vmxdeck::server_transport::TransportCallbacks makeCallbacks()
    {
        return vmxdeck::server_transport::TransportCallbacks{
            .onConnected =
                [this]
            {
                {
                    const std::scoped_lock lock(mutex);
                    connectCount++;
                }
                cv.notify_all();
            },
            .onDisconnected =
                [this](const std::string &reason)
            {
                {
                    const std::scoped_lock lock(mutex);
                    disconnectCount++;
                    lastDisconnectReason = reason;
                }
                cv.notify_all();
            },
            .onBytesReceived =
                [this](std::span<const uint8_t> data)
            {
                {
                    const std::scoped_lock lock(mutex);
                    received.insert(received.end(), data.begin(), data.end());
                    receiveChunks++;
                }
                cv.notify_all();
            },
        };
    }

    bool waitConnects(
        int                       target,
        std::chrono::milliseconds timeout = std::chrono::milliseconds(3000)
    )
    {
        std::unique_lock<std::mutex> lock(mutex);
        return cv.wait_for(
            lock, timeout, [this, target] { return connectCount >= target; }
        );
    }

    bool waitDisconnects(
        int                       target,
        std::chrono::milliseconds timeout = std::chrono::milliseconds(3000)
    )
    {
        std::unique_lock<std::mutex> lock(mutex);
        return cv.wait_for(
            lock, timeout, [this, target] { return disconnectCount >= target; }
        );
    }

    bool waitBytes(
        size_t                    targetSize,
        std::chrono::milliseconds timeout = std::chrono::milliseconds(3000)
    )
    {
        std::unique_lock<std::mutex> lock(mutex);
        return cv.wait_for(
            lock, timeout,
            [this, targetSize] { return received.size() >= targetSize; }
        );
    }

    std::vector<uint8_t> copyReceived()
    {
        const std::scoped_lock lock(mutex);
        return received;
    }

    void clearReceived()
    {
        const std::scoped_lock lock(mutex);
        received.clear();
        receiveChunks = 0U;
    }
};

} // namespace vmxdeck::testing
