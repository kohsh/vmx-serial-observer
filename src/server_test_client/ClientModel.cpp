/**
 * @file ClientModel.cpp
 * @brief Implementation of `vmxdeck::server_test_client::ClientModel` protocol
 *        state machine and audio mirror.
 */

/* ==== Application Includes ================================================ */
#include <vmxdeck/server_test_client/ClientModel.h>

#include "LocalTime.h"

/* ==== Library Includes ==================================================== */
#include <vmxdeck/wire_protocol/codec.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <utility>
#include <vector>

namespace vmxdeck::server_test_client
{

/* ==== Forward Declarations ================================================ */

namespace
{

std::string formatTimestamp();
std::string formatPercent(vmxDeckUq115_t value);

} // namespace

/* ==== Public Function Implementations ===================================== */

const char *
clientStateToString
(
    ClientState state
)
{
    switch (state)
    {
        case ClientState::Disconnected: return "DISCONNECTED";
        case ClientState::Handshaking: return "HANDSHAKING";
        case ClientState::Syncing: return "SYNCING";
        case ClientState::Connected: return "CONNECTED";
        default: return "UNKNOWN";
    }
}

const char *
deviceStateToString
(
    uint8_t state
)
{
    switch (static_cast<vmxDeckDeviceState_t>(state))
    {
        case VMXDECK_DEVICE_STATE_ACTIVE: return "Active";
        case VMXDECK_DEVICE_STATE_DISABLED: return "Disabled";
        case VMXDECK_DEVICE_STATE_NOT_PRESENT: return "NotPresent";
        case VMXDECK_DEVICE_STATE_UNPLUGGED: return "Unplugged";
        case VMXDECK_DEVICE_STATE_UNKNOWN:
        default: return "Unknown";
    }
}

const char *
sessionStateToString
(
    uint8_t state
)
{
    switch (static_cast<vmxDeckSessionState_t>(state))
    {
        case VMXDECK_SESSION_STATE_ACTIVE: return "Active";
        case VMXDECK_SESSION_STATE_INACTIVE: return "Inactive";
        case VMXDECK_SESSION_STATE_EXPIRED: return "Expired";
        case VMXDECK_SESSION_STATE_UNKNOWN:
        default: return "Unknown";
    }
}

const char *
controlCapabilityToString
(
    uint8_t capability
)
{
    switch (static_cast<vmxDeckControlCapability_t>(capability))
    {
        case VMXDECK_CONTROL_FULL: return "Full";
        case VMXDECK_CONTROL_PENDING_AUTH: return "PendingAuth";
        case VMXDECK_CONTROL_UNSUPPORTED:
        default: return "Unsupported";
    }
}

const char *
statusToString
(
    uint8_t status
)
{
    switch (static_cast<vmxDeckStatus_t>(status))
    {
        case VMXDECK_STATUS_OK: return "OK";
        case VMXDECK_STATUS_ERR_UNKNOWN_MSG: return "ERR_UNKNOWN_MSG";
        case VMXDECK_STATUS_ERR_BAD_PAYLOAD: return "ERR_BAD_PAYLOAD";
        case VMXDECK_STATUS_ERR_NOT_FOUND: return "ERR_NOT_FOUND";
        case VMXDECK_STATUS_ERR_UNSUPPORTED: return "ERR_UNSUPPORTED";
        case VMXDECK_STATUS_ERR_BACKEND_FAILED: return "ERR_BACKEND_FAILED";
        case VMXDECK_STATUS_ERR_INVALID_STATE: return "ERR_INVALID_STATE";
        case VMXDECK_STATUS_ERR_VERSION_MISMATCH: return "ERR_VERSION_MISMATCH";
        default: return "ERR_UNKNOWN";
    }
}

const char *
msgTypeToString
(
    uint8_t msgType
)
{
    switch (static_cast<vmxDeckMsgType_t>(msgType))
    {
        case VMXDECK_MSG_CLIENT_HELLO: return "CLIENT_HELLO";
        case VMXDECK_MSG_SERVER_HELLO: return "SERVER_HELLO";
        case VMXDECK_MSG_PING: return "PING";
        case VMXDECK_MSG_PONG: return "PONG";
        case VMXDECK_MSG_REQUEST_SNAPSHOT: return "REQUEST_SNAPSHOT";
        case VMXDECK_MSG_SNAPSHOT_BEGIN: return "SNAPSHOT_BEGIN";
        case VMXDECK_MSG_SNAPSHOT_END: return "SNAPSHOT_END";
        case VMXDECK_MSG_ACK: return "ACK";
        case VMXDECK_MSG_NACK: return "NACK";
        case VMXDECK_MSG_SERVER_GOODBYE: return "SERVER_GOODBYE";
        case VMXDECK_MSG_DEVICE_ADDED: return "DEVICE_ADDED";
        case VMXDECK_MSG_DEVICE_REMOVED: return "DEVICE_REMOVED";
        case VMXDECK_MSG_DEVICE_UPDATED: return "DEVICE_UPDATED";
        case VMXDECK_MSG_SESSION_ADDED: return "SESSION_ADDED";
        case VMXDECK_MSG_SESSION_REMOVED: return "SESSION_REMOVED";
        case VMXDECK_MSG_SESSION_UPDATED: return "SESSION_UPDATED";
        case VMXDECK_MSG_PEAK_BATCH: return "PEAK_BATCH";
        case VMXDECK_MSG_SET_DEVICE_VOLUME: return "SET_DEVICE_VOLUME";
        case VMXDECK_MSG_SET_DEVICE_MUTE: return "SET_DEVICE_MUTE";
        case VMXDECK_MSG_SET_SESSION_VOLUME: return "SET_SESSION_VOLUME";
        case VMXDECK_MSG_SET_SESSION_MUTE: return "SET_SESSION_MUTE";
        case VMXDECK_MSG_SET_PEAK_PERIOD: return "SET_PEAK_PERIOD";
        default: return "UNKNOWN";
    }
}

ClientModel::ClientModel
(
    std::shared_ptr<vmxdeck::server_transport::ITransport> pTransport,
    ClientModelConfig                                      config
)
: m_pTransport(std::move(pTransport)), m_config(config),
  m_startTime(std::chrono::steady_clock::now())
{
    vmxDeckFrameDecoderInit(&m_decoder);
}

ClientModel::~ClientModel()
{
    try
    {
        stop();
    }
    catch (...) // NOLINT(bugprone-empty-catch)
    {
        // Destructor must never propagate exceptions.
    }
}

void
ClientModel::setCallbacks
(
    ClientCallbacks callbacks
)
{
    const std::scoped_lock lock(m_cbMutex);
    m_callbacks = std::move(callbacks);
}

bool
ClientModel::start()
{
    if (!m_pTransport)
    {
        return false;
    }

    if (m_bRunning.exchange(true, std::memory_order_acq_rel))
    {
        return true;
    }

    m_bStopping.store(false, std::memory_order_release);
    setState(ClientState::Disconnected);

    {
        const std::scoped_lock lock(m_rxMutex);
        vmxDeckFrameDecoderInit(&m_decoder);
    }

    m_pTransport->setCallbacks(
        vmxdeck::server_transport::TransportCallbacks{
            .onConnected    = [this] { onTransportConnected(); },
            .onDisconnected = [this](const std::string &reason)
            { onTransportDisconnected(reason); },
            .onBytesReceived = [this](std::span<const uint8_t> data)
            { onTransportBytes(data); },
        }
    );

    if (!m_pTransport->start())
    {
        m_bRunning.store(false, std::memory_order_release);
        return false;
    }

    m_housekeepingThread = std::thread([this] { housekeepingLoop(); });
    recordEvent(
        "SYS", "START", "Connecting to " + m_pTransport->endpointDescription()
    );
    return true;
}

void
ClientModel::stop()
{
    if (!m_bRunning.exchange(false, std::memory_order_acq_rel))
    {
        return;
    }

    m_bStopping.store(true, std::memory_order_release);
    m_cv.notify_all();

    if (m_housekeepingThread.joinable())
    {
        m_housekeepingThread.join();
    }

    if (m_pTransport)
    {
        m_pTransport->stop();
    }

    setState(ClientState::Disconnected);
}

ClientState
ClientModel::state() const
{
    return m_state.load(std::memory_order_acquire);
}

ClientSnapshot
ClientModel::snapshot() const
{
    ClientSnapshot snap;
    snap.state    = state();
    snap.endpoint = m_pTransport ? m_pTransport->endpointDescription() : "";

    {
        const std::scoped_lock lock(m_mutex);
        snap.stats = m_stats;
        snap.devices.reserve(m_devices.size());
        for (const auto &[handle, dev] : m_devices)
        {
            snap.devices.push_back(dev);
        }
        snap.sessions.reserve(m_sessions.size());
        for (const auto &[handle, sess] : m_sessions)
        {
            snap.sessions.push_back(sess);
        }
        snap.recentEvents.assign(m_events.begin(), m_events.end());
    }

    {
        const std::scoped_lock lock(m_rxMutex);
        snap.stats.framesRx   = m_decoder.framesOk;
        snap.stats.crcErrors  = m_decoder.crcErrors;
        snap.stats.cobsErrors = m_decoder.cobsErrors;
    }

    return snap;
}

bool
ClientModel::setDeviceVolume
(
    uint16_t handle,
    float    volume
)
{
    vmxDeckMessage_t msg{};
    msg.header.msgType        = VMXDECK_MSG_SET_DEVICE_VOLUME;
    msg.body.setVolume.handle = handle;
    msg.body.setVolume.volume = vmxDeckUq115FromFloat(volume);
    return sendMessage(
        msg, "dev#" + std::to_string(handle) +
                 " vol=" + formatPercent(msg.body.setVolume.volume)
    );
}

bool
ClientModel::setDeviceMute
(
    uint16_t handle,
    bool     bMuted
)
{
    vmxDeckMessage_t msg{};
    msg.header.msgType        = VMXDECK_MSG_SET_DEVICE_MUTE;
    msg.body.setMute.handle   = handle;
    msg.body.setMute.bIsMuted = bMuted ? 1U : 0U;
    return sendMessage(
        msg, "dev#" + std::to_string(handle) +
                 " muted=" + (bMuted ? "true" : "false")
    );
}

bool
ClientModel::setSessionVolume
(
    uint16_t handle,
    float    volume
)
{
    vmxDeckMessage_t msg{};
    msg.header.msgType        = VMXDECK_MSG_SET_SESSION_VOLUME;
    msg.body.setVolume.handle = handle;
    msg.body.setVolume.volume = vmxDeckUq115FromFloat(volume);
    return sendMessage(
        msg, "sess#" + std::to_string(handle) +
                 " vol=" + formatPercent(msg.body.setVolume.volume)
    );
}

bool
ClientModel::setSessionMute
(
    uint16_t handle,
    bool     bMuted
)
{
    vmxDeckMessage_t msg{};
    msg.header.msgType        = VMXDECK_MSG_SET_SESSION_MUTE;
    msg.body.setMute.handle   = handle;
    msg.body.setMute.bIsMuted = bMuted ? 1U : 0U;
    return sendMessage(
        msg, "sess#" + std::to_string(handle) +
                 " muted=" + (bMuted ? "true" : "false")
    );
}

bool
ClientModel::setPeakPeriod
(
    uint16_t periodMs
)
{
    vmxDeckMessage_t msg{};
    msg.header.msgType              = VMXDECK_MSG_SET_PEAK_PERIOD;
    msg.body.setPeakPeriod.periodMs = periodMs;
    return sendMessage(msg, "period=" + std::to_string(periodMs) + "ms");
}

bool
ClientModel::requestSnapshot()
{
    vmxDeckMessage_t msg{};
    msg.header.msgType = VMXDECK_MSG_REQUEST_SNAPSHOT;
    return sendMessage(msg, "manual resync");
}

bool
ClientModel::rehandshake()
{
    {
        const std::scoped_lock lock(m_mutex);
        m_lastHelloSent = std::chrono::steady_clock::now();
    }
    setState(ClientState::Handshaking);

    vmxDeckMessage_t msg{};
    msg.header.msgType = VMXDECK_MSG_CLIENT_HELLO;
    msg.body.clientHello.maxFrameSize =
        static_cast<uint16_t>(VMXDECK_MAX_ENCODED_FRAME_SIZE);
    msg.body.clientHello.requestedPeakPeriodMs = m_config.requestedPeakPeriodMs;
    msg.body.clientHello.capabilities          = 0U;
    return sendMessage(
        msg,
        "peakPeriod=" + std::to_string(m_config.requestedPeakPeriodMs) + "ms"
    );
}

bool
ClientModel::sendPing()
{
    const uint32_t   ts = nowMillis32();
    vmxDeckMessage_t msg{};
    msg.header.msgType            = VMXDECK_MSG_PING;
    msg.body.pingPong.timestampMs = ts;

    {
        const std::scoped_lock lock(m_mutex);
        m_lastPingSent = std::chrono::steady_clock::now();
    }

    return sendMessage(msg, "ts=" + std::to_string(ts));
}

/* ==== Private Function Implementations ==================================== */

void
ClientModel::onTransportConnected()
{
    {
        const std::scoped_lock lock(m_rxMutex);
        vmxDeckFrameDecoderReset(&m_decoder);
    }
    {
        const std::scoped_lock lock(m_mutex);
        m_devices.clear();
        m_sessions.clear();
        m_stats.lastRttMs    = -1;
        m_lastServerActivity = std::chrono::steady_clock::now();
    }

    recordEvent("SYS", "LINK_UP", m_pTransport->endpointDescription());
    rehandshake();
}

void
ClientModel::onTransportDisconnected
(
    const std::string &reason
)
{
    {
        const std::scoped_lock lock(m_rxMutex);
        vmxDeckFrameDecoderReset(&m_decoder);
    }
    {
        const std::scoped_lock lock(m_mutex);
        m_devices.clear();
        m_sessions.clear();
        m_stats.lastRttMs = -1;
    }

    setState(ClientState::Disconnected);
    recordEvent("SYS", "LINK_DOWN", reason);
    notifyModelUpdated();
}

void
ClientModel::onTransportBytes
(
    std::span<const uint8_t> data
)
{
    if (m_bStopping.load(std::memory_order_acquire) || data.empty())
    {
        return;
    }

    std::vector<vmxDeckMessage_t> decodedMessages;
    {
        const std::scoped_lock lock(m_rxMutex);
        vmxDeckFrameDecoderFeed(
            &m_decoder, data.data(), data.size(),
            [](const uint8_t *pPkt, size_t pktLen, void *pUserData)
            {
                auto *pList =
                    static_cast<std::vector<vmxDeckMessage_t> *>(pUserData);
                vmxDeckMessage_t msg{};
                if (vmxDeckDecodePacket(pPkt, pktLen, &msg) ==
                    VMXDECK_STATUS_OK)
                {
                    pList->push_back(msg);
                }
            },
            &decodedMessages
        );
    }

    for (const auto &msg : decodedMessages)
    {
        if (m_bStopping.load(std::memory_order_acquire))
        {
            break;
        }
        handleMessage(msg);
    }
}

void
ClientModel::handleMessage
(
    const vmxDeckMessage_t &msg
)
{
    const auto now = std::chrono::steady_clock::now();
    {
        const std::scoped_lock lock(m_mutex);
        m_lastServerActivity = now;
    }

    switch (static_cast<vmxDeckMsgType_t>(msg.header.msgType))
    {
        case VMXDECK_MSG_SERVER_HELLO:
        {
            {
                const std::scoped_lock lock(m_mutex);
                m_stats.sessionEpoch = msg.body.serverHello.sessionEpoch;
                m_stats.activePeakPeriodMs =
                    msg.body.serverHello.activePeakPeriodMs;
            }
            setState(ClientState::Syncing);
            recordEvent(
                "RX", "SERVER_HELLO",
                "epoch=" + std::to_string(msg.body.serverHello.sessionEpoch) +
                    " peakPeriod=" +
                    std::to_string(msg.body.serverHello.activePeakPeriodMs) +
                    "ms"
            );
            notifyModelUpdated();
            break;
        }

        case VMXDECK_MSG_SNAPSHOT_BEGIN:
        {
            {
                const std::scoped_lock lock(m_mutex);
                m_activeSnapshotId = msg.body.snapshotBegin.snapshotId;
                m_devices.clear();
                m_sessions.clear();
            }
            setState(ClientState::Syncing);
            recordEvent(
                "RX", "SNAPSHOT_BEGIN",
                "id=" + std::to_string(msg.body.snapshotBegin.snapshotId) +
                    " devs=" +
                    std::to_string(msg.body.snapshotBegin.deviceCount) +
                    " sess=" +
                    std::to_string(msg.body.snapshotBegin.sessionCount)
            );
            break;
        }

        case VMXDECK_MSG_SNAPSHOT_END:
            handleSnapshotEnd(msg.body.snapshotEnd, now);
            break;

        case VMXDECK_MSG_PONG:
        {
            const uint32_t nowMs = nowMillis32();
            const uint32_t rtt   = nowMs - msg.body.pingPong.timestampMs;
            {
                const std::scoped_lock lock(m_mutex);
                m_stats.lastRttMs = static_cast<int64_t>(rtt);
            }
            notifyModelUpdated();
            break;
        }

        case VMXDECK_MSG_ACK:
        case VMXDECK_MSG_NACK: handleAckNack(msg); break;

        case VMXDECK_MSG_SERVER_GOODBYE:
        {
            {
                const std::scoped_lock lock(m_mutex);
                m_devices.clear();
                m_sessions.clear();
                m_stats.lastRttMs = -1;
            }
            setState(ClientState::Disconnected);
            recordEvent("RX", "SERVER_GOODBYE", "server shutting down");
            notifyModelUpdated();
            break;
        }

        case VMXDECK_MSG_DEVICE_ADDED:
            handleDeviceAdded(msg.body.deviceAdded);
            break;

        case VMXDECK_MSG_DEVICE_REMOVED:
        {
            const uint16_t handle = msg.body.deviceRemoved.deviceHandle;
            {
                const std::scoped_lock lock(m_mutex);
                m_devices.erase(handle);
            }
            recordEvent("RX", "DEVICE_REMOVED", "#" + std::to_string(handle));
            notifyModelUpdated();
            break;
        }

        case VMXDECK_MSG_DEVICE_UPDATED:
            handleDeviceUpdated(msg.body.deviceUpdated);
            break;

        case VMXDECK_MSG_SESSION_ADDED:
            handleSessionAdded(msg.body.sessionAdded);
            break;

        case VMXDECK_MSG_SESSION_REMOVED:
        {
            const uint16_t handle = msg.body.sessionRemoved.sessionHandle;
            {
                const std::scoped_lock lock(m_mutex);
                m_sessions.erase(handle);
            }
            recordEvent("RX", "SESSION_REMOVED", "#" + std::to_string(handle));
            notifyModelUpdated();
            break;
        }

        case VMXDECK_MSG_SESSION_UPDATED:
            handleSessionUpdated(msg.body.sessionUpdated);
            break;

        case VMXDECK_MSG_PEAK_BATCH: handlePeakBatch(msg.body.peakBatch); break;

        default:
            recordEvent("RX", msgTypeToString(msg.header.msgType), "unhandled");
            break;
    }
}

void
ClientModel::handleSnapshotEnd
(
    const vmxDeckSnapshotEnd_t           &snapshotEnd,
    std::chrono::steady_clock::time_point now
)
{
    uint32_t epoch    = 0U;
    size_t   devCount = 0U;
    size_t   sesCount = 0U;
    {
        const std::scoped_lock lock(m_mutex);
        m_stats.snapshotsCompleted++;
        epoch          = m_stats.sessionEpoch;
        devCount       = m_devices.size();
        sesCount       = m_sessions.size();
        m_lastPingSent = now;
    }
    setState(ClientState::Connected);
    recordEvent(
        "RX", "SNAPSHOT_END",
        "id=" + std::to_string(snapshotEnd.snapshotId) + " (" +
            std::to_string(devCount) + " devs, " + std::to_string(sesCount) +
            " sess)"
    );

    const auto cb = copyCallbacks();
    if (cb.onSnapshotComplete)
    {
        cb.onSnapshotComplete(epoch, devCount, sesCount);
    }
    notifyModelUpdated();
}

void
ClientModel::handleAckNack
(
    const vmxDeckMessage_t &msg
)
{
    const bool bIsAck = (msg.header.msgType == VMXDECK_MSG_ACK);
    {
        const std::scoped_lock lock(m_mutex);
        if (bIsAck)
        {
            m_stats.acksReceived++;
        }
        else
        {
            m_stats.nacksReceived++;
        }
    }
    recordEvent(
        "RX", bIsAck ? "ACK" : "NACK",
        "ref_seq=" + std::to_string(msg.body.ack.refSeq) +
            " msg=" + msgTypeToString(msg.body.ack.refMsgType) +
            " status=" + statusToString(msg.body.ack.status)
    );
    notifyModelUpdated();
}

void
ClientModel::handleDeviceAdded
(
    const vmxDeckDeviceAdded_t &added
)
{
    DeviceInfo dev;
    dev.handle     = added.deviceHandle;
    dev.name       = std::string(added.name, added.nameLen);
    dev.state      = added.state;
    dev.bIsDefault = (added.bIsDefault != 0U);
    dev.volume     = added.volume;
    dev.bIsMuted   = (added.bIsMuted != 0U);

    {
        const std::scoped_lock lock(m_mutex);
        m_devices[dev.handle] = dev;
    }
    recordEvent(
        "RX", "DEVICE_ADDED",
        "#" + std::to_string(dev.handle) + " \"" + dev.name + "\" vol=" +
            formatPercent(dev.volume) + (dev.bIsDefault ? " [DEFAULT]" : "")
    );
    notifyModelUpdated();
}

void
ClientModel::handleDeviceUpdated
(
    const vmxDeckDeviceUpdated_t &updated
)
{
    std::string summary = "#" + std::to_string(updated.deviceHandle);
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_devices.find(updated.deviceHandle);
        if (it != m_devices.end())
        {
            if ((updated.fieldMask & VMXDECK_DEV_FIELD_NAME) != 0U)
            {
                it->second.name  = std::string(updated.name, updated.nameLen);
                summary         += " name=\"" + it->second.name + "\"";
            }
            if ((updated.fieldMask & VMXDECK_DEV_FIELD_STATE) != 0U)
            {
                it->second.state = updated.state;
                summary +=
                    std::string(" state=") + deviceStateToString(updated.state);
            }
            if ((updated.fieldMask & VMXDECK_DEV_FIELD_DEFAULT) != 0U)
            {
                it->second.bIsDefault = (updated.bIsDefault != 0U);
                summary += std::string(" default=") +
                           (it->second.bIsDefault ? "true" : "false");
            }
            if ((updated.fieldMask & VMXDECK_DEV_FIELD_VOLUME) != 0U)
            {
                it->second.volume  = updated.volume;
                summary           += " vol=" + formatPercent(updated.volume);
            }
            if ((updated.fieldMask & VMXDECK_DEV_FIELD_MUTE) != 0U)
            {
                it->second.bIsMuted  = (updated.bIsMuted != 0U);
                summary             += std::string(" muted=") +
                                       (it->second.bIsMuted ? "true" : "false");
            }
        }
    }
    recordEvent("RX", "DEVICE_UPDATED", summary);
    notifyModelUpdated();
}

