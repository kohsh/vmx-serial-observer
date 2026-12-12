/**
 * @file WebClientTest.cpp
 * @brief Unit tests for the browser client glue (`vmxdeck_web_client`), run on
 *        the host against a real `vmxdeck::server::ServerSession`.
 */

/* ==== Application Includes ================================================ */
#include "FakeVmx.h"

/* ==== Library Includes ==================================================== */
#include <gtest/gtest.h>
#include <vmxdeck/mixer_host/MixerHost.h>
#include <vmxdeck/server/ServerSession.h>
#include <vmxdeck/server/VmxBridge.h>
#include <vmxdeck/server_transport/InMemoryTransport.h>
#include <vmxdeck/web_client/web_client.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <vector>

namespace
{

using namespace std::chrono_literals;
using vmxdeck::server::ServerSession;
using vmxdeck::server::ServerSessionConfig;
using vmxdeck::server::VmxBridge;
using vmxdeck::server_transport::InMemoryTransport;
using vmxdeck::server_transport::TransportCallbacks;
using vmxdeck::testing::FakeAudioDevice;
using vmxdeck::testing::FakeAudioSession;
using vmxdeck::testing::FakeVolumeMixer;

/* ==== Internal Types ====================================================== */

/**
 * @brief A web client wired to a ServerSession over an in-memory link, with
 *        a fake mixer: one device ("Monitors") with two sessions ("DAW",
 *        controllable, and "Locked", read-only).
 *
 * The test thread plays the page's part: it moves bytes between the link
 * and the client, as the page's WebSocket handlers do.
 */
class WebClientHarness
{
  public:
    WebClientHarness()
    : pMixer(std::make_shared<FakeVolumeMixer>()),
      pDevice(
          std::make_shared<FakeAudioDevice>("Monitors", true, 0.70F, false)
      ),
      pSession(std::make_shared<FakeAudioSession>("DAW", 4444U, 0.50F, false)),
      m_pClient(vmxDeckWebClientCreate())
    {
        pDevice->addFakeSession("daw", pSession);
        pDevice->addFakeSession(
            "locked",
            std::make_shared<FakeAudioSession>(
                "Locked", 5555U, 0.25F, false,
                vmx::AudioSession::ControlCapability::PendingAuthorization
            )
        );
        pMixer->addFakeDevice("mon", pDevice);

        auto [pServerSide, pClientSide] = InMemoryTransport::createPair();
        m_pLink                         = pClientSide;
        ServerSessionConfig cfg;
        cfg.defaultPeakPeriod = 0ms;
        cfg.heartbeatTimeout  = 0ms;
        m_pServer             = std::make_unique<ServerSession>(
            pServerSide,
            std::make_shared<VmxBridge>(
                std::make_shared<vmxdeck::mixer_host::MixerHost>(pMixer)
            ),
            cfg
        );
        m_pLink->setCallbacks(
            TransportCallbacks{
                .onConnected    = [] {},
                .onDisconnected = [](const std::string &) {},
                .onBytesReceived =
                    [this](std::span<const uint8_t> data)
                {
                    {
                        const std::scoped_lock lock(m_rxMutex);
                        m_rx.insert(m_rx.end(), data.begin(), data.end());
                    }
                    m_rxCv.notify_all();
                },
            }
        );
    }

    ~WebClientHarness()
    {
        m_pLink->stop();
        m_pServer->stop();
        vmxDeckWebClientDestroy(m_pClient);
    }

    WebClientHarness(const WebClientHarness &)            = delete;
    WebClientHarness &operator=(const WebClientHarness &) = delete;
    WebClientHarness(WebClientHarness &&)                 = delete;
    WebClientHarness &operator=(WebClientHarness &&)      = delete;

    /** @brief Starts both ends and completes the handshake and snapshot. */
    bool connect()
    {
        if (!m_pServer->start() || !m_pLink->start())
        {
            return false;
        }
        vmxDeckWebClientLinkUp(m_pClient, m_clockMs);
        flushTx();
        return pumpUntil(
            [this]
            {
                return (vmxDeckWebClientLinkState(m_pClient) == 3U) &&
                       (vmxDeckWebClientSessionCount(m_pClient) == 2U);
            }
        );
    }

    /** @brief Delivers received bytes and sends queued ones until @p done. */
    bool pumpUntil(
        const std::function<bool()> &done
    )
    {
        const auto deadline = std::chrono::steady_clock::now() + 2s;
        while (!done())
        {
            std::vector<uint8_t> chunk;
            {
                std::unique_lock lock(m_rxMutex);
                if (!m_rxCv.wait_until(
                        lock, deadline, [this] { return !m_rx.empty(); }
                    ))
                {
                    return done();
                }
                chunk.swap(m_rx);
            }
            m_clockMs += 2U;
            feed(chunk);
            flushTx();
        }
        return true;
    }

