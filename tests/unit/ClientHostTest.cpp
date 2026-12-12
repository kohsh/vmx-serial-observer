/**
 * @file ClientHostTest.cpp
 * @brief Unit tests for `vmxdeck::host_service::ClientHost`.
 */

/* ==== Application Includes ================================================ */
#include "FakeVmx.h"
#include "MockWireClient.h"
#include "PseudoTerminal.h"
#include "WebSocketTestClient.h"

/* ==== Library Includes ==================================================== */
#include <gtest/gtest.h>
#include <vmxdeck/client_core/client_proto.h>
#include <vmxdeck/host_service/ClientHost.h>
#include <vmxdeck/mixer_host/MixerHost.h>
#include <vmxdeck/server_transport/ITransport.h>
#include <vmxdeck/server_transport/TcpClientTransport.h>
#include <vmxdeck/web_client/web_client.h>
#include <vmxdeck/wire_protocol/codec.h>
#include <vmxdeck/wire_protocol/usb_identity.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace
{

using namespace std::chrono_literals;
using vmxdeck::host_service::ClientHost;
using vmxdeck::host_service::ClientHostConfig;
using vmxdeck::host_service::ClientHostEvent;
using vmxdeck::host_service::ClientHostEventKind;
using vmxdeck::host_service::ClientHostSnapshot;
using vmxdeck::host_service::ClientKind;
using vmxdeck::host_service::ClientState;
using vmxdeck::host_service::SerialSourceState;
using vmxdeck::host_service::TcpSourceConfig;
using vmxdeck::host_service::TcpSourceState;
using vmxdeck::host_service::WebSourceConfig;
using vmxdeck::host_service::WebSourceState;
using vmxdeck::mixer_host::MixerHost;
using vmxdeck::server_transport::ITransport;
using vmxdeck::server_transport::SerialPortInfo;
using vmxdeck::server_transport::TcpClientTransport;
using vmxdeck::server_transport::TransportCallbacks;
using vmxdeck::test_support::PseudoTerminal;
using vmxdeck::testing::FakeAudioDevice;
using vmxdeck::testing::FakeVolumeMixer;
using vmxdeck::testing::httpGet;
using vmxdeck::testing::MockWireClient;
using vmxdeck::testing::WebSocketTestClient;
using vmxdeck::web_service::WebAsset;

/* ==== Internal Types ====================================================== */

/**
 * @brief The device's end of a PTY as an `ITransport`, so a `MockWireClient`
 *        can play a VMX Deck device on the host's serial port.
 */
class PtyMasterTransport final : public ITransport
{
  public:
    explicit PtyMasterTransport(
        PseudoTerminal &pty
    )
    : m_pty(pty)
    {
    }

    ~PtyMasterTransport() override
    {
        stop();
    }

    PtyMasterTransport(const PtyMasterTransport &)            = delete;
    PtyMasterTransport &operator=(const PtyMasterTransport &) = delete;

    void setCallbacks(
        TransportCallbacks callbacks
    ) override
    {
        m_callbacks = std::move(callbacks);
    }

    bool start() override
    {
        m_bRunning = true;
        m_reader   = std::thread(
            [this]
            {
                while (m_bRunning.load())
                {
                    const auto bytes = m_pty.readMaster(256U, 10ms);
                    if (!bytes.empty() && m_callbacks.onBytesReceived)
                    {
                        m_callbacks.onBytesReceived(bytes);
                    }
                }
            }
        );
        return true;
    }

    void stop() override
    {
        m_bRunning = false;
        if (m_reader.joinable())
        {
            m_reader.join();
        }
    }

    bool send(
        std::span<const uint8_t> data
    ) override
    {
        return m_pty.writeMaster(data);
    }

    [[nodiscard]] bool isConnected() const override
    {
        return m_bRunning.load();
    }

    [[nodiscard]] std::string endpointDescription() const override
    {
        return "pty-master";
    }

  private:
    PseudoTerminal    &m_pty;
    TransportCallbacks m_callbacks;
    std::atomic<bool>  m_bRunning{false};
    std::thread        m_reader;
};

/** @brief A port list the test plugs devices into and out of. */
class FakePorts
{
  public:
    void set(
        std::vector<SerialPortInfo> ports
    )
    {
        const std::scoped_lock lock(m_mutex);
        m_ports = std::move(ports);
    }

    std::vector<SerialPortInfo> list()
    {
        const std::scoped_lock lock(m_mutex);
        return m_ports;
    }

  private:
    std::mutex                  m_mutex;
    std::vector<SerialPortInfo> m_ports;
};

/** @brief Collects log lines. */
class LogLines
{
  public:
    std::function<void(const std::string &)> callback()
    {
        return [this](const std::string &line)
        {
            const std::scoped_lock lock(m_mutex);
            m_lines.push_back(line);
        };
    }

    [[nodiscard]] int count(
        const std::string &prefix
    )
    {
        const std::scoped_lock lock(m_mutex);
        return static_cast<int>(std::ranges::count_if(
            m_lines, [&prefix](const std::string &line)
            { return line.starts_with(prefix); }
        ));
    }

    /** @brief Waits up to 3 s for @p count lines starting with @p prefix;
     *         the host logs on its worker thread, after the state change a
     *         test may have waited for. Returns the count it saw last. */
    [[nodiscard]] int waitForCount(
        const std::string &prefix,
        int                count
    )
    {
        const auto deadline = std::chrono::steady_clock::now() + 3s;
        int        seen     = this->count(prefix);
        while ((seen < count) && (std::chrono::steady_clock::now() < deadline))
        {
            std::this_thread::sleep_for(5ms);
            seen = this->count(prefix);
        }
        return seen;
    }

  private:
    std::mutex               m_mutex;
    std::vector<std::string> m_lines;
};

/**
 * @brief A browser: the web page's C glue (`vmxdeck::web_client`) speaking over
 *        a test WebSocket, pumped by the test thread.
 */
class Browser
{
  public:
    Browser() : m_pClient(vmxDeckWebClientCreate())
    {
    }
    ~Browser()
    {
        vmxDeckWebClientDestroy(m_pClient);
    }

    Browser(const Browser &)            = delete;
    Browser &operator=(const Browser &) = delete;
    Browser(Browser &&)                 = delete;
    Browser &operator=(Browser &&)      = delete;

    /** @brief Opens `/ws` and starts the handshake. */
    bool connect(
        uint16_t port
    )
    {
        if (m_socket.connect(port) != 101)
        {
            return false;
        }
        vmxDeckWebClientLinkUp(m_pClient, nowMs());
        return true;
    }

    /** @brief Pumps bytes both ways until @p done holds (or 3 s pass). */
    bool pumpUntil(
        const std::function<bool(const vmxDeckWebClient_t *)> &done
    )
    {
        const auto deadline = std::chrono::steady_clock::now() + 3s;
        while (std::chrono::steady_clock::now() < deadline)
        {
            pumpOnce();
            if (done(m_pClient))
            {
                return true;
            }
            std::this_thread::sleep_for(2ms);
        }
        return false;
    }

    /** @brief Sets device @p index's volume, as a slider would. */
    void setDeviceVolume(
        uint32_t index,
        float    volume
    )
    {
        vmxDeckWebClientSetVolume(
            m_pClient, true, vmxDeckWebClientDeviceHandle(m_pClient, index),
            volume, nowMs()
        );
    }

    [[nodiscard]] bool waitClosed()
    {
        return m_socket.waitClosed();
    }

    void close()
    {
        m_socket.close();
    }

  private:
    void pumpOnce()
    {
        const auto received = m_socket.received();
        while (m_fed < received.size())
        {
            const size_t chunk = std::min<size_t>(
                received.size() - m_fed, vmxDeckWebClientRxCapacity()
            );
            std::memcpy(
                vmxDeckWebClientRxBuffer(m_pClient), &received[m_fed], chunk
            );
            (void)vmxDeckWebClientFeed(
                m_pClient, static_cast<uint32_t>(chunk), nowMs()
            );
            m_fed += chunk;
        }
        (void)vmxDeckWebClientTick(m_pClient, nowMs());
        const uint32_t size = vmxDeckWebClientTxSize(m_pClient);
        if (size > 0U)
        {
            const uint8_t *pData = vmxDeckWebClientTxData(m_pClient);
            (void)m_socket.sendBinary(
                std::vector<uint8_t>(pData, pData + size)
            );
            vmxDeckWebClientTxClear(m_pClient);
        }
    }

    [[nodiscard]] uint32_t nowMs() const
    {
        return static_cast<uint32_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - m_start
            )
                .count()
        );
    }

    vmxDeckWebClient_t                   *m_pClient;
    WebSocketTestClient                   m_socket;
    size_t                                m_fed = 0U;
    std::chrono::steady_clock::time_point m_start =
        std::chrono::steady_clock::now();
};

