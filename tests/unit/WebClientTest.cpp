/**
 * @file WebClientTest.cpp
 * @brief Unit tests for the browser client glue (`vso_web_client`), run on
 *        the host against a real `vso::server::ServerSession`.
 */

/* ==== Application Includes ================================================ */
#include "FakeVmx.h"

/* ==== Library Includes ==================================================== */
#include <gtest/gtest.h>
#include <vso/mixer_host/MixerHost.h>
#include <vso/server/ServerSession.h>
#include <vso/server/VmxBridge.h>
#include <vso/server_transport/InMemoryTransport.h>
#include <vso/web_client/web_client.h>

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
using vso::server::ServerSession;
using vso::server::ServerSessionConfig;
using vso::server::VmxBridge;
using vso::server_transport::InMemoryTransport;
using vso::server_transport::TransportCallbacks;
using vso::testing::FakeAudioDevice;
using vso::testing::FakeAudioSession;
using vso::testing::FakeVolumeMixer;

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
      m_pClient(vsoWebClientCreate())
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
                std::make_shared<vso::mixer_host::MixerHost>(pMixer)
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
        vsoWebClientDestroy(m_pClient);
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
        vsoWebClientLinkUp(m_pClient, m_clockMs);
        flushTx();
        return pumpUntil(
            [this]
            {
                return (vsoWebClientLinkState(m_pClient) == 3U) &&
                       (vsoWebClientSessionCount(m_pClient) == 2U);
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
        const uint32_t size = vsoWebClientTxSize(m_pClient);
        if (size > 0U)
        {
            (void)m_pLink->send(
                std::span<const uint8_t>(vsoWebClientTxData(m_pClient), size)
            );
            vsoWebClientTxClear(m_pClient);
        }
    }

    /** @brief Feeds @p bytes through the receive buffer, in chunks. */
    void feed(
        const std::vector<uint8_t> &bytes
    )
    {
        const uint32_t capacity = vsoWebClientRxCapacity();
        for (size_t at = 0U; at < bytes.size(); at += capacity)
        {
            const auto len = static_cast<uint32_t>(
                std::min<size_t>(capacity, bytes.size() - at)
            );
            std::memcpy(vsoWebClientRxBuffer(m_pClient), &bytes[at], len);
            (void)vsoWebClientFeed(m_pClient, len, m_clockMs);
        }
    }

    [[nodiscard]] vsoWebClient_t *client() const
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
        for (uint32_t i = 0U; i < vsoWebClientSessionCount(m_pClient); ++i)
        {
            if (name == vsoWebClientSessionName(m_pClient, i))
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
    vsoWebClient_t                    *m_pClient;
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
    const vsoWebClient_t *pClient = h.client();

    EXPECT_GT(vsoWebClientEpoch(pClient), 0U);
    EXPECT_GT(vsoWebClientRevision(pClient), 0U);

    ASSERT_EQ(vsoWebClientDeviceCount(pClient), 1U);
    EXPECT_STREQ(vsoWebClientDeviceName(pClient, 0U), "Monitors");
    EXPECT_NEAR(vsoWebClientDeviceVolume(pClient, 0U), 0.70F, 0.001F);
    EXPECT_FALSE(vsoWebClientDeviceMuted(pClient, 0U));
    EXPECT_TRUE(vsoWebClientDeviceIsDefault(pClient, 0U));
    const uint32_t deviceHandle = vsoWebClientDeviceHandle(pClient, 0U);
    EXPECT_NE(deviceHandle, 0U);

    const int daw    = h.sessionIndex("DAW");
    const int locked = h.sessionIndex("Locked");
    ASSERT_GE(daw, 0);
    ASSERT_GE(locked, 0);
    const auto dawIdx = static_cast<uint32_t>(daw);
    EXPECT_EQ(vsoWebClientSessionDevice(pClient, dawIdx), deviceHandle);
    EXPECT_NEAR(vsoWebClientSessionVolume(pClient, dawIdx), 0.50F, 0.001F);
    EXPECT_TRUE(vsoWebClientSessionControllable(pClient, dawIdx));
    EXPECT_FALSE(
        vsoWebClientSessionControllable(pClient, static_cast<uint32_t>(locked))
    );
    EXPECT_FALSE(vsoWebClientSessionIsSystemSounds(pClient, dawIdx));
}

TEST(
    WebClientTest,
    VolumeAndMuteReachTheMixer
)
{
    WebClientHarness h;
    ASSERT_TRUE(h.connect());
    vsoWebClient_t *pClient = h.client();
    const uint32_t  device  = vsoWebClientDeviceHandle(pClient, 0U);
    const auto      dawIdx  = static_cast<uint32_t>(h.sessionIndex("DAW"));
    const uint32_t  daw     = vsoWebClientSessionHandle(pClient, dawIdx);

    // The model changes at once; the mixer follows over the wire.
    vsoWebClientSetVolume(pClient, true, device, 0.25F, h.now());
    EXPECT_NEAR(vsoWebClientDeviceVolume(pClient, 0U), 0.25F, 0.001F);
    h.flushTx();
    EXPECT_TRUE(h.pumpUntil(
        [&h] { return std::fabs(h.pDevice->getVolume() - 0.25F) < 0.001F; }
    ));

    EXPECT_TRUE(vsoWebClientSetMute(pClient, false, daw, true));
    h.flushTx();
    EXPECT_TRUE(h.pumpUntil([&h] { return h.pSession->isMuted(); }));
    EXPECT_TRUE(h.pumpUntil(
        [pClient, dawIdx] { return vsoWebClientSessionMuted(pClient, dawIdx); }
    ));

    // Out-of-range volumes are clamped, NaN reads as 0.
    vsoWebClientSetVolume(pClient, false, daw, 7.0F, h.now() + 100U);
    EXPECT_NEAR(vsoWebClientSessionVolume(pClient, dawIdx), 1.0F, 0.001F);
    vsoWebClientSetVolume(pClient, false, daw, std::nanf(""), h.now() + 200U);
    EXPECT_NEAR(vsoWebClientSessionVolume(pClient, dawIdx), 0.0F, 0.001F);
}

TEST(
    WebClientTest,
    PeaksFollowThePeakPeriod
)
{
    WebClientHarness h;
    ASSERT_TRUE(h.connect());
    vsoWebClient_t *pClient = h.client();

    EXPECT_TRUE(vsoWebClientSetPeakPeriod(pClient, 40U));
    h.flushTx();
    ASSERT_TRUE(h.pMixer->waitPeakSamplingPeriod(40ms));

    h.pDevice->emitPeak(0.8F);
    EXPECT_TRUE(h.pumpUntil(
        [pClient] { return vsoWebClientDevicePeak(pClient, 0U) > 0.7F; }
    ));

    // The peak hold decays as the page ticks.
    h.pDevice->emitPeak(0.0F);
    const float held = vsoWebClientDevicePeak(pClient, 0U);
    for (int i = 0; i < 20; ++i)
    {
        h.advance(100U);
        (void)vsoWebClientTick(pClient, h.now());
    }
    EXPECT_LT(vsoWebClientDevicePeak(pClient, 0U), held);
}

TEST(
    WebClientTest,
    LinkDownForgetsTheMixerAndLinkUpSaysHello
)
{
    WebClientHarness h;
    ASSERT_TRUE(h.connect());
    vsoWebClient_t *pClient = h.client();

    vsoWebClientLinkDown(pClient, h.now());
    EXPECT_EQ(vsoWebClientLinkState(pClient), 0U);
    EXPECT_EQ(vsoWebClientDeviceCount(pClient), 0U);
    EXPECT_EQ(vsoWebClientTxSize(pClient), 0U);

    vsoWebClientLinkUp(pClient, h.now() + 10U);
    EXPECT_EQ(vsoWebClientLinkState(pClient), 1U) << "handshaking";
    ASSERT_GT(vsoWebClientTxSize(pClient), 0U);
    EXPECT_EQ(vsoWebClientTxData(pClient)[vsoWebClientTxSize(pClient) - 1U], 0U)
        << "a whole COBS frame, ending in its delimiter";
}

TEST(
    WebClientTest,
    OutOfRangeReadsAndGarbageAreHarmless
)
{
    vsoWebClient_t *pClient = vsoWebClientCreate();
    ASSERT_NE(pClient, nullptr);
    EXPECT_EQ(vsoWebClientDeviceCount(pClient), 0U);
    EXPECT_EQ(vsoWebClientDeviceHandle(pClient, 3U), 0U);
    EXPECT_STREQ(vsoWebClientDeviceName(pClient, 3U), "");
    EXPECT_STREQ(vsoWebClientSessionName(pClient, 99U), "");
    EXPECT_EQ(vsoWebClientSessionVolume(pClient, 99U), 0.0F);
    EXPECT_FALSE(vsoWebClientSessionControllable(pClient, 99U));

    // Noise, then an oversized length, decode to nothing.
    std::memset(vsoWebClientRxBuffer(pClient), 0xA5, vsoWebClientRxCapacity());
    EXPECT_FALSE(vsoWebClientFeed(pClient, vsoWebClientRxCapacity() * 2U, 5U));
    EXPECT_EQ(vsoWebClientDeviceCount(pClient), 0U);
    vsoWebClientDestroy(pClient);
}
