#include <gtest/gtest.h>

#include "FakeVmx.h"

#include <vso/wire_protocol/codec.h>
#include <vso/wire_protocol/frame.h>
#include <vso/server/ServerSession.h>
#include <vso/server/VmxBridge.h>
#include <vso/server_transport/InMemoryTransport.h>

#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace
{

using namespace std::chrono_literals;
using vso::server::ServerSession;
using vso::server::ServerSessionConfig;
using vso::server::SessionState;
using vso::server::VmxBridge;
using vso::testing::FakeAudioDevice;
using vso::testing::FakeAudioSession;
using vso::testing::FakeVolumeMixer;
using vso::server_transport::InMemoryTransport;
using vso::server_transport::TransportCallbacks;

class MockWireClient
{
public:
    explicit MockWireClient(std::shared_ptr<InMemoryTransport> transport)
        : m_transport(std::move(transport))
    {
        vso_frame_decoder_init(&m_decoder);
        m_transport->setCallbacks(TransportCallbacks{
            .onConnected     = []() {},
            .onDisconnected  = [](const std::string &) {},
            .onBytesReceived = [this](std::span<const uint8_t> data) { onBytes(data); }});
    }

    ~MockWireClient()
    {
        m_transport->stop();
    }

    bool start() { return m_transport->start(); }
    void stop() { m_transport->stop(); }

    uint8_t send(vso_message_t msg)
    {
        msg.header.version = VSO_PROTOCOL_VERSION;
        msg.header.seq     = m_seq++;

        std::array<uint8_t, VSO_MAX_ENCODED_FRAME_SIZE> frame{};
        size_t frameLen = 0u;
        EXPECT_EQ(vso_encode_message(&msg, frame.data(), frame.size(), &frameLen), VSO_STATUS_OK);
        EXPECT_TRUE(m_transport->send(std::span<const uint8_t>(frame.data(), frameLen)));
        return msg.header.seq;
    }

    uint8_t sendHello(uint16_t requestedPeakPeriodMs = 0u)
    {
        vso_message_t msg{};
        msg.header.msg_type                       = VSO_MSG_CLIENT_HELLO;
        msg.body.client_hello.max_frame_size      = static_cast<uint16_t>(VSO_MAX_ENCODED_FRAME_SIZE);
        msg.body.client_hello.requested_peak_period_ms = requestedPeakPeriodMs;
        msg.body.client_hello.capabilities        = 0u;
        return send(msg);
    }

    bool waitUntil(
        const std::function<bool(const std::vector<vso_message_t> &)> &pred,
        std::chrono::milliseconds timeout = 2000ms)
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        return m_cv.wait_for(lock, timeout, [&]() { return pred(m_messages); });
    }

    std::vector<vso_message_t> takeMessages()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto out = std::move(m_messages);
        m_messages.clear();
        return out;
    }

    std::vector<vso_message_t> copyMessages() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_messages;
    }

private:
    void onBytes(std::span<const uint8_t> data)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        vso_frame_decoder_feed(
            &m_decoder,
            data.data(),
            data.size(),
            [](const uint8_t *pkt, size_t pktLen, void *ud)
            {
                auto *self = static_cast<MockWireClient *>(ud);
                vso_message_t decoded{};
                if (vso_decode_packet(pkt, pktLen, &decoded) == VSO_STATUS_OK)
                {
                    self->m_messages.push_back(decoded);
                }
            },
            this);
        m_cv.notify_all();
    }

    std::shared_ptr<InMemoryTransport> m_transport;
    mutable std::mutex                 m_mutex;
    std::condition_variable            m_cv;
    vso_frame_decoder_t                m_decoder{};
    std::vector<vso_message_t>         m_messages;
    uint8_t                            m_seq = 1u;
};

bool hasMsgType(const std::vector<vso_message_t> &msgs, uint8_t type)
{
    for (const auto &m : msgs)
    {
        if (m.header.msg_type == type)
        {
            return true;
        }
    }
    return false;
}

} // namespace

