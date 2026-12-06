/**
 * @file ClientModel.cpp
 * @brief Implementation of `vso::server_test_client::ClientModel` protocol state machine and audio mirror.
 */
#include <vso/server_test_client/ClientModel.h>

#include <vso/wire_protocol/codec.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <ctime>
#include <utility>

namespace vso::server_test_client
{

namespace
{

std::string formatTimestamp()
{
    using namespace std::chrono;
    const auto now       = system_clock::now();
    const auto ms        = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;
    const std::time_t tt = system_clock::to_time_t(now);
    std::tm tmBuf{};
#if defined(_WIN32)
    localtime_s(&tmBuf, &tt);
#else
    localtime_r(&tt, &tmBuf);
#endif
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%02d:%02d:%02d.%03d",
                  tmBuf.tm_hour, tmBuf.tm_min, tmBuf.tm_sec, static_cast<int>(ms.count()));
    return buf;
}

std::string formatPercent(vso_uq1_15_t v)
{
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%.1f%%", static_cast<double>(vso_uq1_15_to_float(v) * 100.0f));
    return buf;
}

} // namespace

const char *clientStateToString(ClientState state)
{
    switch (state)
    {
    case ClientState::Disconnected: return "DISCONNECTED";
    case ClientState::Handshaking:  return "HANDSHAKING";
    case ClientState::Syncing:      return "SYNCING";
    case ClientState::Connected:    return "CONNECTED";
    default:                        return "UNKNOWN";
    }
}

const char *deviceStateToString(uint8_t state)
{
    switch ((vso_device_state_t)state)
    {
    case VSO_DEVICE_STATE_ACTIVE:      return "Active";
    case VSO_DEVICE_STATE_DISABLED:    return "Disabled";
    case VSO_DEVICE_STATE_NOT_PRESENT: return "NotPresent";
    case VSO_DEVICE_STATE_UNPLUGGED:   return "Unplugged";
    case VSO_DEVICE_STATE_UNKNOWN:
    default:                           return "Unknown";
    }
}

const char *sessionStateToString(uint8_t state)
{
    switch ((vso_session_state_t)state)
    {
    case VSO_SESSION_STATE_ACTIVE:   return "Active";
    case VSO_SESSION_STATE_INACTIVE: return "Inactive";
    case VSO_SESSION_STATE_EXPIRED:  return "Expired";
    case VSO_SESSION_STATE_UNKNOWN:
    default:                         return "Unknown";
    }
}

const char *controlCapabilityToString(uint8_t capability)
{
    switch ((vso_control_capability_t)capability)
    {
    case VSO_CONTROL_FULL:         return "Full";
    case VSO_CONTROL_PENDING_AUTH: return "PendingAuth";
    case VSO_CONTROL_UNSUPPORTED:
    default:                       return "Unsupported";
    }
}

const char *statusToString(uint8_t status)
{
    switch ((vso_status_t)status)
    {
    case VSO_STATUS_OK:                   return "OK";
    case VSO_STATUS_ERR_UNKNOWN_MSG:      return "ERR_UNKNOWN_MSG";
    case VSO_STATUS_ERR_BAD_PAYLOAD:      return "ERR_BAD_PAYLOAD";
    case VSO_STATUS_ERR_NOT_FOUND:        return "ERR_NOT_FOUND";
    case VSO_STATUS_ERR_UNSUPPORTED:      return "ERR_UNSUPPORTED";
    case VSO_STATUS_ERR_BACKEND_FAILED:   return "ERR_BACKEND_FAILED";
    case VSO_STATUS_ERR_INVALID_STATE:    return "ERR_INVALID_STATE";
    case VSO_STATUS_ERR_VERSION_MISMATCH: return "ERR_VERSION_MISMATCH";
    default:                              return "ERR_UNKNOWN";
    }
}

