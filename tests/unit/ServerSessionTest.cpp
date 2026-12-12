/**
 * @file ServerSessionTest.cpp
 * @brief Unit tests for `vmxdeck::server::ServerSession` and
 *        `vmxdeck::server::VmxBridge`.
 */

/* ==== Application Includes ================================================ */
#include "FakeVmx.h"
#include "MockWireClient.h"

/* ==== Library Includes ==================================================== */
#include <gtest/gtest.h>
#include <vmxdeck/mixer_host/MixerHost.h>
#include <vmxdeck/server/ServerSession.h>
#include <vmxdeck/server/VmxBridge.h>
#include <vmxdeck/server_transport/InMemoryTransport.h>
#include <vmxdeck/wire_protocol/codec.h>
#include <vmxdeck/wire_protocol/frame.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace
{

using namespace std::chrono_literals;
using vmxdeck::server::ServerSession;
using vmxdeck::server::ServerSessionConfig;
using vmxdeck::server::ServerSessionStatus;
using vmxdeck::server::SessionStatusKind;
using vmxdeck::server::VmxBridge;
using vmxdeck::server_transport::InMemoryTransport;
using vmxdeck::testing::FakeAudioDevice;
using vmxdeck::testing::FakeAudioSession;
using vmxdeck::testing::FakeVolumeMixer;
using vmxdeck::testing::MockWireClient;

/* ==== Internal Types ====================================================== */

struct SnapshotHandles
{
    uint16_t devHandle    = VMXDECK_INVALID_HANDLE;
    uint16_t sessHandle   = VMXDECK_INVALID_HANDLE;
    uint16_t roSessHandle = VMXDECK_INVALID_HANDLE;
};

/** @brief Collects a session's status reports, with a wait. */
class StatusLog
{
  public:
    std::function<void(const ServerSessionStatus &)> callback()
    {
        return [this](const ServerSessionStatus &status)
        {
            {
                const std::scoped_lock lock(m_mutex);
                m_statuses.push_back(status);
            }
            m_cv.notify_all();
        };
    }

    /** @brief Waits for @p count reports, then returns all of them. */
    std::vector<ServerSessionStatus> waitFor(
        size_t                    count,
        std::chrono::milliseconds timeout = 2s
    )
    {
        std::unique_lock lock(m_mutex);
        (void)m_cv.wait_for(
            lock, timeout, [this, count] { return m_statuses.size() >= count; }
        );
        return m_statuses;
    }

  private:
    std::mutex                       m_mutex;
    std::condition_variable          m_cv;
    std::vector<ServerSessionStatus> m_statuses;
};

/* ==== Forward Declarations ================================================ */

bool hasMsgType(const std::vector<vmxDeckMessage_t> &msgs, uint8_t type);
SnapshotHandles
extractSnapshotHandles(const std::vector<vmxDeckMessage_t> &msgs);
void verifySetDeviceVolume(
    MockWireClient                         &client,
    const std::shared_ptr<FakeAudioDevice> &pDev,
    uint16_t                                devHandle
);
void verifySetSessionMute(
    MockWireClient                          &client,
    const std::shared_ptr<FakeAudioSession> &pSess,
    uint16_t                                 sessHandle
);
void verifyUnsupportedSessionVolume(
    MockWireClient                          &client,
    const std::shared_ptr<FakeAudioSession> &pRoSess,
    uint16_t                                 roSessHandle
);
void verifyBackendFailureNack(
    MockWireClient                         &client,
    const std::shared_ptr<FakeAudioDevice> &pDev,
    uint16_t                                devHandle
);
void verifyUnknownHandleNack(MockWireClient &client);
void verifySessionRemoval(
    MockWireClient                         &client,
    const std::shared_ptr<FakeAudioDevice> &pDev,
    uint16_t                                sessHandle
);
void verifyPeakBatchMessages(const std::vector<vmxDeckMessage_t> &msgs);

/* ==== Static Function Implementations ===================================== */

bool
hasMsgType
(
    const std::vector<vmxDeckMessage_t> &msgs,
    uint8_t                              type
)
{
    return std::ranges::any_of(
        msgs, [type](const vmxDeckMessage_t &msg)
        { return msg.header.msgType == type; }
    );
}

SnapshotHandles
extractSnapshotHandles
(
    const std::vector<vmxDeckMessage_t> &msgs
)
{
    SnapshotHandles handles;
    for (const auto &m : msgs)
    {
        if (m.header.msgType == VMXDECK_MSG_DEVICE_ADDED)
        {
            handles.devHandle = m.body.deviceAdded.deviceHandle;
        }
        else if (m.header.msgType == VMXDECK_MSG_SESSION_ADDED)
        {
            if (std::string(m.body.sessionAdded.name) == "Music")
            {
                handles.sessHandle = m.body.sessionAdded.sessionHandle;
            }
            else if (std::string(m.body.sessionAdded.name) == "Restricted")
            {
                handles.roSessHandle = m.body.sessionAdded.sessionHandle;
            }
        }
    }
    return handles;
}

void
verifySetDeviceVolume
(
    MockWireClient                         &client,
    const std::shared_ptr<FakeAudioDevice> &pDev,
    uint16_t                                devHandle
)
{
    vmxDeckMessage_t cmd{};
    cmd.header.msgType        = VMXDECK_MSG_SET_DEVICE_VOLUME;
    cmd.body.setVolume.handle = devHandle;
    cmd.body.setVolume.volume = vmxDeckUq115FromFloat(0.25F);
    const uint8_t seq         = client.send(cmd);

    ASSERT_TRUE(client.waitUntil(
        [](const auto &msgs)
        {
            return hasMsgType(msgs, VMXDECK_MSG_ACK) &&
                   hasMsgType(msgs, VMXDECK_MSG_DEVICE_UPDATED);
        }
    ));

    bool bSawAck = false;
    bool bSawUpd = false;
    for (const auto &m : client.takeMessages())
    {
        if (m.header.msgType == VMXDECK_MSG_ACK && m.body.ack.refSeq == seq)
        {
            EXPECT_EQ(m.body.ack.status, VMXDECK_STATUS_OK);
            bSawAck = true;
        }
        else if (m.header.msgType == VMXDECK_MSG_DEVICE_UPDATED)
        {
            EXPECT_EQ(m.body.deviceUpdated.deviceHandle, devHandle);
            EXPECT_EQ(m.body.deviceUpdated.fieldMask, VMXDECK_DEV_FIELD_VOLUME);
            EXPECT_EQ(
                m.body.deviceUpdated.volume, vmxDeckUq115FromFloat(0.25F)
            );
            bSawUpd = true;
        }
    }
    EXPECT_TRUE(bSawAck);
    EXPECT_TRUE(bSawUpd);
    EXPECT_FLOAT_EQ(pDev->getVolume(), 0.25F);
}

void
verifySetSessionMute
(
    MockWireClient                          &client,
    const std::shared_ptr<FakeAudioSession> &pSess,
    uint16_t                                 sessHandle
)
{
    vmxDeckMessage_t cmd{};
    cmd.header.msgType        = VMXDECK_MSG_SET_SESSION_MUTE;
    cmd.body.setMute.handle   = sessHandle;
    cmd.body.setMute.bIsMuted = 1U;
    const uint8_t seq         = client.send(cmd);

    ASSERT_TRUE(client.waitUntil(
        [](const auto &msgs)
        {
            return hasMsgType(msgs, VMXDECK_MSG_ACK) &&
                   hasMsgType(msgs, VMXDECK_MSG_SESSION_UPDATED);
        }
    ));

    bool bSawAck = false;
    for (const auto &m : client.takeMessages())
    {
        if (m.header.msgType == VMXDECK_MSG_ACK && m.body.ack.refSeq == seq)
        {
            bSawAck = true;
        }
    }
    EXPECT_TRUE(bSawAck);
    EXPECT_TRUE(pSess->isMuted());
}

void
verifyUnsupportedSessionVolume
(
    MockWireClient                          &client,
    const std::shared_ptr<FakeAudioSession> &pRoSess,
    uint16_t                                 roSessHandle
)
{
    vmxDeckMessage_t cmd{};
    cmd.header.msgType        = VMXDECK_MSG_SET_SESSION_VOLUME;
    cmd.body.setVolume.handle = roSessHandle;
    cmd.body.setVolume.volume = vmxDeckUq115FromFloat(0.1F);
    const uint8_t seq         = client.send(cmd);

    ASSERT_TRUE(client.waitUntil(
        [](const auto &msgs) { return hasMsgType(msgs, VMXDECK_MSG_NACK); }
    ));
    const auto msgs = client.takeMessages();
    ASSERT_EQ(msgs.size(), 1U);
    EXPECT_EQ(msgs[0].body.ack.refSeq, seq);
    EXPECT_EQ(msgs[0].body.ack.status, VMXDECK_STATUS_ERR_UNSUPPORTED);
    EXPECT_FLOAT_EQ(pRoSess->getVolume(), 1.0F);
}

void
verifyBackendFailureNack
(
    MockWireClient                         &client,
    const std::shared_ptr<FakeAudioDevice> &pDev,
    uint16_t                                devHandle
)
{
    pDev->setFailBackend(true);
    vmxDeckMessage_t cmd{};
    cmd.header.msgType        = VMXDECK_MSG_SET_DEVICE_MUTE;
    cmd.body.setMute.handle   = devHandle;
    cmd.body.setMute.bIsMuted = 1U;
    client.send(cmd);

    ASSERT_TRUE(client.waitUntil(
        [](const auto &msgs) { return hasMsgType(msgs, VMXDECK_MSG_NACK); }
    ));
    const auto msgs = client.takeMessages();
    EXPECT_EQ(msgs.back().body.ack.status, VMXDECK_STATUS_ERR_BACKEND_FAILED);
    pDev->setFailBackend(false);
}

void
verifyUnknownHandleNack
(
    MockWireClient &client
)
{
    vmxDeckMessage_t cmd{};
    cmd.header.msgType        = VMXDECK_MSG_SET_DEVICE_VOLUME;
    cmd.body.setVolume.handle = 9999U;
    cmd.body.setVolume.volume = VMXDECK_UQ1_15_ONE;
    client.send(cmd);

    ASSERT_TRUE(client.waitUntil(
        [](const auto &msgs) { return hasMsgType(msgs, VMXDECK_MSG_NACK); }
    ));
    const auto msgs = client.takeMessages();
    EXPECT_EQ(msgs.back().body.ack.status, VMXDECK_STATUS_ERR_NOT_FOUND);
}

void
verifySessionRemoval
(
    MockWireClient                         &client,
    const std::shared_ptr<FakeAudioDevice> &pDev,
    uint16_t                                sessHandle
)
{
    pDev->removeFakeSession("music");
    ASSERT_TRUE(client.waitUntil(
        [](const auto &msgs)
        { return hasMsgType(msgs, VMXDECK_MSG_SESSION_REMOVED); }
    ));
    const auto msgs = client.takeMessages();
    EXPECT_EQ(msgs.back().body.sessionRemoved.sessionHandle, sessHandle);
}

void
verifyPeakBatchMessages
(
    const std::vector<vmxDeckMessage_t> &msgs
)
{
    bool bFoundBatch = false;
    for (const auto &m : msgs)
    {
        if (m.header.msgType == VMXDECK_MSG_PEAK_BATCH)
        {
            bFoundBatch = true;
            EXPECT_GE(m.body.peakBatch.count, 1U);
            EXPECT_LE(m.body.peakBatch.count, 2U);
        }
    }
    EXPECT_TRUE(bFoundBatch);
}

} // namespace