/* ==== Forward Declarations ================================================ */

bool waitForHost(
    const ClientHost                                      &host,
    const std::function<bool(const ClientHostSnapshot &)> &done
);
size_t countClients(
    const ClientHostSnapshot &snap,
    ClientKind                kind,
    ClientState               state
);
bool hasMsgType(const std::vector<vmxDeckMessage_t> &msgs, uint8_t type);
bool handshake(MockWireClient &client, const ITransport &transport);
SerialPortInfo          vmxDeckPort(const std::string &path);
uint16_t                portOf(const std::string &endpoint);
std::optional<WebAsset> pageAssets(std::string_view path);
std::shared_ptr<MixerHost>
makeMixerHost(std::shared_ptr<FakeAudioDevice> &pDevice);

/* ==== Static Function Implementations ===================================== */

/** @brief Polls the host's snapshot until @p done holds (or 3 s pass). */
bool
waitForHost
(
    const ClientHost                                      &host,
    const std::function<bool(const ClientHostSnapshot &)> &done
)
{
    const auto deadline = std::chrono::steady_clock::now() + 3s;
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (done(host.snapshot()))
        {
            return true;
        }
        std::this_thread::sleep_for(5ms);
    }
    return false;
}

size_t
countClients
(
    const ClientHostSnapshot &snap,
    ClientKind                kind,
    ClientState               state
)
{
    return static_cast<size_t>(std::ranges::count_if(
        snap.clients, [kind, state](const auto &c)
        { return (c.kind == kind) && (c.state == state); }
    ));
}

