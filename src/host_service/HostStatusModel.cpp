/**
 * @file HostStatusModel.cpp
 * @ingroup vmxdeck_host_service
 * @brief A `ClientHost`'s sources and clients, with the queue of changes.
 */

/* ==== Application Includes ================================================ */
#include "HostStatusModel.h"

/* ==== Standard Library Includes =========================================== */
#include <utility>

namespace vmxdeck::host_service
{

/* ==== Forward Declarations ================================================ */

namespace
{
bool sameSerial(const SerialSourceStatus &a, const SerialSourceStatus &b);
bool sameTcp(const TcpSourceStatus &a, const TcpSourceStatus &b);
} // namespace

/* ==== Public Function Implementations ===================================== */

HostStatusModel::HostStatusModel
(
    size_t maxQueuedEvents
)
: m_maxQueuedEvents(maxQueuedEvents)
{
}

void
HostStatusModel::setSerial
(
    const SerialSourceStatus &status
)
{
    bool bWake = false;
    {
        const std::scoped_lock lock(m_mutex);
        if (sameSerial(m_serial, status))
        {
            return;
        }
        m_serial = status;
        bWake    = pushLocked(
            {
                .kind   = ClientHostEventKind::SerialSourceChanged,
                .serial = status,
                .tcp    = {},
                .web    = {},
                .client = {},
            }
        );
    }
    if (bWake)
    {
        wake();
    }
}

void
HostStatusModel::setTcp
(
    const TcpSourceStatus &status
)
{
    bool bWake = false;
    {
        const std::scoped_lock lock(m_mutex);
        if (sameTcp(m_tcp, status))
        {
            return;
        }
        m_tcp = status;
        bWake = pushLocked(
            {
                .kind   = ClientHostEventKind::TcpSourceChanged,
                .serial = {},
                .tcp    = status,
                .web    = {},
                .client = {},
            }
        );
    }
    if (bWake)
    {
        wake();
    }
}

void
HostStatusModel::setWeb
(
    const WebSourceStatus &status
)
{
    bool bWake = false;
    {
        const std::scoped_lock lock(m_mutex);
        if (sameTcp(m_web, status))
        {
            return;
        }
        m_web = status;
        bWake = pushLocked(
            {
                .kind   = ClientHostEventKind::WebSourceChanged,
                .serial = {},
                .tcp    = {},
                .web    = status,
                .client = {},
            }
        );
    }
    if (bWake)
    {
        wake();
    }
}

SerialSourceStatus
HostStatusModel::serial() const
{
    const std::scoped_lock lock(m_mutex);
    return m_serial;
}

void
HostStatusModel::addClient
(
    const ClientStatus &client
)
{
    bool bWake = false;
    {
        const std::scoped_lock lock(m_mutex);
        m_clients[client.id] = client;
        bWake                = pushLocked(
            {
                .kind   = ClientHostEventKind::ClientAdded,
                .serial = {},
                .tcp    = {},
                .web    = {},
                .client = client,
            }
        );
    }
    if (bWake)
    {
        wake();
    }
}

bool
HostStatusModel::updateClient
(
    uint64_t                                   id,
    const std::function<void(ClientStatus &)> &edit
)
{
    bool bWake = false;
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_clients.find(id);
        if (it == m_clients.end())
        {
            return false;
        }
        edit(it->second);
        bWake = pushLocked(
            {
                .kind   = ClientHostEventKind::ClientUpdated,
                .serial = {},
                .tcp    = {},
                .web    = {},
                .client = it->second,
            }
        );
    }
    if (bWake)
    {
        wake();
    }
    return true;
}

void
HostStatusModel::removeClient
(
    uint64_t id
)
{
    bool bWake = false;
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_clients.find(id);
        if (it == m_clients.end())
        {
            return;
        }
        ClientStatus removed = std::move(it->second);
        m_clients.erase(it);
        bWake = pushLocked(
            {
                .kind   = ClientHostEventKind::ClientRemoved,
                .serial = {},
                .tcp    = {},
                .web    = {},
                .client = std::move(removed),
            }
        );
    }
    if (bWake)
    {
        wake();
    }
}

std::optional<ClientStatus>
HostStatusModel::client
(
    uint64_t id
) const
{
    const std::scoped_lock lock(m_mutex);
    const auto             it = m_clients.find(id);
    if (it == m_clients.end())
    {
        return std::nullopt;
    }
    return it->second;
}

std::vector<ClientStatus>
HostStatusModel::clients() const
{
    const std::scoped_lock    lock(m_mutex);
    std::vector<ClientStatus> out;
    out.reserve(m_clients.size());
    for (const auto &[id, client] : m_clients)
    {
        out.push_back(client);
    }
    return out;
}

ClientHostSnapshot
HostStatusModel::snapshot() const
{
    ClientHostSnapshot snap;
    snap.clients = clients();
    const std::scoped_lock lock(m_mutex);
    snap.serial = m_serial;
    snap.tcp    = m_tcp;
    snap.web    = m_web;
    return snap;
}

std::vector<ClientHostEvent>
HostStatusModel::takeEvents()
{
    const std::scoped_lock       lock(m_mutex);
    std::vector<ClientHostEvent> out(m_events.begin(), m_events.end());
    m_events.clear();
    m_bOverflowed = false;
    m_bWakeFired  = false;
    return out;
}

void
HostStatusModel::setWakeCallback
(
    std::function<void()> callback
)
{
    const std::scoped_lock lock(m_wakeMutex);
    m_wake = std::move(callback);
}

/* ==== Private Function Implementations ==================================== */

bool
HostStatusModel::pushLocked
(
    ClientHostEvent event
)
{
    if (!m_bOverflowed)
    {
        if (m_events.size() >= m_maxQueuedEvents)
        {
            m_events.clear();
            m_events.push_back(
                {
                    .kind   = ClientHostEventKind::Resync,
                    .serial = {},
                    .tcp    = {},
                    .web    = {},
                    .client = {},
                }
            );
            m_bOverflowed = true;
        }
        else
        {
            m_events.push_back(std::move(event));
        }
    }
    const bool bWake = !m_bWakeFired;
    m_bWakeFired     = true;
    return bWake;
}

void
HostStatusModel::wake()
{
    const std::scoped_lock lock(m_wakeMutex);
    if (m_wake)
    {
        m_wake();
    }
}

/* ==== Static Function Implementations ===================================== */

namespace
{

bool
sameSerial
(
    const SerialSourceStatus &a,
    const SerialSourceStatus &b
)
{
    return (a.state == b.state) && (a.endpoint == b.endpoint);
}

bool
sameTcp
(
    const TcpSourceStatus &a,
    const TcpSourceStatus &b
)
{
    return (a.state == b.state) && (a.endpoint == b.endpoint) &&
           (a.error == b.error);
}

} // namespace

} // namespace vmxdeck::host_service
