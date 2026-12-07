/**
 * @file InMemoryTransport.h
 * @ingroup vso_server_transport
 * @brief Deterministic in-memory bidirectional byte pipe for unit tests.
 */
#pragma once

/* ========================================================================== */
/* Library Includes                                                           */
/* ========================================================================== */
#include <vso/server_transport/ITransport.h>

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <cstddef>
#include <memory>
#include <mutex>
#include <string>
#include <utility>

namespace vso::server_transport
{

/**
 * @brief Deterministic in-memory bidirectional byte pipe for unit testing.
 *
 * Supports simulated link connect/disconnect, configurable RX chunk
 * fragmentation (e.g. 1-byte chunks), and raw byte injection for fault testing.
 */
class InMemoryTransport final : public ITransport
{
  public:
    /**
     * @brief Creates a linked pair of in-memory endpoints (first <-> second).
     */
    static std::pair<std::shared_ptr<InMemoryTransport>,
                     std::shared_ptr<InMemoryTransport>>
    createPair(std::string firstName  = "mem://server",
               std::string secondName = "mem://client");

    ~InMemoryTransport() override;

    void        setCallbacks(TransportCallbacks callbacks) override;
    bool        start() override;
    void        stop() override;
    bool        send(std::span<const uint8_t> data) override;
    bool        isConnected() const override;
    std::string endpointDescription() const override;

    /**
     * @brief Simulates establishing the link between both endpoints.
     */
    void connect();

    /**
     * @brief Simulates dropping the link on both endpoints with @p reason.
     */
    void disconnect(const std::string &reason = "simulated disconnect");

    /**
     * @brief Limits each `onBytesReceived` delivery to @p maxChunkBytes.
     */
    void setMaxReceiveChunkSize(size_t maxChunkBytes);

    /**
     * @brief Delivers arbitrary raw bytes into `onBytesReceived`.
     */
    void injectIncomingBytes(std::span<const uint8_t> data);

  private:
    struct SharedLink;
    InMemoryTransport(std::shared_ptr<SharedLink> pLink, bool bIsFirst,
                      std::string name);

    void               deliverBytes(std::span<const uint8_t> data);
    void               notifyConnected();
    void               notifyDisconnected(const std::string &reason);
    TransportCallbacks copyCallbacks() const;

    std::shared_ptr<SharedLink> m_pLink;
    bool                        m_bIsFirst = false;
    std::string                 m_name;

    mutable std::mutex m_cbMutex;
    TransportCallbacks m_callbacks;
    size_t             m_maxChunkBytes = 0U;
};

} // namespace vso::server_transport