const char *msgTypeToString(uint8_t msgType)
{
    switch ((vso_msg_type_t)msgType)
    {
    case VSO_MSG_CLIENT_HELLO:       return "CLIENT_HELLO";
    case VSO_MSG_SERVER_HELLO:       return "SERVER_HELLO";
    case VSO_MSG_PING:               return "PING";
    case VSO_MSG_PONG:               return "PONG";
    case VSO_MSG_REQUEST_SNAPSHOT:   return "REQUEST_SNAPSHOT";
    case VSO_MSG_SNAPSHOT_BEGIN:     return "SNAPSHOT_BEGIN";
    case VSO_MSG_SNAPSHOT_END:       return "SNAPSHOT_END";
    case VSO_MSG_ACK:                return "ACK";
    case VSO_MSG_NACK:               return "NACK";
    case VSO_MSG_SERVER_GOODBYE:     return "SERVER_GOODBYE";
    case VSO_MSG_DEVICE_ADDED:       return "DEVICE_ADDED";
    case VSO_MSG_DEVICE_REMOVED:     return "DEVICE_REMOVED";
    case VSO_MSG_DEVICE_UPDATED:     return "DEVICE_UPDATED";
    case VSO_MSG_SESSION_ADDED:      return "SESSION_ADDED";
    case VSO_MSG_SESSION_REMOVED:    return "SESSION_REMOVED";
    case VSO_MSG_SESSION_UPDATED:    return "SESSION_UPDATED";
    case VSO_MSG_PEAK_BATCH:         return "PEAK_BATCH";
    case VSO_MSG_SET_DEVICE_VOLUME:  return "SET_DEVICE_VOLUME";
    case VSO_MSG_SET_DEVICE_MUTE:    return "SET_DEVICE_MUTE";
    case VSO_MSG_SET_SESSION_VOLUME: return "SET_SESSION_VOLUME";
    case VSO_MSG_SET_SESSION_MUTE:   return "SET_SESSION_MUTE";
    case VSO_MSG_SET_PEAK_PERIOD:    return "SET_PEAK_PERIOD";
    default:                         return "UNKNOWN";
    }
}

ClientModel::ClientModel(
    std::shared_ptr<vso::server_transport::ITransport> transport,
    ClientModelConfig                           config)
    : m_transport(std::move(transport))
    , m_config(std::move(config))
    , m_startTime(std::chrono::steady_clock::now())
{
    vso_frame_decoder_init(&m_decoder);
}

ClientModel::~ClientModel()
{
    stop();
}

void
ClientModel::setCallbacks(ClientCallbacks callbacks)
{
    std::lock_guard<std::mutex> lock(m_cbMutex);
    m_callbacks = std::move(callbacks);
}

bool
ClientModel::start()
{
    if (!m_transport)
    {
        return false;
    }

    if (m_running.exchange(true, std::memory_order_acq_rel))
    {
        return true;
    }

    m_stopping.store(false, std::memory_order_release);
    setState(ClientState::Disconnected);

    {
        std::lock_guard<std::mutex> lock(m_rxMutex);
        vso_frame_decoder_init(&m_decoder);
    }

    m_transport->setCallbacks(vso::server_transport::TransportCallbacks{
        .onConnected     = [this]() { onTransportConnected(); },
        .onDisconnected  = [this](const std::string &reason) { onTransportDisconnected(reason); },
        .onBytesReceived = [this](std::span<const uint8_t> data) { onTransportBytes(data); }});

    if (!m_transport->start())
    {
        m_running.store(false, std::memory_order_release);
        return false;
    }

    m_housekeepingThread = std::thread([this]() { housekeepingLoop(); });
    recordEvent("SYS", "START", "Connecting to " + m_transport->endpointDescription());
    return true;
}