void
ClientModel::handleSessionAdded
(
    const vmxDeckSessionAdded_t &added
)
{
    SessionInfo sess;
    sess.handle            = added.sessionHandle;
    sess.deviceHandle      = added.deviceHandle;
    sess.processId         = added.processId;
    sess.name              = std::string(added.name, added.nameLen);
    sess.state             = added.state;
    sess.controlCapability = added.controlCapability;
    sess.bIsSystemSounds   = (added.bIsSystemSounds != 0U);
    sess.volume            = added.volume;
    sess.bIsMuted          = (added.bIsMuted != 0U);

    {
        const std::scoped_lock lock(m_mutex);
        m_sessions[sess.handle] = sess;
    }
    recordEvent(
        "RX", "SESSION_ADDED",
        "#" + std::to_string(sess.handle) + " (dev#" +
            std::to_string(sess.deviceHandle) + ") \"" + sess.name +
            "\" vol=" + formatPercent(sess.volume)
    );
    notifyModelUpdated();
}

void
ClientModel::handleSessionUpdated
(
    const vmxDeckSessionUpdated_t &updated
)
{
    std::string summary = "#" + std::to_string(updated.sessionHandle);
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_sessions.find(updated.sessionHandle);
        if (it != m_sessions.end())
        {
            if ((updated.fieldMask & VMXDECK_SESS_FIELD_NAME) != 0U)
            {
                it->second.name  = std::string(updated.name, updated.nameLen);
                summary         += " name=\"" + it->second.name + "\"";
            }
            if ((updated.fieldMask & VMXDECK_SESS_FIELD_STATE) != 0U)
            {
                it->second.state  = updated.state;
                summary          += std::string(" state=") +
                                    sessionStateToString(updated.state);
            }
            if ((updated.fieldMask & VMXDECK_SESS_FIELD_CONTROL_CAPABILITY) !=
                0U)
            {
                it->second.controlCapability = updated.controlCapability;
                summary += std::string(" cap=") +
                           controlCapabilityToString(updated.controlCapability);
            }
            if ((updated.fieldMask & VMXDECK_SESS_FIELD_VOLUME) != 0U)
            {
                it->second.volume  = updated.volume;
                summary           += " vol=" + formatPercent(updated.volume);
            }
            if ((updated.fieldMask & VMXDECK_SESS_FIELD_MUTE) != 0U)
            {
                it->second.bIsMuted  = (updated.bIsMuted != 0U);
                summary             += std::string(" muted=") +
                                       (it->second.bIsMuted ? "true" : "false");
            }
        }
    }
    recordEvent("RX", "SESSION_UPDATED", summary);
    notifyModelUpdated();
}

