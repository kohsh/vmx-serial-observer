#include <gtest/gtest.h>

#include <vso/server_transport/InMemoryTransport.h>
#include <vso/server_transport/SerialDiscovery.h>
#include <vso/server_transport/SerialTransport.h>
#include <vso/server_transport/TcpClientTransport.h>
#include <vso/server_transport/TcpServerTransport.h>

#if defined(__APPLE__)
#include <fcntl.h>
#include <termios.h>
#include <unistd.h>
#include <util.h>
#endif

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace
{

using namespace std::chrono_literals;
using vso::server_transport::InMemoryTransport;
using vso::server_transport::SerialConfig;
using vso::server_transport::SerialTransport;
using vso::server_transport::TcpClientTransport;
using vso::server_transport::TcpServerTransport;
using vso::server_transport::TransportCallbacks;

struct EndpointRecorder
{
    std::mutex              mutex;
    std::condition_variable cv;
    int                     connectCount    = 0;
    int                     disconnectCount = 0;
    std::string             lastDisconnectReason;
    std::vector<uint8_t>    received;
    size_t                  receiveChunks   = 0;

    TransportCallbacks makeCallbacks()
    {
        return TransportCallbacks{
            .onConnected = [this]()
            {
                {
                    std::lock_guard<std::mutex> lock(mutex);
                    connectCount++;
                }
                cv.notify_all();
            },
            .onDisconnected = [this](const std::string &reason)
            {
                {
                    std::lock_guard<std::mutex> lock(mutex);
                    disconnectCount++;
                    lastDisconnectReason = reason;
                }
                cv.notify_all();
            },
            .onBytesReceived = [this](std::span<const uint8_t> data)
            {
                {
                    std::lock_guard<std::mutex> lock(mutex);
                    received.insert(received.end(), data.begin(), data.end());
                    receiveChunks++;
                }
                cv.notify_all();
            }};
    }

    bool waitConnects(int target, std::chrono::milliseconds timeout = 3000ms)
    {
        std::unique_lock<std::mutex> lock(mutex);
        return cv.wait_for(lock, timeout, [&]() { return connectCount >= target; });
    }

    bool waitDisconnects(int target, std::chrono::milliseconds timeout = 3000ms)
    {
        std::unique_lock<std::mutex> lock(mutex);
        return cv.wait_for(lock, timeout, [&]() { return disconnectCount >= target; });
    }

    bool waitBytes(size_t targetSize, std::chrono::milliseconds timeout = 3000ms)
    {
        std::unique_lock<std::mutex> lock(mutex);
        return cv.wait_for(lock, timeout, [&]() { return received.size() >= targetSize; });
    }

    std::vector<uint8_t> copyReceived()
    {
        std::lock_guard<std::mutex> lock(mutex);
        return received;
    }

    void clearReceived()
    {
        std::lock_guard<std::mutex> lock(mutex);
        received.clear();
        receiveChunks = 0;
    }
};

} // namespace

/* ==== InMemoryTransport Tests ============================================ */

TEST(TransportTest, InMemoryBidirectionalAndChunking)
{
    EndpointRecorder serverRec;
    EndpointRecorder clientRec;

    auto [server, client] = InMemoryTransport::createPair();

    server->setCallbacks(serverRec.makeCallbacks());
    client->setCallbacks(clientRec.makeCallbacks());
    server->setMaxReceiveChunkSize(1u);

    EXPECT_FALSE(server->isConnected());
    EXPECT_TRUE(server->start());
    EXPECT_FALSE(server->isConnected());
    EXPECT_TRUE(client->start());

    EXPECT_TRUE(server->isConnected());
    EXPECT_TRUE(client->isConnected());
    EXPECT_EQ(serverRec.connectCount, 1);
    EXPECT_EQ(clientRec.connectCount, 1);

    const std::vector<uint8_t> c2s = {0x01, 0x00, 0x03, 0xFE, 0xFF};
    const std::vector<uint8_t> s2c = {0xAA, 0xBB, 0xCC};

    EXPECT_TRUE(client->send(c2s));
    EXPECT_TRUE(server->send(s2c));

    EXPECT_EQ(serverRec.copyReceived(), c2s);
    EXPECT_EQ(serverRec.receiveChunks, c2s.size());
    EXPECT_EQ(clientRec.copyReceived(), s2c);
    EXPECT_EQ(clientRec.receiveChunks, 1u);

    // Simulated disconnect & reconnect
    server->disconnect("cable pulled");
    EXPECT_FALSE(server->isConnected());
    EXPECT_FALSE(client->isConnected());
    EXPECT_FALSE(client->send(c2s));
    EXPECT_EQ(serverRec.disconnectCount, 1);
    EXPECT_EQ(clientRec.disconnectCount, 1);

    // Raw fault injection
    const std::vector<uint8_t> noise = {0xDE, 0xAD};
    serverRec.clearReceived();
    server->injectIncomingBytes(noise);
    EXPECT_EQ(serverRec.copyReceived(), noise);

    server->connect();
    EXPECT_TRUE(server->isConnected());
    EXPECT_EQ(serverRec.connectCount, 2);

    client->stop();
    server->stop();
}