/* ==== Tests =============================================================== */

TEST(
    ServerSessionTest,
    ClearingBridgeCallbackWaitsForInFlightEvent
)
{
    // Regression: ServerSession::stop() clears the bridge callback and may then
    // be destroyed. setEventCallback() must not return while a vmx
    // notification thread is still inside the previous callback, or that
    // thread runs on a destroyed ServerSession (TSan heap-use-after-free).
    const auto pMixer = std::make_shared<FakeVolumeMixer>();
    const auto pDev =
        std::make_shared<FakeAudioDevice>("Speakers", true, 0.5F, false);
    pMixer->addFakeDevice("d1", pDev);

    const auto pBridge = std::make_shared<VmxBridge>(
        std::make_shared<vmxdeck::mixer_host::MixerHost>(pMixer)
    );
    pBridge->start();

    std::mutex              gateMutex;
    std::condition_variable gateCv;
    bool                    bEntered = false;
    bool                    bRelease = false;
    std::atomic<bool>       bCallbackDone{false};
    pBridge->setEventCallback(
        [&](const vmxDeckMessage_t &)
        {
            std::unique_lock<std::mutex> lock(gateMutex);
            if (bEntered)
            {
                return; // Only the first event is held open.
            }
            bEntered = true;
            gateCv.notify_all();
            gateCv.wait(lock, [&] { return bRelease; });
            bCallbackDone.store(true);
        }
    );

    std::thread emitter([&] { pDev->emitVolume(0.25F); });
    {
        std::unique_lock<std::mutex> lock(gateMutex);
        ASSERT_TRUE(gateCv.wait_for(lock, 2s, [&] { return bEntered; }));
    }

    std::atomic<bool> bCleared{false};
    std::thread       clearer(
        [&]
        {
            pBridge->setEventCallback(nullptr);
            bCleared.store(true);
        }
    );

    std::this_thread::sleep_for(100ms);
    EXPECT_FALSE(bCleared.load())
        << "setEventCallback(nullptr) returned while a callback was running";

    {
        const std::scoped_lock lock(gateMutex);
        bRelease = true;
    }
    gateCv.notify_all();
    clearer.join();
    emitter.join();

    EXPECT_TRUE(bCallbackDone.load());
    EXPECT_TRUE(bCleared.load());
    pBridge->stop();
}

