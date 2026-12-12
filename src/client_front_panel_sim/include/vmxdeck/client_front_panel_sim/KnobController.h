/**
 * @file KnobController.h
 * @brief SDL2-free rotary-knob geometry, drag-to-detent conversion, and
 * long-press state machine.
 * @ingroup vmxdeck_client_front_panel_sim
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmxdeck/client_front_panel_sim/PanelLayout.h>

/* ==== Standard Library Includes =========================================== */
#include <cstdint>
#include <vector>

namespace vmxdeck::client_front_panel_sim
{

/**
 * @addtogroup vmxdeck_client_front_panel_sim
 * @{
 */

/// Default angular step per rotary detent (radians) for visual knob rotation.
inline constexpr float kRadiansPerDetent = 0.35F;

/// Vertical drag distance (pixels) required to emit one encoder detent.
inline constexpr int kPixelsPerDetent = 12;

/// Extra circular hit-testing padding (pixels) around each knob's outer radius.
inline constexpr int kKnobHitPadding = 8;

/// Default hold duration (milliseconds) for the convenience long-press shortcut
/// (`L` / right-click K2).
inline constexpr uint32_t kDefaultLongPressMs = 850U;

/**
 * @brief Abstract host-to-Renode hardware input command produced by @ref
 * FrontPanelInputController.
 */
struct PanelCommand
{
    /**
     * @brief Command discriminant matching `VmxDeckFrontPanel.cs` wire tags (`'E'`
     * / `'B'`).
     */
    enum class Kind : uint8_t
    {
        Encoder, ///< Relative mechanical detent injection (`value` = signed
                 ///< detents).
        Button,  ///< Pushbutton assertion/release (`value` = `1` pressed, `0`
                 ///< released).
    };

    Kind    kind  = Kind::Encoder; ///< Target peripheral type.
    uint8_t id    = 0U;            ///< Knob index (`1` = K1 NAV, `2` = K2 VOL).
    int8_t  value = 0; ///< Signed detents (Encoder) or `1`/`0` (Button).

    bool operator==(const PanelCommand &other) const = default;
};

/**
 * @brief Geometry and transient interaction state of a single virtual rotary
 * encoder knob.
 */
struct KnobWidget
{
    uint8_t     id        = 1U;    ///< Encoder/button channel (`1` or `2`).
    int         cx        = 0;     ///< Center X coordinate in window pixels.
    int         cy        = 0;     ///< Center Y coordinate in window pixels.
    int         radius    = 42;    ///< Nominal cap radius in pixels.
    const char *pTitle    = "";    ///< Primary label rendered beneath the knob.
    const char *pSubtitle = "";    ///< Secondary control hint label.
    float angleRad  = -1.5707963F; ///< Current pointer notch angle in radians.
    bool  bPressed  = false; ///< Whether the pushbutton is currently asserted.
    bool  bDragging = false; ///< Whether left-button vertical drag is active.
    int   dragLastY = 0;     ///< Previous mouse Y sample during drag.
    int   dragAccum = 0;     ///< Sub-detent vertical drag pixel accumulator.
};

/**
 * @brief Circular hit test against a virtual knob (including @ref
 * kKnobHitPadding tolerance).
 *
 * @param knob Target knob geometry.
 * @param mx   Cursor X coordinate in window pixels.
 * @param my   Cursor Y coordinate in window pixels.
 * @return `true` if `(mx, my)` lies within the interactive hit circle.
 */
bool hitKnob(const KnobWidget &knob, int mx, int my);

/**
 * @brief Pure, deterministic input controller for the two STM32 front-panel
 * knobs.
 *
 * Translates keyboard, mouse wheel, click-and-drag, and timed long-press
 * interactions into ordered lists of @ref PanelCommand events ready to forward
 * to @ref RenodeBridgeClient.
 */
class FrontPanelInputController
{
  public:
    /// Construct K1 (NAV) and K2 (VOL) placed for the board's panel size
    /// (@ref computePanelLayout() of @ref kLcdWidth x @ref kLcdHeight).
    FrontPanelInputController();

    /// Construct K1 (NAV) and K2 (VOL) at the knob positions of @p layout.
    explicit FrontPanelInputController(const PanelLayout &layout);

    /// Construct with custom knob geometries (useful for layout overrides and
    /// unit tests).
    FrontPanelInputController(KnobWidget k1, KnobWidget k2);