void
ClientModel::handlePeakBatch
(
    const vmxDeckPeakBatch_t &batch
)
{
    {
        const std::scoped_lock lock(m_mutex);
        m_stats.peakBatchesRx++;
        for (uint8_t i = 0U; i < batch.count; ++i)
        {
            const auto &entry = batch.entries[i];
            if (entry.kind == VMXDECK_PEAK_TARGET_DEVICE)
            {
                const auto it = m_devices.find(entry.handle);
                if (it != m_devices.end())
                {
                    it->second.peak = entry.peak;
                }
            }
            else if (entry.kind == VMXDECK_PEAK_TARGET_SESSION)
            {
                const auto it = m_sessions.find(entry.handle);
                if (it != m_sessions.end())
                {
                    it->second.peak = entry.peak;
                }
            }
        }
    }
    if (m_config.bLogPeakBatches)
    {
        recordEvent(
            "RX", "PEAK_BATCH", "entries=" + std::to_string(batch.count)
        );
    }
    notifyModelUpdated();
}

bool
ClientModel::sendMessage
(
    vmxDeckMessage_t   msg,
    const std::string &detail
)
{
    if (!m_pTransport || !m_pTransport->isConnected())
    {
        return false;
    }

    std::array<uint8_t, VMXDECK_MAX_ENCODED_FRAME_SIZE> frame{};
    size_t                                              frameLen = 0U;
    uint8_t                                             seqUsed  = 0U;

    {
        const std::scoped_lock lock(m_txMutex);
        msg.header.version = VMXDECK_PROTOCOL_VERSION;
        msg.header.seq     = m_txSeq++;
        seqUsed            = msg.header.seq;

        if (vmxDeckEncodeMessage(&msg, frame.data(), frame.size(), &frameLen) !=
            VMXDECK_STATUS_OK)
        {
            return false;
        }

        if (!m_pTransport->send(
                std::span<const uint8_t>(frame.data(), frameLen)
            ))
        {
            return false;
        }
    }

    {
        const std::scoped_lock lock(m_mutex);
        m_stats.framesTx++;
    }

    if (msg.header.msgType != VMXDECK_MSG_PING)
    {
        recordEvent(
            "TX", msgTypeToString(msg.header.msgType),
            "seq=" + std::to_string(seqUsed) +
                (detail.empty() ? "" : (" " + detail))
        );
    }

    return true;
}