void
ClientModel::stop()
{
    if (!m_running.exchange(false, std::memory_order_acq_rel))
    {
        return;
    }

    m_stopping.store(true, std::memory_order_release);
    m_cv.notify_all();

    if (m_housekeepingThread.joinable())
    {
        m_housekeepingThread.join();
    }

    if (m_transport)
    {
        m_transport->stop();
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
    snap.endpoint = m_transport ? m_transport->endpointDescription() : "";

    {
        std::lock_guard<std::mutex> lock(m_mutex);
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
        std::lock_guard<std::mutex> lock(m_rxMutex);
        snap.stats.framesRx   = m_decoder.frames_ok;
        snap.stats.crcErrors  = m_decoder.crc_errors;
        snap.stats.cobsErrors = m_decoder.cobs_errors;
    }

    return snap;
}

/* ==== Client Control Commands ============================================ */

bool
ClientModel::setDeviceVolume(uint16_t handle, float volume)
{
    vso_message_t msg{};
    msg.header.msg_type       = VSO_MSG_SET_DEVICE_VOLUME;
    msg.body.set_volume.handle = handle;
    msg.body.set_volume.volume = vso_uq1_15_from_float(volume);
    return sendMessage(msg, "dev#" + std::to_string(handle) + " vol=" + formatPercent(msg.body.set_volume.volume));
}

bool
ClientModel::setDeviceMute(uint16_t handle, bool muted)
{
    vso_message_t msg{};
    msg.header.msg_type       = VSO_MSG_SET_DEVICE_MUTE;
    msg.body.set_mute.handle   = handle;
    msg.body.set_mute.is_muted = muted ? 1u : 0u;
    return sendMessage(msg, "dev#" + std::to_string(handle) + " muted=" + (muted ? "true" : "false"));
}

bool
ClientModel::setSessionVolume(uint16_t handle, float volume)
{
    vso_message_t msg{};
    msg.header.msg_type       = VSO_MSG_SET_SESSION_VOLUME;
    msg.body.set_volume.handle = handle;
    msg.body.set_volume.volume = vso_uq1_15_from_float(volume);
    return sendMessage(msg, "sess#" + std::to_string(handle) + " vol=" + formatPercent(msg.body.set_volume.volume));
}

bool
ClientModel::setSessionMute(uint16_t handle, bool muted)
{
    vso_message_t msg{};
    msg.header.msg_type       = VSO_MSG_SET_SESSION_MUTE;
    msg.body.set_mute.handle   = handle;
    msg.body.set_mute.is_muted = muted ? 1u : 0u;
    return sendMessage(msg, "sess#" + std::to_string(handle) + " muted=" + (muted ? "true" : "false"));
}

bool
ClientModel::setPeakPeriod(uint16_t periodMs)
{
    vso_message_t msg{};
    msg.header.msg_type               = VSO_MSG_SET_PEAK_PERIOD;
    msg.body.set_peak_period.period_ms = periodMs;
    return sendMessage(msg, "period=" + std::to_string(periodMs) + "ms");
}

bool
ClientModel::requestSnapshot()
{
    vso_message_t msg{};
    msg.header.msg_type = VSO_MSG_REQUEST_SNAPSHOT;
    return sendMessage(msg, "manual resync");
}

bool
ClientModel::rehandshake()
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_lastHelloSent = std::chrono::steady_clock::now();
    }
    setState(ClientState::Handshaking);

    vso_message_t msg{};
    msg.header.msg_type                            = VSO_MSG_CLIENT_HELLO;
    msg.body.client_hello.max_frame_size           = static_cast<uint16_t>(VSO_MAX_ENCODED_FRAME_SIZE);
    msg.body.client_hello.requested_peak_period_ms = m_config.requestedPeakPeriodMs;
    msg.body.client_hello.capabilities             = 0u;
    return sendMessage(msg, "peakPeriod=" + std::to_string(m_config.requestedPeakPeriodMs) + "ms");
}

bool
ClientModel::sendPing()
{
    const uint32_t ts = nowMillis32();
    vso_message_t msg{};
    msg.header.msg_type             = VSO_MSG_PING;
    msg.body.ping_pong.timestamp_ms = ts;

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_lastPingSent = std::chrono::steady_clock::now();
    }

    return sendMessage(msg, "ts=" + std::to_string(ts));
}

