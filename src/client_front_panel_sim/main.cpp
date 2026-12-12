/**
 * @file client_front_panel_sim/main.cpp
 * @brief Interactive SDL2 Virtual Front-Panel GUI for Renode full-ELF
 * STM32F411CE emulation.
 * @ingroup vmxdeck_client_front_panel_sim
 *
 * Thin SDL2 presentation shell backed by @ref
 * vmxdeck::client_front_panel_sim::RenodeBridgeClient and @ref
 * vmxdeck::client_front_panel_sim::FrontPanelInputController. Displays the live
 * board-sized RGB565 ST7789VW LCD framebuffer (see @ref
 * vmxdeck::client_front_panel_sim::computePanelLayout) with simulated TIM2 PWM
 * backlight dimming and PC13 LED state, and injects interactive rotary encoder
 * detents and pushbutton press/release events back into the emulated STM32.
 */

/* ==== Library Includes ==================================================== */
#include <SDL.h>
#include <vmxdeck/client_front_panel_sim/KnobController.h>
#include <vmxdeck/client_front_panel_sim/PanelProtocol.h>
#include <vmxdeck/client_front_panel_sim/RenodeBridgeClient.h>

/* ==== Standard Library Includes =========================================== */
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <numbers>
#include <string>
#include <vector>

/* ==== Internal Types ====================================================== */

namespace
{

using vmxdeck::client_front_panel_sim::backlightOverlayAlpha;
using vmxdeck::client_front_panel_sim::computePanelLayout;
using vmxdeck::client_front_panel_sim::FrontPanelInputController;
using vmxdeck::client_front_panel_sim::kLcdHeight;
using vmxdeck::client_front_panel_sim::kLcdWidth;
using vmxdeck::client_front_panel_sim::KnobWidget;
using vmxdeck::client_front_panel_sim::PanelCommand;
using vmxdeck::client_front_panel_sim::PanelLayout;
using vmxdeck::client_front_panel_sim::PanelSnapshot;
using vmxdeck::client_front_panel_sim::RenodeBridgeClient;

constexpr int kLcdW = static_cast<int>(kLcdWidth);
constexpr int kLcdH = static_cast<int>(kLcdHeight);

} // namespace

/* ==== Forward Declarations ================================================ */

namespace
{

const PanelLayout &layout();
uint16_t           parsePortArg(const char *pArg, uint16_t fallback);
void               dispatchCommands(
    RenodeBridgeClient              &client,
    const std::vector<PanelCommand> &cmds
);
const uint8_t *font5x7Glyph(char ch);

void drawTextSdl(
    SDL_Renderer *pRenderer,
    int           x,
    int           y,
    const char   *pText,
    int           scale,
    SDL_Color     col
);
void
drawFilledCircle(SDL_Renderer *pRenderer, int cx, int cy, int r, SDL_Color col);
void drawCircleOutline(
    SDL_Renderer *pRenderer,
    int           cx,
    int           cy,
    int           r,
    SDL_Color     col
);
void
drawKnob(SDL_Renderer *pRenderer, const KnobWidget &knob, SDL_Color accent);
void saveScreenshotBmp(const std::vector<uint16_t> &fb, const char *pPath);
void handleKeyDown(
    const SDL_KeyboardEvent   &keyEv,
    RenodeBridgeClient        &client,
    FrontPanelInputController &controls,
    bool                      &bQuit
);
void handleKeyUp(
    const SDL_KeyboardEvent   &keyEv,
    RenodeBridgeClient        &client,
    FrontPanelInputController &controls
);
void handleSdlEvent(
    const SDL_Event           &ev,
    RenodeBridgeClient        &client,
    FrontPanelInputController &controls,
    bool                      &bQuit
);
void renderFrame(
    SDL_Renderer                    *pRenderer,
    SDL_Texture                     *pLcdTex,
    const PanelSnapshot             &snap,
    const FrontPanelInputController &controls
);
int runApp(int argc, const char *const *ppArgv);

} // namespace

