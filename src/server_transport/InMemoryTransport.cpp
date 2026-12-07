/**
 * @file InMemoryTransport.cpp
 * @brief Deterministic in-memory byte-pipe transport implementation.
 */

/* ========================================================================== */
/* Application Includes                                                       */
/* ========================================================================== */
#include <vso/server_transport/InMemoryTransport.h>

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <algorithm>
#include <vector>

namespace vso::server_transport
{

/* ========================================================================== */
/* Internal Types                                                             */
/* ========================================================================== */

struct InMemoryTransport::SharedLink
{
    std::mutex                       mutex;
    bool                             bStarted[2] = {false, false};
    bool                             bConnected  = false;
    std::weak_ptr<InMemoryTransport> pEndpoints[2];
};

/* ========================================================================== */
/* Public Function Implementations                                            */
/* ========================================================================== */

std::pair<std::shared_ptr<InMemoryTransport>,
          std::shared_ptr<InMemoryTransport>>
InMemoryTransport::createPair(std::string firstName, std::string secondName)
{
    const auto pLink  = std::make_shared<SharedLink>();
    auto       pFirst = std::shared_ptr<InMemoryTransport>(
        new InMemoryTransport(pLink, true, std::move(firstName)));
    auto pSecond = std::shared_ptr<InMemoryTransport>(
        new InMemoryTransport(pLink, false, std::move(secondName)));

    pLink->pEndpoints[0] = pFirst;
    pLink->pEndpoints[1] = pSecond;

    return {std::move(pFirst), std::move(pSecond)};
}

InMemoryTransport::~InMemoryTransport()
{
    try
    {
        stop();
    }
    catch (...) // NOLINT(bugprone-empty-catch)
    {
        // Destructor must never propagate callback exceptions.
    }
}

void InMemoryTransport::setCallbacks(TransportCallbacks callbacks)
{
    const std::scoped_lock lock(m_cbMutex);
    m_callbacks = std::move(callbacks);
}

bool InMemoryTransport::start()
{
    const size_t                       idx            = m_bIsFirst ? 0U : 1U;
    bool                               bShouldConnect = false;
    std::shared_ptr<InMemoryTransport> pPeer;

    {
        const std::scoped_lock lock(m_pLink->mutex);
        m_pLink->bStarted[idx] = true;
        if (m_pLink->bStarted[0] && m_pLink->bStarted[1] &&
            !m_pLink->bConnected)
        {
            m_pLink->bConnected = true;
            bShouldConnect      = true;
            pPeer               = m_pLink->pEndpoints[1U - idx].lock();
        }
    }

    if (bShouldConnect)
    {
        notifyConnected();
        if (pPeer)
        {
            pPeer->notifyConnected();
        }
    }

    return true;
}

void InMemoryTransport::stop()
{
    const size_t                       idx           = m_bIsFirst ? 0U : 1U;
    bool                               bWasConnected = false;
    std::shared_ptr<InMemoryTransport> pPeer;

    {
        const std::scoped_lock lock(m_pLink->mutex);
        m_pLink->bStarted[idx] = false;
        if (m_pLink->bConnected)
        {
            m_pLink->bConnected = false;
            bWasConnected       = true;
            pPeer               = m_pLink->pEndpoints[1U - idx].lock();
        }
    }

    if (bWasConnected && pPeer)
    {
        pPeer->notifyDisconnected("peer stopped");
    }
}

bool InMemoryTransport::send(std::span<const uint8_t> data)
{
    const size_t                       peerIdx = m_bIsFirst ? 1U : 0U;
    std::shared_ptr<InMemoryTransport> pPeer;

    {
        const std::scoped_lock lock(m_pLink->mutex);
        if (!m_pLink->bConnected)
        {
            return false;
        }
        pPeer = m_pLink->pEndpoints[peerIdx].lock();
    }

    if (!pPeer)
    {
        return false;
    }

    if (data.empty())
    {
        return true;
    }

    // Copy to decouple caller buffer lifetime from synchronous delivery.
    const std::vector<uint8_t> copy(data.begin(), data.end());
    pPeer->deliverBytes(copy);
    return true;
}

bool InMemoryTransport::isConnected() const
{
    const std::scoped_lock lock(m_pLink->mutex);
    return m_pLink->bConnected;
}

std::string InMemoryTransport::endpointDescription() const
{
    return m_name;
}

void InMemoryTransport::connect()
{
    std::shared_ptr<InMemoryTransport> pFirst;
    std::shared_ptr<InMemoryTransport> pSecond;
    bool                               bBecameConnected = false;

    {
        const std::scoped_lock lock(m_pLink->mutex);
        if (m_pLink->bStarted[0] && m_pLink->bStarted[1] &&
            !m_pLink->bConnected)
        {
            m_pLink->bConnected = true;
            bBecameConnected    = true;
            pFirst              = m_pLink->pEndpoints[0].lock();
            pSecond             = m_pLink->pEndpoints[1].lock();
        }
    }

    if (bBecameConnected)
    {
        if (pFirst)
        {
            pFirst->notifyConnected();
        }
        if (pSecond)
        {
            pSecond->notifyConnected();
        }
    }
}

void InMemoryTransport::disconnect(const std::string &reason)
{
    std::shared_ptr<InMemoryTransport> pFirst;
    std::shared_ptr<InMemoryTransport> pSecond;
    bool                               bWasConnected = false;

    {
        const std::scoped_lock lock(m_pLink->mutex);
        if (m_pLink->bConnected)
        {
            m_pLink->bConnected = false;
            bWasConnected       = true;
            pFirst              = m_pLink->pEndpoints[0].lock();
            pSecond             = m_pLink->pEndpoints[1].lock();
        }
    }

    if (bWasConnected)
    {
        if (pFirst)
        {
            pFirst->notifyDisconnected(reason);
        }
        if (pSecond)
        {
            pSecond->notifyDisconnected(reason);
        }
    }
}

void InMemoryTransport::setMaxReceiveChunkSize(size_t maxChunkBytes)
{
    const std::scoped_lock lock(m_cbMutex);
    m_maxChunkBytes = maxChunkBytes;
}

void InMemoryTransport::injectIncomingBytes(std::span<const uint8_t> data)
{
    if (!data.empty())
    {
        deliverBytes(data);
    }
}

/* ========================================================================== */
/* Private Function Implementations                                           */
/* ========================================================================== */

InMemoryTransport::InMemoryTransport(std::shared_ptr<SharedLink> pLink,
                                     bool bIsFirst, std::string name)
    : m_pLink(std::move(pLink)), m_bIsFirst(bIsFirst), m_name(std::move(name))
{
}

void InMemoryTransport::deliverBytes(std::span<const uint8_t> data)
{
    TransportCallbacks cb;
    size_t             maxChunk = 0U;

    {
        const std::scoped_lock lock(m_cbMutex);
        cb       = m_callbacks;
        maxChunk = m_maxChunkBytes;
    }

    if (!cb.onBytesReceived)
    {
        return;
    }

    if ((maxChunk == 0U) || (data.size() <= maxChunk))
    {
        cb.onBytesReceived(data);
        return;
    }

    size_t offset = 0U;
    while (offset < data.size())
    {
        const size_t chunkLen = std::min(maxChunk, data.size() - offset);
        cb.onBytesReceived(data.subspan(offset, chunkLen));
        offset += chunkLen;
    }
}

void InMemoryTransport::notifyConnected()
{
    const auto cb = copyCallbacks();
    if (cb.onConnected)
    {
        cb.onConnected();
    }
}

void InMemoryTransport::notifyDisconnected(const std::string &reason)
{
    const auto cb = copyCallbacks();
    if (cb.onDisconnected)
    {
        cb.onDisconnected(reason);
    }
}

TransportCallbacks InMemoryTransport::copyCallbacks() const
{
    const std::scoped_lock lock(m_cbMutex);
    return m_callbacks;
}

} // namespace vso::server_transport