TEST(
    ServerSessionTest,
    HandshakeAndFullSnapshotWithSingleByteChunking
)
{
    const auto pMixer = std::make_shared<FakeVolumeMixer>();
    const auto pDev1 =
        std::make_shared<FakeAudioDevice>("Speakers", true, 0.5F, false);
    const auto pDev2 =
        std::make_shared<FakeAudioDevice>("Headphones", false, 1.0F, true);
    const auto pSess1 =
        std::make_shared<FakeAudioSession>("Spotify", 1001U, 0.75F, false);
    const auto pSess2 =
        std::make_shared<FakeAudioSession>("Chrome", 2002U, 0.25F, true);
    pDev1->addFakeSession("s1", pSess1);
    pDev2->addFakeSession("s2", pSess2);
    pMixer->addFakeDevice("d1", pDev1);
    pMixer->addFakeDevice("d2", pDev2);

    auto [pServerTransport, pClientTransport] = InMemoryTransport::createPair();
    pServerTransport->setMaxReceiveChunkSize(
        1U
    ); // Stress streaming COBS RX on server

    const auto pBridge = std::make_shared<VmxBridge>(
        std::make_shared<vmxdeck::mixer_host::MixerHost>(pMixer)
    );
    ServerSessionConfig cfg;
    cfg.defaultPeakPeriod = 80ms;
    cfg.heartbeatTimeout  = 0ms;

    ServerSession  session(pServerTransport, pBridge, cfg);
    MockWireClient client(pClientTransport);

    ASSERT_TRUE(session.start());
    ASSERT_TRUE(client.start());

    // Peak sampling must remain paused until CLIENT_HELLO completes.
    EXPECT_FALSE(session.isSessionConnected());
    EXPECT_EQ(pMixer->lastPeakSamplingPeriod(), 0ms);

    client.sendHello();
    ASSERT_TRUE(
        client.waitUntil([](const auto &msgs)
                         { return hasMsgType(msgs, VMXDECK_MSG_SNAPSHOT_END); })
    );

    EXPECT_TRUE(session.isSessionConnected());
    EXPECT_EQ(session.sessionEpoch(), 1U);
    EXPECT_TRUE(pMixer->waitPeakSamplingPeriod(80ms));

    const auto msgs = client.takeMessages();
    ASSERT_EQ(msgs.size(),
              7U); // SERVER_HELLO, SNAPSHOT_BEGIN, 2x DEV_ADDED,
                   // 2x SESS_ADDED, SNAPSHOT_END

    EXPECT_EQ(msgs[0].header.msgType, VMXDECK_MSG_SERVER_HELLO);
    EXPECT_EQ(msgs[0].body.serverHello.sessionEpoch, 1U);
    EXPECT_EQ(msgs[0].body.serverHello.activePeakPeriodMs, 80U);

    EXPECT_EQ(msgs[1].header.msgType, VMXDECK_MSG_SNAPSHOT_BEGIN);
    EXPECT_EQ(msgs[1].body.snapshotBegin.deviceCount, 2U);
    EXPECT_EQ(msgs[1].body.snapshotBegin.sessionCount, 2U);

    EXPECT_EQ(msgs[2].header.msgType, VMXDECK_MSG_DEVICE_ADDED);
    EXPECT_EQ(msgs[3].header.msgType, VMXDECK_MSG_DEVICE_ADDED);
    EXPECT_EQ(msgs[4].header.msgType, VMXDECK_MSG_SESSION_ADDED);
    EXPECT_EQ(msgs[5].header.msgType, VMXDECK_MSG_SESSION_ADDED);
    EXPECT_EQ(msgs[6].header.msgType, VMXDECK_MSG_SNAPSHOT_END);
    EXPECT_EQ(
        msgs[6].body.snapshotEnd.snapshotId,
        msgs[1].body.snapshotBegin.snapshotId
    );

    session.stop();
    client.stop();
}

