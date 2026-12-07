/**
 * @file ClientModelTest.cpp
 * @brief End-to-end unit tests for `vso::server_test_client::ClientModel`.
 */

/* ========================================================================== */
/* Application Includes                                                       */
/* ========================================================================== */
#include "FakeVmx.h"

/* ========================================================================== */
/* Library Includes                                                           */
/* ========================================================================== */
#include <gtest/gtest.h>
#include <vso/server/ServerSession.h>
#include <vso/server/VmxBridge.h>
#include <vso/server_test_client/ClientModel.h>
#include <vso/server_transport/InMemoryTransport.h>

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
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
using vso::server_transport::InMemoryTransport;
using vso::testing::FakeAudioDevice;
using vso::testing::FakeAudioSession;
using vso::testing::FakeVolumeMixer;

/* ========================================================================== */
/* Internal Types                                                             */
/* ========================================================================== */

struct ClientWaiter
{
    std::mutex              mutex;
    std::condition_variable cv;
    int                     updates = 0;

    void notify()
    {
        {
            const std::scoped_lock lock(mutex);
            updates++;
        }
        cv.notify_all();
    }

    bool waitUntil(const ClientModel                                 &model,
                   const std::function<bool(const ClientSnapshot &)> &pred,
                   std::chrono::milliseconds timeout = 2000ms)
    {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        while (true)
        {
            if (pred(model.snapshot()))
            {
                return true;
            }
            std::unique_lock<std::mutex> lock(mutex);
            const int                    seen = updates;
            if (!cv.wait_until(lock, deadline,
                               [this, seen] { return updates != seen; }))
            {
                return pred(model.snapshot());
            }
        }
    }
};

/* ========================================================================== */
/* Forward Declarations                                                       */
/* ========================================================================== */

void verifyInitialSnapshot(ClientModel &client, ClientWaiter &waiter,
                           uint16_t &devHandle, uint16_t &sessHandle);
void verifyCommandsAndPeaks(ClientModel &client, ClientWaiter &waiter,
                            const std::shared_ptr<FakeAudioDevice>  &pDev,
                            const std::shared_ptr<FakeAudioSession> &pSess,
                            uint16_t devHandle, uint16_t sessHandle);
void verifyRehandshakeAndReconnect(
    ClientModel &client, ClientWaiter &waiter,
    const std::shared_ptr<InMemoryTransport> &pServerTransport);

/* ========================================================================== */
/* Static Function Implementations                                            */
/* ========================================================================== */

void verifyInitialSnapshot(ClientModel &client, ClientWaiter &waiter,
                           uint16_t &devHandle, uint16_t &sessHandle)
{
    ASSERT_TRUE(waiter.waitUntil(client,
                                 [](const ClientSnapshot &s)
                                 {
                                     return s.state == ClientState::Connected &&
                                            s.stats.snapshotsCompleted >= 1U;
                                 }));

    const auto snap = client.snapshot();
    EXPECT_EQ(snap.stats.sessionEpoch, 1U);
    ASSERT_EQ(snap.devices.size(), 1U);
    ASSERT_EQ(snap.sessions.size(), 1U);
    EXPECT_EQ(snap.devices[0].name, "Studio Monitors");
    EXPECT_TRUE(snap.devices[0].bIsDefault);
    EXPECT_EQ(snap.devices[0].volume, vsoUq115FromFloat(0.75F));
    EXPECT_EQ(snap.sessions[0].name, "DAW");
    EXPECT_EQ(snap.sessions[0].processId, 8888U);
    EXPECT_EQ(snap.sessions[0].deviceHandle, snap.devices[0].handle);

    devHandle  = snap.devices[0].handle;
    sessHandle = snap.sessions[0].handle;
}

void verifyCommandsAndPeaks(ClientModel &client, ClientWaiter &waiter,
                            const std::shared_ptr<FakeAudioDevice>  &pDev,
                            const std::shared_ptr<FakeAudioSession> &pSess,
                            uint16_t devHandle, uint16_t sessHandle)
{
    ASSERT_TRUE(client.setDeviceVolume(devHandle, 0.25F));
    ASSERT_TRUE(client.setSessionMute(sessHandle, true));

    ASSERT_TRUE(waiter.waitUntil(client,
                                 [](const ClientSnapshot &s)
                                 {
                                     return s.stats.acksReceived >= 2U &&
                                            !s.devices.empty() &&
                                            s.devices[0].volume ==
                                                vsoUq115FromFloat(0.25F) &&
                                            !s.sessions.empty() &&
                                            s.sessions[0].bIsMuted;
                                 }));

    pDev->emitPeak(0.5F);
    pSess->emitPeak(1.0F);
    ASSERT_TRUE(waiter.waitUntil(
        client,
        [](const ClientSnapshot &s)
        {
            return s.stats.peakBatchesRx >= 1U && !s.devices.empty() &&
                   s.devices[0].peak == vsoUq115FromFloat(0.5F) &&
                   !s.sessions.empty() && s.sessions[0].peak == VSO_UQ1_15_ONE;
        }));
}