void
ClientModel::setState
(
    ClientState newState
)
{
    const auto prev = m_state.exchange(newState, std::memory_order_acq_rel);
    if (prev != newState)
    {
        const auto cb = copyCallbacks();
        if (cb.onStateChanged)
        {
            cb.onStateChanged(newState);
        }
    }
}

void
ClientModel::recordEvent
(
    const std::string &dir,
    const std::string &type,
    const std::string &detail
)
{
    const ProtocolEvent evt{
        .timestamp = formatTimestamp(),
        .direction = dir,
        .msgType   = type,
        .detail    = detail,
    };

    {
        const std::scoped_lock lock(m_mutex);
        m_events.push_back(evt);
        while (m_events.size() > m_config.maxProtocolEvents)
        {
            m_events.pop_front();
        }
    }

    const auto cb = copyCallbacks();
    if (cb.onProtocolEvent)
    {
        cb.onProtocolEvent(evt);
    }
}

void
ClientModel::notifyModelUpdated()
{
    const auto cb = copyCallbacks();
    if (cb.onModelUpdated)
    {
        cb.onModelUpdated();
    }
}

void
ClientModel::housekeepingLoop()
{
    std::unique_lock<std::mutex> lock(m_mutex);
    while (!m_bStopping.load(std::memory_order_acquire))
    {
        m_cv.wait_for(
            lock, m_config.housekeepingTick,
            [this] { return m_bStopping.load(std::memory_order_acquire); }
        );

        if (m_bStopping.load(std::memory_order_acquire))
        {
            break;
        }

        if (!m_pTransport || !m_pTransport->isConnected())
        {
            continue;
        }

        const auto now = std::chrono::steady_clock::now();
        const auto st  = state();

        if (st == ClientState::Handshaking)
        {
            // Retry CLIENT_HELLO periodically (handles serial server starting
            // after client).
            if ((now - m_lastHelloSent) >= std::chrono::milliseconds(1000))
            {
                lock.unlock();
                rehandshake();
                lock.lock();
            }
            continue;
        }

        if (st == ClientState::Connected)
        {
            if ((m_config.heartbeatTimeout.count() > 0) &&
                ((now - m_lastServerActivity) > m_config.heartbeatTimeout))
            {
                lock.unlock();
                recordEvent(
                    "SYS", "TIMEOUT",
                    "Server heartbeat timed out; retrying handshake"
                );
                rehandshake();
                lock.lock();
                continue;
            }

            if ((m_config.pingInterval.count() > 0) &&
                ((now - m_lastPingSent) >= m_config.pingInterval))
            {
                lock.unlock();
                sendPing();
                lock.lock();
            }
        }
    }
}

uint32_t
ClientModel::nowMillis32() const
{
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - m_startTime
    );
    return static_cast<uint32_t>(elapsed.count());
}

ClientCallbacks
ClientModel::copyCallbacks() const
{
    const std::scoped_lock lock(m_cbMutex);
    return m_callbacks;
}

/* ==== Static Function Implementations ===================================== */

namespace
{

std::string
formatTimestamp()
{
    using namespace std::chrono;
    const auto now = system_clock::now();
    const auto ms  = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;
    const std::tm tmBuf = toLocalTime(system_clock::to_time_t(now));
    char          buf[32]{};
    (void)std::snprintf(
        buf, sizeof(buf), "%02d:%02d:%02d.%03d", tmBuf.tm_hour, tmBuf.tm_min,
        tmBuf.tm_sec, static_cast<int>(ms.count())
    );
    return buf;
}

std::string
formatPercent
(
    vmxDeckUq115_t value
)
{
    char buf[32]{};
    (void)std::snprintf(
        buf, sizeof(buf), "%.1f%%",
        static_cast<double>(vmxDeckUq115ToFloat(value) * 100.0F)
    );
    return buf;
}

} // namespace

} // namespace vmxdeck::server_test_client