/* ==== Transport Callbacks ================================================ */

void
ClientModel::onTransportConnected()
{
    {
        std::lock_guard<std::mutex> lock(m_rxMutex);
        vso_frame_decoder_reset(&m_decoder);
    }
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_devices.clear();
        m_sessions.clear();
        m_stats.lastRttMs    = -1;
        m_lastServerActivity = std::chrono::steady_clock::now();
    }

    recordEvent("SYS", "LINK_UP", m_transport->endpointDescription());
    rehandshake();
}

void
ClientModel::onTransportDisconnected(const std::string &reason)
{
    {
        std::lock_guard<std::mutex> lock(m_rxMutex);
        vso_frame_decoder_reset(&m_decoder);
    }
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_devices.clear();
        m_sessions.clear();
        m_stats.lastRttMs = -1;
    }

    setState(ClientState::Disconnected);
    recordEvent("SYS", "LINK_DOWN", reason);
    notifyModelUpdated();
}

void
ClientModel::onTransportBytes(std::span<const uint8_t> data)
{
    if (m_stopping.load(std::memory_order_acquire) || data.empty())
    {
        return;
    }

    std::vector<vso_message_t> decodedMessages;
    {
        std::lock_guard<std::mutex> lock(m_rxMutex);
        vso_frame_decoder_feed(
            &m_decoder,
            data.data(),
            data.size(),
            [](const uint8_t *pkt, size_t pktLen, void *ud)
            {
                auto *list = static_cast<std::vector<vso_message_t> *>(ud);
                vso_message_t msg{};
                if (vso_decode_packet(pkt, pktLen, &msg) == VSO_STATUS_OK)
                {
                    list->push_back(msg);
                }
            },
            &decodedMessages);
    }

    for (const auto &msg : decodedMessages)
    {
        if (m_stopping.load(std::memory_order_acquire))
        {
            break;
        }
        handleMessage(msg);
    }
}

