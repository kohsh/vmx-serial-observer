/**
 * @file RenodeBridgeClient.h
 * @brief Thread-safe TCP bridge client connecting the virtual front panel to
 * Renode's `VsoFrontPanel.cs`.
 * @ingroup vso_client_front_panel_sim
 */
#pragma once

/* ========================================================================== */
/* Library Includes                                                           */
/* ========================================================================== */
#include <vso/client_front_panel_sim/KnobController.h>
#include <vso/client_front_panel_sim/PanelProtocol.h>

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace vso::client_front_panel_sim
{

/**
 * @addtogroup vso_client_front_panel_sim
 * @{
 */

/**
 * @brief Thread-safe snapshot of the latest emulated hardware telemetry and LCD
 * pixels.
 */
struct PanelSnapshot
{
    bool bConnected =
        false; ///< `true` when TCP link to `VsoFrontPanel.cs` is live.
    bool    bLedOn = false; ///< Latest PC13 LED state.
    uint8_t backlightPct =
        100U; ///< Latest TIM2_CH2 PWM backlight duty `[0..100]`.
    uint64_t frameCount = 0U;          ///< Cumulative RGB565 frames received.
    std::vector<uint16_t> framebuffer; ///< Latest 320x240 RGB565 pixel buffer.

    PanelSnapshot() : framebuffer(kFramePixelCount, 0U)
    {
    }
};

/**
 * @brief Background auto-reconnecting TCP client for `VsoFrontPanel.cs`.
 *
 * Continuously reads `VF` RGB565 frames via @ref FrameStreamParser on a
 * dedicated receiver thread while allowing the UI (or unit test) thread to send
 * 4-byte encoder and button commands safely.
 */
class RenodeBridgeClient
{
  public:
    /**
     * @brief Construct a bridge client targeting @p host : @p port.
     *
     * @param host IPv4 address of the Renode front-panel server (typically
     *             `"127.0.0.1"`).
     * @param port TCP port exposed by `VsoFrontPanel.cs` (default `9100`).
     */
    RenodeBridgeClient(std::string host, uint16_t port);

    /// Stops the background worker thread and closes any open socket.
    ~RenodeBridgeClient();

    RenodeBridgeClient(const RenodeBridgeClient &)            = delete;
    RenodeBridgeClient &operator=(const RenodeBridgeClient &) = delete;

    /// Start the background auto-reconnecting receiver thread (idempotent).
    void start();

    /// Signal the receiver thread to terminate cleanly and join it
    /// (idempotent).
    void stop();

    /**
     * @brief Send a rotary-encoder detent command over the active TCP
     * connection.
     *
     * @param encId   Encoder channel (`1` or `2`).
     * @param detents Signed mechanical detents (`0` is a no-op returning
     *                `false`).
     * @return `true` if the 4-byte command was written to the socket.
     */
    bool sendEncoder(uint8_t encId, int8_t detents);

    /**
     * @brief Send a pushbutton state command over the active TCP connection.
     *
     * @param btnId    Button channel (`1` or `2`).
     * @param bPressed `true` for pressed, `false` for released.
     * @return `true` if the 4-byte command was written to the socket.
     */
    bool sendButton(uint8_t btnId, bool bPressed);

    /**
     * @brief Dispatch an abstract @ref PanelCommand over the active TCP
     * connection.
     *
     * @param cmd Encoder or button command emitted by @ref
     *            FrontPanelInputController.
     * @return `true` if the command was written to the socket.
     */
    bool sendCommand(const PanelCommand &cmd);

    /**
     * @brief Copy latest telemetry and (if dirty) framebuffer pixels into @p
     * out.
     *
     * @param[out] out Destination snapshot updated with latest state.
     * @return `true` if a new framebuffer arrived since the previous
     * `consumeFrame()` call.
     */
    bool consumeFrame(PanelSnapshot &out);

    /// Copy the current telemetry and full framebuffer snapshot without
    /// clearing the dirty flag.
    [[nodiscard]] PanelSnapshot snapshot() const;

    /// Return `true` when currently connected to `VsoFrontPanel.cs`.
    [[nodiscard]] bool isConnected() const;

    /// Return cumulative count of decoded RGB565 frames received on this client.
    [[nodiscard]] uint64_t frameCount() const;

  private:
#ifdef _WIN32
    using SocketHandle = uintptr_t;
#else
    using SocketHandle = int;
#endif

    bool sendRaw(const std::array<uint8_t, kCommandPacketSize> &cmd);
    void rxLoop();
    void sleepInterruptibleMs(int totalMs) const;

    std::string       m_host;
    uint16_t          m_port = 0U;
    std::atomic<bool> m_bRunning{false};
    std::thread       m_rxThread;

    mutable std::mutex m_txMutex;
    SocketHandle       m_sock;

    mutable std::mutex m_stateMutex;
    PanelSnapshot      m_state;
    bool               m_bFbDirty = false;
};

/** @} */

} // namespace vso::client_front_panel_sim