/* ==== TCP Transport Tests ================================================ */

TEST(TransportTest, TcpClientComeAndGoLifecycle)
{
    TcpServerTransport server("127.0.0.1", 0u);
    EndpointRecorder   serverRec;
    server.setCallbacks(serverRec.makeCallbacks());

    ASSERT_TRUE(server.start());
    const uint16_t port = server.boundPort();
    ASSERT_GT(port, 0u);

    const std::vector<uint8_t> binaryPayload = {0x00, 0x01, 0x02, 0x03, 0x0A, 0x0D, 0xFE, 0xFF, 0x00};

    // Session 1: first client connects, exchanges bytes, then terminates.
    {
        TcpClientTransport client1("127.0.0.1", port, false);
        EndpointRecorder   client1Rec;
        client1.setCallbacks(client1Rec.makeCallbacks());

        ASSERT_TRUE(client1.start());
        ASSERT_TRUE(serverRec.waitConnects(1));
        ASSERT_TRUE(client1Rec.waitConnects(1));
        EXPECT_TRUE(server.isConnected());
        EXPECT_TRUE(client1.isConnected());

        ASSERT_TRUE(client1.send(binaryPayload));
        ASSERT_TRUE(serverRec.waitBytes(binaryPayload.size()));
        EXPECT_EQ(serverRec.copyReceived(), binaryPayload);

        ASSERT_TRUE(server.send(binaryPayload));
        ASSERT_TRUE(client1Rec.waitBytes(binaryPayload.size()));
        EXPECT_EQ(client1Rec.copyReceived(), binaryPayload);

        client1.stop();
    }

    // Server detects disconnect and stays alive listening for the next client.
    ASSERT_TRUE(serverRec.waitDisconnects(1));
    EXPECT_FALSE(server.isConnected());
    serverRec.clearReceived();

    // Session 2: a fresh client launches and connects to the same running server.
    {
        TcpClientTransport client2("127.0.0.1", port, false);
        EndpointRecorder   client2Rec;
        client2.setCallbacks(client2Rec.makeCallbacks());

        ASSERT_TRUE(client2.start());
        ASSERT_TRUE(serverRec.waitConnects(2));
        ASSERT_TRUE(client2Rec.waitConnects(1));

        const std::vector<uint8_t> secondMsg = {0x42, 0x00, 0x99};
        ASSERT_TRUE(client2.send(secondMsg));
        ASSERT_TRUE(serverRec.waitBytes(secondMsg.size()));
        EXPECT_EQ(serverRec.copyReceived(), secondMsg);

        client2.stop();
    }

    ASSERT_TRUE(serverRec.waitDisconnects(2));
    server.stop();
}

TEST(TransportTest, TcpClientAutoReconnectsWhenServerAppears)
{
    // Pick an ephemeral port, stop server, start client with autoReconnect, then restart server.
    uint16_t port = 0;
    {
        TcpServerTransport probe("127.0.0.1", 0u);
        ASSERT_TRUE(probe.start());
        port = probe.boundPort();
        probe.stop();
    }
    ASSERT_GT(port, 0u);

    TcpClientTransport client("127.0.0.1", port, true, 50ms);
    EndpointRecorder   clientRec;
    client.setCallbacks(clientRec.makeCallbacks());
    ASSERT_TRUE(client.start());

    // Start server shortly after client begins retrying.
    TcpServerTransport server("127.0.0.1", port);
    EndpointRecorder   serverRec;
    server.setCallbacks(serverRec.makeCallbacks());
    ASSERT_TRUE(server.start());

    ASSERT_TRUE(clientRec.waitConnects(1));
    ASSERT_TRUE(serverRec.waitConnects(1));

    // Manual disconnect and reconnect cycle
    client.disconnect();
    ASSERT_TRUE(clientRec.waitDisconnects(1));
    ASSERT_TRUE(serverRec.waitDisconnects(1));

    client.reconnect();
    ASSERT_TRUE(clientRec.waitConnects(2));
    ASSERT_TRUE(serverRec.waitConnects(2));

    client.stop();
    server.stop();
}

