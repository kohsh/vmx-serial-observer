/**
 * @file ClientHostStatus.h
 * @ingroup vmxdeck_host_service
 * @brief Status types of `vmxdeck::host_service::ClientHost`: its sources, its
 *        clients, and the events that report changes to them.
 *
 * Plain value types (strings, vectors, enums, integers) with light includes,
 * so the native apps can bind them directly; C++/CLI code in particular
 * cannot include the threading headers the host itself uses.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmxdeck/server/ServerSessionStats.h>

/* ==== Standard Library Includes =========================================== */
#include <cstdint>
#include <string>
#include <vector>

namespace vmxdeck::host_service
{

/* ==== Status ============================================================== */

/** @brief State of the serial source. */
enum class SerialSourceState : uint8_t
{
    Off,              /**< Disabled, or the host is stopped. */
    WaitingForDevice, /**< On, but no serial link is up. */
    Serving,          /**< At least one serial link is up. */
};

/** @brief State of the TCP source. */
enum class TcpSourceState : uint8_t
{
    Off,       /**< Disabled, or the host is stopped. */
    Listening, /**< Accepting clients on `TcpSourceStatus::endpoint`. */
    Error,     /**< Could not listen; see `TcpSourceStatus::error`. */
};

/** @brief Status of the serial source. */
struct SerialSourceStatus
{
    SerialSourceState state = SerialSourceState::Off; /**< State. */
    /** @brief `serial://auto@<baud>` or `serial://<port>@<baud>`. */
    std::string endpoint;
};

/** @brief Status of the TCP source. */
struct TcpSourceStatus
{
    TcpSourceState state = TcpSourceState::Off; /**< State. */
    std::string    endpoint; /**< `tcp://<host>:<port>` once listening. */
    std::string    error;    /**< Why listening failed (`Error`). */
};

/** @brief State of the web source (the same states as TCP's). */
using WebSourceState = TcpSourceState;

/** @brief Status of the web source: `endpoint` is `http://<host>:<port>`. */
using WebSourceStatus = TcpSourceStatus;

/** @brief How a client reaches the host. */
enum class ClientKind : uint8_t
{
    Serial, /**< A VMX Deck device on a serial port. */
    Tcp,    /**< A TCP client. */
    Web,    /**< A browser, over WebSocket. */
};

/** @brief Where one client is in its connection. */
enum class ClientState : uint8_t
{
    WaitingForLink, /**< Serial port not open yet (or reopening). */
    LinkUp,         /**< Port open or client accepted; no handshake yet. */
    Connected,      /**< Handshake done; the client is live. */
};

/** @brief Status of one client. */
struct ClientStatus
{
    uint64_t    id    = 0U;                 /**< Unique for the host's life. */
    ClientKind  kind  = ClientKind::Serial; /**< Serial or TCP. */
    ClientState state = ClientState::WaitingForLink; /**< Connection state. */
    std::string endpoint; /**< `serial://<port>@<baud>`, or the peer's
                               `tcp://<address>:<port>` or
                               `ws://<address>:<port>`. */
    /** @brief The USB device, for an auto-detected serial port. */
    std::string deviceDescription;
    uint32_t    epoch = 0U; /**< Session epoch of the last handshake. */
    std::string lastReason; /**< Why the last session or link ended. */
    /** @brief Frame and command counters (filled in by `snapshot()`). */
    vmxdeck::server::ServerSessionStats stats;
};

/** @brief Everything a `ClientHost` is doing right now. */
struct ClientHostSnapshot
{
    SerialSourceStatus        serial;  /**< Serial source. */
    TcpSourceStatus           tcp;     /**< TCP source. */
    WebSourceStatus           web;     /**< Web source. */
    std::vector<ClientStatus> clients; /**< Clients, oldest first. */
};

/** @brief What changed in a `ClientHostEvent`. */
enum class ClientHostEventKind : uint8_t
{
    SerialSourceChanged, /**< `ClientHostEvent::serial` is the new status. */
    TcpSourceChanged,    /**< `ClientHostEvent::tcp` is the new status. */
    WebSourceChanged,    /**< `ClientHostEvent::web` is the new status. */
    ClientAdded,         /**< `ClientHostEvent::client` appeared. */
    ClientUpdated,       /**< `ClientHostEvent::client` changed. */
    ClientRemoved,       /**< `ClientHostEvent::client` is gone. */
    /** @brief Events were dropped because nobody took them; re-read
     *         `ClientHost::snapshot()`. */
    Resync,
};

/** @brief One change, carrying the complete new record. */
struct ClientHostEvent
{
    ClientHostEventKind kind = ClientHostEventKind::Resync; /**< Kind. */
    SerialSourceStatus  serial; /**< For `SerialSourceChanged`. */
    TcpSourceStatus     tcp;    /**< For `TcpSourceChanged`. */
    WebSourceStatus     web;    /**< For `WebSourceChanged`. */
    ClientStatus        client; /**< For the client events. */
};

} // namespace vmxdeck::host_service