bool
hasMsgType
(
    const std::vector<vmxDeckMessage_t> &msgs,
    uint8_t                              type
)
{
    return std::ranges::any_of(
        msgs,
        [type](const vmxDeckMessage_t &m) { return m.header.msgType == type; }
    );
}

/** @brief Waits for the link, sends CLIENT_HELLO and waits for the end of
 *         the snapshot. */
bool
handshake
(
    MockWireClient   &client,
    const ITransport &transport
)
{
    const auto deadline = std::chrono::steady_clock::now() + 3s;
    while (!transport.isConnected() &&
           (std::chrono::steady_clock::now() < deadline))
    {
        std::this_thread::sleep_for(2ms);
    }
    client.sendHello();
    return client.waitUntil(
        [](const auto &msgs)
        { return hasMsgType(msgs, VMXDECK_MSG_SNAPSHOT_END); }
    );
}

/** @brief A port that identifies itself as a VMX Deck device. */
SerialPortInfo
vmxDeckPort
(
    const std::string &path
)
{
    return {
        .port         = path,
        .manufacturer = VMXDECK_USB_MANUFACTURER_STR,
        .product      = VMXDECK_USB_PRODUCT_STR,
        .serialNumber = "VXD-0001",
    };
}

/** @brief The port at the end of an endpoint like `http://host:port`. */
uint16_t
portOf
(
    const std::string &endpoint
)
{
    return static_cast<uint16_t>(
        std::stoi(endpoint.substr(endpoint.rfind(':') + 1U))
    );
}