TEST(ServerSessionTest, HandshakeAndFullSnapshotWithSingleByteChunking)
{
    auto mixer = std::make_shared<FakeVolumeMixer>();
    auto dev1  = std::make_shared<FakeAudioDevice>("Speakers", true, 0.5f, false);
    auto dev2  = std::make_shared<FakeAudioDevice>("Headphones", false, 1.0f, true);
    auto sess1 = std::make_shared<FakeAudioSession>("Spotify", 1001u, 0.75f, false);
    auto sess2 = std::make_shared<FakeAudioSession>("Chrome", 2002u, 0.25f, true);
    dev1->addFakeSession("s1", sess1);
    dev2->addFakeSession("s2", sess2);
    mixer->addFakeDevice("d1", dev1);
    mixer->addFakeDevice("d2", dev2);

    auto [serverTransport, clientTransport] = InMemoryTransport::createPair();
    serverTransport->setMaxReceiveChunkSize(1u); // Stress streaming COBS RX on server

    auto bridge = std::make_shared<VmxBridge>(mixer);
    ServerSessionConfig cfg;
    cfg.defaultPeakPeriod = 80ms;
    cfg.heartbeatTimeout  = 0ms;

    ServerSession  session(serverTransport, bridge, cfg);
    MockWireClient client(clientTransport);

    ASSERT_TRUE(session.start());
    ASSERT_TRUE(client.start());

    // Peak sampling must remain paused until CLIENT_HELLO completes.
    EXPECT_FALSE(session.isSessionConnected());
    EXPECT_EQ(mixer->lastPeakSamplingPeriod(), 0ms);

    client.sendHello();
    ASSERT_TRUE(client.waitUntil([](const auto &msgs) { return hasMsgType(msgs, VSO_MSG_SNAPSHOT_END); }));

    EXPECT_TRUE(session.isSessionConnected());
    EXPECT_EQ(session.sessionEpoch(), 1u);
    EXPECT_TRUE(mixer->waitPeakSamplingPeriod(80ms));

    const auto msgs = client.takeMessages();
    ASSERT_EQ(msgs.size(), 7u); // SERVER_HELLO, SNAPSHOT_BEGIN, 2x DEV_ADDED, 2x SESS_ADDED, SNAPSHOT_END

    EXPECT_EQ(msgs[0].header.msg_type, VSO_MSG_SERVER_HELLO);
    EXPECT_EQ(msgs[0].body.server_hello.session_epoch, 1u);
    EXPECT_EQ(msgs[0].body.server_hello.active_peak_period_ms, 80u);

    EXPECT_EQ(msgs[1].header.msg_type, VSO_MSG_SNAPSHOT_BEGIN);
    EXPECT_EQ(msgs[1].body.snapshot_begin.device_count, 2u);
    EXPECT_EQ(msgs[1].body.snapshot_begin.session_count, 2u);

    EXPECT_EQ(msgs[2].header.msg_type, VSO_MSG_DEVICE_ADDED);
    EXPECT_EQ(msgs[3].header.msg_type, VSO_MSG_DEVICE_ADDED);
    EXPECT_EQ(msgs[4].header.msg_type, VSO_MSG_SESSION_ADDED);
    EXPECT_EQ(msgs[5].header.msg_type, VSO_MSG_SESSION_ADDED);
    EXPECT_EQ(msgs[6].header.msg_type, VSO_MSG_SNAPSHOT_END);
    EXPECT_EQ(msgs[6].body.snapshot_end.snapshot_id, msgs[1].body.snapshot_begin.snapshot_id);

    session.stop();
    client.stop();
}

