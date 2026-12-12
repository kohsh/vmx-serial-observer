/**
 * @file HostStatusModel.h
 * @ingroup vmxdeck_host_service
 * @brief A `ClientHost`'s sources and clients, with the queue of changes.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmxdeck/host_service/ClientHostStatus.h>

/* ==== Standard Library Includes =========================================== */
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <vector>

namespace vmxdeck::host_service
{

/**
 * @brief Holds the status records and queues one event per change.
 *
 * Written by the host's worker thread, read from any thread. The wake
 * callback fires (with no model lock held) on the first change after each
 * `takeEvents()`. Past @p maxQueuedEvents undrained events, the queue
 * collapses into one `ClientHostEventKind::Resync`.
 */
class HostStatusModel
{
  public:
    explicit HostStatusModel(size_t maxQueuedEvents);

    /** @brief Sets the serial source's status (queued only if changed). */
    void setSerial(const SerialSourceStatus &status);
    /** @brief Sets the TCP source's status (queued only if changed). */
    void setTcp(const TcpSourceStatus &status);
    /** @brief Sets the web source's status (queued only if changed). */
    void setWeb(const WebSourceStatus &status);
    /** @brief The serial source's status. */
    [[nodiscard]] SerialSourceStatus serial() const;

    /** @brief Adds a client. */
    void addClient(const ClientStatus &client);
    /**
     * @brief Applies @p edit to client @p id and queues the result.
     * @return False if there is no such client.
     */
    bool
    updateClient(uint64_t id, const std::function<void(ClientStatus &)> &edit);
    /** @brief Removes client @p id (queued only if it existed). */
    void removeClient(uint64_t id);
    /** @brief Client @p id, if present. */
    [[nodiscard]] std::optional<ClientStatus> client(uint64_t id) const;
    /** @brief Every client, oldest first. */
    [[nodiscard]] std::vector<ClientStatus> clients() const;

    /** @brief The sources and clients (without session counters). */
    [[nodiscard]] ClientHostSnapshot snapshot() const;
    /** @brief The queued changes, oldest first; re-arms the wake. */
    std::vector<ClientHostEvent> takeEvents();
    /** @brief Sets the wake callback; waits for a call in flight. */
    void setWakeCallback(std::function<void()> callback);

  private:
    /** @brief Queues @p event; returns true if the wake should fire. */
    bool pushLocked(ClientHostEvent event);
    void wake();

    const size_t m_maxQueuedEvents;

    mutable std::mutex               m_mutex;
    SerialSourceStatus               m_serial;
    TcpSourceStatus                  m_tcp;
    WebSourceStatus                  m_web;
    std::map<uint64_t, ClientStatus> m_clients;
    std::deque<ClientHostEvent>      m_events;
    bool                             m_bOverflowed = false;
    bool                             m_bWakeFired  = false;

    std::mutex            m_wakeMutex; /**< Held while the wake runs. */
    std::function<void()> m_wake;
};

} // namespace vmxdeck::host_service
