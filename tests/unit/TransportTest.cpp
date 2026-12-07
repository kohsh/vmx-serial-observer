/**
 * @file TransportTest.cpp
 * @brief Unit tests for `vso::server_transport` implementations and serial
 *        auto-detection.
 */

/* ========================================================================== */
/* Library Includes                                                           */
/* ========================================================================== */
#include <gtest/gtest.h>
#include <vso/server_transport/InMemoryTransport.h>
#include <vso/server_transport/SerialDiscovery.h>
#include <vso/server_transport/SerialTransport.h>
#include <vso/server_transport/TcpClientTransport.h>
#include <vso/server_transport/TcpServerTransport.h>

/* ========================================================================== */
/* System Includes                                                            */
/* ========================================================================== */
#ifdef __APPLE__
#include <fcntl.h>
#include <termios.h>
#include <unistd.h>
#include <util.h>
#endif

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <span>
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

/* ========================================================================== */
/* Internal Types                                                             */
/* ========================================================================== */

struct EndpointRecorder
{
    std::mutex              mutex;
    std::condition_variable cv;
    int                     connectCount    = 0;
    int                     disconnectCount = 0;
    std::string             lastDisconnectReason;
    std::vector<uint8_t>    received;
    size_t                  receiveChunks = 0U;

    TransportCallbacks makeCallbacks()
    {
        return TransportCallbacks{
            .onConnected =
                [this]
            {
                {
                    const std::scoped_lock lock(mutex);
                    connectCount++;
                }
                cv.notify_all();
            },
            .onDisconnected =
                [this](const std::string &reason)
            {
                {
                    const std::scoped_lock lock(mutex);
                    disconnectCount++;
                    lastDisconnectReason = reason;
                }
                cv.notify_all();
            },
            .onBytesReceived =
                [this](std::span<const uint8_t> data)
            {
                {
                    const std::scoped_lock lock(mutex);
                    received.insert(received.end(), data.begin(), data.end());
                    receiveChunks++;
                }
                cv.notify_all();
            },
        };
    }

    bool waitConnects(int target, std::chrono::milliseconds timeout = 3000ms)
    {
        std::unique_lock<std::mutex> lock(mutex);
        return cv.wait_for(lock, timeout,
                           [this, target] { return connectCount >= target; });
    }

    bool waitDisconnects(int target, std::chrono::milliseconds timeout = 3000ms)
    {
        std::unique_lock<std::mutex> lock(mutex);
        return cv.wait_for(lock, timeout, [this, target]
                           { return disconnectCount >= target; });
    }

    bool waitBytes(size_t                    targetSize,
                   std::chrono::milliseconds timeout = 3000ms)
    {
        std::unique_lock<std::mutex> lock(mutex);
        return cv.wait_for(lock, timeout, [this, targetSize]
                           { return received.size() >= targetSize; });
    }

    std::vector<uint8_t> copyReceived()
    {
        const std::scoped_lock lock(mutex);
        return received;
    }

    void clearReceived()
    {
        const std::scoped_lock lock(mutex);
        received.clear();
        receiveChunks = 0U;
    }
};

#ifdef __APPLE__

/* ========================================================================== */
/* Forward Declarations                                                       */
/* ========================================================================== */

bool                 openRawPty(int &masterFd, int &slaveFd, char *pSlaveName);
std::vector<uint8_t> readFdUntilSize(int fd, size_t targetSize,
                                     std::chrono::milliseconds timeout);

/* ========================================================================== */
/* Static Function Implementations                                            */
/* ========================================================================== */

bool openRawPty(int &masterFd, int &slaveFd, char *pSlaveName)
{
    if (::openpty(&masterFd, &slaveFd, pSlaveName, nullptr, nullptr) != 0)
    {
        return false;
    }

    struct termios tio{};
    if (::tcgetattr(masterFd, &tio) != 0)
    {
        return false;
    }
    ::cfmakeraw(&tio);
    return ::tcsetattr(masterFd, TCSANOW, &tio) == 0;
}

std::vector<uint8_t> readFdUntilSize(int fd, size_t targetSize,
                                     std::chrono::milliseconds timeout)
{
    std::vector<uint8_t> result;
    const auto           deadline = std::chrono::steady_clock::now() + timeout;
    const int            flags    = ::fcntl(fd, F_GETFL, 0);
    const int            nonBlock =
        static_cast<int>(static_cast<unsigned int>(flags) |
                         static_cast<unsigned int>(O_NONBLOCK));
    ::fcntl(fd, F_SETFL, nonBlock);

    while (result.size() < targetSize &&
           std::chrono::steady_clock::now() < deadline)
    {
        uint8_t       tmp[64]{};
        const ssize_t n = ::read(fd, tmp, sizeof(tmp));
        if (n > 0)
        {
            result.insert(result.end(), tmp, tmp + n);
        }
        else
        {
            std::this_thread::sleep_for(5ms);
        }
    }
    return result;
}