TEST(ServerSessionTest, LiveDeltasAndClientCommandsWithAckNack)
{
    auto mixer = std::make_shared<FakeVolumeMixer>();
    auto dev   = std::make_shared<FakeAudioDevice>("Speakers", true, 0.5f, false);
    auto sess  = std::make_shared<FakeAudioSession>("Music", 4242u, 0.5f, false, vmx::AudioSession::ControlCapability::Full);
    auto roSess = std::make_shared<FakeAudioSession>(
        "Restricted", 5555u, 1.0f, false, vmx::AudioSession::ControlCapability::PendingAuthorization);
    dev->addFakeSession("music", sess);
    dev->addFakeSession("restricted", roSess);
    mixer->addFakeDevice("spk", dev);

    auto [serverTransport, clientTransport] = InMemoryTransport::createPair();
    auto bridge = std::make_shared<VmxBridge>(mixer);
    ServerSessionConfig cfg;
    cfg.defaultPeakPeriod = 0ms;
    cfg.heartbeatTimeout  = 0ms;

    ServerSession  session(serverTransport, bridge, cfg);
    MockWireClient client(clientTransport);

    ASSERT_TRUE(session.start());
    ASSERT_TRUE(client.start());

    client.sendHello();
    ASSERT_TRUE(client.waitUntil([](const auto &msgs) { return hasMsgType(msgs, VSO_MSG_SNAPSHOT_END); }));

    // Find assigned handles from initial snapshot.
    uint16_t devHandle    = VSO_INVALID_HANDLE;
    uint16_t sessHandle   = VSO_INVALID_HANDLE;
    uint16_t roSessHandle = VSO_INVALID_HANDLE;
    for (const auto &m : client.takeMessages())
    {
        if (m.header.msg_type == VSO_MSG_DEVICE_ADDED)
        {
            devHandle = m.body.device_added.device_handle;
        }
        else if (m.header.msg_type == VSO_MSG_SESSION_ADDED)
        {
            if (std::string(m.body.session_added.name) == "Music")
            {
                sessHandle = m.body.session_added.session_handle;
            }
            else if (std::string(m.body.session_added.name) == "Restricted")
            {
                roSessHandle = m.body.session_added.session_handle;
            }
        }
    }
    ASSERT_NE(devHandle, VSO_INVALID_HANDLE);
    ASSERT_NE(sessHandle, VSO_INVALID_HANDLE);
    ASSERT_NE(roSessHandle, VSO_INVALID_HANDLE);

    // 1. SET_DEVICE_VOLUME -> ACK + live DEVICE_UPDATED delta
    {
        vso_message_t cmd{};
        cmd.header.msg_type       = VSO_MSG_SET_DEVICE_VOLUME;
        cmd.body.set_volume.handle = devHandle;
        cmd.body.set_volume.volume = vso_uq1_15_from_float(0.25f);
        const uint8_t seq = client.send(cmd);

        ASSERT_TRUE(client.waitUntil([](const auto &msgs)
        {
            return hasMsgType(msgs, VSO_MSG_ACK) && hasMsgType(msgs, VSO_MSG_DEVICE_UPDATED);
        }));

        bool sawAck = false;
        bool sawUpd = false;
        for (const auto &m : client.takeMessages())
        {
            if (m.header.msg_type == VSO_MSG_ACK && m.body.ack.ref_seq == seq)
            {
                EXPECT_EQ(m.body.ack.status, VSO_STATUS_OK);
                sawAck = true;
            }
            else if (m.header.msg_type == VSO_MSG_DEVICE_UPDATED)
            {
                EXPECT_EQ(m.body.device_updated.device_handle, devHandle);
                EXPECT_EQ(m.body.device_updated.field_mask, VSO_DEV_FIELD_VOLUME);
                EXPECT_EQ(m.body.device_updated.volume, vso_uq1_15_from_float(0.25f));
                sawUpd = true;
            }
        }
        EXPECT_TRUE(sawAck);
        EXPECT_TRUE(sawUpd);
        EXPECT_FLOAT_EQ(dev->getVolume(), 0.25f);
    }

    // 2. SET_SESSION_MUTE on Full session -> ACK + live SESSION_UPDATED
    {
        vso_message_t cmd{};
        cmd.header.msg_type       = VSO_MSG_SET_SESSION_MUTE;
        cmd.body.set_mute.handle   = sessHandle;
        cmd.body.set_mute.is_muted = 1u;
        const uint8_t seq = client.send(cmd);

        ASSERT_TRUE(client.waitUntil([](const auto &msgs)
        {
            return hasMsgType(msgs, VSO_MSG_ACK) && hasMsgType(msgs, VSO_MSG_SESSION_UPDATED);
        }));

        bool sawAck = false;
        for (const auto &m : client.takeMessages())
        {
            if (m.header.msg_type == VSO_MSG_ACK && m.body.ack.ref_seq == seq)
            {
                sawAck = true;
            }
        }
        EXPECT_TRUE(sawAck);
        EXPECT_TRUE(sess->isMuted());
    }

    // 3. SET_SESSION_VOLUME on PendingAuthorization session -> NACK(UNSUPPORTED)
    {
        vso_message_t cmd{};
        cmd.header.msg_type       = VSO_MSG_SET_SESSION_VOLUME;
        cmd.body.set_volume.handle = roSessHandle;
        cmd.body.set_volume.volume = vso_uq1_15_from_float(0.1f);
        const uint8_t seq = client.send(cmd);

        ASSERT_TRUE(client.waitUntil([](const auto &msgs) { return hasMsgType(msgs, VSO_MSG_NACK); }));
        const auto msgs = client.takeMessages();
        ASSERT_EQ(msgs.size(), 1u);
        EXPECT_EQ(msgs[0].body.ack.ref_seq, seq);
        EXPECT_EQ(msgs[0].body.ack.status, VSO_STATUS_ERR_UNSUPPORTED);
        EXPECT_FLOAT_EQ(roSess->getVolume(), 1.0f);
    }

    // 4. Backend failure -> NACK(BACKEND_FAILED)
    {
        dev->setFailBackend(true);
        vso_message_t cmd{};
        cmd.header.msg_type       = VSO_MSG_SET_DEVICE_MUTE;
        cmd.body.set_mute.handle   = devHandle;
        cmd.body.set_mute.is_muted = 1u;
        client.send(cmd);

        ASSERT_TRUE(client.waitUntil([](const auto &msgs) { return hasMsgType(msgs, VSO_MSG_NACK); }));
        const auto msgs = client.takeMessages();
        EXPECT_EQ(msgs.back().body.ack.status, VSO_STATUS_ERR_BACKEND_FAILED);
        dev->setFailBackend(false);
    }

    // 5. Unknown handle -> NACK(NOT_FOUND)
    {
        vso_message_t cmd{};
        cmd.header.msg_type       = VSO_MSG_SET_DEVICE_VOLUME;
        cmd.body.set_volume.handle = 9999u;
        cmd.body.set_volume.volume = VSO_UQ1_15_ONE;
        client.send(cmd);

        ASSERT_TRUE(client.waitUntil([](const auto &msgs) { return hasMsgType(msgs, VSO_MSG_NACK); }));
        const auto msgs = client.takeMessages();
        EXPECT_EQ(msgs.back().body.ack.status, VSO_STATUS_ERR_NOT_FOUND);
    }

    // 6. Session removal emits SESSION_REMOVED
    dev->removeFakeSession("music");
    ASSERT_TRUE(client.waitUntil([](const auto &msgs) { return hasMsgType(msgs, VSO_MSG_SESSION_REMOVED); }));
    {
        const auto msgs = client.takeMessages();
        EXPECT_EQ(msgs.back().body.session_removed.session_handle, sessHandle);
    }

    session.stop();
    client.stop();
}