/** @brief A one-file page. */
std::optional<WebAsset>
pageAssets
(
    std::string_view path
)
{
    if (path == "/index.html")
    {
        return WebAsset{
            .body        = "<title>VMX Deck</title>",
            .contentType = "text/html; charset=utf-8",
        };
    }
    return std::nullopt;
}

/** @brief A mixer with one device. */
std::shared_ptr<MixerHost>
makeMixerHost
(
    std::shared_ptr<FakeAudioDevice> &pDevice
)
{
    const auto pMixer = std::make_shared<FakeVolumeMixer>();
    pDevice = std::make_shared<FakeAudioDevice>("Speakers", true, 0.5F);
    pMixer->addFakeDevice("d1", pDevice);
    return std::make_shared<MixerHost>(pMixer);
}

} // namespace

/* ==== Tests =============================================================== */

TEST(
    ClientHostTest,
    ServesSerialAndTcpClientsTogether
)
{
    if (!PseudoTerminal::isSupported())
    {
        GTEST_SKIP() << "No pseudo-terminal support on this platform";
    }
    PseudoTerminal pty;
    ASSERT_TRUE(pty.open());

    std::shared_ptr<FakeAudioDevice> pDevice;
    ClientHostConfig                 cfg;
    cfg.serial.bEnabled     = true;
    cfg.serial.port         = pty.slavePath();
    cfg.serial.pollInterval = 20ms;
    cfg.tcp.bEnabled        = true;
    cfg.heartbeatTimeout    = 0ms;
    ClientHost host(makeMixerHost(pDevice), cfg);
    ASSERT_TRUE(host.start());

    // The serial port opens: the source is serving, the client awaits HELLO.
    ASSERT_TRUE(waitForHost(
        host, [](const auto &s)
        { return s.serial.state == SerialSourceState::Serving; }
    ));
    auto snap = host.snapshot();
    EXPECT_EQ(snap.serial.endpoint, "serial://" + pty.slavePath() + "@115200");
    ASSERT_EQ(snap.tcp.state, TcpSourceState::Listening);
    const auto port = static_cast<uint16_t>(
        std::stoi(snap.tcp.endpoint.substr(snap.tcp.endpoint.rfind(':') + 1U))
    );

    const auto pDeviceLink = std::make_shared<PtyMasterTransport>(pty);
    const auto pLinkA = std::make_shared<TcpClientTransport>("127.0.0.1", port);
    const auto pLinkB = std::make_shared<TcpClientTransport>("127.0.0.1", port);
    MockWireClient device(pDeviceLink);
    MockWireClient tcpA(pLinkA);
    MockWireClient tcpB(pLinkB);
    ASSERT_TRUE(device.start());
    ASSERT_TRUE(handshake(device, *pDeviceLink));
    ASSERT_TRUE(tcpA.start());
    ASSERT_TRUE(tcpB.start());
    ASSERT_TRUE(handshake(tcpA, *pLinkA));
    ASSERT_TRUE(handshake(tcpB, *pLinkB));
    ASSERT_TRUE(waitForHost(
        host,
        [](const auto &s)
        {
            return (countClients(
                        s, ClientKind::Serial, ClientState::Connected
                    ) == 1U) &&
                   (countClients(s, ClientKind::Tcp, ClientState::Connected) ==
                    2U);
        }
    ));
    snap = host.snapshot();
    EXPECT_GT(snap.clients[0].stats.snapshotsSent, 0U) << "live counters";
    EXPECT_EQ(snap.clients[0].epoch, 1U);

    // A change made by one client is seen by the others.
    uint16_t deviceHandle = VMXDECK_INVALID_HANDLE;
    for (const auto &m : tcpA.takeMessages())
    {
        if (m.header.msgType == VMXDECK_MSG_DEVICE_ADDED)
        {
            deviceHandle = m.body.deviceAdded.deviceHandle;
        }
    }
    (void)tcpB.takeMessages();
    (void)device.takeMessages();
    vmxDeckMessage_t cmd{};
    cmd.header.msgType        = VMXDECK_MSG_SET_DEVICE_VOLUME;
    cmd.body.setVolume.handle = deviceHandle;
    cmd.body.setVolume.volume = vmxDeckUq115FromFloat(0.25F);
    (void)tcpA.send(cmd);
    const auto sawUpdate = [](const auto &msgs)
    {
        return hasMsgType(msgs, VMXDECK_MSG_DEVICE_UPDATED);
    };
    EXPECT_TRUE(tcpB.waitUntil(sawUpdate));
    EXPECT_TRUE(device.waitUntil(sawUpdate));
    EXPECT_FLOAT_EQ(pDevice->getVolume(), 0.25F);

    // Switching TCP off drops only the TCP clients.
    EXPECT_TRUE(host.setTcpSource(TcpSourceConfig{.bEnabled = false}));
    ASSERT_TRUE(
        waitForHost(host, [](const auto &s) { return s.clients.size() == 1U; })
    );
    snap = host.snapshot();
    EXPECT_EQ(snap.tcp.state, TcpSourceState::Off);
    EXPECT_EQ(snap.clients[0].kind, ClientKind::Serial);
    EXPECT_EQ(snap.clients[0].state, ClientState::Connected);
    (void)device.takeMessages();
    pDevice->emitVolume(0.75F);
    EXPECT_TRUE(device.waitUntil(sawUpdate)) << "serial keeps working";

    host.stop();
    EXPECT_FALSE(host.isRunning());
    snap = host.snapshot();
    EXPECT_EQ(snap.serial.state, SerialSourceState::Off);
    EXPECT_TRUE(snap.clients.empty());
    device.stop();
}

