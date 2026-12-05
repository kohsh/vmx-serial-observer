#include <gtest/gtest.h>

#include "FakeVmx.h"

#include <vso/server/ServerSession.h>
#include <vso/server/VmxBridge.h>
#include <vso/server_test_client/ClientModel.h>
#include <vso/server_transport/InMemoryTransport.h>

#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

namespace
{

using namespace std::chrono_literals;
using vso::server::ServerSession;
using vso::server::ServerSessionConfig;
using vso::server::VmxBridge;
using vso::server_test_client::ClientCallbacks;
using vso::server_test_client::ClientModel;
using vso::server_test_client::ClientModelConfig;
using vso::server_test_client::ClientSnapshot;
using vso::server_test_client::ClientState;
using vso::testing::FakeAudioDevice;
using vso::testing::FakeAudioSession;
using vso::testing::FakeVolumeMixer;
using vso::server_transport::InMemoryTransport;

struct ClientWaiter
{
    std::mutex              mutex;
    std::condition_variable cv;
    int                     updates = 0;

    void notify()
    {
        {
            std::lock_guard<std::mutex> lock(mutex);
            updates++;
        }
        cv.notify_all();
    }

    bool waitUntil(
        const ClientModel                       &model,
        const std::function<bool(const ClientSnapshot &)> &pred,
        std::chrono::milliseconds                timeout = 2000ms)
    {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        while (true)
        {
            if (pred(model.snapshot()))
            {
                return true;
            }
            std::unique_lock<std::mutex> lock(mutex);
            const int seen = updates;
            if (!cv.wait_until(lock, deadline, [&]() { return updates != seen; }))
            {
                return pred(model.snapshot());
            }
        }
    }
};

} // namespace

TEST(ClientModelTest, EndToEndSnapshotCommandsPeaksAndReconnect)
{
    auto mixer = std::make_shared<FakeVolumeMixer>();
    auto dev   = std::make_shared<FakeAudioDevice>("Studio Monitors", true, 0.75f, false);
    auto sess  = std::make_shared<FakeAudioSession>("DAW", 8888u, 0.50f, false);
    dev->addFakeSession("daw-1", sess);
    mixer->addFakeDevice("monitors", dev);

    auto [serverTransport, clientTransport] = InMemoryTransport::createPair();
    serverTransport->setMaxReceiveChunkSize(1u);
    clientTransport->setMaxReceiveChunkSize(1u);

    auto bridge = std::make_shared<VmxBridge>(mixer);

    ServerSessionConfig srvCfg;
    srvCfg.defaultPeakPeriod = 30ms;
    srvCfg.housekeepingTick  = 10ms;
    srvCfg.heartbeatTimeout  = 0ms;

    ClientModelConfig cliCfg;
    cliCfg.requestedPeakPeriodMs = 30u;
    cliCfg.pingInterval          = 0ms;
    cliCfg.heartbeatTimeout      = 0ms;
    cliCfg.housekeepingTick      = 10ms;

    ServerSession server(serverTransport, bridge, srvCfg);
    ClientModel   client(clientTransport, cliCfg);
    ClientWaiter  waiter;

    client.setCallbacks(ClientCallbacks{
        .onStateChanged     = [&waiter](ClientState) { waiter.notify(); },
        .onModelUpdated     = [&waiter]() { waiter.notify(); },
        .onSnapshotComplete = [&waiter](uint32_t, size_t, size_t) { waiter.notify(); },
        .onProtocolEvent    = [&waiter](const auto &) { waiter.notify(); }});

    ASSERT_TRUE(server.start());
    ASSERT_TRUE(client.start());

    // 1. Handshake + Snapshot mirror
    ASSERT_TRUE(waiter.waitUntil(client, [](const ClientSnapshot &s)
    {
        return s.state == ClientState::Connected && s.stats.snapshotsCompleted >= 1u;
    }));

    auto snap = client.snapshot();
    EXPECT_EQ(snap.stats.sessionEpoch, 1u);
    ASSERT_EQ(snap.devices.size(), 1u);
    ASSERT_EQ(snap.sessions.size(), 1u);
    EXPECT_EQ(snap.devices[0].name, "Studio Monitors");
    EXPECT_TRUE(snap.devices[0].isDefault);
    EXPECT_EQ(snap.devices[0].volume, vso_uq1_15_from_float(0.75f));
    EXPECT_EQ(snap.sessions[0].name, "DAW");
    EXPECT_EQ(snap.sessions[0].processId, 8888u);
    EXPECT_EQ(snap.sessions[0].deviceHandle, snap.devices[0].handle);

    const uint16_t devHandle  = snap.devices[0].handle;
    const uint16_t sessHandle = snap.sessions[0].handle;

    // 2. Client commands -> Server -> VMX -> ACK + live delta back to ClientModel
    ASSERT_TRUE(client.setDeviceVolume(devHandle, 0.25f));
    ASSERT_TRUE(client.setSessionMute(sessHandle, true));

    ASSERT_TRUE(waiter.waitUntil(client, [](const ClientSnapshot &s)
    {
        return s.stats.acksReceived >= 2u &&
               !s.devices.empty() &&
               s.devices[0].volume == vso_uq1_15_from_float(0.25f) &&
               !s.sessions.empty() &&
               s.sessions[0].isMuted;
    }));

    // 3. Peak batch propagation
    dev->emitPeak(0.5f);
    sess->emitPeak(1.0f);
    ASSERT_TRUE(waiter.waitUntil(client, [](const ClientSnapshot &s)
    {
        return s.stats.peakBatchesRx >= 1u &&
               !s.devices.empty() &&
               s.devices[0].peak == vso_uq1_15_from_float(0.5f) &&
               !s.sessions.empty() &&
               s.sessions[0].peak == VSO_UQ1_15_ONE;
    }));

    // 4. Unsolicited re-handshake (simulated MCU reboot) -> epoch 2
    ASSERT_TRUE(client.rehandshake());
    ASSERT_TRUE(waiter.waitUntil(client, [](const ClientSnapshot &s)
    {
        return s.state == ClientState::Connected && s.stats.sessionEpoch == 2u;
    }));

    // 5. Simulated transport disconnect & reconnect -> epoch 3
    serverTransport->disconnect("unplugged");
    ASSERT_TRUE(waiter.waitUntil(client, [](const ClientSnapshot &s)
    {
        return s.state == ClientState::Disconnected && s.devices.empty();
    }));

    serverTransport->connect();
    ASSERT_TRUE(waiter.waitUntil(client, [](const ClientSnapshot &s)
    {
        return s.state == ClientState::Connected &&
               s.stats.sessionEpoch == 3u &&
               s.devices.size() == 1u &&
               s.devices[0].volume == vso_uq1_15_from_float(0.25f);
    }));

    client.stop();
    server.stop();
}
