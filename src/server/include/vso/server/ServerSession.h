#pragma once

#include <vso/protocol/frame.h>
#include <vso/protocol/vmx_serial_if.h>
#include <vso/server/VmxBridge.h>
#include <vso/transport/ITransport.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace vso::server
{

enum class SessionState
{
    Disconnected,
    Connected,
};

struct ServerSessionConfig
{
    std::chrono::milliseconds                 defaultPeakPeriod = std::chrono::milliseconds(125);
    std::chrono::milliseconds                 heartbeatTimeout  = std::chrono::milliseconds(3000);
    std::chrono::milliseconds                 housekeepingTick  = std::chrono::milliseconds(20);
    std::function<void(const std::string &)>  logCallback;
};

struct ServerSessionStats
{
    uint32_t framesRx        = 0u;
    uint32_t framesTx        = 0u;
    uint32_t crcErrors       = 0u;
    uint32_t cobsErrors      = 0u;
    uint32_t snapshotsSent   = 0u;
    uint32_t commandsHandled = 0u;
};

/**
 * @brief Protocol session state machine connecting an ITransport to VmxBridge.
 *
 * Manages CLIENT_HELLO/SERVER_HELLO handshake, atomic snapshot resyncs,
 * heartbeat liveness timeouts, periodic PEAK_BATCH flushing, and client command
 * dispatch with ACK/NACK replies. Survives client disconnects and restarts
 * continuously while keeping the underlying VmxBridge warm.
 */
class ServerSession
{
public:
    ServerSession(
        std::shared_ptr<vso::transport::ITransport> transport,
        std::shared_ptr<VmxBridge>                  bridge,
        ServerSessionConfig                         config = {});
    ~ServerSession();

    ServerSession(const ServerSession &)            = delete;
    ServerSession &operator=(const ServerSession &) = delete;

    bool start();
    void stop();

    SessionState       state() const;
    bool               isSessionConnected() const;
    uint32_t           sessionEpoch() const;
    ServerSessionStats stats() const;

private:
    void onTransportConnected();
    void onTransportDisconnected(const std::string &reason);
    void onTransportBytes(std::span<const uint8_t> data);
    void onFrameDecoded(const uint8_t *packet, size_t packetLen);
    void onBridgeEvent(const vso_message_t &msg);

    void handleClientHello(const vso_message_t &msg);
    void sendSnapshot(uint32_t snapshotId);
    void sendAckOrNack(uint8_t refSeq, uint8_t refMsgType, vso_status_t status);
    bool sendMessage(vso_message_t msg);

    void transitionToDisconnected(const std::string &reason);
    void housekeepingLoop();
    void log(const std::string &line) const;

    std::shared_ptr<vso::transport::ITransport> m_transport;
    std::shared_ptr<VmxBridge>                  m_bridge;
    ServerSessionConfig                         m_config;

    std::atomic<bool>         m_running{false};
    std::atomic<bool>         m_stopping{false};
    std::atomic<SessionState> m_state{SessionState::Disconnected};
    std::atomic<uint32_t>     m_sessionEpoch{0u};

    mutable std::mutex                    m_stateMutex;
    std::condition_variable               m_housekeepingCv;
    std::chrono::steady_clock::time_point m_lastClientActivity{};
    std::chrono::steady_clock::time_point m_lastPeakFlush{};
    std::chrono::milliseconds             m_activePeakPeriod{125};
    uint32_t                              m_nextSnapshotId = 0u;
    uint32_t                              m_snapshotsSent  = 0u;
    uint32_t                              m_commandsHandled = 0u;

    mutable std::mutex  m_rxMutex;
    vso_frame_decoder_t m_decoder{};

    mutable std::mutex m_txMutex;
    uint8_t            m_txSeq    = 0u;
    uint32_t           m_framesTx = 0u;

    std::thread m_housekeepingThread;
};

} // namespace vso::server