TEST(
    ServerSessionTest,
    LiveDeltasAndClientCommandsWithAckNack
)
{
    const auto pMixer = std::make_shared<FakeVolumeMixer>();
    const auto pDev =
        std::make_shared<FakeAudioDevice>("Speakers", true, 0.5F, false);
    const auto pSess = std::make_shared<FakeAudioSession>(
        "Music", 4242U, 0.5F, false, vmx::AudioSession::ControlCapability::Full
    );
    const auto pRoSess = std::make_shared<FakeAudioSession>(
        "Restricted", 5555U, 1.0F, false,
        vmx::AudioSession::ControlCapability::PendingAuthorization
    );
    pDev->addFakeSession("music", pSess);
    pDev->addFakeSession("restricted", pRoSess);
    pMixer->addFakeDevice("spk", pDev);

    auto [pServerTransport, pClientTransport] = InMemoryTransport::createPair();
    const auto pBridge                        = std::make_shared<VmxBridge>(
        std::make_shared<vmxdeck::mixer_host::MixerHost>(pMixer)
    );
    ServerSessionConfig cfg;
    cfg.defaultPeakPeriod = 0ms;
    cfg.heartbeatTimeout  = 0ms;

    ServerSession  session(pServerTransport, pBridge, cfg);
    MockWireClient client(pClientTransport);

    ASSERT_TRUE(session.start());
    ASSERT_TRUE(client.start());

    client.sendHello();
    ASSERT_TRUE(
        client.waitUntil([](const auto &msgs)
                         { return hasMsgType(msgs, VMXDECK_MSG_SNAPSHOT_END); })
    );

    const SnapshotHandles handles =
        extractSnapshotHandles(client.takeMessages());
    ASSERT_NE(handles.devHandle, VMXDECK_INVALID_HANDLE);
    ASSERT_NE(handles.sessHandle, VMXDECK_INVALID_HANDLE);
    ASSERT_NE(handles.roSessHandle, VMXDECK_INVALID_HANDLE);

    // 1. SET_DEVICE_VOLUME -> ACK + live DEVICE_UPDATED delta
    verifySetDeviceVolume(client, pDev, handles.devHandle);

    // 2. SET_SESSION_MUTE on Full session -> ACK + live SESSION_UPDATED
    verifySetSessionMute(client, pSess, handles.sessHandle);

    // 3. SET_SESSION_VOLUME on PendingAuthorization session ->
    //    NACK(UNSUPPORTED)
    verifyUnsupportedSessionVolume(client, pRoSess, handles.roSessHandle);

    // 4. Backend failure -> NACK(BACKEND_FAILED)
    verifyBackendFailureNack(client, pDev, handles.devHandle);

    // 5. Unknown handle -> NACK(NOT_FOUND)
    verifyUnknownHandleNack(client);

    // 6. Session removal emits SESSION_REMOVED
    verifySessionRemoval(client, pDev, handles.sessHandle);

    session.stop();
    client.stop();
}