#endif

} // namespace

/* ========================================================================== */
/* Tests                                                                      */
/* ========================================================================== */

TEST(TransportTest, InMemoryBidirectionalAndChunking)
{
    EndpointRecorder serverRec;
    EndpointRecorder clientRec;

    auto [pServer, pClient] = InMemoryTransport::createPair();

    pServer->setCallbacks(serverRec.makeCallbacks());
    pClient->setCallbacks(clientRec.makeCallbacks());
    pServer->setMaxReceiveChunkSize(1U);

    EXPECT_FALSE(pServer->isConnected());
    EXPECT_TRUE(pServer->start());
    EXPECT_FALSE(pServer->isConnected());
    EXPECT_TRUE(pClient->start());

    EXPECT_TRUE(pServer->isConnected());
    EXPECT_TRUE(pClient->isConnected());
    EXPECT_EQ(serverRec.connectCount, 1);
    EXPECT_EQ(clientRec.connectCount, 1);

    const std::vector<uint8_t> c2s = {0x01U, 0x00U, 0x03U, 0xFEU, 0xFFU};
    const std::vector<uint8_t> s2c = {0xAAU, 0xBBU, 0xCCU};

    EXPECT_TRUE(pClient->send(c2s));
    EXPECT_TRUE(pServer->send(s2c));

    EXPECT_EQ(serverRec.copyReceived(), c2s);
    EXPECT_EQ(serverRec.receiveChunks, c2s.size());
    EXPECT_EQ(clientRec.copyReceived(), s2c);
    EXPECT_EQ(clientRec.receiveChunks, 1U);

    // Simulated disconnect & reconnect
    pServer->disconnect("cable pulled");
    EXPECT_FALSE(pServer->isConnected());
    EXPECT_FALSE(pClient->isConnected());
    EXPECT_FALSE(pClient->send(c2s));
    EXPECT_EQ(serverRec.disconnectCount, 1);
    EXPECT_EQ(clientRec.disconnectCount, 1);

    // Raw fault injection
    const std::vector<uint8_t> noise = {0xDEU, 0xADU};
    serverRec.clearReceived();
    pServer->injectIncomingBytes(noise);
    EXPECT_EQ(serverRec.copyReceived(), noise);

    pServer->connect();
    EXPECT_TRUE(pServer->isConnected());
    EXPECT_EQ(serverRec.connectCount, 2);

    pClient->stop();
    pServer->stop();
}

