/**
 * @file KnobController.h
 * @brief SDL2-free rotary-knob geometry, drag-to-detent conversion, and long-press state machine.
 * @ingroup vso_client_front_panel_sim
 */

#ifndef VSO_CLIENT_FRONT_PANEL_SIM_KNOB_CONTROLLER_H
#define VSO_CLIENT_FRONT_PANEL_SIM_KNOB_CONTROLLER_H

#include <cstdint>
#include <vector>

namespace vso::client_front_panel_sim
{

/**
 * @addtogroup vso_client_front_panel_sim
 * @{
 */

/// Default angular step per rotary detent (radians) for visual knob rotation.
inline constexpr float kRadiansPerDetent = 0.35f;

/// Vertical drag distance (pixels) required to emit one encoder detent.
inline constexpr int kPixelsPerDetent = 12;

/// Extra circular hit-testing padding (pixels) around each knob's outer radius.
inline constexpr int kKnobHitPadding = 8;

/// Default hold duration (milliseconds) for the convenience long-press shortcut (`L` / right-click K2).
inline constexpr uint32_t kDefaultLongPressMs = 850u;

/**
 * @brief Abstract host-to-Renode hardware input command produced by @ref FrontPanelInputController.
 */
struct PanelCommand
{
    /**
     * @brief Command discriminant matching `VsoFrontPanel.cs` wire tags (`'E'` / `'B'`).
     */
    enum class Kind : uint8_t
    {
        Encoder, ///< Relative mechanical detent injection (`value` = signed detents).
        Button,  ///< Pushbutton assertion/release (`value` = `1` pressed, `0` released).
    };

    Kind    kind  = Kind::Encoder; ///< Target peripheral type.
    uint8_t id    = 0u;            ///< Knob index (`1` = K1 NAV, `2` = K2 VOL).
    int8_t  value = 0;             ///< Signed detents (Encoder) or `1`/`0` (Button).

    bool operator==(const PanelCommand &other) const = default;
};

/**
 * @brief Geometry and transient interaction state of a single virtual rotary encoder knob.
 */
struct KnobWidget
{
    uint8_t     id          = 1u;          ///< Encoder/button channel (`1` or `2`).
    int         cx          = 0;           ///< Center X coordinate in window pixels.
    int         cy          = 0;           ///< Center Y coordinate in window pixels.
    int         radius      = 42;          ///< Nominal cap radius in pixels.
    const char *title       = "";          ///< Primary label rendered beneath the knob.
    const char *subtitle    = "";          ///< Secondary control hint label.
    float       angle_rad   = -1.5707963f; ///< Current pointer notch angle in radians.
    bool        pressed     = false;       ///< Whether the pushbutton is currently asserted.
    bool        dragging    = false;       ///< Whether left-button vertical drag is active.
    int         drag_last_y = 0;           ///< Previous mouse Y sample during drag.
    int         drag_accum  = 0;           ///< Sub-detent vertical drag pixel accumulator.
};

/**
 * @brief Circular hit test against a virtual knob (including @ref kKnobHitPadding tolerance).
 *
 * @param knob Target knob geometry.
 * @param mx   Cursor X coordinate in window pixels.
 * @param my   Cursor Y coordinate in window pixels.
 * @return `true` if `(mx, my)` lies within the interactive hit circle.
 */
bool hitKnob(const KnobWidget &knob, int mx, int my);

/**
 * @brief Pure, deterministic input controller for the two STM32 front-panel knobs.
 *
 * Translates keyboard, mouse wheel, click-and-drag, and timed long-press interactions
 * into ordered lists of @ref PanelCommand events ready to forward to @ref RenodeBridgeClient.
 */
class FrontPanelInputController
{
public:
    /// Construct the default K1 (NAV) and K2 (VOL) layout matching the 700x692 enclosure window.
    FrontPanelInputController();

    /// Construct with custom knob geometries (useful for layout overrides and unit tests).
    FrontPanelInputController(KnobWidget k1, KnobWidget k2);

    /// Read-only access to knob 1 (NAV).
    const KnobWidget &knob1() const { return knob1_; }

