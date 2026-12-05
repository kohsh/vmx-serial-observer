/**
 * @file InMemoryTransport.cpp
 * @brief Deterministic in-memory byte-pipe transport implementation.
 */
#include <vso/server_transport/InMemoryTransport.h>

#include <algorithm>
#include <vector>

namespace vso::server_transport
{

struct InMemoryTransport::SharedLink
{
    std::mutex mutex;
    bool       started[2] = {false, false};
    bool       connected  = false;

    std::weak_ptr<InMemoryTransport> endpoints[2];
};

std::pair<std::shared_ptr<InMemoryTransport>, std::shared_ptr<InMemoryTransport>>
InMemoryTransport::createPair(std::string firstName, std::string secondName)
{
    auto link = std::make_shared<SharedLink>();
    auto first  = std::shared_ptr<InMemoryTransport>(new InMemoryTransport(link, true, std::move(firstName)));
    auto second = std::shared_ptr<InMemoryTransport>(new InMemoryTransport(link, false, std::move(secondName)));

    link->endpoints[0] = first;
    link->endpoints[1] = second;

    return {std::move(first), std::move(second)};
}

InMemoryTransport::InMemoryTransport(
    std::shared_ptr<SharedLink> link,
    bool                        isFirst,
    std::string                 name)
    : m_link(std::move(link))
    , m_isFirst(isFirst)
    , m_name(std::move(name))
{
}

InMemoryTransport::~InMemoryTransport()
{
    stop();
}

void
InMemoryTransport::setCallbacks(TransportCallbacks callbacks)
{
    std::lock_guard<std::mutex> lock(m_cbMutex);
    m_callbacks = std::move(callbacks);
}

bool
InMemoryTransport::start()
{
    const size_t idx = m_isFirst ? 0u : 1u;
    bool shouldConnect = false;
    std::shared_ptr<InMemoryTransport> peer;

    {
        std::lock_guard<std::mutex> lock(m_link->mutex);
        m_link->started[idx] = true;
        if (m_link->started[0] && m_link->started[1] && !m_link->connected)
        {
            m_link->connected = true;
            shouldConnect     = true;
            peer              = m_link->endpoints[1u - idx].lock();
        }
    }

    if (shouldConnect)
    {
        notifyConnected();
        if (peer)
        {
            peer->notifyConnected();
        }
    }

    return true;
}

void
InMemoryTransport::stop()
{
    const size_t idx = m_isFirst ? 0u : 1u;
    bool wasConnected = false;
    std::shared_ptr<InMemoryTransport> peer;

    {
        std::lock_guard<std::mutex> lock(m_link->mutex);
        m_link->started[idx] = false;
        if (m_link->connected)
        {
            m_link->connected = false;
            wasConnected      = true;
            peer              = m_link->endpoints[1u - idx].lock();
        }
    }

    if (wasConnected && peer)
    {
        peer->notifyDisconnected("peer stopped");
    }
}

bool
InMemoryTransport::send(std::span<const uint8_t> data)
{
    const size_t peerIdx = m_isFirst ? 1u : 0u;
    std::shared_ptr<InMemoryTransport> peer;

    {
        std::lock_guard<std::mutex> lock(m_link->mutex);
        if (!m_link->connected)
        {
            return false;
        }
        peer = m_link->endpoints[peerIdx].lock();
    }

    if (!peer)
    {
        return false;
    }

    if (data.empty())
    {
        return true;
    }

    // Copy to decouple caller buffer lifetime from synchronous delivery.
    std::vector<uint8_t> copy(data.begin(), data.end());
    peer->deliverBytes(copy);
    return true;
}

bool
InMemoryTransport::isConnected() const
{
    std::lock_guard<std::mutex> lock(m_link->mutex);
    return m_link->connected;
}

std::string
InMemoryTransport::endpointDescription() const
{
    return m_name;
}

void
InMemoryTransport::connect()
{
    std::shared_ptr<InMemoryTransport> first;
    std::shared_ptr<InMemoryTransport> second;
    bool becameConnected = false;

    {
        std::lock_guard<std::mutex> lock(m_link->mutex);
        if (m_link->started[0] && m_link->started[1] && !m_link->connected)
        {
            m_link->connected = true;
            becameConnected   = true;
            first             = m_link->endpoints[0].lock();
            second            = m_link->endpoints[1].lock();
        }
    }

    if (becameConnected)
    {
        if (first)
        {
            first->notifyConnected();
        }
        if (second)
        {
            second->notifyConnected();
        }
    }
}

void
InMemoryTransport::disconnect(const std::string &reason)
{
    std::shared_ptr<InMemoryTransport> first;
    std::shared_ptr<InMemoryTransport> second;
    bool wasConnected = false;

    {
        std::lock_guard<std::mutex> lock(m_link->mutex);
        if (m_link->connected)
        {
            m_link->connected = false;
            wasConnected      = true;
            first             = m_link->endpoints[0].lock();
            second            = m_link->endpoints[1].lock();
        }
    }

    if (wasConnected)
    {
        if (first)
        {
            first->notifyDisconnected(reason);
        }
        if (second)
        {
            second->notifyDisconnected(reason);
        }
    }
}

void
InMemoryTransport::setMaxReceiveChunkSize(size_t maxChunkBytes)
{
    std::lock_guard<std::mutex> lock(m_cbMutex);
    m_maxChunkBytes = maxChunkBytes;
}

void
InMemoryTransport::injectIncomingBytes(std::span<const uint8_t> data)
{
    if (!data.empty())
    {
        deliverBytes(data);
    }
}

void
InMemoryTransport::deliverBytes(std::span<const uint8_t> data)
{
    TransportCallbacks cb;
    size_t maxChunk = 0;

    {
        std::lock_guard<std::mutex> lock(m_cbMutex);
        cb       = m_callbacks;
        maxChunk = m_maxChunkBytes;
    }

    if (!cb.onBytesReceived)
    {
        return;
    }

    if ((maxChunk == 0u) || (data.size() <= maxChunk))
    {
        cb.onBytesReceived(data);
        return;
    }

    size_t offset = 0;
    while (offset < data.size())
    {
        const size_t chunkLen = std::min(maxChunk, data.size() - offset);
        cb.onBytesReceived(data.subspan(offset, chunkLen));
        offset += chunkLen;
    }
}

void
InMemoryTransport::notifyConnected()
{
    auto cb = copyCallbacks();
    if (cb.onConnected)
    {
        cb.onConnected();
    }
}

void
InMemoryTransport::notifyDisconnected(const std::string &reason)
{
    auto cb = copyCallbacks();
    if (cb.onDisconnected)
    {
        cb.onDisconnected(reason);
    }
}

TransportCallbacks
InMemoryTransport::copyCallbacks() const
{
    std::lock_guard<std::mutex> lock(m_cbMutex);
    return m_callbacks;
}

} // namespace vso::server_transport