TEST(TransportTest, TcpClientComeAndGoLifecycle)
{
    TcpServerTransport server("127.0.0.1", 0U);
    EndpointRecorder   serverRec;
    server.setCallbacks(serverRec.makeCallbacks());

    ASSERT_TRUE(server.start());
    const uint16_t port = server.boundPort();
    ASSERT_GT(port, 0U);

    const std::vector<uint8_t> binaryPayload = {
        0x00U, 0x01U, 0x02U, 0x03U, 0x0AU, 0x0DU, 0xFEU, 0xFFU, 0x00U,
    };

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

    // Session 2: a fresh client launches and connects to the same server.
    {
        TcpClientTransport client2("127.0.0.1", port, false);
        EndpointRecorder   client2Rec;
        client2.setCallbacks(client2Rec.makeCallbacks());

        ASSERT_TRUE(client2.start());
        ASSERT_TRUE(serverRec.waitConnects(2));
        ASSERT_TRUE(client2Rec.waitConnects(1));

        const std::vector<uint8_t> secondMsg = {0x42U, 0x00U, 0x99U};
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
    // Pick an ephemeral port, stop server, start client with bAutoReconnect,
    // then restart server.
    uint16_t port = 0U;
    {
        TcpServerTransport probe("127.0.0.1", 0U);
        ASSERT_TRUE(probe.start());
        port = probe.boundPort();
        probe.stop();
    }
    ASSERT_GT(port, 0U);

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

#ifdef __APPLE__
TEST(TransportTest, SerialTransportOverMacOSPty)
{
    int  masterFd = -1;
    int  slaveFd  = -1;
    char slaveName[128]{};
    ASSERT_TRUE(openRawPty(masterFd, slaveFd, slaveName));

    // Close our extra slave fd after SerialTransport opens it.
    SerialConfig cfg;
    cfg.port              = slaveName;
    cfg.baudRate          = 115200U;
    cfg.bAutoReconnect    = false;
    cfg.reconnectInterval = 50ms;

    SerialTransport  serial(cfg);
    EndpointRecorder rec;
    serial.setCallbacks(rec.makeCallbacks());

    ASSERT_TRUE(serial.start());
    ASSERT_TRUE(rec.waitConnects(1));
    ::close(slaveFd);

    // Master -> SerialTransport (raw binary including NUL, ETX, CR, LF)
    const std::vector<uint8_t> m2s = {
        0x00U, 0x03U, 0x0AU, 0x0DU, 0x11U, 0x13U, 0xFEU, 0xFFU, 0x00U,
    };
    ASSERT_EQ(::write(masterFd, m2s.data(), m2s.size()),
              static_cast<ssize_t>(m2s.size()));
    ASSERT_TRUE(rec.waitBytes(m2s.size()));
    EXPECT_EQ(rec.copyReceived(), m2s);

    // SerialTransport -> Master
    const std::vector<uint8_t> s2m = {0x5AU, 0x00U, 0xA5U, 0x03U, 0x00U};
    ASSERT_TRUE(serial.send(s2m));
    EXPECT_EQ(readFdUntilSize(masterFd, s2m.size(), 2s), s2m);

    // Closing master simulates cable unplug / peer termination.
    ::close(masterFd);

    ASSERT_TRUE(rec.waitDisconnects(1));
    EXPECT_FALSE(serial.isConnected());

    serial.stop();
}
#endif

TEST(TransportTest, SerialDiscoveryScoringAndSelection)
{
    using namespace vso::server_transport;

    SerialPortInfo bt{};
    bt.port    = "/dev/cu.Bluetooth-Incoming-Port";
    bt.product = "Bluetooth";
    EXPECT_EQ(scoreVsoSerialPort(bt), 0);

    SerialPortInfo stlink{};
    stlink.port    = "COM4";
    stlink.vid     = 0x0483U;
    stlink.pid     = 0x3752U;
    stlink.product = "STM32 STLink";
    // Debugger serial ports (ST-Link / CMSIS-DAP) are debug-only and must
    // never be auto-selected.
    EXPECT_EQ(scoreVsoSerialPort(stlink), 0);

    SerialPortInfo cmsisDap{};
    cmsisDap.port    = "COM8";
    cmsisDap.vid     = 0x0D28U;
    cmsisDap.pid     = 0x0204U;
    cmsisDap.product = "CMSIS-DAP";
    EXPECT_EQ(scoreVsoSerialPort(cmsisDap), 0);

    SerialPortInfo genericVcp{};
    genericVcp.port    = "COM6";
    genericVcp.vid     = 0x0483U;
    genericVcp.pid     = 0x5740U;
    genericVcp.product = "USB Serial Device";
    EXPECT_EQ(scoreVsoSerialPort(genericVcp), 50);

    SerialPortInfo vsoBySerial{};
    vsoBySerial.port         = "COM7";
    vsoBySerial.vid          = 0x1209U;
    vsoBySerial.pid          = 0x0001U;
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

    // Exact VSO USB-C firmware beats generic VCP, debugger ports, and
    // unrelated ports.
    const auto best1 = findBestVsoSerialPort(
        {bt, stlink, cmsisDap, genericVcp, vsoBySerial, vsoExact});
    ASSERT_TRUE(best1.has_value());
    EXPECT_EQ(best1->port, "COM5");

    // Never falls back to ST-Link or CMSIS-DAP debugger UART when native USB-C
    // isn't plugged in.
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

#ifdef __APPLE__
TEST(TransportTest, SerialTransportDynamicPortResolverHotplug)
{
    int  masterFd = -1;
    int  slaveFd  = -1;
    char slaveName[128]{};
    ASSERT_TRUE(openRawPty(masterFd, slaveFd, slaveName));

    // Simulate device absent on first 2 probes, then hot-plugged on probe 3.
    std::atomic<int> probes{0};
    SerialConfig     cfg;
    cfg.port              = "auto";
    cfg.baudRate          = 115200U;
    cfg.bAutoReconnect    = true;
    cfg.reconnectInterval = 30ms;
    cfg.portResolver =
        [&probes, path = std::string(slaveName)]() -> std::optional<std::string>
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