TEST(
    ClientHostTest,
    VmxDeckDevicesAreServedAsTheyArePluggedIn
)
{
    FakePorts                        ports;
    LogLines                         log;
    std::shared_ptr<FakeAudioDevice> pDevice;
    ClientHostConfig                 cfg;
    cfg.serial.bEnabled     = true;
    cfg.serial.pollInterval = 5ms;
    cfg.serial.enumerator   = [&ports]
    {
        return ports.list();
    };
    cfg.logCallback = log.callback();
    ClientHost host(makeMixerHost(pDevice), cfg);
    ASSERT_TRUE(host.start());

    auto snap = host.snapshot();
    EXPECT_EQ(snap.serial.state, SerialSourceState::WaitingForDevice);
    EXPECT_EQ(snap.serial.endpoint, "serial://auto@115200");
    EXPECT_EQ(snap.tcp.state, TcpSourceState::Off);
    EXPECT_EQ(log.count("ServerSession started on serial://auto@115200"), 1);
    EXPECT_EQ(log.count("Waiting for VMX Deck USB-C / serial device..."), 1);

    // Two devices plugged in (paths that never open: the link stays down).
    ports.set(
        {
            vmxDeckPort("/nonexistent/vmxdeck-a"),
            vmxDeckPort("/nonexistent/vmxdeck-b"),
        }
    );
    ASSERT_TRUE(
        waitForHost(host, [](const auto &s) { return s.clients.size() == 2U; })
    );
    snap = host.snapshot();
    EXPECT_EQ(snap.clients[0].state, ClientState::WaitingForLink);
    EXPECT_NE(
        snap.clients[0].deviceDescription.find("sn=VXD-0001"), std::string::npos
    );
    EXPECT_EQ(snap.serial.state, SerialSourceState::WaitingForDevice);
    EXPECT_EQ(log.count("Auto-detected VMX Deck device: "), 2);

    // Unplugged one at a time; the last one going brings back the waiting line.
    ports.set({vmxDeckPort("/nonexistent/vmxdeck-b")});
    ASSERT_TRUE(
        waitForHost(host, [](const auto &s) { return s.clients.size() == 1U; })
    );
    ports.set({});
    ASSERT_TRUE(
        waitForHost(host, [](const auto &s) { return s.clients.empty(); })
    );
    // The worker logs the waiting line just after it removes the last client.
    EXPECT_EQ(
        log.waitForCount("Waiting for VMX Deck USB-C / serial device...", 2), 2
    );

    const auto events = host.takeEvents();
    const auto added  = std::ranges::count_if(
        events, [](const ClientHostEvent &e)
        { return e.kind == ClientHostEventKind::ClientAdded; }
    );
    const auto removed = std::ranges::count_if(
        events, [](const ClientHostEvent &e)
        { return e.kind == ClientHostEventKind::ClientRemoved; }
    );
    EXPECT_EQ(added, 2);
    EXPECT_EQ(removed, 2);
    EXPECT_EQ(events.front().kind, ClientHostEventKind::SerialSourceChanged);
    host.stop();
}

