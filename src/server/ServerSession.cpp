#include <vso/server/ServerSession.h>

#include <vso/protocol/codec.h>

#include <algorithm>
#include <array>
#include <utility>

namespace vso::server
{

ServerSession::ServerSession(
    std::shared_ptr<vso::transport::ITransport> transport,
    std::shared_ptr<VmxBridge>                  bridge,
    ServerSessionConfig                         config)
    : m_transport(std::move(transport))
    , m_bridge(std::move(bridge))
    , m_config(std::move(config))
    , m_activePeakPeriod(m_config.defaultPeakPeriod)
{
    vso_frame_decoder_init(&m_decoder);
}

ServerSession::~ServerSession()
{
    stop();
}

bool
ServerSession::start()
{
    if (!m_transport || !m_bridge)
    {
        return false;
    }

    if (m_running.exchange(true, std::memory_order_acq_rel))
    {
        return true;
    }

    m_stopping.store(false, std::memory_order_release);
    m_state.store(SessionState::Disconnected, std::memory_order_release);

    {
        std::lock_guard<std::mutex> lock(m_rxMutex);
        vso_frame_decoder_init(&m_decoder);
    }

    m_bridge->setEventCallback([this](const vso_message_t &msg) { onBridgeEvent(msg); });
    m_bridge->start();
    m_bridge->setActivePeakSamplingPeriod(std::chrono::milliseconds(0));

    m_transport->setCallbacks(vso::transport::TransportCallbacks{
        .onConnected     = [this]() { onTransportConnected(); },
        .onDisconnected  = [this](const std::string &reason) { onTransportDisconnected(reason); },
        .onBytesReceived = [this](std::span<const uint8_t> data) { onTransportBytes(data); }});

    if (!m_transport->start())
    {
        m_bridge->setEventCallback(nullptr);
        m_bridge->stop();
        m_running.store(false, std::memory_order_release);
        return false;
    }

    m_housekeepingThread = std::thread([this]() { housekeepingLoop(); });
    log("ServerSession started on " + m_transport->endpointDescription());
    return true;
}

void
ServerSession::stop()
{
    if (!m_running.exchange(false, std::memory_order_acq_rel))
    {
        return;
    }

    m_stopping.store(true, std::memory_order_release);
    m_housekeepingCv.notify_all();

    if (m_housekeepingThread.joinable())
    {
        m_housekeepingThread.join();
    }

    if (m_transport)
    {
        m_transport->stop();
    }

    if (m_bridge)
    {
        m_bridge->setEventCallback(nullptr);
        m_bridge->setActivePeakSamplingPeriod(std::chrono::milliseconds(0));
        m_bridge->stop();
    }

    m_state.store(SessionState::Disconnected, std::memory_order_release);
}

SessionState
ServerSession::state() const
{
    return m_state.load(std::memory_order_acquire);
}

bool
ServerSession::isSessionConnected() const
{
    return state() == SessionState::Connected;
}

uint32_t
ServerSession::sessionEpoch() const
{
    return m_sessionEpoch.load(std::memory_order_acquire);
}

ServerSessionStats
ServerSession::stats() const
{
    ServerSessionStats out{};
    {
        std::lock_guard<std::mutex> lock(m_rxMutex);
        out.framesRx   = m_decoder.frames_ok;
        out.crcErrors  = m_decoder.crc_errors;
        out.cobsErrors = m_decoder.cobs_errors;
    }
    {
        std::lock_guard<std::mutex> lock(m_txMutex);
        out.framesTx = m_framesTx;
    }
    {
        std::lock_guard<std::mutex> lock(m_stateMutex);
        out.snapshotsSent   = m_snapshotsSent;
        out.commandsHandled = m_commandsHandled;
    }
    return out;
}

void
ServerSession::onTransportConnected()
{
    {
        std::lock_guard<std::mutex> lock(m_rxMutex);
        vso_frame_decoder_reset(&m_decoder);
    }
    log("Transport link up (" + m_transport->endpointDescription() + "), awaiting CLIENT_HELLO");
}

void
ServerSession::onTransportDisconnected(const std::string &reason)
{
    {
        std::lock_guard<std::mutex> lock(m_rxMutex);
        vso_frame_decoder_reset(&m_decoder);
    }
    transitionToDisconnected("transport disconnected: " + reason);
}

void
ServerSession::onTransportBytes(std::span<const uint8_t> data)
{
    if (m_stopping.load(std::memory_order_acquire) || data.empty())
    {
        return;
    }

    // Collect decoded packets under m_rxMutex, then dispatch without holding m_rxMutex.
    struct DecodedBuf
    {
        std::array<uint8_t, VSO_HEADER_SIZE + VSO_MAX_PAYLOAD_SIZE> bytes{};
        size_t                                                      len = 0u;
    };
    std::vector<DecodedBuf> packets;

    {
        std::lock_guard<std::mutex> lock(m_rxMutex);
        vso_frame_decoder_feed(
            &m_decoder,
            data.data(),
            data.size(),
            [](const uint8_t *pkt, size_t pktLen, void *ud)
            {
                auto *list = static_cast<std::vector<DecodedBuf> *>(ud);
                if (pktLen <= (VSO_HEADER_SIZE + VSO_MAX_PAYLOAD_SIZE))
                {
                    DecodedBuf entry{};
                    std::copy_n(pkt, pktLen, entry.bytes.data());
                    entry.len = pktLen;
                    list->push_back(entry);
                }
            },
            &packets);
    }

    for (const auto &pkt : packets)
    {
        if (m_stopping.load(std::memory_order_acquire))
        {
            break;
        }
        onFrameDecoded(pkt.bytes.data(), pkt.len);
    }
}

void
ServerSession::onFrameDecoded(const uint8_t *packet, size_t packetLen)
{
    vso_message_t msg{};
    const vso_status_t decodeStatus = vso_decode_packet(packet, packetLen, &msg);
    if (decodeStatus != VSO_STATUS_OK)
    {
        const uint8_t refMsgType = (packetLen >= 2u) ? packet[1] : 0u;
        const uint8_t refSeq     = (packetLen >= 4u) ? packet[3] : 0u;
        sendAckOrNack(refSeq, refMsgType, decodeStatus);
        return;
    }

    const auto now = std::chrono::steady_clock::now();
    {
        std::lock_guard<std::mutex> lock(m_stateMutex);
        m_lastClientActivity = now;
    }

    if (msg.header.msg_type == VSO_MSG_CLIENT_HELLO)
    {
        handleClientHello(msg);
        return;
    }

    if (!isSessionConnected())
    {
        sendAckOrNack(msg.header.seq, msg.header.msg_type, VSO_STATUS_ERR_INVALID_STATE);
        return;
    }

    switch ((vso_msg_type_t)msg.header.msg_type)
    {
    case VSO_MSG_PING:
    {
        vso_message_t pong{};
        pong.header.msg_type             = VSO_MSG_PONG;
        pong.body.ping_pong.timestamp_ms = msg.body.ping_pong.timestamp_ms;
        sendMessage(pong);
        break;
    }

    case VSO_MSG_PONG:
        break;

    case VSO_MSG_REQUEST_SNAPSHOT:
    {
        uint32_t snapshotId = 0u;
        {
            std::lock_guard<std::mutex> lock(m_stateMutex);
            snapshotId = ++m_nextSnapshotId;
        }
        sendSnapshot(snapshotId);
        break;
    }

    case VSO_MSG_SET_DEVICE_VOLUME:
    case VSO_MSG_SET_DEVICE_MUTE:
    case VSO_MSG_SET_SESSION_VOLUME:
    case VSO_MSG_SET_SESSION_MUTE:
    case VSO_MSG_SET_PEAK_PERIOD:
    {
        const vso_status_t cmdStatus = m_bridge->executeCommand(msg);
        {
            std::lock_guard<std::mutex> lock(m_stateMutex);
            m_commandsHandled++;
            if ((msg.header.msg_type == VSO_MSG_SET_PEAK_PERIOD) && (cmdStatus == VSO_STATUS_OK))
            {
                m_activePeakPeriod = std::chrono::milliseconds(msg.body.set_peak_period.period_ms);
            }
        }
        sendAckOrNack(msg.header.seq, msg.header.msg_type, cmdStatus);
        break;
    }

    default:
        sendAckOrNack(msg.header.seq, msg.header.msg_type, VSO_STATUS_ERR_UNKNOWN_MSG);
        break;
    }
}

void
ServerSession::handleClientHello(const vso_message_t &msg)
{
    const auto now = std::chrono::steady_clock::now();

    std::chrono::milliseconds activePeriod = m_config.defaultPeakPeriod;
    if (msg.body.client_hello.requested_peak_period_ms > 0u)
    {
        activePeriod = std::chrono::milliseconds(msg.body.client_hello.requested_peak_period_ms);
    }

    const uint32_t epoch = m_sessionEpoch.fetch_add(1u, std::memory_order_acq_rel) + 1u;
    uint32_t snapshotId  = 0u;

    {
        std::lock_guard<std::mutex> lock(m_stateMutex);
        m_lastClientActivity = now;
        m_lastPeakFlush      = now;
        m_activePeakPeriod   = activePeriod;
        snapshotId           = ++m_nextSnapshotId;
    }

    m_state.store(SessionState::Connected, std::memory_order_release);
    m_bridge->setActivePeakSamplingPeriod(activePeriod);

    vso_message_t hello{};
    hello.header.msg_type                       = VSO_MSG_SERVER_HELLO;
    hello.body.server_hello.max_frame_size      = static_cast<uint16_t>(VSO_MAX_ENCODED_FRAME_SIZE);
    hello.body.server_hello.active_peak_period_ms = static_cast<uint16_t>(activePeriod.count());
    hello.body.server_hello.session_epoch       = epoch;
    hello.body.server_hello.capabilities        = 0u;
    sendMessage(hello);

    sendSnapshot(snapshotId);
    log("Client session established (epoch=" + std::to_string(epoch) +
        ", peakPeriodMs=" + std::to_string(activePeriod.count()) + ")");
}

void
ServerSession::sendSnapshot(uint32_t snapshotId)
{
    const auto messages = m_bridge->buildSnapshot(snapshotId);
    for (const auto &m : messages)
    {
        if (!sendMessage(m))
        {
            break;
        }
    }

    std::lock_guard<std::mutex> lock(m_stateMutex);
    m_snapshotsSent++;
}

void
ServerSession::sendAckOrNack(uint8_t refSeq, uint8_t refMsgType, vso_status_t status)
{
    vso_message_t reply{};
    reply.header.msg_type     = (status == VSO_STATUS_OK)
                                    ? static_cast<uint8_t>(VSO_MSG_ACK)
                                    : static_cast<uint8_t>(VSO_MSG_NACK);
    reply.body.ack.ref_seq      = refSeq;
    reply.body.ack.ref_msg_type = refMsgType;
    reply.body.ack.status       = static_cast<uint8_t>(status);
    sendMessage(reply);
}

void
ServerSession::onBridgeEvent(const vso_message_t &msg)
{
    if (m_stopping.load(std::memory_order_acquire) || !isSessionConnected())
    {
        return;
    }
    sendMessage(msg);
}

bool
ServerSession::sendMessage(vso_message_t msg)
{
    if (!m_transport || !m_transport->isConnected())
    {
        return false;
    }

    std::array<uint8_t, VSO_MAX_ENCODED_FRAME_SIZE> frame{};
    size_t frameLen = 0u;

    std::lock_guard<std::mutex> lock(m_txMutex);
    msg.header.version = VSO_PROTOCOL_VERSION;
    msg.header.seq     = m_txSeq++;

    if (vso_encode_message(&msg, frame.data(), frame.size(), &frameLen) != VSO_STATUS_OK)
    {
        return false;
    }

    if (!m_transport->send(std::span<const uint8_t>(frame.data(), frameLen)))
    {
        return false;
    }

    m_framesTx++;
    return true;
}

void
ServerSession::transitionToDisconnected(const std::string &reason)
{
    const auto prev = m_state.exchange(SessionState::Disconnected, std::memory_order_acq_rel);
    if (prev == SessionState::Connected)
    {
        m_bridge->setActivePeakSamplingPeriod(std::chrono::milliseconds(0));
        // Clear any stale dirty peaks so the next client starts clean.
        (void)m_bridge->drainPeakBatches();
        log("Client session closed (" + reason + ")");
    }
}

void
ServerSession::housekeepingLoop()
{
    std::unique_lock<std::mutex> lock(m_stateMutex);
    while (!m_stopping.load(std::memory_order_acquire))
    {
        m_housekeepingCv.wait_for(
            lock,
            m_config.housekeepingTick,
            [this]() { return m_stopping.load(std::memory_order_acquire); });

        if (m_stopping.load(std::memory_order_acquire))
        {
            break;
        }

        if (!isSessionConnected())
        {
            continue;
        }

        const auto now = std::chrono::steady_clock::now();

        // Check heartbeat timeout (detects silent UART unplug / MCU hang).
        if ((m_config.heartbeatTimeout.count() > 0) &&
            ((now - m_lastClientActivity) > m_config.heartbeatTimeout))
        {
            lock.unlock();
            transitionToDisconnected("heartbeat timeout");
            lock.lock();
            continue;
        }

        // Flush coalesced PEAK_BATCH frames at activePeakPeriod.
        if ((m_activePeakPeriod.count() > 0) &&
            ((now - m_lastPeakFlush) >= m_activePeakPeriod))
        {
            m_lastPeakFlush = now;
            lock.unlock();
            const auto batches = m_bridge->drainPeakBatches();
            for (const auto &batch : batches)
            {
                if (!isSessionConnected() || m_stopping.load(std::memory_order_acquire))
                {
                    break;
                }
                sendMessage(batch);
            }
            lock.lock();
        }
    }
}

void
ServerSession::log(const std::string &line) const
{
    if (m_config.logCallback)
    {
        m_config.logCallback(line);
    }
}

} // namespace vso::server