TEST(ServerSessionTest, PeakBatchCoalescing)
{
    auto mixer = std::make_shared<FakeVolumeMixer>();
    auto dev   = std::make_shared<FakeAudioDevice>("Speakers", true);
    auto sess  = std::make_shared<FakeAudioSession>("Player", 777u);
    dev->addFakeSession("p1", sess);
    mixer->addFakeDevice("d1", dev);

    auto [serverTransport, clientTransport] = InMemoryTransport::createPair();
    auto bridge = std::make_shared<VmxBridge>(mixer);

    ServerSessionConfig cfg;
    cfg.defaultPeakPeriod = 30ms;
    cfg.housekeepingTick  = 10ms;
    cfg.heartbeatTimeout  = 0ms;

    ServerSession  session(serverTransport, bridge, cfg);
    MockWireClient client(clientTransport);

    ASSERT_TRUE(session.start());
    ASSERT_TRUE(client.start());

    client.sendHello();
    ASSERT_TRUE(client.waitUntil([](const auto &msgs) { return hasMsgType(msgs, VSO_MSG_SNAPSHOT_END); }));
    client.takeMessages();

    dev->emitPeak(0.5f);
    sess->emitPeak(1.0f);

    ASSERT_TRUE(client.waitUntil([](const auto &msgs) { return hasMsgType(msgs, VSO_MSG_PEAK_BATCH); }));
    const auto msgs = client.takeMessages();

    bool foundBatch = false;
    for (const auto &m : msgs)
    {
        if (m.header.msg_type == VSO_MSG_PEAK_BATCH)
        {
            foundBatch = true;
            EXPECT_GE(m.body.peak_batch.count, 1u);
            EXPECT_LE(m.body.peak_batch.count, 2u);
        }
    }
    EXPECT_TRUE(foundBatch);

    // Orderly stop() must deliver SERVER_GOODBYE to the connected client before closing transport.
    session.stop();
    ASSERT_TRUE(client.waitUntil([](const auto &byeMsgs) { return hasMsgType(byeMsgs, VSO_MSG_SERVER_GOODBYE); }));
    client.stop();
}