TEST(
    ServerSessionTest,
    PeakBatchCoalescing
)
{
    const auto pMixer = std::make_shared<FakeVolumeMixer>();
    const auto pDev   = std::make_shared<FakeAudioDevice>("Speakers", true);
    const auto pSess  = std::make_shared<FakeAudioSession>("Player", 777U);
    pDev->addFakeSession("p1", pSess);
    pMixer->addFakeDevice("d1", pDev);

    auto [pServerTransport, pClientTransport] = InMemoryTransport::createPair();
    const auto pBridge                        = std::make_shared<VmxBridge>(
        std::make_shared<vmxdeck::mixer_host::MixerHost>(pMixer)
    );

    ServerSessionConfig cfg;
    cfg.defaultPeakPeriod = 30ms;
    cfg.housekeepingTick  = 10ms;
    cfg.heartbeatTimeout  = 0ms;

    ServerSession  session(pServerTransport, pBridge, cfg);
    MockWireClient client(pClientTransport);

    ASSERT_TRUE(session.start());
    ASSERT_TRUE(client.start());

    client.sendHello();
    ASSERT_TRUE(
        client.waitUntil([](const auto &msgs)
                         { return hasMsgType(msgs, VMXDECK_MSG_SNAPSHOT_END); })
    );
    client.takeMessages();

    pDev->emitPeak(0.5F);
    pSess->emitPeak(1.0F);

    ASSERT_TRUE(
        client.waitUntil([](const auto &msgs)
                         { return hasMsgType(msgs, VMXDECK_MSG_PEAK_BATCH); })
    );
    verifyPeakBatchMessages(client.takeMessages());

    // Orderly stop() must deliver SERVER_GOODBYE to the connected client
    // before closing transport.
    session.stop();
    ASSERT_TRUE(client.waitUntil(
        [](const auto &byeMsgs)
        { return hasMsgType(byeMsgs, VMXDECK_MSG_SERVER_GOODBYE); }
    ));
    client.stop();
}