void
ClientModel::handleMessage(const vso_message_t &msg)
{
    const auto now = std::chrono::steady_clock::now();
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_lastServerActivity = now;
    }

    switch ((vso_msg_type_t)msg.header.msg_type)
    {
    case VSO_MSG_SERVER_HELLO:
    {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_stats.sessionEpoch       = msg.body.server_hello.session_epoch;
            m_stats.activePeakPeriodMs = msg.body.server_hello.active_peak_period_ms;
        }
        setState(ClientState::Syncing);
        recordEvent(
            "RX",
            "SERVER_HELLO",
            "epoch=" + std::to_string(msg.body.server_hello.session_epoch) +
                " peakPeriod=" + std::to_string(msg.body.server_hello.active_peak_period_ms) + "ms");
        notifyModelUpdated();
        break;
    }

    case VSO_MSG_SNAPSHOT_BEGIN:
    {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_activeSnapshotId = msg.body.snapshot_begin.snapshot_id;
            m_devices.clear();
            m_sessions.clear();
        }
        setState(ClientState::Syncing);
        recordEvent(
            "RX",
            "SNAPSHOT_BEGIN",
            "id=" + std::to_string(msg.body.snapshot_begin.snapshot_id) +
                " devs=" + std::to_string(msg.body.snapshot_begin.device_count) +
                " sess=" + std::to_string(msg.body.snapshot_begin.session_count));
        break;
    }

    case VSO_MSG_SNAPSHOT_END:
    {
        uint32_t epoch    = 0u;
        size_t   devCount = 0u;
        size_t   sesCount = 0u;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_stats.snapshotsCompleted++;
            epoch    = m_stats.sessionEpoch;
            devCount = m_devices.size();
            sesCount = m_sessions.size();
            m_lastPingSent = now;
        }
        setState(ClientState::Connected);
        recordEvent(
            "RX",
            "SNAPSHOT_END",
            "id=" + std::to_string(msg.body.snapshot_end.snapshot_id) +
                " (" + std::to_string(devCount) + " devs, " + std::to_string(sesCount) + " sess)");

        auto cb = copyCallbacks();
        if (cb.onSnapshotComplete)
        {
            cb.onSnapshotComplete(epoch, devCount, sesCount);
        }
        notifyModelUpdated();
        break;
    }

    case VSO_MSG_PONG:
    {
        const uint32_t nowMs = nowMillis32();
        const uint32_t rtt   = nowMs - msg.body.ping_pong.timestamp_ms;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_stats.lastRttMs = static_cast<int64_t>(rtt);
        }
        notifyModelUpdated();
        break;
    }

    case VSO_MSG_ACK:
    case VSO_MSG_NACK:
    {
        const bool isAck = (msg.header.msg_type == VSO_MSG_ACK);
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (isAck)
            {
                m_stats.acksReceived++;
            }
            else
            {
                m_stats.nacksReceived++;
            }
        }
        recordEvent(
            "RX",
            isAck ? "ACK" : "NACK",
            "ref_seq=" + std::to_string(msg.body.ack.ref_seq) +
                " msg=" + msgTypeToString(msg.body.ack.ref_msg_type) +
                " status=" + statusToString(msg.body.ack.status));
        notifyModelUpdated();
        break;
    }

    case VSO_MSG_SERVER_GOODBYE:
    {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_devices.clear();
            m_sessions.clear();
            m_stats.lastRttMs = -1;
        }
        setState(ClientState::Disconnected);
        recordEvent("RX", "SERVER_GOODBYE", "server shutting down");
        notifyModelUpdated();
        break;
    }

    case VSO_MSG_DEVICE_ADDED:
    {
        DeviceInfo dev;
        dev.handle    = msg.body.device_added.device_handle;
        dev.name      = std::string(msg.body.device_added.name, msg.body.device_added.name_len);
        dev.state     = msg.body.device_added.state;
        dev.isDefault = (msg.body.device_added.is_default != 0u);
        dev.volume    = msg.body.device_added.volume;
        dev.isMuted   = (msg.body.device_added.is_muted != 0u);

        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_devices[dev.handle] = dev;
        }
        recordEvent(
            "RX",
            "DEVICE_ADDED",
            "#" + std::to_string(dev.handle) + " \"" + dev.name + "\" vol=" + formatPercent(dev.volume) +
                (dev.isDefault ? " [DEFAULT]" : ""));
        notifyModelUpdated();
        break;
    }

    case VSO_MSG_DEVICE_REMOVED:
    {
        const uint16_t handle = msg.body.device_removed.device_handle;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_devices.erase(handle);
        }
        recordEvent("RX", "DEVICE_REMOVED", "#" + std::to_string(handle));
        notifyModelUpdated();
        break;
    }

    case VSO_MSG_DEVICE_UPDATED:
    {
        const auto &u = msg.body.device_updated;
        std::string summary = "#" + std::to_string(u.device_handle);
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            auto it = m_devices.find(u.device_handle);
            if (it != m_devices.end())
            {
                if ((u.field_mask & VSO_DEV_FIELD_NAME) != 0u)
                {
                    it->second.name = std::string(u.name, u.name_len);
                    summary += " name=\"" + it->second.name + "\"";
                }
                if ((u.field_mask & VSO_DEV_FIELD_STATE) != 0u)
                {
                    it->second.state = u.state;
                    summary += std::string(" state=") + deviceStateToString(u.state);
                }
                if ((u.field_mask & VSO_DEV_FIELD_DEFAULT) != 0u)
                {
                    it->second.isDefault = (u.is_default != 0u);
                    summary += std::string(" default=") + (it->second.isDefault ? "true" : "false");
                }
                if ((u.field_mask & VSO_DEV_FIELD_VOLUME) != 0u)
                {
                    it->second.volume = u.volume;
                    summary += " vol=" + formatPercent(u.volume);
                }
                if ((u.field_mask & VSO_DEV_FIELD_MUTE) != 0u)
                {
                    it->second.isMuted = (u.is_muted != 0u);
                    summary += std::string(" muted=") + (it->second.isMuted ? "true" : "false");
                }
            }
        }
        recordEvent("RX", "DEVICE_UPDATED", summary);
        notifyModelUpdated();
        break;
    }

    case VSO_MSG_SESSION_ADDED:
    {
        SessionInfo sess;
        sess.handle            = msg.body.session_added.session_handle;
        sess.deviceHandle      = msg.body.session_added.device_handle;
        sess.processId         = msg.body.session_added.process_id;
        sess.name              = std::string(msg.body.session_added.name, msg.body.session_added.name_len);
        sess.state             = msg.body.session_added.state;
        sess.controlCapability = msg.body.session_added.control_capability;
        sess.isSystemSounds    = (msg.body.session_added.is_system_sounds != 0u);
        sess.volume            = msg.body.session_added.volume;
        sess.isMuted           = (msg.body.session_added.is_muted != 0u);

        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_sessions[sess.handle] = sess;
        }
        recordEvent(
            "RX",
            "SESSION_ADDED",
            "#" + std::to_string(sess.handle) + " (dev#" + std::to_string(sess.deviceHandle) +
                ") \"" + sess.name + "\" vol=" + formatPercent(sess.volume));
        notifyModelUpdated();
        break;
    }

    case VSO_MSG_SESSION_REMOVED:
    {
        const uint16_t handle = msg.body.session_removed.session_handle;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_sessions.erase(handle);
        }
        recordEvent("RX", "SESSION_REMOVED", "#" + std::to_string(handle));
        notifyModelUpdated();
        break;
    }

    case VSO_MSG_SESSION_UPDATED:
    {
        const auto &u = msg.body.session_updated;
        std::string summary = "#" + std::to_string(u.session_handle);
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            auto it = m_sessions.find(u.session_handle);
            if (it != m_sessions.end())
            {
                if ((u.field_mask & VSO_SESS_FIELD_NAME) != 0u)
                {
                    it->second.name = std::string(u.name, u.name_len);
                    summary += " name=\"" + it->second.name + "\"";
                }
                if ((u.field_mask & VSO_SESS_FIELD_STATE) != 0u)
                {
                    it->second.state = u.state;
                    summary += std::string(" state=") + sessionStateToString(u.state);
                }
                if ((u.field_mask & VSO_SESS_FIELD_CONTROL_CAPABILITY) != 0u)
                {
                    it->second.controlCapability = u.control_capability;
                    summary += std::string(" cap=") + controlCapabilityToString(u.control_capability);
                }
                if ((u.field_mask & VSO_SESS_FIELD_VOLUME) != 0u)
                {
                    it->second.volume = u.volume;
                    summary += " vol=" + formatPercent(u.volume);
                }
                if ((u.field_mask & VSO_SESS_FIELD_MUTE) != 0u)
                {
                    it->second.isMuted = (u.is_muted != 0u);
                    summary += std::string(" muted=") + (it->second.isMuted ? "true" : "false");
                }
            }
        }
        recordEvent("RX", "SESSION_UPDATED", summary);
        notifyModelUpdated();
        break;
    }

    case VSO_MSG_PEAK_BATCH:
    {
        const auto &b = msg.body.peak_batch;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_stats.peakBatchesRx++;
            for (uint8_t i = 0u; i < b.count; ++i)
            {
                const auto &e = b.entries[i];
                if (e.kind == VSO_PEAK_TARGET_DEVICE)
                {
                    auto it = m_devices.find(e.handle);
                    if (it != m_devices.end())
                    {
                        it->second.peak = e.peak;
                    }
                }
                else if (e.kind == VSO_PEAK_TARGET_SESSION)
                {
                    auto it = m_sessions.find(e.handle);
                    if (it != m_sessions.end())
                    {
                        it->second.peak = e.peak;
                    }
                }
            }
        }
        if (m_config.logPeakBatches)
        {
            recordEvent("RX", "PEAK_BATCH", "entries=" + std::to_string(b.count));
        }
        notifyModelUpdated();
        break;
    }

    default:
        recordEvent("RX", msgTypeToString(msg.header.msg_type), "unhandled");
        break;
    }
}

