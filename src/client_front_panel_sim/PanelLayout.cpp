/**
 * @file PanelLayout.cpp
 * @brief Enclosure window geometry derived from the LCD size.
 * @ingroup vmxdeck_client_front_panel_sim
 */

/* ==== Library Includes ==================================================== */
#include <vmxdeck/client_front_panel_sim/PanelLayout.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>

namespace vmxdeck::client_front_panel_sim
{

/* ==== Internal Types ====================================================== */

namespace
{

constexpr int kMinWindowW  = 700; ///< Room for the status strip and knobs.
constexpr int kSideMargin  = 30;  ///< Gap either side of the LCD bezel.
constexpr int kLcdTop      = 36;  ///< Below the status strip.
constexpr int kKnobBelow   = 70;  ///< LCD bottom to knob centres.
constexpr int kWindowBelow = 176; ///< LCD bottom to window bottom.
constexpr int kKnobSpread  = 165; ///< Knob centre offset from window middle.
constexpr int kMax2xWidth  = 400; ///< Widest panel still shown at 2x.
constexpr int kMax2xHeight = 300; ///< Tallest panel still shown at 2x.

} // namespace

/* ==== Public Function Implementations ===================================== */

PanelLayout
computePanelLayout
(
    uint16_t lcdWidth,
    uint16_t lcdHeight
)
{
    PanelLayout layout;
    layout.scale =
        ((lcdWidth <= kMax2xWidth) && (lcdHeight <= kMax2xHeight)) ? 2 : 1;

    layout.lcd.w = static_cast<int>(lcdWidth) * layout.scale;
    layout.lcd.h = static_cast<int>(lcdHeight) * layout.scale;

    layout.windowW = std::max(kMinWindowW, layout.lcd.w + (2 * kSideMargin));
    layout.lcd.x   = (layout.windowW - layout.lcd.w) / 2;
    layout.lcd.y   = kLcdTop;

    const int lcdBottom = layout.lcd.y + layout.lcd.h;
    layout.windowH      = lcdBottom + kWindowBelow;
    layout.knobY        = lcdBottom + kKnobBelow;
    layout.knob1X       = (layout.windowW / 2) - kKnobSpread;
    layout.knob2X       = (layout.windowW / 2) + kKnobSpread;
    return layout;
}

} // namespace vmxdeck::client_front_panel_sim
