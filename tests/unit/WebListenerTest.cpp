/**
 * @file WebListenerTest.cpp
 * @brief Unit tests for `vmxdeck::web_service::WebListener`.
 */

/* ==== Application Includes ================================================ */
#include "EndpointRecorder.h"
#include "WebSocketTestClient.h"

/* ==== Library Includes ==================================================== */
#include <gtest/gtest.h>
#include <vmxdeck/web_service/WebListener.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace
{

using namespace std::chrono_literals;
using vmxdeck::server_transport::ITransport;
using vmxdeck::testing::EndpointRecorder;
using vmxdeck::testing::httpGet;
using vmxdeck::testing::httpGetKeepAlive;
using vmxdeck::testing::WebSocketTestClient;
using vmxdeck::web_service::WebAsset;
using vmxdeck::web_service::WebListener;
using vmxdeck::web_service::WebListenerConfig;

/* ==== Internal Types ====================================================== */

/** @brief One accepted connection; the recorder outlives the transport. */
struct Accepted
{
    std::unique_ptr<EndpointRecorder> pRecorder;
    std::shared_ptr<ITransport>       pTransport;
};

/** @brief Keeps accepted connections, starting them unless told not to. */
class AcceptLog
{
  public:
    explicit AcceptLog(
        bool bStart = true
    )
    : m_bStart(bStart)
    {
    }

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

    WebListener::AcceptHandler handler()
    {
        return [this](const std::shared_ptr<ITransport> &pTransport)
        {
            auto pRecorder = std::make_unique<EndpointRecorder>();
            pTransport->setCallbacks(pRecorder->makeCallbacks());
            if (m_bStart)
            {
                (void)pTransport->start();
            }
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

  private:
    const bool              m_bStart;
    std::mutex              m_mutex;
    std::condition_variable m_cv;
    std::vector<Accepted>   m_accepted;
};

/** @brief SIGINTs seen by onSigint(). */
volatile std::sig_atomic_t gSigints = 0;

extern "C" void
onSigint
(
    int /*signal*/
)
{
    gSigints = gSigints + 1;
}

/** @brief A two-file site. */
std::optional<WebAsset>
testAssets
(
    std::string_view path
)
{
    if (path == "/index.html")
    {
        return WebAsset{
            .body        = "<h1>VMX Deck</h1>",
            .contentType = "text/html; charset=utf-8",
        };
    }
    if (path == "/app.wasm")
    {
        return WebAsset{
            .body        = std::string_view("\0asm", 4U),
            .contentType = "application/wasm",
        };
    }
    return std::nullopt;
}

WebListenerConfig
loopback
(
    size_t maxConnections = 8U
)
{
    return {
        .bindHost       = "127.0.0.1",
        .port           = 0U,
        .maxConnections = maxConnections,
        .assets         = testAssets,
    };
}

} // namespace

/* ==== Tests =============================================================== */

TEST(
    WebListenerTest,
    ServesThePageAndNothingElse
)
{
    WebListener listener(loopback());
    ASSERT_TRUE(listener.start()) << listener.lastError();
    EXPECT_TRUE(listener.isListening());
    EXPECT_NE(listener.boundPort(), 0U);
    EXPECT_EQ(
        listener.endpointDescription(),
        "http://127.0.0.1:" + std::to_string(listener.boundPort())
    );

    const auto index = httpGet(listener.boundPort(), "/");
    EXPECT_EQ(index.status, 200);
    EXPECT_EQ(index.contentType, "text/html; charset=utf-8");
    EXPECT_EQ(index.body, "<h1>VMX Deck</h1>");

    const auto wasm = httpGet(listener.boundPort(), "/app.wasm");
    EXPECT_EQ(wasm.status, 200);
    EXPECT_EQ(wasm.contentType, "application/wasm");
    EXPECT_EQ(wasm.body.size(), 4U);

    EXPECT_EQ(httpGet(listener.boundPort(), "/missing").status, 404);
    EXPECT_EQ(
        httpGet(listener.boundPort(), "/static/../CMakeLists.txt").status, 404
    ) << "no files outside the asset table";
    listener.stop();
    EXPECT_FALSE(listener.isListening());
}

TEST(
    WebListenerTest,
    KeepAliveConnectionsGetTheRightResponses
)
{
    // A 404 must not leak into the next response on the same connection.
    WebListener listener(loopback());
    ASSERT_TRUE(listener.start());
    const auto responses = httpGetKeepAlive(
        listener.boundPort(), {"/missing", "/app.wasm", "/missing", "/"}
    );
    ASSERT_EQ(responses.size(), 4U);
    EXPECT_EQ(responses[0].status, 404);
    EXPECT_EQ(responses[1].status, 200);
    EXPECT_EQ(responses[1].contentType, "application/wasm");
    EXPECT_EQ(responses[1].body.size(), 4U);
    EXPECT_EQ(responses[2].status, 404);
    EXPECT_EQ(responses[3].status, 200);
    EXPECT_EQ(responses[3].body, "<h1>VMX Deck</h1>");
    listener.stop();
}

TEST(
    WebListenerTest,
    CarriesBytesBothWays
)
{
    WebListener listener(loopback());
    AcceptLog   log;
    listener.setAcceptHandler(log.handler());
    ASSERT_TRUE(listener.start());

    WebSocketTestClient client;
    ASSERT_EQ(client.connect(listener.boundPort()), 101);
    ASSERT_TRUE(log.waitCount(1U));
    auto &accepted = log.at(0U);
    EXPECT_TRUE(accepted.pRecorder->waitConnects(1));
    EXPECT_TRUE(accepted.pTransport->isConnected());
    EXPECT_EQ(
        accepted.pTransport->endpointDescription().rfind("ws://127.0.0.1:", 0U),
        0U
    );
    EXPECT_EQ(listener.connectionCount(), 1U);

    ASSERT_TRUE(client.sendBinary({1U, 2U, 3U, 0U}));
    ASSERT_TRUE(accepted.pRecorder->waitBytes(4U));
    EXPECT_EQ(
        accepted.pRecorder->copyReceived(),
        (std::vector<uint8_t>{1U, 2U, 3U, 0U})
    );

    // A larger message, past the 125-byte short length.
    std::vector<uint8_t> big(300U);
    for (size_t i = 0U; i < big.size(); ++i)
    {
        big[i] = static_cast<uint8_t>(i);
    }
    const std::vector<uint8_t> reply = {9U, 8U, 7U};
    EXPECT_TRUE(accepted.pTransport->send(reply));
    EXPECT_TRUE(accepted.pTransport->send(big));
    ASSERT_TRUE(client.waitBytes(reply.size() + big.size()));
    auto got = client.received();
    EXPECT_EQ(std::vector<uint8_t>(got.begin(), got.begin() + 3), reply);
    listener.stop();
}

TEST(
    WebListenerTest,
    BytesBeforeStartAreKept
)
{
    WebListener listener(loopback());
    AcceptLog   log(false);
    listener.setAcceptHandler(log.handler());
    ASSERT_TRUE(listener.start());

    WebSocketTestClient client;
    ASSERT_EQ(client.connect(listener.boundPort()), 101);
    ASSERT_TRUE(log.waitCount(1U));
    ASSERT_TRUE(client.sendBinary({5U, 6U}));
    std::this_thread::sleep_for(50ms);

    auto &accepted = log.at(0U);
    EXPECT_TRUE(accepted.pRecorder->copyReceived().empty());
    ASSERT_TRUE(accepted.pTransport->start());
    EXPECT_TRUE(accepted.pRecorder->waitBytes(2U));
    listener.stop();
}

TEST(
    WebListenerTest,
    ClientsOverTheCapAreRefused
)
{
    WebListener listener(loopback(1U));
    AcceptLog   log;
    listener.setAcceptHandler(log.handler());
    ASSERT_TRUE(listener.start());

    WebSocketTestClient first;
    ASSERT_EQ(first.connect(listener.boundPort()), 101);
    ASSERT_TRUE(log.waitCount(1U));

    WebSocketTestClient second;
    EXPECT_NE(second.connect(listener.boundPort()), 101);

    // The first leaving frees its slot.
    first.close();
    EXPECT_TRUE(log.at(0U).pRecorder->waitDisconnects(1));
    WebSocketTestClient third;
    EXPECT_EQ(third.connect(listener.boundPort()), 101);
    EXPECT_TRUE(log.waitCount(2U));
    listener.stop();
}

TEST(
    WebListenerTest,
    ClientClosingReportsADisconnectOnce
)
{
    WebListener listener(loopback());
    AcceptLog   log;
    listener.setAcceptHandler(log.handler());
    ASSERT_TRUE(listener.start());

    WebSocketTestClient client;
    ASSERT_EQ(client.connect(listener.boundPort()), 101);
    ASSERT_TRUE(log.waitCount(1U));
    client.close();
    auto &accepted = log.at(0U);
    EXPECT_TRUE(accepted.pRecorder->waitDisconnects(1));
    EXPECT_FALSE(accepted.pTransport->isConnected());
    const std::vector<uint8_t> late = {1U};
    EXPECT_FALSE(accepted.pTransport->send(late));
    std::this_thread::sleep_for(50ms);
    EXPECT_FALSE(accepted.pRecorder->waitDisconnects(2, 0ms))
        << "reported once";
    EXPECT_EQ(listener.connectionCount(), 0U);
    listener.stop();
}

TEST(
    WebListenerTest,
    StopDisconnectsEveryoneAndStartListensAgain
)
{
    WebListener listener(loopback());
    AcceptLog   log;
    listener.setAcceptHandler(log.handler());
    ASSERT_TRUE(listener.start());

    WebSocketTestClient a;
    WebSocketTestClient b;
    ASSERT_EQ(a.connect(listener.boundPort()), 101);
    ASSERT_EQ(b.connect(listener.boundPort()), 101);
    ASSERT_TRUE(log.waitCount(2U));

    listener.stop();
    EXPECT_TRUE(log.at(0U).pRecorder->waitDisconnects(1));
    EXPECT_TRUE(log.at(1U).pRecorder->waitDisconnects(1));
    EXPECT_EQ(
        log.at(0U).pRecorder->lastDisconnectReason, "server stopped listening"
    );
    EXPECT_TRUE(a.waitClosed());
    EXPECT_EQ(listener.boundPort(), 0U);

    ASSERT_TRUE(listener.start());
    WebSocketTestClient c;
    EXPECT_EQ(c.connect(listener.boundPort()), 101);
    EXPECT_TRUE(log.waitCount(3U));
    listener.stop();
}

TEST(
    WebListenerTest,
    LeavesSignalsToTheProcess
)
{
    // Crow takes SIGINT and SIGTERM for itself unless told not to, which
    // would keep the server from shutting down (and quietly stop the page).
    gSigints            = 0;
    const auto  pBefore = std::signal(SIGINT, onSigint);
    WebListener listener(loopback());
    ASSERT_TRUE(listener.start());
    (void)std::raise(SIGINT);
    EXPECT_EQ(gSigints, 1) << "the process's handler still runs";
    EXPECT_EQ(httpGet(listener.boundPort(), "/").status, 200)
        << "still serving";
    listener.stop();
    (void)std::signal(SIGINT, pBefore);
}

TEST(
    WebListenerTest,
    ABadBindAddressFails
)
{
    WebListenerConfig cfg = loopback();
    cfg.bindHost          = "not-an-address";
    WebListener listener(cfg);
    EXPECT_FALSE(listener.start());
    EXPECT_FALSE(listener.isListening());
    EXPECT_NE(listener.lastError().find("not-an-address"), std::string::npos)
        << listener.lastError();
}