bool
ClientModel::sendMessage(vso_message_t msg, const std::string &detail)
{
    if (!m_transport || !m_transport->isConnected())
    {
        return false;
    }

    std::array<uint8_t, VSO_MAX_ENCODED_FRAME_SIZE> frame{};
    size_t  frameLen = 0u;
    uint8_t seqUsed  = 0u;

    {
        std::lock_guard<std::mutex> lock(m_txMutex);
        msg.header.version = VSO_PROTOCOL_VERSION;
        msg.header.seq     = m_txSeq++;
        seqUsed            = msg.header.seq;

        if (vso_encode_message(&msg, frame.data(), frame.size(), &frameLen) != VSO_STATUS_OK)
        {
            return false;
        }

        if (!m_transport->send(std::span<const uint8_t>(frame.data(), frameLen)))
        {
            return false;
        }
    }

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_stats.framesTx++;
    }

    if (msg.header.msg_type != VSO_MSG_PING)
    {
        recordEvent(
            "TX",
            msgTypeToString(msg.header.msg_type),
            "seq=" + std::to_string(seqUsed) + (detail.empty() ? "" : (" " + detail)));
    }

    return true;
}

void
ClientModel::setState(ClientState newState)
{
    const auto prev = m_state.exchange(newState, std::memory_order_acq_rel);
    if (prev != newState)
    {
        auto cb = copyCallbacks();
        if (cb.onStateChanged)
        {
            cb.onStateChanged(newState);
        }
    }
}

