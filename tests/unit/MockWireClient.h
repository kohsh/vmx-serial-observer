/**
 * @file MockWireClient.h
 * @brief Minimal wire-protocol client for host unit tests: sends encoded
 *        frames over a transport and collects the decoded replies.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <gtest/gtest.h>
#include <vso/server_transport/ITransport.h>
#include <vso/wire_protocol/codec.h>
#include <vso/wire_protocol/frame.h>
#include <vso/wire_protocol/vmx_serial_if.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace vso::testing
{

/* ==== Types =============================================================== */

/**
 * @brief Test-side wire client bound to one end of a transport.
 *
 * Encodes outgoing messages with a running sequence number and decodes every
 * frame the server sends into a message list that tests can wait on.
 */
class MockWireClient
{
  public:
    explicit MockWireClient(
        std::shared_ptr<vso::server_transport::ITransport> pTransport
    )
    : m_pTransport(std::move(pTransport))
    {
        vsoFrameDecoderInit(&m_decoder);
        m_pTransport->setCallbacks(
            vso::server_transport::TransportCallbacks{
                .onConnected     = [] {},
                .onDisconnected  = [](const std::string &) {},
                .onBytesReceived = [this](std::span<const uint8_t> data)
                { onBytes(data); },
            }
        );
    }

    ~MockWireClient()
    {
        try
        {
            m_pTransport->stop();
        }
        catch (...) // NOLINT(bugprone-empty-catch)
        {
            // Destructor must never propagate exceptions.
        }
    }

    MockWireClient(const MockWireClient &)            = delete;
    MockWireClient &operator=(const MockWireClient &) = delete;

    bool start()
    {
        return m_pTransport->start();
    }

    void stop()
    {
        m_pTransport->stop();
    }

    uint8_t send(
        vsoMessage_t msg
    )
    {
        msg.header.version = VSO_PROTOCOL_VERSION;
        msg.header.seq     = m_seq++;

        std::array<uint8_t, VSO_MAX_ENCODED_FRAME_SIZE> frame{};
        size_t                                          frameLen = 0U;
        EXPECT_EQ(
            vsoEncodeMessage(&msg, frame.data(), frame.size(), &frameLen),
            VSO_STATUS_OK
        );
        EXPECT_TRUE(
            m_pTransport->send(std::span<const uint8_t>(frame.data(), frameLen))
        );
        return msg.header.seq;
    }

    uint8_t sendHello(
        uint16_t requestedPeakPeriodMs = 0U
    )
    {
        vsoMessage_t msg{};
        msg.header.msgType = VSO_MSG_CLIENT_HELLO;
        msg.body.clientHello.maxFrameSize =
            static_cast<uint16_t>(VSO_MAX_ENCODED_FRAME_SIZE);
        msg.body.clientHello.requestedPeakPeriodMs = requestedPeakPeriodMs;
        msg.body.clientHello.capabilities          = 0U;
        return send(msg);
    }

    bool waitUntil(
        const std::function<bool(const std::vector<vsoMessage_t> &)> &pred,
        std::chrono::milliseconds timeout = std::chrono::milliseconds(2000)
    )
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        return m_cv.wait_for(
            lock, timeout, [this, &pred] { return pred(m_messages); }
        );
    }

    std::vector<vsoMessage_t> takeMessages()
    {
        const std::scoped_lock lock(m_mutex);
        auto                   out = std::move(m_messages);
        m_messages.clear();
        return out;
    }

    [[nodiscard]] std::vector<vsoMessage_t> copyMessages() const
    {
        const std::scoped_lock lock(m_mutex);
        return m_messages;
    }

  private:
    void onBytes(
        std::span<const uint8_t> data
    )
    {
        const std::scoped_lock lock(m_mutex);
        vsoFrameDecoderFeed(
            &m_decoder, data.data(), data.size(),
            [](const uint8_t *pPkt, size_t pktLen, void *pUserData)
            {
                auto        *pSelf = static_cast<MockWireClient *>(pUserData);
                vsoMessage_t decoded{};
                if (vsoDecodePacket(pPkt, pktLen, &decoded) == VSO_STATUS_OK)
                {
                    pSelf->m_messages.push_back(decoded);
                }
            },
            this
        );
        m_cv.notify_all();
    }

    std::shared_ptr<vso::server_transport::ITransport> m_pTransport;
    mutable std::mutex                                 m_mutex;
    std::condition_variable                            m_cv;
    vsoFrameDecoder_t                                  m_decoder{};
    std::vector<vsoMessage_t>                          m_messages;
    uint8_t                                            m_seq = 1U;
};

} // namespace vso::testing