void verifyRehandshakeAndReconnect(
    ClientModel &client, ClientWaiter &waiter,
    const std::shared_ptr<InMemoryTransport> &pServerTransport)
{
    ASSERT_TRUE(client.rehandshake());
    ASSERT_TRUE(waiter.waitUntil(client,
                                 [](const ClientSnapshot &s)
                                 {
                                     return s.state == ClientState::Connected &&
                                            s.stats.sessionEpoch == 2U;
                                 }));

    pServerTransport->disconnect("unplugged");
    ASSERT_TRUE(waiter.waitUntil(
        client, [](const ClientSnapshot &s)
        { return s.state == ClientState::Disconnected && s.devices.empty(); }));

    pServerTransport->connect();
    ASSERT_TRUE(waiter.waitUntil(client,
                                 [](const ClientSnapshot &s)
                                 {
                                     return s.state == ClientState::Connected &&
                                            s.stats.sessionEpoch == 3U &&
                                            s.devices.size() == 1U &&
                                            s.devices[0].volume ==
                                                vsoUq115FromFloat(0.25F);
                                 }));
}

} // namespace

/* ========================================================================== */
/* Tests                                                                      */
/* ========================================================================== */

TEST(ClientModelTest, EndToEndSnapshotCommandsPeaksAndReconnect)
{
    const auto pMixer = std::make_shared<FakeVolumeMixer>();
    const auto pDev = std::make_shared<FakeAudioDevice>("Studio Monitors", true,
                                                        0.75F, false);
    const auto pSess =
        std::make_shared<FakeAudioSession>("DAW", 8888U, 0.50F, false);
    pDev->addFakeSession("daw-1", pSess);
    pMixer->addFakeDevice("monitors", pDev);

    auto [pServerTransport, pClientTransport] = InMemoryTransport::createPair();
    pServerTransport->setMaxReceiveChunkSize(1U);
    pClientTransport->setMaxReceiveChunkSize(1U);

    const auto pBridge = std::make_shared<VmxBridge>(pMixer);

    ServerSessionConfig srvCfg;
    srvCfg.defaultPeakPeriod = 30ms;
    srvCfg.housekeepingTick  = 10ms;
    srvCfg.heartbeatTimeout  = 0ms;

    ClientModelConfig cliCfg;
    cliCfg.requestedPeakPeriodMs = 30U;
    cliCfg.pingInterval          = 0ms;
    cliCfg.heartbeatTimeout      = 0ms;
    cliCfg.housekeepingTick      = 10ms;

    ServerSession server(pServerTransport, pBridge, srvCfg);
    ClientModel   client(pClientTransport, cliCfg);
    ClientWaiter  waiter;

    client.setCallbacks(ClientCallbacks{
        .onStateChanged     = [&waiter](ClientState) { waiter.notify(); },
        .onModelUpdated     = [&waiter] { waiter.notify(); },
        .onSnapshotComplete = [&waiter](uint32_t, size_t, size_t)
        { waiter.notify(); },
        .onProtocolEvent = [&waiter](const auto &) { waiter.notify(); },
    });

    ASSERT_TRUE(server.start());
    ASSERT_TRUE(client.start());

    // 1. Handshake + Snapshot mirror
    uint16_t devHandle  = VSO_INVALID_HANDLE;
    uint16_t sessHandle = VSO_INVALID_HANDLE;
    verifyInitialSnapshot(client, waiter, devHandle, sessHandle);

    // 2. Client commands + 3. Peak batch propagation
    verifyCommandsAndPeaks(client, waiter, pDev, pSess, devHandle, sessHandle);

    // 4. Unsolicited re-handshake (epoch 2) + 5. Transport reconnect (epoch 3)
    verifyRehandshakeAndReconnect(client, waiter, pServerTransport);

    client.stop();
    server.stop();
}