TEST(
    ClientHostTest,
    TcpClientsComeAndGoWithIncreasingEpochs
)
{
    std::shared_ptr<FakeAudioDevice> pDevice;
    ClientHostConfig                 cfg;
    cfg.tcp.bEnabled = true;
    ClientHost host(makeMixerHost(pDevice), cfg);
    ASSERT_TRUE(host.start());
    const auto endpoint = host.snapshot().tcp.endpoint;
    const auto port     = static_cast<uint16_t>(
        std::stoi(endpoint.substr(endpoint.rfind(':') + 1U))
    );

    // One client after another: each is removed when it leaves, and epochs
    // keep counting across clients, as they did with one session.
    for (uint32_t expectedEpoch = 1U; expectedEpoch <= 2U; ++expectedEpoch)
    {
        const auto pLink =
            std::make_shared<TcpClientTransport>("127.0.0.1", port);
        MockWireClient client(pLink);
        ASSERT_TRUE(client.start());
        ASSERT_TRUE(handshake(client, *pLink));
        ASSERT_TRUE(waitForHost(
            host,
            [](const auto &s)
            {
                return countClients(
                           s, ClientKind::Tcp, ClientState::Connected
                       ) == 1U;
            }
        ));
        const auto connected = host.snapshot().clients.at(0);
        EXPECT_EQ(connected.endpoint.rfind("tcp://127.0.0.1:", 0), 0U);
        EXPECT_EQ(connected.epoch, expectedEpoch);
        client.stop();
        ASSERT_TRUE(
            waitForHost(host, [](const auto &s) { return s.clients.empty(); })
        );
    }
    const auto events = host.takeEvents();
    ASSERT_FALSE(events.empty());
    EXPECT_EQ(events.back().kind, ClientHostEventKind::ClientRemoved);
    host.stop();
}