/* ==== SerialTransport PTY Test (macOS) =================================== */

#if defined(__APPLE__)
TEST(TransportTest, SerialTransportOverMacOSPty)
{
    int masterFd = -1;
    int slaveFd  = -1;
    char slaveName[128]{};

    ASSERT_EQ(::openpty(&masterFd, &slaveFd, slaveName, nullptr, nullptr), 0);

    // Put master side in raw mode so binary bytes (0x00, 0x03, 0x0D, etc.) pass untouched.
    struct termios tio{};
    ASSERT_EQ(::tcgetattr(masterFd, &tio), 0);
    ::cfmakeraw(&tio);
    ASSERT_EQ(::tcsetattr(masterFd, TCSANOW, &tio), 0);

    // Close our extra slave fd after SerialTransport opens it.
    SerialConfig cfg;
    cfg.port              = slaveName;
    cfg.baudRate          = 115200u;
    cfg.autoReconnect     = false;
    cfg.reconnectInterval = 50ms;

    SerialTransport  serial(cfg);
    EndpointRecorder rec;
    serial.setCallbacks(rec.makeCallbacks());

    ASSERT_TRUE(serial.start());
    ASSERT_TRUE(rec.waitConnects(1));
    ::close(slaveFd);
    slaveFd = -1;

    // Master -> SerialTransport (raw binary including NUL, ETX, CR, LF)
    const std::vector<uint8_t> m2s = {0x00, 0x03, 0x0A, 0x0D, 0x11, 0x13, 0xFE, 0xFF, 0x00};
    ASSERT_EQ(::write(masterFd, m2s.data(), m2s.size()), static_cast<ssize_t>(m2s.size()));
    ASSERT_TRUE(rec.waitBytes(m2s.size()));
    EXPECT_EQ(rec.copyReceived(), m2s);

    // SerialTransport -> Master
    const std::vector<uint8_t> s2m = {0x5A, 0x00, 0xA5, 0x03, 0x00};
    ASSERT_TRUE(serial.send(s2m));

    std::vector<uint8_t> masterRead;
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    int flags = ::fcntl(masterFd, F_GETFL, 0);
    ::fcntl(masterFd, F_SETFL, flags | O_NONBLOCK);

    while (masterRead.size() < s2m.size() && std::chrono::steady_clock::now() < deadline)
    {
        uint8_t tmp[64]{};
        ssize_t n = ::read(masterFd, tmp, sizeof(tmp));
        if (n > 0)
        {
            masterRead.insert(masterRead.end(), tmp, tmp + n);
        }
        else
        {
            std::this_thread::sleep_for(5ms);
        }
    }
    EXPECT_EQ(masterRead, s2m);

    // Closing master simulates cable unplug / peer termination.
    ::close(masterFd);
    masterFd = -1;

    ASSERT_TRUE(rec.waitDisconnects(1));
    EXPECT_FALSE(serial.isConnected());

    serial.stop();
}
#endif

/* ==== SerialDiscovery Auto-Detection Unit Tests ========================== */