    /// Read-only access to knob 2 (VOL).
    const KnobWidget &knob2() const { return knob2_; }

    /// Return `true` while a convenience timed long-press on K1 is counting down.
    bool isTimedHoldActive() const { return k1_timed_hold_; }

    /**
     * @brief Advance internal timers (releases a convenience K1 long-press once elapsed).
     *
     * @param now_ms Monotonic host timestamp in milliseconds.
     * @return Zero or one button-release @ref PanelCommand.
     */
    std::vector<PanelCommand> tick(uint32_t now_ms);

    /**
     * @brief Rotate an encoder by @p detents mechanical steps and update its visual angle.
     *
     * @param enc_id  Encoder channel (`1` or `2`).
     * @param detents Signed mechanical detents (`0` is ignored).
     * @return Emitted encoder command (empty if @p detents is zero or @p enc_id is invalid).
     */
    std::vector<PanelCommand> rotateEncoder(uint8_t enc_id, int8_t detents);

    /**
     * @brief Directly press or release a knob pushbutton (e.g. from keyboard shortcuts).
     *
     * @param btn_id  Button channel (`1` or `2`).
     * @param pressed `true` on keydown, `false` on keyup.
     * @return Emitted button command (empty if @p btn_id is invalid).
     */
    std::vector<PanelCommand> setButton(uint8_t btn_id, bool pressed);

    /**
     * @brief Trigger a timed hold on K1 (used for the 850 ms Sleep/Wake long-press shortcut).
     *
     * @param now_ms  Current monotonic timestamp in milliseconds.
     * @param hold_ms Duration to hold K1 before @ref tick releases it.
     * @return Button-press command for K1.
     */
    std::vector<PanelCommand> triggerK1LongPress(uint32_t now_ms, uint32_t hold_ms = kDefaultLongPressMs);

    /**
     * @brief Handle a mouse wheel event over either knob.
     *
     * Wheel-up over K1 navigates upward (`-1`); wheel-up over K2 raises volume (`+1`).
     *
     * @param mx      Cursor X coordinate.
     * @param my      Cursor Y coordinate.
     * @param wheel_y Vertical wheel delta (`>0` up, `<0` down).
     * @return Zero or one encoder command.
     */
    std::vector<PanelCommand> onMouseWheel(int mx, int my, int wheel_y);

    /**
     * @brief Handle a mouse button press event.
     *
     * Left-click starts a press + potential vertical drag on the hit knob; right-click on K1
     * triggers @ref triggerK1LongPress.
     *
     * @param mx           Cursor X coordinate.
     * @param my           Cursor Y coordinate.
     * @param left_button  `true` if left mouse button was pressed.
     * @param right_button `true` if right mouse button was pressed.
     * @param now_ms       Current monotonic timestamp in milliseconds.
     * @return Emitted button command(s).
     */
    std::vector<PanelCommand> onMouseDown(
        int      mx,
        int      my,
        bool     left_button,
        bool     right_button,
        uint32_t now_ms);

    /**
     * @brief Handle mouse motion while dragging a knob vertically.
     *
     * Once accumulated vertical drag exceeds @ref kPixelsPerDetent, any pending click press
     * is released first so the gesture acts purely as knob rotation.
     *
     * @param my Current cursor Y coordinate.
     * @return Zero or more commands (optional button release followed by encoder detents).
     */
    std::vector<PanelCommand> onMouseMove(int my);

    /**
     * @brief Handle mouse button release.
     *
     * @param left_button `true` if the left mouse button was released.
     * @return Zero or more button-release commands.
     */
    std::vector<PanelCommand> onMouseUp(bool left_button);

private:
    KnobWidget *findKnob(uint8_t id);
    void        handleDrag(KnobWidget &knob, int my, int sign, std::vector<PanelCommand> &out);

    KnobWidget knob1_;
    KnobWidget knob2_;
    bool       k1_timed_hold_    = false;
    uint32_t   k1_release_at_ms_ = 0u;
};

/** @} */

} // namespace vso::client_front_panel_sim

#endif // VSO_CLIENT_FRONT_PANEL_SIM_KNOB_CONTROLLER_H