TEST(
    ClientHostTest,
    SourcesSwitchAndReportErrors
)
{
    std::shared_ptr<FakeAudioDevice> pDevice;
    ClientHostConfig                 cfg;
    cfg.tcp = {.bEnabled = true, .bindHost = "not-an-address"};
    ClientHost       host(makeMixerHost(pDevice), cfg);
    std::atomic<int> wakes{0};
    host.setWakeCallback([&wakes] { wakes.fetch_add(1); });

    EXPECT_FALSE(host.start()) << "the TCP source could not listen";
    EXPECT_TRUE(host.isRunning());
    const auto snap = host.snapshot();
    EXPECT_EQ(snap.tcp.state, TcpSourceState::Error);
    EXPECT_EQ(snap.tcp.error, "could not listen on tcp://not-an-address:0");
    EXPECT_EQ(wakes.load(), 1) << "one wake until the events are taken";

    EXPECT_TRUE(host.setTcpSource({.bEnabled = true, .bindHost = "127.0.0.1"}));
    EXPECT_EQ(host.snapshot().tcp.state, TcpSourceState::Listening);
    const auto events = host.takeEvents();
    ASSERT_EQ(events.size(), 2U);
    EXPECT_EQ(events[0].tcp.state, TcpSourceState::Error);
    EXPECT_EQ(events[1].tcp.state, TcpSourceState::Listening);

    host.setSerialSource(
        {
            .bEnabled   = true,
            .port       = "/nonexistent/fixed",
            .enumerator = {},
        }
    );
    ASSERT_TRUE(
        waitForHost(host, [](const auto &s) { return s.clients.size() == 1U; })
    );
    EXPECT_EQ(
        host.snapshot().serial.state, SerialSourceState::WaitingForDevice
    );
    EXPECT_EQ(wakes.load(), 2);

    host.stop();
    host.stop(); // idempotent
    EXPECT_EQ(host.snapshot().tcp.state, TcpSourceState::Off);
    EXPECT_TRUE(host.start()) << "restarts with the new settings";
    EXPECT_EQ(host.snapshot().tcp.state, TcpSourceState::Listening);
    host.setWakeCallback(nullptr);
    host.stop();

    const std::shared_ptr<MixerHost> pNull;
    EXPECT_THROW(ClientHost(pNull, {}), std::invalid_argument);
}

TEST(
    ClientHostTest,
    UnplugReturnsToWaitingAndReplugServesAgain
)
{
    if (!PseudoTerminal::isSupported())
    {
        GTEST_SKIP() << "No pseudo-terminal support on this platform";
    }
    PseudoTerminal pty;
    ASSERT_TRUE(pty.open());

    FakePorts                        ports;
    std::shared_ptr<FakeAudioDevice> pDevice;
    ClientHostConfig                 cfg;
    cfg.serial.bEnabled     = true;
    cfg.serial.pollInterval = 5ms;
    cfg.serial.enumerator   = [&ports]
    {
        return ports.list();
    };
    ClientHost host(makeMixerHost(pDevice), cfg);
    ASSERT_TRUE(host.start());
    EXPECT_EQ(
        host.snapshot().serial.state, SerialSourceState::WaitingForDevice
    );

    const auto serving = [](const ClientHostSnapshot &s)
    {
        return s.serial.state == SerialSourceState::Serving;
    };
    const auto waiting = [](const ClientHostSnapshot &s)
    {
        return (s.serial.state == SerialSourceState::WaitingForDevice) &&
               s.clients.empty();
    };

    ports.set({vmxDeckPort(pty.slavePath())});
    ASSERT_TRUE(waitForHost(host, serving));
    EXPECT_EQ(host.snapshot().clients[0].state, ClientState::LinkUp);

    ports.set({});
    ASSERT_TRUE(waitForHost(host, waiting));

    ports.set({vmxDeckPort(pty.slavePath())});
    ASSERT_TRUE(waitForHost(host, serving));
    host.stop();
}