TEST(TransportTest, SerialDiscoveryScoringAndSelection)
{
    using namespace vso::server_transport;

    SerialPortInfo bt{};
    bt.port    = "/dev/cu.Bluetooth-Incoming-Port";
    bt.product = "Bluetooth";
    EXPECT_EQ(scoreVsoSerialPort(bt), 0);

    SerialPortInfo stlink{};
    stlink.port    = "COM4";
    stlink.vid     = 0x0483u;
    stlink.pid     = 0x3752u;
    stlink.product = "STM32 STLink";
    // Debugger serial ports (ST-Link / CMSIS-DAP) are debug-only and must never be auto-selected.
    EXPECT_EQ(scoreVsoSerialPort(stlink), 0);

    SerialPortInfo cmsisDap{};
    cmsisDap.port    = "COM8";
    cmsisDap.vid     = 0x0D28u;
    cmsisDap.pid     = 0x0204u;
    cmsisDap.product = "CMSIS-DAP";
    EXPECT_EQ(scoreVsoSerialPort(cmsisDap), 0);

    SerialPortInfo genericVcp{};
    genericVcp.port    = "COM6";
    genericVcp.vid     = 0x0483u;
    genericVcp.pid     = 0x5740u;
    genericVcp.product = "USB Serial Device";
    EXPECT_EQ(scoreVsoSerialPort(genericVcp), 50);

    SerialPortInfo vsoBySerial{};
    vsoBySerial.port         = "COM7";
    vsoBySerial.vid          = 0x1209u;
    vsoBySerial.pid          = 0x0001u;
    vsoBySerial.serialNumber = "VSO-AABBCCDDEEFF";
    EXPECT_EQ(scoreVsoSerialPort(vsoBySerial), 80);

    SerialPortInfo vsoExact{};
    vsoExact.port         = "COM5";
    vsoExact.vid          = kVsoUsbVendorId;
    vsoExact.pid          = kVsoUsbProductId;
    vsoExact.manufacturer = "VMX Serial Observer";
    vsoExact.product      = "VSO Audio Controller";
    vsoExact.serialNumber = "VSO-112233445566";
    EXPECT_EQ(scoreVsoSerialPort(vsoExact), 100);

    // Exact VSO USB-C firmware beats generic VCP, debugger ports, and unrelated ports.
    const auto best1 = findBestVsoSerialPort({bt, stlink, cmsisDap, genericVcp, vsoBySerial, vsoExact});
    ASSERT_TRUE(best1.has_value());
    EXPECT_EQ(best1->port, "COM5");

    // Never falls back to ST-Link or CMSIS-DAP debugger UART when native USB-C isn't plugged in.
    EXPECT_FALSE(findBestVsoSerialPort({bt, stlink, cmsisDap}).has_value());

    // Returns empty when only unrelated ports exist.
    EXPECT_FALSE(findBestVsoSerialPort({bt}).has_value());

    // Human-readable formatting includes port, VID:PID, product, and serial.
    const std::string desc = formatSerialPortInfo(vsoExact);
    EXPECT_NE(desc.find("COM5"), std::string::npos);
    EXPECT_NE(desc.find("0483:5740"), std::string::npos);
    EXPECT_NE(desc.find("VSO Audio Controller"), std::string::npos);
    EXPECT_NE(desc.find("VSO-112233445566"), std::string::npos);
}

#if defined(__APPLE__)
TEST(TransportTest, SerialTransportDynamicPortResolverHotplug)
{
    int masterFd = -1;
    int slaveFd  = -1;
    char slaveName[128]{};
    ASSERT_EQ(::openpty(&masterFd, &slaveFd, slaveName, nullptr, nullptr), 0);

    struct termios tio{};
    ASSERT_EQ(::tcgetattr(masterFd, &tio), 0);
    ::cfmakeraw(&tio);
    ASSERT_EQ(::tcsetattr(masterFd, TCSANOW, &tio), 0);

    // Simulate device absent on first 2 probes, then hot-plugged on probe 3.
    std::atomic<int> probes{0};
    SerialConfig cfg;
    cfg.port              = "auto";
    cfg.baudRate          = 115200u;
    cfg.autoReconnect     = true;
    cfg.reconnectInterval = 30ms;
    cfg.portResolver      = [&probes, path = std::string(slaveName)]() -> std::optional<std::string>
    {
        if (probes.fetch_add(1) < 2)
        {
            return std::nullopt;
        }
        return path;
    };

    SerialTransport  serial(cfg);
    EndpointRecorder rec;
    serial.setCallbacks(rec.makeCallbacks());

    ASSERT_TRUE(serial.start());
    ASSERT_TRUE(rec.waitConnects(1, 3s));
    EXPECT_GE(probes.load(), 3);
    EXPECT_NE(serial.endpointDescription().find(slaveName), std::string::npos);

    ::close(slaveFd);
    ::close(masterFd);
    serial.stop();
}
#endif