TEST(
    ServerSessionTest,
    PingPongHeartbeatTimeoutAndRebootResync
)
{
    const auto pMixer = std::make_shared<FakeVolumeMixer>();
    const auto pDev   = std::make_shared<FakeAudioDevice>("DAC", true);
    pMixer->addFakeDevice("dac", pDev);

    auto [pServerTransport, pClientTransport] = InMemoryTransport::createPair();
    const auto pBridge                        = std::make_shared<VmxBridge>(
        std::make_shared<vmxdeck::mixer_host::MixerHost>(pMixer)
    );

    ServerSessionConfig cfg;
    cfg.defaultPeakPeriod = 60ms;
    cfg.heartbeatTimeout  = 400ms;
    cfg.housekeepingTick  = 20ms;

    ServerSession  session(pServerTransport, pBridge, cfg);
    MockWireClient client(pClientTransport);

    ASSERT_TRUE(session.start());
    ASSERT_TRUE(client.start());

    // Command before handshake -> NACK(INVALID_STATE)
    {
        vmxDeckMessage_t ping{};
        ping.header.msgType            = VMXDECK_MSG_PING;
        ping.body.pingPong.timestampMs = 111U;
        client.send(ping);
        ASSERT_TRUE(client.waitUntil(
            [](const auto &msgs) { return hasMsgType(msgs, VMXDECK_MSG_NACK); }
        ));
        EXPECT_EQ(
            client.takeMessages().back().body.ack.status,
            VMXDECK_STATUS_ERR_INVALID_STATE
        );
    }

    // Handshake -> epoch 1
    client.sendHello();
    ASSERT_TRUE(
        client.waitUntil([](const auto &msgs)
                         { return hasMsgType(msgs, VMXDECK_MSG_SNAPSHOT_END); })
    );
    client.takeMessages();
    EXPECT_EQ(session.sessionEpoch(), 1U);

    // PING -> PONG echoes timestamp
    {
        vmxDeckMessage_t ping{};
        ping.header.msgType            = VMXDECK_MSG_PING;
        ping.body.pingPong.timestampMs = 0x11223344U;
        client.send(ping);
        ASSERT_TRUE(client.waitUntil(
            [](const auto &msgs) { return hasMsgType(msgs, VMXDECK_MSG_PONG); }
        ));
        EXPECT_EQ(
            client.takeMessages().back().body.pingPong.timestampMs, 0x11223344U
        );
    }

    // Unsolicited CLIENT_HELLO while Connected simulates STM32 reboot on open
    // UART -> epoch 2
    client.sendHello(40U);
    ASSERT_TRUE(
        client.waitUntil([](const auto &msgs)
                         { return hasMsgType(msgs, VMXDECK_MSG_SNAPSHOT_END); })
    );
    {
        const auto msgs = client.takeMessages();
        EXPECT_EQ(msgs[0].header.msgType, VMXDECK_MSG_SERVER_HELLO);
        EXPECT_EQ(msgs[0].body.serverHello.sessionEpoch, 2U);
        EXPECT_EQ(msgs[0].body.serverHello.activePeakPeriodMs, 40U);
        EXPECT_TRUE(pMixer->waitPeakSamplingPeriod(40ms));
    }

    // Go silent -> heartbeat timeout transitions server to Disconnected and
    // pauses peak sampling
    ASSERT_TRUE(pMixer->waitPeakSamplingPeriod(0ms, 2000ms));
    EXPECT_FALSE(session.isSessionConnected());

    // Transport disconnect & reconnect -> fresh handshake -> epoch 3
    pServerTransport->disconnect("client killed");
    pServerTransport->connect();

    client.sendHello();
    ASSERT_TRUE(
        client.waitUntil([](const auto &msgs)
                         { return hasMsgType(msgs, VMXDECK_MSG_SNAPSHOT_END); })
    );
    EXPECT_TRUE(session.isSessionConnected());
    EXPECT_EQ(session.sessionEpoch(), 3U);

    session.stop();
    client.stop();
}