/* ==== Public Function Implementations ===================================== */

int
main
(
    int    argc,
    char **argv // NOLINT(misc-const-correctness)
)
{
    try
    {
        return runApp(argc, argv);
    }
    catch (const std::exception &ex)
    {
        std::fprintf(stderr, "Fatal error: %s\n", ex.what());
        return 1;
    }
    catch (...)
    {
        std::fprintf(stderr, "Fatal unknown error\n");
        return 1;
    }
}

/* ==== Static Function Implementations ===================================== */

namespace
{

/// Enclosure geometry for the board's panel size.
const PanelLayout &
layout()
{
    static const PanelLayout kLayout =
        computePanelLayout(kLcdWidth, kLcdHeight);
    return kLayout;
}

uint16_t
parsePortArg
(
    const char *pArg,
    uint16_t    fallback
)
{
    if (pArg == nullptr || *pArg == '\0')
    {
        return fallback;
    }
    char      *pEnd = nullptr;
    const long val  = std::strtol(pArg, &pEnd, 10);
    if (pEnd == pArg || *pEnd != '\0' || val < 0 || val > 65535)
    {
        return fallback;
    }
    return static_cast<uint16_t>(val);
}

void
dispatchCommands
(
    RenodeBridgeClient              &client,
    const std::vector<PanelCommand> &cmds
)
{
    for (const auto &cmd : cmds)
    {
        (void)client.sendCommand(cmd);
    }
}

const uint8_t *
font5x7Glyph
(
    char ch
)
{
    static constexpr uint8_t kFont5x7[95][5] = {
        {0x00U, 0x00U, 0x00U, 0x00U, 0x00U}, // ' '
        {0x00U, 0x00U, 0x5FU, 0x00U, 0x00U}, // '!'
        {0x00U, 0x07U, 0x00U, 0x07U, 0x00U}, // '"'
        {0x14U, 0x7FU, 0x14U, 0x7FU, 0x14U}, // '#'
        {0x24U, 0x2AU, 0x7FU, 0x2AU, 0x12U}, // '$'
        {0x23U, 0x13U, 0x08U, 0x64U, 0x62U}, // '%'
        {0x36U, 0x49U, 0x55U, 0x22U, 0x50U}, // '&'
        {0x00U, 0x05U, 0x03U, 0x00U, 0x00U}, // '\''
        {0x00U, 0x1CU, 0x22U, 0x41U, 0x00U}, // '('
        {0x00U, 0x41U, 0x22U, 0x1CU, 0x00U}, // ')'
        {0x14U, 0x08U, 0x3EU, 0x08U, 0x14U}, // '*'
        {0x08U, 0x08U, 0x3EU, 0x08U, 0x08U}, // '+'
        {0x00U, 0x50U, 0x30U, 0x00U, 0x00U}, // ','
        {0x08U, 0x08U, 0x08U, 0x08U, 0x08U}, // '-'
        {0x00U, 0x60U, 0x60U, 0x00U, 0x00U}, // '.'
        {0x20U, 0x10U, 0x08U, 0x04U, 0x02U}, // '/'
        {0x3EU, 0x51U, 0x49U, 0x45U, 0x3EU}, // '0'
        {0x00U, 0x42U, 0x7FU, 0x40U, 0x00U}, // '1'
        {0x42U, 0x61U, 0x51U, 0x49U, 0x46U}, // '2'
        {0x21U, 0x41U, 0x45U, 0x4BU, 0x31U}, // '3'
        {0x18U, 0x14U, 0x12U, 0x7FU, 0x10U}, // '4'
        {0x27U, 0x45U, 0x45U, 0x45U, 0x39U}, // '5'
        {0x3CU, 0x4AU, 0x49U, 0x49U, 0x30U}, // '6'
        {0x01U, 0x71U, 0x09U, 0x05U, 0x03U}, // '7'
        {0x36U, 0x49U, 0x49U, 0x49U, 0x36U}, // '8'
        {0x06U, 0x49U, 0x49U, 0x29U, 0x1EU}, // '9'
        {0x00U, 0x36U, 0x36U, 0x00U, 0x00U}, // ':'
        {0x00U, 0x56U, 0x36U, 0x00U, 0x00U}, // ';'
        {0x08U, 0x14U, 0x22U, 0x41U, 0x00U}, // '<'
        {0x14U, 0x14U, 0x14U, 0x14U, 0x14U}, // '='
        {0x00U, 0x41U, 0x22U, 0x14U, 0x08U}, // '>'
        {0x02U, 0x01U, 0x51U, 0x09U, 0x06U}, // '?'
        {0x32U, 0x49U, 0x79U, 0x41U, 0x3EU}, // '@'
        {0x7EU, 0x11U, 0x11U, 0x11U, 0x7EU}, // 'A'
        {0x7FU, 0x49U, 0x49U, 0x49U, 0x36U}, // 'B'
        {0x3EU, 0x41U, 0x41U, 0x41U, 0x22U}, // 'C'
        {0x7FU, 0x41U, 0x41U, 0x22U, 0x1CU}, // 'D'
        {0x7FU, 0x49U, 0x49U, 0x49U, 0x41U}, // 'E'
        {0x7FU, 0x09U, 0x09U, 0x09U, 0x01U}, // 'F'
        {0x3EU, 0x41U, 0x49U, 0x49U, 0x7AU}, // 'G'
        {0x7FU, 0x08U, 0x08U, 0x08U, 0x7FU}, // 'H'
        {0x00U, 0x41U, 0x7FU, 0x41U, 0x00U}, // 'I'
        {0x20U, 0x40U, 0x41U, 0x3FU, 0x01U}, // 'J'
        {0x7FU, 0x08U, 0x14U, 0x22U, 0x41U}, // 'K'
        {0x7FU, 0x40U, 0x40U, 0x40U, 0x40U}, // 'L'
        {0x7FU, 0x02U, 0x0CU, 0x02U, 0x7FU}, // 'M'
        {0x7FU, 0x04U, 0x08U, 0x10U, 0x7FU}, // 'N'
        {0x3EU, 0x41U, 0x41U, 0x41U, 0x3EU}, // 'O'
        {0x7FU, 0x09U, 0x09U, 0x09U, 0x06U}, // 'P'
        {0x3EU, 0x41U, 0x51U, 0x21U, 0x5EU}, // 'Q'
        {0x7FU, 0x09U, 0x19U, 0x29U, 0x46U}, // 'R'
        {0x46U, 0x49U, 0x49U, 0x49U, 0x31U}, // 'S'
        {0x01U, 0x01U, 0x7FU, 0x01U, 0x01U}, // 'T'
        {0x3FU, 0x40U, 0x40U, 0x40U, 0x3FU}, // 'U'
        {0x1FU, 0x20U, 0x40U, 0x20U, 0x1FU}, // 'V'
        {0x3FU, 0x40U, 0x38U, 0x40U, 0x3FU}, // 'W'
        {0x63U, 0x14U, 0x08U, 0x14U, 0x63U}, // 'X'
        {0x07U, 0x08U, 0x70U, 0x08U, 0x07U}, // 'Y'
        {0x61U, 0x51U, 0x49U, 0x45U, 0x43U}, // 'Z'
        {0x00U, 0x7FU, 0x41U, 0x41U, 0x00U}, // '['
        {0x02U, 0x04U, 0x08U, 0x10U, 0x20U}, // '\\'
        {0x00U, 0x41U, 0x41U, 0x7FU, 0x00U}, // ']'
        {0x04U, 0x02U, 0x01U, 0x02U, 0x04U}, // '^'
        {0x40U, 0x40U, 0x40U, 0x40U, 0x40U}, // '_'
        {0x00U, 0x01U, 0x02U, 0x04U, 0x00U}, // '`'
        {0x20U, 0x54U, 0x54U, 0x54U, 0x78U}, // 'a'
        {0x7FU, 0x48U, 0x44U, 0x44U, 0x38U}, // 'b'
        {0x38U, 0x44U, 0x44U, 0x44U, 0x20U}, // 'c'
        {0x38U, 0x44U, 0x44U, 0x48U, 0x7FU}, // 'd'
        {0x38U, 0x54U, 0x54U, 0x54U, 0x18U}, // 'e'
        {0x08U, 0x7EU, 0x09U, 0x01U, 0x02U}, // 'f'
        {0x0CU, 0x52U, 0x52U, 0x52U, 0x3EU}, // 'g'
        {0x7FU, 0x08U, 0x04U, 0x04U, 0x78U}, // 'h'
        {0x00U, 0x44U, 0x7DU, 0x40U, 0x00U}, // 'i'
        {0x20U, 0x40U, 0x44U, 0x3DU, 0x00U}, // 'j'
        {0x7FU, 0x10U, 0x28U, 0x44U, 0x00U}, // 'k'
        {0x00U, 0x41U, 0x7FU, 0x40U, 0x00U}, // 'l'
        {0x7CU, 0x04U, 0x18U, 0x04U, 0x78U}, // 'm'
        {0x7CU, 0x08U, 0x04U, 0x04U, 0x78U}, // 'n'
        {0x38U, 0x44U, 0x44U, 0x44U, 0x38U}, // 'o'
        {0x7CU, 0x14U, 0x14U, 0x14U, 0x08U}, // 'p'
        {0x08U, 0x14U, 0x14U, 0x18U, 0x7CU}, // 'q'
        {0x7CU, 0x08U, 0x04U, 0x04U, 0x08U}, // 'r'
        {0x48U, 0x54U, 0x54U, 0x54U, 0x20U}, // 's'
        {0x04U, 0x3FU, 0x44U, 0x40U, 0x20U}, // 't'
        {0x3CU, 0x40U, 0x40U, 0x20U, 0x7CU}, // 'u'
        {0x1CU, 0x20U, 0x40U, 0x20U, 0x1CU}, // 'v'
        {0x3CU, 0x40U, 0x30U, 0x40U, 0x3CU}, // 'w'
        {0x44U, 0x28U, 0x10U, 0x28U, 0x44U}, // 'x'
        {0x0CU, 0x50U, 0x50U, 0x50U, 0x3CU}, // 'y'
        {0x44U, 0x64U, 0x54U, 0x4CU, 0x44U}, // 'z'
        {0x00U, 0x08U, 0x36U, 0x41U, 0x00U}, // '{'
        {0x00U, 0x00U, 0x7FU, 0x00U, 0x00U}, // '|'
        {0x00U, 0x41U, 0x36U, 0x08U, 0x00U}, // '}'
        {0x10U, 0x08U, 0x08U, 0x10U, 0x08U}, // '~'
    };
    const auto code = static_cast<uint8_t>(ch);
    if (code < 0x20U || code > 0x7EU)
    {
        return kFont5x7['?' - 0x20U];
    }
    return kFont5x7[code - 0x20U];
}

void
drawTextSdl
(
    SDL_Renderer *pRenderer,
    int           x,
    int           y,
    const char   *pText,
    int           scale,
    SDL_Color     col
)
{
    SDL_SetRenderDrawColor(pRenderer, col.r, col.g, col.b, col.a);
    int cx = x;
    for (const char *pCh = pText; *pCh != '\0'; ++pCh)
    {
        const uint8_t *pCols = font5x7Glyph(*pCh);
        for (int colIdx = 0; colIdx < 5; ++colIdx)
        {
            const uint8_t bits = pCols[colIdx];
            for (int rowIdx = 0; rowIdx < 7; ++rowIdx)
            {
                if ((bits & (1U << static_cast<unsigned>(rowIdx))) != 0U)
                {
                    const SDL_Rect px{
                        .x = cx + (colIdx * scale),
                        .y = y + (rowIdx * scale),
                        .w = scale,
                        .h = scale,
                    };
                    SDL_RenderFillRect(pRenderer, &px);
                }
            }
        }
        cx += 6 * scale;
    }
}

void
drawFilledCircle
(
    SDL_Renderer *pRenderer,
    int           cx,
    int           cy,
    int           r,
    SDL_Color     col
)
{
    SDL_SetRenderDrawColor(pRenderer, col.r, col.g, col.b, col.a);
    for (int dy = -r; dy <= r; ++dy)
    {
        const int dx = static_cast<int>(
            std::sqrt(static_cast<double>((r * r) - (dy * dy)))
        );
        SDL_RenderDrawLine(pRenderer, cx - dx, cy + dy, cx + dx, cy + dy);
    }
}

void
drawCircleOutline
(
    SDL_Renderer *pRenderer,
    int           cx,
    int           cy,
    int           r,
    SDL_Color     col
)
{
    SDL_SetRenderDrawColor(pRenderer, col.r, col.g, col.b, col.a);
    for (int deg = 0; deg < 360; ++deg)
    {
        const double rad = static_cast<double>(deg) * std::numbers::pi / 180.0;
        const int    px  = cx + static_cast<int>(std::round(std::cos(rad) * r));
        const int    py  = cy + static_cast<int>(std::round(std::sin(rad) * r));
        SDL_RenderDrawPoint(pRenderer, px, py);
    }
}

void
drawKnob
(
    SDL_Renderer     *pRenderer,
    const KnobWidget &knob,
    SDL_Color         accent
)
{
    const SDL_Color ringCol =
        knob.bPressed ? SDL_Color{.r = 250, .g = 204, .b = 21, .a = 255}
                      : accent;
    drawFilledCircle(
        pRenderer, knob.cx, knob.cy, knob.radius + 4,
        SDL_Color{.r = 30, .g = 41, .b = 59, .a = 255}
    );
    drawCircleOutline(pRenderer, knob.cx, knob.cy, knob.radius + 4, ringCol);
    drawCircleOutline(pRenderer, knob.cx, knob.cy, knob.radius + 3, ringCol);

    const SDL_Color capCol =
        knob.bPressed ? SDL_Color{.r = 51, .g = 65, .b = 85, .a = 255}
                      : SDL_Color{.r = 22, .g = 27, .b = 34, .a = 255};
    drawFilledCircle(pRenderer, knob.cx, knob.cy, knob.radius - 4, capCol);
    drawCircleOutline(
        pRenderer, knob.cx, knob.cy, knob.radius - 4,
        SDL_Color{.r = 71, .g = 85, .b = 105, .a = 255}
    );

    /* Radial notch line showing rotation angle. */
    const auto angle    = static_cast<double>(knob.angleRad);
    const auto outerRad = static_cast<double>(knob.radius - 9);
    const int  ix0 =
        knob.cx + static_cast<int>(std::round(std::cos(angle) * 10.0));
    const int iy0 =
        knob.cy + static_cast<int>(std::round(std::sin(angle) * 10.0));
    const int ix1 =
        knob.cx + static_cast<int>(std::round(std::cos(angle) * outerRad));
    const int iy1 =
        knob.cy + static_cast<int>(std::round(std::sin(angle) * outerRad));
    SDL_SetRenderDrawColor(pRenderer, ringCol.r, ringCol.g, ringCol.b, 255);
    for (int offset = -1; offset <= 1; ++offset)
    {
        SDL_RenderDrawLine(pRenderer, ix0 + offset, iy0, ix1 + offset, iy1);
        SDL_RenderDrawLine(pRenderer, ix0, iy0 + offset, ix1, iy1 + offset);
    }

    const int titleW = static_cast<int>(std::strlen(knob.pTitle)) * 12;
    drawTextSdl(
        pRenderer, knob.cx - (titleW / 2), knob.cy + knob.radius + 14,
        knob.pTitle, 2, SDL_Color{.r = 240, .g = 246, .b = 252, .a = 255}
    );

    const int subW = static_cast<int>(std::strlen(knob.pSubtitle)) * 6;
    drawTextSdl(
        pRenderer, knob.cx - (subW / 2), knob.cy + knob.radius + 34,
        knob.pSubtitle, 1, SDL_Color{.r = 139, .g = 148, .b = 158, .a = 255}
    );
}

void
saveScreenshotBmp
(
    const std::vector<uint16_t> &fb,
    const char                  *pPath
)
{
    SDL_Surface *pSurface = SDL_CreateRGBSurfaceWithFormatFrom(
        const_cast<uint16_t *>(fb.data()), kLcdW, kLcdH, 16, kLcdW * 2,
        SDL_PIXELFORMAT_RGB565
    );
    if (pSurface != nullptr)
    {
        if (SDL_SaveBMP(pSurface, pPath) == 0)
        {
            std::printf("Saved %dx%d screenshot to %s\n", kLcdW, kLcdH, pPath);
        }
        SDL_FreeSurface(pSurface);
    }
}

void
handleKeyDown
(
    const SDL_KeyboardEvent   &keyEv,
    RenodeBridgeClient        &client,
    FrontPanelInputController &controls,
    bool                      &bQuit
)
{
    const SDL_Keycode sym = keyEv.keysym.sym;
    if (keyEv.repeat != 0U &&
        (sym == SDLK_m || sym == SDLK_SPACE || sym == SDLK_TAB ||
         sym == SDLK_RETURN || sym == SDLK_l))
    {
        return;
    }

    switch (sym)
    {
        case SDLK_ESCAPE:
        case SDLK_q: bQuit = true; break;
        case SDLK_UP:
        case SDLK_w:
            dispatchCommands(client, controls.rotateEncoder(1U, -1));
            break;
        case SDLK_DOWN:
        case SDLK_s:
            dispatchCommands(client, controls.rotateEncoder(1U, 1));
            break;
        case SDLK_LEFT:
        case SDLK_a:
            dispatchCommands(client, controls.rotateEncoder(2U, -1));
            break;
        case SDLK_RIGHT:
        case SDLK_d:
            dispatchCommands(client, controls.rotateEncoder(2U, 1));
            break;
        case SDLK_m:
        case SDLK_SPACE:
            dispatchCommands(client, controls.setButton(2U, true));
            break;
        case SDLK_TAB:
        case SDLK_RETURN:
            dispatchCommands(client, controls.setButton(1U, true));
            break;
        case SDLK_l:
            dispatchCommands(
                client, controls.triggerK1LongPress(SDL_GetTicks())
            );
            break;
        case SDLK_F12:
        {
            const PanelSnapshot cur = client.snapshot();
            saveScreenshotBmp(cur.framebuffer, "vmxdeck_lcd_capture.bmp");
            break;
        }
        default: break;
    }
}

void
handleKeyUp
(
    const SDL_KeyboardEvent   &keyEv,
    RenodeBridgeClient        &client,
    FrontPanelInputController &controls
)
{
    const SDL_Keycode sym = keyEv.keysym.sym;
    if (sym == SDLK_m || sym == SDLK_SPACE)
    {
        dispatchCommands(client, controls.setButton(2U, false));
    }
    else if (sym == SDLK_TAB || sym == SDLK_RETURN)
    {
        dispatchCommands(client, controls.setButton(1U, false));
    }
}

void
handleSdlEvent
(
    const SDL_Event           &ev,
    RenodeBridgeClient        &client,
    FrontPanelInputController &controls,
    bool                      &bQuit
)
{
    switch (ev.type)
    {
        case SDL_QUIT: bQuit = true; break;

        case SDL_KEYDOWN: handleKeyDown(ev.key, client, controls, bQuit); break;

        case SDL_KEYUP: handleKeyUp(ev.key, client, controls); break;

        case SDL_MOUSEWHEEL:
        {
            int mx = 0;
            int my = 0;
            SDL_GetMouseState(&mx, &my);
            dispatchCommands(client, controls.onMouseWheel(mx, my, ev.wheel.y));
            break;
        }

        case SDL_MOUSEBUTTONDOWN:
            dispatchCommands(
                client, controls.onMouseDown(
                            ev.button.x, ev.button.y,
                            ev.button.button == SDL_BUTTON_LEFT,
                            ev.button.button == SDL_BUTTON_RIGHT, SDL_GetTicks()
                        )
            );
            break;

        case SDL_MOUSEMOTION:
            dispatchCommands(client, controls.onMouseMove(ev.motion.y));
            break;

        case SDL_MOUSEBUTTONUP:
            dispatchCommands(
                client, controls.onMouseUp(ev.button.button == SDL_BUTTON_LEFT)
            );
            break;

        default: break;
    }
}

void
renderFrame
(
    SDL_Renderer                    *pRenderer,
    SDL_Texture                     *pLcdTex,
    const PanelSnapshot             &snap,
    const FrontPanelInputController &controls
)
{
    /* Render enclosure background. */
    SDL_SetRenderDrawColor(pRenderer, 13, 17, 23, 255);
    SDL_RenderClear(pRenderer);

    /* Top status strip. */
    drawTextSdl(
        pRenderer, 30, 12, "STM32F411CE + GMT020-02 (RENODE ELF)", 1,
        SDL_Color{.r = 139, .g = 148, .b = 158, .a = 255}
    );

    /* PC13 LED indicator. */
    drawFilledCircle(
        pRenderer, layout().windowW - 245, 16, 5,
        snap.bLedOn ? SDL_Color{.r = 56, .g = 189, .b = 248, .a = 255}
                    : SDL_Color{.r = 30, .g = 41, .b = 59, .a = 255}
    );
    drawTextSdl(
        pRenderer, layout().windowW - 234, 12, "PC13", 1,
        SDL_Color{.r = 139, .g = 148, .b = 158, .a = 255}
    );

    char blBuf[16];
    std::snprintf(
        blBuf, sizeof(blBuf), "BL:%3u%%",
        static_cast<unsigned>(snap.backlightPct)
    );
    drawTextSdl(
        pRenderer, layout().windowW - 188, 12, blBuf, 1,
        SDL_Color{.r = 245, .g = 158, .b = 11, .a = 255}
    );

    drawTextSdl(
        pRenderer, layout().windowW - 116, 12,
        snap.bConnected ? "EMU:LIVE" : "EMU:WAIT", 1,
        snap.bConnected ? SDL_Color{.r = 52, .g = 211, .b = 153, .a = 255}
                        : SDL_Color{.r = 239, .g = 68, .b = 68, .a = 255}
    );

    /* LCD Bezel & scaled RGB565 viewport. */
    const PanelLayout &lay = layout();
    const SDL_Rect     bezel{
        .x = lay.lcd.x - 4,
        .y = lay.lcd.y - 4,
        .w = lay.lcd.w + 8,
        .h = lay.lcd.h + 8,
    };
    SDL_SetRenderDrawColor(pRenderer, 48, 54, 61, 255);
    SDL_RenderDrawRect(pRenderer, &bezel);

    const SDL_Rect lcdDst{
        .x = lay.lcd.x,
        .y = lay.lcd.y,
        .w = lay.lcd.w,
        .h = lay.lcd.h,
    };
    SDL_RenderCopy(pRenderer, pLcdTex, nullptr, &lcdDst);

    /* Simulate TIM2_CH2 PWM backlight dimming overlay. */
    const uint8_t alpha = backlightOverlayAlpha(snap.backlightPct);
    if (alpha > 0U)
    {
        SDL_SetRenderDrawColor(pRenderer, 0, 0, 0, alpha);
        SDL_RenderFillRect(pRenderer, &lcdDst);
    }

    /* Draw interactive virtual encoder knobs. */
    drawKnob(
        pRenderer, controls.knob1(),
        SDL_Color{.r = 52, .g = 211, .b = 153, .a = 255}
    );
    drawKnob(
        pRenderer, controls.knob2(),
        SDL_Color{.r = 167, .g = 139, .b = 250, .a = 255}
    );

    /* Bottom hint bar. */
    drawTextSdl(
        pRenderer, (lay.windowW / 2) - 175, lay.windowH - 18,
        "WHEEL/DRAG: ROTATE   CLICK: PUSH   F12: SCREENSHOT", 1,
        SDL_Color{.r = 100, .g = 116, .b = 139, .a = 255}
    );

    SDL_RenderPresent(pRenderer);
}

int
runApp
(
    int                argc,
    const char *const *ppArgv
)
{
    std::string host = "127.0.0.1";
    uint16_t    port = 9100U;

    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(ppArgv[i], "--host") == 0 && i + 1 < argc)
        {
            host = ppArgv[++i];
        }
        else if (std::strcmp(ppArgv[i], "--port") == 0 && i + 1 < argc)
        {
            port = parsePortArg(ppArgv[++i], port);
        }
    }

    if (SDL_Init(SDL_INIT_VIDEO) != 0)
    {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");

    SDL_Window *pWindow = SDL_CreateWindow(
        "VMX Deck — STM32F411CE Virtual Front Panel (Renode)",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, layout().windowW,
        layout().windowH, SDL_WINDOW_SHOWN
    );
    if (pWindow == nullptr)
    {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    SDL_Renderer *pRenderer = SDL_CreateRenderer(
        pWindow, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC
    );
    if (pRenderer == nullptr)
    {
        pRenderer = SDL_CreateRenderer(pWindow, -1, SDL_RENDERER_SOFTWARE);
    }
    SDL_SetRenderDrawBlendMode(pRenderer, SDL_BLENDMODE_BLEND);

    /*
     * A vsync'd present already paces the loop to the display; sleeping as
     * well would halve the frame rate (and how often input is read).
     */
    SDL_RendererInfo rendererInfo{};
    const bool       bVsync =
        (SDL_GetRendererInfo(pRenderer, &rendererInfo) == 0) &&
        ((rendererInfo.flags & SDL_RENDERER_PRESENTVSYNC) != 0U);

    SDL_Texture *pLcdTex = SDL_CreateTexture(
        pRenderer, SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING, kLcdW,
        kLcdH
    );

    RenodeBridgeClient        client(host, port);
    FrontPanelInputController controls(layout());
    PanelSnapshot             snap;

    client.start();

    bool bQuit = false;
    while (!bQuit)
    {
        const uint32_t nowMs = SDL_GetTicks();
        dispatchCommands(client, controls.tick(nowMs));

        SDL_Event ev;
        while (SDL_PollEvent(&ev) != 0)
        {
            handleSdlEvent(ev, client, controls, bQuit);
        }

        if (client.consumeFrame(snap))
        {
            SDL_UpdateTexture(
                pLcdTex, nullptr, snap.framebuffer.data(), kLcdW * 2
            );
        }

        renderFrame(pRenderer, pLcdTex, snap, controls);
        if (!bVsync)
        {
            SDL_Delay(16);
        }
    }

    client.stop();
    SDL_DestroyTexture(pLcdTex);
    SDL_DestroyRenderer(pRenderer);
    SDL_DestroyWindow(pWindow);
    SDL_Quit();
    return 0;
}

} // namespace
