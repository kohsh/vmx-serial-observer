/**
 * @file ClientHostTypes.h
 * @ingroup vso_host_service
 * @brief Configuration and status types of `vso::host_service::ClientHost`.
 *
 * Plain value types (strings, vectors, enums), so the native apps can bind
 * them directly.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vso/server/ServerSession.h>
#include <vso/server_transport/SerialDiscovery.h>
#include <vso/web_service/WebListener.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace vso::host_service
{

/* ==== Configuration ======================================================= */

/** @brief The serial client source. */
struct SerialSourceConfig
{
    bool bEnabled = false; /**< Serve VSO devices over serial. */
    /** @brief A fixed port path; empty serves every port that identifies
     *         itself as a VSO device (USB strings in `usb_identity.h`). */
    std::string port;
    uint32_t    baudRate = 115200U; /**< Baud rate for every serial port. */
    /** @brief How often the port list is re-read for plugged devices. */
    std::chrono::milliseconds pollInterval = std::chrono::milliseconds(500);
    /** @brief Port lister; empty means the OS's. Tests replace it. */
    std::function<std::vector<vso::server_transport::SerialPortInfo>()>
        enumerator;
};

/** @brief The TCP client source. */
struct TcpSourceConfig
{
    bool        bEnabled = false;       /**< Serve clients over TCP. */
    std::string bindHost = "127.0.0.1"; /**< `0.0.0.0` serves the network. */
    uint16_t    port     = 0U;          /**< 0 picks an ephemeral port. */
    size_t      maxConnections = 8U;    /**< Live TCP clients allowed. */
};

/** @brief The web source: the mixer page over HTTP, clients over WebSocket. */
struct WebSourceConfig
{
    bool        bEnabled       = false;     /**< Serve the page and `/ws`. */
    std::string bindHost       = "0.0.0.0"; /**< The local network by default;
                                           `127.0.0.1` keeps it on this host. */
    uint16_t    port           = 0U;        /**< 0 picks an ephemeral port. */
    size_t      maxConnections = 8U; /**< Live WebSocket clients allowed. */
    /** @brief The page's files; unset serves only `/ws`. */
    vso::web_service::WebAssetLookup assets;
};

/** @brief Everything a `ClientHost` serves, and how. */
struct ClientHostConfig
{
    SerialSourceConfig serial; /**< Serial source (off by default). */
    TcpSourceConfig    tcp;    /**< TCP source (off by default). */
    WebSourceConfig    web;    /**< Web source (off by default). */
    /** @brief Peak period used when a client asks for 0. */
    std::chrono::milliseconds defaultPeakPeriod =
        std::chrono::milliseconds(125);
    /** @brief Client inactivity timeout (`0ms` disables it). */
    std::chrono::milliseconds heartbeatTimeout =
        std::chrono::milliseconds(3000);
    /** @brief Optional sink for the host's and every session's log lines.
     *         Called from several threads; must be thread-safe. */
    std::function<void(const std::string &)> logCallback;
};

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
    Serial, /**< A VSO device on a serial port. */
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
    vso::server::ServerSessionStats stats;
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

} // namespace vso::host_service