TEST(
    ClientHostTest,
    ServesTheWebPageAndBrowserClients
)
{
    std::shared_ptr<FakeAudioDevice> pDevice;
    ClientHostConfig                 cfg;
    cfg.web = {
        .bEnabled = true,
        .bindHost = "127.0.0.1",
        .assets   = pageAssets,
    };
    ClientHost host(makeMixerHost(pDevice), cfg);
    ASSERT_TRUE(host.start());
    const auto web = host.snapshot().web;
    ASSERT_EQ(web.state, WebSourceState::Listening);
    ASSERT_EQ(web.endpoint.rfind("http://127.0.0.1:", 0), 0U);
    const uint16_t port = portOf(web.endpoint);

    EXPECT_EQ(httpGet(port, "/").body, "<title>VMX Deck</title>");

    // A browser handshakes and reads the mixer, like any other client.
    Browser browser;
    ASSERT_TRUE(browser.connect(port));
    ASSERT_TRUE(browser.pumpUntil(
        [](const vmxDeckWebClient_t *pClient)
        {
            return (vmxDeckWebClientLinkState(pClient) == VMXDECK_LINK_READY) &&
                   (vmxDeckWebClientDeviceCount(pClient) == 1U);
        }
    ));
    ASSERT_TRUE(waitForHost(
        host,
        [](const auto &s)
        {
            return countClients(s, ClientKind::Web, ClientState::Connected) ==
                   1U;
        }
    ));
    EXPECT_EQ(
        host.snapshot().clients.at(0).endpoint.rfind("ws://127.0.0.1:", 0), 0U
    );

    // Its volume command reaches the mixer.
    browser.setDeviceVolume(0U, 0.25F);
    const auto deadline = std::chrono::steady_clock::now() + 3s;
    while ((std::abs(pDevice->getVolume() - 0.25F) > 0.01F) &&
           (std::chrono::steady_clock::now() < deadline))
    {
        (void)browser.pumpUntil([](const vmxDeckWebClient_t *)
                                { return true; });
        std::this_thread::sleep_for(5ms);
    }
    EXPECT_NEAR(pDevice->getVolume(), 0.25F, 0.01F);

    // Turning the source off drops the browser and reports Off.
    EXPECT_TRUE(
        host.setWebSource(WebSourceConfig{.bEnabled = false, .assets = {}})
    );
    EXPECT_TRUE(browser.waitClosed());
    EXPECT_TRUE(host.snapshot().clients.empty());
    EXPECT_EQ(host.snapshot().web.state, WebSourceState::Off);
    const auto events = host.takeEvents();
    EXPECT_TRUE(
        std::ranges::any_of(
            events, [](const ClientHostEvent &e)
            { return e.kind == ClientHostEventKind::WebSourceChanged; }
        )
    );
    host.stop();
}

TEST(
    ClientHostTest,
    BrowsersLeavingAreRemovedAndABadWebBindIsReported
)
{
    std::shared_ptr<FakeAudioDevice> pDevice;
    ClientHostConfig                 cfg;
    cfg.tcp.bEnabled = true;
    cfg.web          = {
        .bEnabled = true,
        .bindHost = "not-an-address",
        .assets   = {},
    };
    ClientHost host(makeMixerHost(pDevice), cfg);
    EXPECT_FALSE(host.start()) << "the web source could not listen";
    auto snap = host.snapshot();
    EXPECT_EQ(snap.tcp.state, TcpSourceState::Listening) << "TCP still runs";
    EXPECT_EQ(snap.web.state, WebSourceState::Error);
    EXPECT_NE(snap.web.error.find("not-an-address"), std::string::npos)
        << snap.web.error;

    ASSERT_TRUE(host.setWebSource(
        {.bEnabled = true, .bindHost = "127.0.0.1", .assets = {}}
    ));
    snap = host.snapshot();
    ASSERT_EQ(snap.web.state, WebSourceState::Listening);
    {
        Browser browser;
        ASSERT_TRUE(browser.connect(portOf(snap.web.endpoint)));
        ASSERT_TRUE(waitForHost(
            host,
            [](const auto &s)
            {
                return countClients(s, ClientKind::Web, ClientState::LinkUp) ==
                       1U;
            }
        ));
        browser.close();
    }
    EXPECT_TRUE(
        waitForHost(host, [](const auto &s) { return s.clients.empty(); })
    );
    host.stop();
    EXPECT_EQ(host.snapshot().web.state, WebSourceState::Off);
}