    /// Read-only access to knob 1 (NAV).
    [[nodiscard]] const KnobWidget &knob1() const
    {
        return m_knob1;
    }

    /// Read-only access to knob 2 (VOL).
    [[nodiscard]] const KnobWidget &knob2() const
    {
        return m_knob2;
    }

    /// Return `true` while a convenience timed long-press on K1 is counting
    /// down.
    [[nodiscard]] bool isTimedHoldActive() const
    {
        return m_bK1TimedHold;
    }

    /**
     * @brief Advance internal timers (releases a convenience K1 long-press once
     * elapsed).
     *
     * @param nowMs Monotonic host timestamp in milliseconds.
     * @return Zero or one button-release @ref PanelCommand.
     */
    std::vector<PanelCommand> tick(uint32_t nowMs);

    /**
     * @brief Rotate an encoder by @p detents mechanical steps and update its
     * visual angle.
     *
     * @param encId   Encoder channel (`1` or `2`).
     * @param detents Signed mechanical detents (`0` is ignored).
     * @return Emitted encoder command (empty if @p detents is zero or @p encId
     * is invalid).
     */
    std::vector<PanelCommand> rotateEncoder(uint8_t encId, int8_t detents);

    /**
     * @brief Directly press or release a knob pushbutton (e.g. from keyboard
     * shortcuts).
     *
     * @param btnId    Button channel (`1` or `2`).
     * @param bPressed `true` on keydown, `false` on keyup.
     * @return Emitted button command (empty if @p btnId is invalid).
     */
    std::vector<PanelCommand> setButton(uint8_t btnId, bool bPressed);

    /**
     * @brief Trigger a timed hold on K1 (used for the 850 ms Sleep/Wake
     * long-press shortcut).
     *
     * @param nowMs  Current monotonic timestamp in milliseconds.
     * @param holdMs Duration to hold K1 before @ref tick releases it.
     * @return Button-press command for K1.
     */
    std::vector<PanelCommand>
    triggerK1LongPress(uint32_t nowMs, uint32_t holdMs = kDefaultLongPressMs);

    /**
     * @brief Handle a mouse wheel event over either knob.
     *
     * Wheel-up over K1 navigates upward (`-1`); wheel-up over K2 raises volume
     * (`+1`).
     *
     * @param mx     Cursor X coordinate.
     * @param my     Cursor Y coordinate.
     * @param wheelY Vertical wheel delta (`>0` up, `<0` down).
     * @return Zero or one encoder command.
     */
    std::vector<PanelCommand> onMouseWheel(int mx, int my, int wheelY);

    /**
     * @brief Handle a mouse button press event.
     *
     * Left-click starts a press + potential vertical drag on the hit knob;
     * right-click on K1 triggers @ref triggerK1LongPress.
     *
     * @param mx           Cursor X coordinate.
     * @param my           Cursor Y coordinate.
     * @param bLeftButton  `true` if left mouse button was pressed.
     * @param bRightButton `true` if right mouse button was pressed.
     * @param nowMs        Current monotonic timestamp in milliseconds.
     * @return Emitted button command(s).
     */
    std::vector<PanelCommand> onMouseDown(
        int      mx,
        int      my,
        bool     bLeftButton,
        bool     bRightButton,
        uint32_t nowMs
    );

    /**
     * @brief Handle mouse motion while dragging a knob vertically.
     *
     * Once accumulated vertical drag exceeds @ref kPixelsPerDetent, any pending
     * click press is released first so the gesture acts purely as knob
     * rotation.
     *
     * @param my Current cursor Y coordinate.
     * @return Zero or more commands (optional button release followed by
     * encoder detents).
     */
    std::vector<PanelCommand> onMouseMove(int my);

    /**
     * @brief Handle mouse button release.
     *
     * @param bLeftButton `true` if the left mouse button was released.
     * @return Zero or more button-release commands.
     */
    std::vector<PanelCommand> onMouseUp(bool bLeftButton);

  private:
    KnobWidget *findKnob(uint8_t id);
    static void handleDrag(
        KnobWidget                &knob,
        int                        my,
        int                        sign,
        std::vector<PanelCommand> &out
    );

    KnobWidget m_knob1;
    KnobWidget m_knob2;
    bool       m_bK1TimedHold  = false;
    uint32_t   m_k1ReleaseAtMs = 0U;
};

/** @} */

} // namespace vmxdeck::client_front_panel_sim