TEST(
    ServerSessionTest,
    DynamicDeviceAndSessionObserverDeltas
)
{
    const auto pMixer = std::make_shared<FakeVolumeMixer>();
    const auto pDev1 =
        std::make_shared<FakeAudioDevice>("Speakers", true, 0.8F, false);
    const auto pSess1 =
        std::make_shared<FakeAudioSession>("Music", 1111U, 0.6F, false);
    pDev1->addFakeSession("music", pSess1);
    pMixer->addFakeDevice("spk", pDev1);

    auto [pServerTransport, pClientTransport] = InMemoryTransport::createPair();
    const auto pBridge                        = std::make_shared<VmxBridge>(
        std::make_shared<vmxdeck::mixer_host::MixerHost>(pMixer)
    );
    ServerSessionConfig cfg;
    cfg.defaultPeakPeriod = 0ms;
    cfg.heartbeatTimeout  = 0ms;

    ServerSession  session(pServerTransport, pBridge, cfg);
    MockWireClient client(pClientTransport);
    ASSERT_TRUE(session.start());
    ASSERT_TRUE(client.start());

    client.sendHello();
    ASSERT_TRUE(
        client.waitUntil([](const auto &msgs)
                         { return hasMsgType(msgs, VMXDECK_MSG_SNAPSHOT_END); })
    );
    client.takeMessages();

    // 1. Dynamically add a 2nd device and a 2nd session.
    const auto pDev2 =
        std::make_shared<FakeAudioDevice>("HDMI", false, 0.5F, false);
    pMixer->addFakeDevice("hdmi", pDev2);
    ASSERT_TRUE(
        client.waitUntil([](const auto &msgs)
                         { return hasMsgType(msgs, VMXDECK_MSG_DEVICE_ADDED); })
    );
    const auto     devAddMsgs = client.takeMessages();
    const uint16_t dev2Handle = devAddMsgs.back().body.deviceAdded.deviceHandle;

    const auto pSess2 =
        std::make_shared<FakeAudioSession>("Browser", 2222U, 0.9F, false);
    pDev2->addFakeSession("browser", pSess2);
    ASSERT_TRUE(client.waitUntil(
        [](const auto &msgs)
        { return hasMsgType(msgs, VMXDECK_MSG_SESSION_ADDED); }
    ));
    const auto     sessAddMsgs = client.takeMessages();
    const uint16_t sess2Handle =
        sessAddMsgs.back().body.sessionAdded.sessionHandle;

    // 2. Emit device deltas covering mute, name, state, and default flags.
    pDev2->emitMute(true);
    pDev2->emitName("HDMI Out");
    pDev2->emitState(vmx::AudioDevice::State::Unplugged);
    pDev2->emitDefault(true);

    ASSERT_TRUE(client.waitUntil(
        [dev2Handle](const auto &msgs)
        {
            uint16_t mask = 0U;
            for (const auto &m : msgs)
            {
                if (m.header.msgType == VMXDECK_MSG_DEVICE_UPDATED &&
                    m.body.deviceUpdated.deviceHandle == dev2Handle)
                {
                    mask = static_cast<uint16_t>(
                        mask | m.body.deviceUpdated.fieldMask
                    );
                }
            }
            const auto want = static_cast<uint16_t>(
                static_cast<unsigned int>(VMXDECK_DEV_FIELD_MUTE) |
                static_cast<unsigned int>(VMXDECK_DEV_FIELD_NAME) |
                static_cast<unsigned int>(VMXDECK_DEV_FIELD_STATE) |
                static_cast<unsigned int>(VMXDECK_DEV_FIELD_DEFAULT)
            );
            return (mask & want) == want;
        }
    ));
    client.takeMessages();

    // 3. Emit session deltas covering name, state, volume, and capability.
    pSess2->emitName("Firefox");
    pSess2->emitState(vmx::AudioSession::State::Inactive);
    pSess2->emitVolume(0.35F);
    pSess2->emitControlCapability(
        vmx::AudioSession::ControlCapability::PendingAuthorization
    );

    ASSERT_TRUE(client.waitUntil(
        [sess2Handle](const auto &msgs)
        {
            uint16_t mask = 0U;
            for (const auto &m : msgs)
            {
                if (m.header.msgType == VMXDECK_MSG_SESSION_UPDATED &&
                    m.body.sessionUpdated.sessionHandle == sess2Handle)
                {
                    mask = static_cast<uint16_t>(
                        mask | m.body.sessionUpdated.fieldMask
                    );
                }
            }
            const auto want = static_cast<uint16_t>(
                static_cast<unsigned int>(VMXDECK_SESS_FIELD_NAME) |
                static_cast<unsigned int>(VMXDECK_SESS_FIELD_STATE) |
                static_cast<unsigned int>(VMXDECK_SESS_FIELD_VOLUME) |
                static_cast<unsigned int>(VMXDECK_SESS_FIELD_CONTROL_CAPABILITY)
            );
            return (mask & want) == want;
        }
    ));
    client.takeMessages();

    // 4. Remove the 2nd device -> DEVICE_REMOVED delta emitted.
    pMixer->removeFakeDevice("hdmi");
    ASSERT_TRUE(client.waitUntil(
        [dev2Handle](const auto &msgs)
        {
            return std::ranges::any_of(
                msgs,
                [dev2Handle](const vmxDeckMessage_t &m)
                {
                    return m.header.msgType == VMXDECK_MSG_DEVICE_REMOVED &&
                           m.body.deviceRemoved.deviceHandle == dev2Handle;
                }
            );
        }
    ));

    session.stop();
    client.stop();
}