void
ClientModel::recordEvent(const std::string &dir, const std::string &type, const std::string &detail)
{
    ProtocolEvent evt{
        .timestamp = formatTimestamp(),
        .direction = dir,
        .msgType   = type,
        .detail    = detail};

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_events.push_back(evt);
        while (m_events.size() > m_config.maxProtocolEvents)
        {
            m_events.pop_front();
        }
    }

    auto cb = copyCallbacks();
    if (cb.onProtocolEvent)
    {
        cb.onProtocolEvent(evt);
    }
}

void
ClientModel::notifyModelUpdated()
{
    auto cb = copyCallbacks();
    if (cb.onModelUpdated)
    {
        cb.onModelUpdated();
    }
}

void
ClientModel::housekeepingLoop()
{
    std::unique_lock<std::mutex> lock(m_mutex);
    while (!m_stopping.load(std::memory_order_acquire))
    {
        m_cv.wait_for(
            lock,
            m_config.housekeepingTick,
            [this]() { return m_stopping.load(std::memory_order_acquire); });

        if (m_stopping.load(std::memory_order_acquire))
        {
            break;
        }

        if (!m_transport || !m_transport->isConnected())
        {
            continue;
        }

        const auto now = std::chrono::steady_clock::now();
        const auto st  = state();

        if (st == ClientState::Handshaking)
        {
            // Retry CLIENT_HELLO periodically (handles serial server starting after client).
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
                recordEvent("SYS", "TIMEOUT", "Server heartbeat timed out; retrying handshake");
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
        std::chrono::steady_clock::now() - m_startTime);
    return static_cast<uint32_t>(elapsed.count());
}

ClientCallbacks
ClientModel::copyCallbacks() const
{
    std::lock_guard<std::mutex> lock(m_cbMutex);
    return m_callbacks;
}

} // namespace vso::server_test_client