TEST(ServerSessionTest, PingPongHeartbeatTimeoutAndRebootResync)
{
    auto mixer = std::make_shared<FakeVolumeMixer>();
    auto dev   = std::make_shared<FakeAudioDevice>("DAC", true);
    mixer->addFakeDevice("dac", dev);

    auto [serverTransport, clientTransport] = InMemoryTransport::createPair();
    auto bridge = std::make_shared<VmxBridge>(mixer);

    ServerSessionConfig cfg;
    cfg.defaultPeakPeriod = 60ms;
    cfg.heartbeatTimeout  = 120ms;
    cfg.housekeepingTick  = 15ms;

    ServerSession  session(serverTransport, bridge, cfg);
    MockWireClient client(clientTransport);

    ASSERT_TRUE(session.start());
    ASSERT_TRUE(client.start());

    // Command before handshake -> NACK(INVALID_STATE)
    {
        vso_message_t ping{};
        ping.header.msg_type             = VSO_MSG_PING;
        ping.body.ping_pong.timestamp_ms = 111u;
        client.send(ping);
        ASSERT_TRUE(client.waitUntil([](const auto &msgs) { return hasMsgType(msgs, VSO_MSG_NACK); }));
        EXPECT_EQ(client.takeMessages().back().body.ack.status, VSO_STATUS_ERR_INVALID_STATE);
    }

    // Handshake -> epoch 1
    client.sendHello();
    ASSERT_TRUE(client.waitUntil([](const auto &msgs) { return hasMsgType(msgs, VSO_MSG_SNAPSHOT_END); }));
    client.takeMessages();
    EXPECT_EQ(session.sessionEpoch(), 1u);

    // PING -> PONG echoes timestamp
    {
        vso_message_t ping{};
        ping.header.msg_type             = VSO_MSG_PING;
        ping.body.ping_pong.timestamp_ms = 0x11223344u;
        client.send(ping);
        ASSERT_TRUE(client.waitUntil([](const auto &msgs) { return hasMsgType(msgs, VSO_MSG_PONG); }));
        EXPECT_EQ(client.takeMessages().back().body.ping_pong.timestamp_ms, 0x11223344u);
    }

    // Unsolicited CLIENT_HELLO while Connected simulates STM32 reboot on open UART -> epoch 2
    client.sendHello(40u);
    ASSERT_TRUE(client.waitUntil([](const auto &msgs) { return hasMsgType(msgs, VSO_MSG_SNAPSHOT_END); }));
    {
        const auto msgs = client.takeMessages();
        EXPECT_EQ(msgs[0].header.msg_type, VSO_MSG_SERVER_HELLO);
        EXPECT_EQ(msgs[0].body.server_hello.session_epoch, 2u);
        EXPECT_EQ(msgs[0].body.server_hello.active_peak_period_ms, 40u);
        EXPECT_TRUE(mixer->waitPeakSamplingPeriod(40ms));
    }

    // Go silent -> heartbeat timeout transitions server to Disconnected and pauses peak sampling
    ASSERT_TRUE(mixer->waitPeakSamplingPeriod(0ms, 1000ms));
    EXPECT_FALSE(session.isSessionConnected());

    // Transport disconnect & reconnect -> fresh handshake -> epoch 3
    serverTransport->disconnect("client killed");
    serverTransport->connect();

    client.sendHello();
    ASSERT_TRUE(client.waitUntil([](const auto &msgs) { return hasMsgType(msgs, VSO_MSG_SNAPSHOT_END); }));
    EXPECT_TRUE(session.isSessionConnected());
    EXPECT_EQ(session.sessionEpoch(), 3u);

    session.stop();
    client.stop();
}