    /** @brief Sends whatever the client queued. */
    void flushTx()
    {
        const uint32_t size = vmxDeckWebClientTxSize(m_pClient);
        if (size > 0U)
        {
            (void)m_pLink->send(
                std::span<const uint8_t>(
                    vmxDeckWebClientTxData(m_pClient), size
                )
            );
            vmxDeckWebClientTxClear(m_pClient);
        }
    }

    /** @brief Feeds @p bytes through the receive buffer, in chunks. */
    void feed(
        const std::vector<uint8_t> &bytes
    )
    {
        const uint32_t capacity = vmxDeckWebClientRxCapacity();
        for (size_t at = 0U; at < bytes.size(); at += capacity)
        {
            const auto len = static_cast<uint32_t>(
                std::min<size_t>(capacity, bytes.size() - at)
            );
            std::memcpy(vmxDeckWebClientRxBuffer(m_pClient), &bytes[at], len);
            (void)vmxDeckWebClientFeed(m_pClient, len, m_clockMs);
        }
    }

    [[nodiscard]] vmxDeckWebClient_t *client() const
    {
        return m_pClient;
    }
    [[nodiscard]] uint32_t now() const
    {
        return m_clockMs;
    }
    void advance(
        uint32_t ms
    )
    {
        m_clockMs += ms;
    }

