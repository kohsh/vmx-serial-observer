/**
 * @file TcpListenerTest.cpp
 * @brief Unit tests for `vmxdeck::server_transport::TcpListener`.
 */

/* ==== Application Includes ================================================ */
#include "EndpointRecorder.h"

/* ==== Library Includes ==================================================== */
#include <gtest/gtest.h>
#include <vmxdeck/server_transport/TcpClientTransport.h>
#include <vmxdeck/server_transport/TcpListener.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace
{

using namespace std::chrono_literals;
using vmxdeck::server_transport::ITransport;
using vmxdeck::server_transport::TcpClientTransport;
using vmxdeck::server_transport::TcpListener;
using vmxdeck::testing::EndpointRecorder;

/* ==== Internal Types ====================================================== */

/** @brief One connection the listener handed out, with its recorder.
 *
 * The recorder is declared first so it is destroyed last: the transport's
 * I/O thread may call into it until the transport stops. */
struct Accepted
{
    std::unique_ptr<EndpointRecorder> pRecorder;
    std::shared_ptr<ITransport>       pTransport;
};

/** @brief Starts every accepted connection and keeps it for assertions. */
class AcceptLog
{
  public:
    AcceptLog() = default;

    /** @brief Stops every connection before its recorder goes: a client
        closing at the end of a test makes the server side report a
        disconnect on its own thread. */
    ~AcceptLog()
    {
        for (const auto &accepted : m_accepted)
        {
            accepted.pTransport->stop();
        }
    }

    AcceptLog(const AcceptLog &)            = delete;
    AcceptLog &operator=(const AcceptLog &) = delete;
    AcceptLog(AcceptLog &&)                 = delete;
    AcceptLog &operator=(AcceptLog &&)      = delete;

    TcpListener::AcceptHandler handler()
    {
        return [this](const std::shared_ptr<ITransport> &pTransport)
        {
            auto pRecorder = std::make_unique<EndpointRecorder>();
            pTransport->setCallbacks(pRecorder->makeCallbacks());
            (void)pTransport->start();
            {
                const std::scoped_lock lock(m_mutex);
                m_accepted.push_back(
                    {
                        .pRecorder  = std::move(pRecorder),
                        .pTransport = pTransport,
                    }
                );
            }
            m_cv.notify_all();
        };
    }

    bool waitCount(
        size_t count
    )
    {
        std::unique_lock lock(m_mutex);
        return m_cv.wait_for(
            lock, 3s, [this, count] { return m_accepted.size() >= count; }
        );
    }

    Accepted &at(
        size_t index
    )
    {
        const std::scoped_lock lock(m_mutex);
        return m_accepted.at(index);
    }

    size_t size()
    {
        const std::scoped_lock lock(m_mutex);
        return m_accepted.size();
    }

  private:
    std::mutex              m_mutex;
    std::condition_variable m_cv;
    std::vector<Accepted>   m_accepted;
};

/** @brief A connected test client (recorder first, as in `Accepted`). */
struct Client
{
    std::unique_ptr<EndpointRecorder>   pRecorder;
    std::unique_ptr<TcpClientTransport> pTransport;
};

/* ==== Forward Declarations ================================================ */

Client connectClient(uint16_t port);

/* ==== Static Function Implementations ===================================== */

/** @brief Starts a client on @p port and waits for it to connect. */
Client
connectClient
(
    uint16_t port
)
{
    Client client{
        .pRecorder  = std::make_unique<EndpointRecorder>(),
        .pTransport = std::make_unique<TcpClientTransport>("127.0.0.1", port),
    };
    client.pTransport->setCallbacks(client.pRecorder->makeCallbacks());
    EXPECT_TRUE(client.pTransport->start());
    EXPECT_TRUE(client.pRecorder->waitConnects(1));
    return client;
}

/** @brief Waits until @p listener reports @p count live connections. */
bool
waitConnectionCount
(
    const TcpListener &listener,
    size_t             count
)
{
    const auto deadline = std::chrono::steady_clock::now() + 3s;
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (listener.connectionCount() == count)
        {
            return true;
        }
        std::this_thread::sleep_for(2ms);
    }
    return false;
}

} // namespace

/* ==== Tests =============================================================== */