TEST(
    ServerSessionTest,
    ReportsLinkAndHandshakeStatus
)
{
    const auto pMixer = std::make_shared<FakeVolumeMixer>();
    pMixer->addFakeDevice(
        "d1", std::make_shared<FakeAudioDevice>("Speakers", true)
    );
    auto [pServerTransport, pClientTransport] = InMemoryTransport::createPair();
    const auto pBridge                        = std::make_shared<VmxBridge>(
        std::make_shared<vmxdeck::mixer_host::MixerHost>(pMixer)
    );

    StatusLog           statusLog;
    ServerSessionConfig cfg;
    cfg.housekeepingTick = 5ms;
    cfg.heartbeatTimeout = 250ms;
    cfg.statusCallback   = statusLog.callback();

    ServerSession  session(pServerTransport, pBridge, cfg);
    MockWireClient client(pClientTransport);
    ASSERT_TRUE(session.start());
    ASSERT_TRUE(client.start());

    auto statuses = statusLog.waitFor(1U);
    ASSERT_EQ(statuses.size(), 1U);
    EXPECT_EQ(statuses[0].kind, SessionStatusKind::LinkUp);
    EXPECT_EQ(statuses[0].endpoint, pServerTransport->endpointDescription());

    client.sendHello();
    statuses = statusLog.waitFor(2U);
    ASSERT_EQ(statuses.size(), 2U);
    EXPECT_EQ(statuses[1].kind, SessionStatusKind::SessionOpened);
    EXPECT_EQ(statuses[1].epoch, 1U);

    client.sendHello(); // a re-handshake reports the new epoch
    statuses = statusLog.waitFor(3U);
    ASSERT_EQ(statuses.size(), 3U);
    EXPECT_EQ(statuses[2].kind, SessionStatusKind::SessionOpened);
    EXPECT_EQ(statuses[2].epoch, 2U);

    // Silence ends the session but not the link.
    statuses = statusLog.waitFor(4U);
    ASSERT_EQ(statuses.size(), 4U);
    EXPECT_EQ(statuses[3].kind, SessionStatusKind::SessionClosed);
    EXPECT_EQ(statuses[3].reason, "heartbeat timeout");

    pClientTransport->disconnect("unplugged");
    statuses = statusLog.waitFor(5U);
    ASSERT_EQ(statuses.size(), 5U);
    EXPECT_EQ(statuses[4].kind, SessionStatusKind::LinkDown);
    EXPECT_EQ(statuses[4].reason, "unplugged");

    // A live session closes before its link goes down.
    pClientTransport->connect();
    client.sendHello();
    statuses = statusLog.waitFor(7U);
    ASSERT_EQ(statuses.size(), 7U);
    EXPECT_EQ(statuses[5].kind, SessionStatusKind::LinkUp);
    EXPECT_EQ(statuses[6].epoch, 3U);
    pClientTransport->disconnect("unplugged again");
    statuses = statusLog.waitFor(9U);
    ASSERT_EQ(statuses.size(), 9U);
    EXPECT_EQ(statuses[7].kind, SessionStatusKind::SessionClosed);
    EXPECT_EQ(statuses[7].reason, "transport disconnected: unplugged again");
    EXPECT_EQ(statuses[8].kind, SessionStatusKind::LinkDown);

    session.stop();
    client.stop();
    EXPECT_EQ(statusLog.waitFor(10U, 50ms).size(), 9U)
        << "stop() reports nothing";
}