    /** @brief The index of the session named @p name, or -1. */
    [[nodiscard]] int sessionIndex(
        const std::string &name
    ) const
    {
        for (uint32_t i = 0U; i < vmxDeckWebClientSessionCount(m_pClient); ++i)
        {
            if (name == vmxDeckWebClientSessionName(m_pClient, i))
            {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    std::shared_ptr<FakeVolumeMixer>  pMixer;
    std::shared_ptr<FakeAudioDevice>  pDevice;
    std::shared_ptr<FakeAudioSession> pSession;

  private:
    vmxDeckWebClient_t                *m_pClient;
    std::shared_ptr<InMemoryTransport> m_pLink;
    std::unique_ptr<ServerSession>     m_pServer;
    std::mutex                         m_rxMutex;
    std::condition_variable            m_rxCv;
    std::vector<uint8_t>               m_rx;
    uint32_t                           m_clockMs = 100U;
};

} // namespace

/* ==== Tests =============================================================== */

TEST(
    WebClientTest,
    HandshakesAndReadsTheMixer
)
{
    WebClientHarness h;
    ASSERT_TRUE(h.connect());
    const vmxDeckWebClient_t *pClient = h.client();

    EXPECT_GT(vmxDeckWebClientEpoch(pClient), 0U);
    EXPECT_GT(vmxDeckWebClientRevision(pClient), 0U);

    ASSERT_EQ(vmxDeckWebClientDeviceCount(pClient), 1U);
    EXPECT_STREQ(vmxDeckWebClientDeviceName(pClient, 0U), "Monitors");
    EXPECT_NEAR(vmxDeckWebClientDeviceVolume(pClient, 0U), 0.70F, 0.001F);
    EXPECT_FALSE(vmxDeckWebClientDeviceMuted(pClient, 0U));
    EXPECT_TRUE(vmxDeckWebClientDeviceIsDefault(pClient, 0U));
    const uint32_t deviceHandle = vmxDeckWebClientDeviceHandle(pClient, 0U);
    EXPECT_NE(deviceHandle, 0U);

    const int daw    = h.sessionIndex("DAW");
    const int locked = h.sessionIndex("Locked");
    ASSERT_GE(daw, 0);
    ASSERT_GE(locked, 0);
    const auto dawIdx = static_cast<uint32_t>(daw);
    EXPECT_EQ(vmxDeckWebClientSessionDevice(pClient, dawIdx), deviceHandle);
    EXPECT_NEAR(vmxDeckWebClientSessionVolume(pClient, dawIdx), 0.50F, 0.001F);
    EXPECT_TRUE(vmxDeckWebClientSessionControllable(pClient, dawIdx));
    EXPECT_FALSE(vmxDeckWebClientSessionControllable(
        pClient, static_cast<uint32_t>(locked)
    ));
    EXPECT_FALSE(vmxDeckWebClientSessionIsSystemSounds(pClient, dawIdx));
}

TEST(
    WebClientTest,
    VolumeAndMuteReachTheMixer
)
{
    WebClientHarness h;
    ASSERT_TRUE(h.connect());
    vmxDeckWebClient_t *pClient = h.client();
    const uint32_t      device  = vmxDeckWebClientDeviceHandle(pClient, 0U);
    const auto          dawIdx  = static_cast<uint32_t>(h.sessionIndex("DAW"));
    const uint32_t      daw = vmxDeckWebClientSessionHandle(pClient, dawIdx);

    // The model changes at once; the mixer follows over the wire.
    vmxDeckWebClientSetVolume(pClient, true, device, 0.25F, h.now());
    EXPECT_NEAR(vmxDeckWebClientDeviceVolume(pClient, 0U), 0.25F, 0.001F);
    h.flushTx();
    EXPECT_TRUE(h.pumpUntil(
        [&h] { return std::fabs(h.pDevice->getVolume() - 0.25F) < 0.001F; }
    ));

    EXPECT_TRUE(vmxDeckWebClientSetMute(pClient, false, daw, true));
    h.flushTx();
    EXPECT_TRUE(h.pumpUntil([&h] { return h.pSession->isMuted(); }));
    EXPECT_TRUE(
        h.pumpUntil([pClient, dawIdx]
                    { return vmxDeckWebClientSessionMuted(pClient, dawIdx); })
    );

    // Out-of-range volumes are clamped, NaN reads as 0.
    vmxDeckWebClientSetVolume(pClient, false, daw, 7.0F, h.now() + 100U);
    EXPECT_NEAR(vmxDeckWebClientSessionVolume(pClient, dawIdx), 1.0F, 0.001F);
    vmxDeckWebClientSetVolume(
        pClient, false, daw, std::nanf(""), h.now() + 200U
    );
    EXPECT_NEAR(vmxDeckWebClientSessionVolume(pClient, dawIdx), 0.0F, 0.001F);
}

TEST(
    WebClientTest,
    PeaksFollowThePeakPeriod
)
{
    WebClientHarness h;
    ASSERT_TRUE(h.connect());
    vmxDeckWebClient_t *pClient = h.client();

    EXPECT_TRUE(vmxDeckWebClientSetPeakPeriod(pClient, 40U));
    h.flushTx();
    ASSERT_TRUE(h.pMixer->waitPeakSamplingPeriod(40ms));

    h.pDevice->emitPeak(0.8F);
    EXPECT_TRUE(h.pumpUntil(
        [pClient] { return vmxDeckWebClientDevicePeak(pClient, 0U) > 0.7F; }
    ));

    // The peak hold decays as the page ticks.
    h.pDevice->emitPeak(0.0F);
    const float held = vmxDeckWebClientDevicePeak(pClient, 0U);
    for (int i = 0; i < 20; ++i)
    {
        h.advance(100U);
        (void)vmxDeckWebClientTick(pClient, h.now());
    }
    EXPECT_LT(vmxDeckWebClientDevicePeak(pClient, 0U), held);
}

TEST(
    WebClientTest,
    LinkDownForgetsTheMixerAndLinkUpSaysHello
)
{
    WebClientHarness h;
    ASSERT_TRUE(h.connect());
    vmxDeckWebClient_t *pClient = h.client();

    vmxDeckWebClientLinkDown(pClient, h.now());
    EXPECT_EQ(vmxDeckWebClientLinkState(pClient), 0U);
    EXPECT_EQ(vmxDeckWebClientDeviceCount(pClient), 0U);
    EXPECT_EQ(vmxDeckWebClientTxSize(pClient), 0U);

    vmxDeckWebClientLinkUp(pClient, h.now() + 10U);
    EXPECT_EQ(vmxDeckWebClientLinkState(pClient), 1U) << "handshaking";
    ASSERT_GT(vmxDeckWebClientTxSize(pClient), 0U);
    EXPECT_EQ(
        vmxDeckWebClientTxData(pClient)[vmxDeckWebClientTxSize(pClient) - 1U],
        0U
    ) << "a whole COBS frame, ending in its delimiter";
}

TEST(
    WebClientTest,
    OutOfRangeReadsAndGarbageAreHarmless
)
{
    vmxDeckWebClient_t *pClient = vmxDeckWebClientCreate();
    ASSERT_NE(pClient, nullptr);
    EXPECT_EQ(vmxDeckWebClientDeviceCount(pClient), 0U);
    EXPECT_EQ(vmxDeckWebClientDeviceHandle(pClient, 3U), 0U);
    EXPECT_STREQ(vmxDeckWebClientDeviceName(pClient, 3U), "");
    EXPECT_STREQ(vmxDeckWebClientSessionName(pClient, 99U), "");
    EXPECT_EQ(vmxDeckWebClientSessionVolume(pClient, 99U), 0.0F);
    EXPECT_FALSE(vmxDeckWebClientSessionControllable(pClient, 99U));

    // Noise, then an oversized length, decode to nothing.
    std::memset(
        vmxDeckWebClientRxBuffer(pClient), 0xA5, vmxDeckWebClientRxCapacity()
    );
    EXPECT_FALSE(
        vmxDeckWebClientFeed(pClient, vmxDeckWebClientRxCapacity() * 2U, 5U)
    );
    EXPECT_EQ(vmxDeckWebClientDeviceCount(pClient), 0U);
    vmxDeckWebClientDestroy(pClient);
}