TEST(
    TcpListenerTest,
    ServesSeveralClientsIndependently
)
{
    TcpListener listener({.bindHost = "127.0.0.1", .port = 0U});
    AcceptLog   log;
    listener.setAcceptHandler(log.handler());
    ASSERT_TRUE(listener.start());
    EXPECT_TRUE(listener.isListening());
    const uint16_t port = listener.boundPort();
    ASSERT_GT(port, 0U);
    EXPECT_EQ(
        listener.endpointDescription(),
        "tcp://127.0.0.1:" + std::to_string(port)
    );

    Client a = connectClient(port);
    Client b = connectClient(port);
    ASSERT_TRUE(log.waitCount(2U));
    ASSERT_TRUE(log.at(0).pRecorder->waitConnects(1));
    ASSERT_TRUE(log.at(1).pRecorder->waitConnects(1));
    EXPECT_EQ(listener.connectionCount(), 2U);
    EXPECT_TRUE(log.at(0).pTransport->isConnected());
    EXPECT_EQ(
        log.at(0).pTransport->endpointDescription().rfind(
            "tcp://127.0.0.1:", 0
        ),
        0U
    );

    // Each server-side transport talks only to its own client.
    const std::vector<uint8_t> toA = {0x01U, 0x02U};
    const std::vector<uint8_t> toB = {0x03U, 0x04U, 0x05U};
    ASSERT_TRUE(log.at(0).pTransport->send(toA));
    ASSERT_TRUE(log.at(1).pTransport->send(toB));
    ASSERT_TRUE(a.pRecorder->waitBytes(toA.size()));
    ASSERT_TRUE(b.pRecorder->waitBytes(toB.size()));
    EXPECT_EQ(a.pRecorder->copyReceived(), toA);
    EXPECT_EQ(b.pRecorder->copyReceived(), toB);

    const std::vector<uint8_t> fromB = {0xAAU, 0x00U, 0xBBU};
    ASSERT_TRUE(b.pTransport->send(fromB));
    ASSERT_TRUE(log.at(1).pRecorder->waitBytes(fromB.size()));
    EXPECT_EQ(log.at(1).pRecorder->copyReceived(), fromB);
    EXPECT_TRUE(log.at(0).pRecorder->copyReceived().empty());

    // One client leaving ends only its own transport.
    a.pTransport->stop();
    ASSERT_TRUE(log.at(0).pRecorder->waitDisconnects(1));
    EXPECT_FALSE(log.at(0).pTransport->isConnected());
    EXPECT_TRUE(waitConnectionCount(listener, 1U));
    EXPECT_TRUE(log.at(1).pTransport->isConnected());
    EXPECT_FALSE(log.at(0).pTransport->start()) << "transports are single-use";

    listener.stop();
}

TEST(
    TcpListenerTest,
    ClientsOverTheCapAreTurnedAway
)
{
    TcpListener listener(
        {.bindHost = "127.0.0.1", .port = 0U, .maxConnections = 1U}
    );
    AcceptLog log;
    listener.setAcceptHandler(log.handler());
    ASSERT_TRUE(listener.start());

    Client first = connectClient(listener.boundPort());
    ASSERT_TRUE(log.waitCount(1U));

    // The second client's TCP handshake completes, then the server closes it.
    Client second = connectClient(listener.boundPort());
    EXPECT_TRUE(second.pRecorder->waitDisconnects(1));
    EXPECT_EQ(log.size(), 1U);

    first.pTransport->stop();
    ASSERT_TRUE(waitConnectionCount(listener, 0U));
    const Client third = connectClient(listener.boundPort());
    EXPECT_TRUE(log.waitCount(2U)) << "a freed slot is reused";
    listener.stop();
}

TEST(
    TcpListenerTest,
    StopDisconnectsEveryoneAndStartListensAgain
)
{
    TcpListener listener({.bindHost = "127.0.0.1", .port = 0U});
    AcceptLog   log;
    listener.setAcceptHandler(log.handler());
    ASSERT_TRUE(listener.start());

    Client a = connectClient(listener.boundPort());
    Client b = connectClient(listener.boundPort());
    ASSERT_TRUE(log.waitCount(2U));
    ASSERT_TRUE(log.at(1).pRecorder->waitConnects(1));

    listener.stop();
    EXPECT_FALSE(listener.isListening());
    EXPECT_TRUE(log.at(0).pRecorder->waitDisconnects(1));
    EXPECT_TRUE(log.at(1).pRecorder->waitDisconnects(1));
    EXPECT_EQ(
        log.at(0).pRecorder->lastDisconnectReason, "server stopped listening"
    );
    EXPECT_TRUE(a.pRecorder->waitDisconnects(1));
    EXPECT_TRUE(b.pRecorder->waitDisconnects(1));
    EXPECT_EQ(listener.connectionCount(), 0U);
    listener.stop(); // idempotent

    ASSERT_TRUE(listener.start());
    const Client c = connectClient(listener.boundPort());
    EXPECT_TRUE(log.waitCount(3U));
    listener.stop();
}

TEST(
    TcpListenerTest,
    ServerSideDisconnectEndsTheConnection
)
{
    TcpListener listener({.bindHost = "127.0.0.1", .port = 0U});
    AcceptLog   log;
    listener.setAcceptHandler(log.handler());
    ASSERT_TRUE(listener.start());

    Client client = connectClient(listener.boundPort());
    ASSERT_TRUE(log.waitCount(1U));
    ASSERT_TRUE(log.at(0).pRecorder->waitConnects(1));

    log.at(0).pTransport->stop();
    EXPECT_TRUE(client.pRecorder->waitDisconnects(1));
    EXPECT_TRUE(waitConnectionCount(listener, 0U));
    listener.stop();
}

TEST(
    TcpListenerTest,
    RejectsAnInvalidBindAddress
)
{
    TcpListener listener({.bindHost = "not-an-address", .port = 0U});
    EXPECT_FALSE(listener.start());
    EXPECT_FALSE(listener.isListening());
    EXPECT_EQ(listener.boundPort(), 0U);
    EXPECT_EQ(listener.endpointDescription(), "tcp://not-an-address:0");
}
