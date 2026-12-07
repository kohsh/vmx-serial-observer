/**
 * @file client_front_panel_sim/main.cpp
 * @brief Interactive SDL2 Virtual Front-Panel GUI for Renode full-ELF
 * STM32F411CE emulation.
 * @ingroup vso_client_front_panel_sim
 *
 * Thin SDL2 presentation shell backed by @ref
 * vso::client_front_panel_sim::RenodeBridgeClient and @ref
 * vso::client_front_panel_sim::FrontPanelInputController. Displays the live
 * 320x240 RGB565 ST7789VW LCD framebuffer (scaled 2x) with simulated TIM2 PWM
 * backlight dimming and PC13 LED state, and injects interactive rotary encoder
 * detents and pushbutton press/release events back into the emulated STM32.
 */

/* ========================================================================== */
/* Library Includes                                                           */
/* ========================================================================== */
#include <SDL.h>
#include <vso/client_core/gfx.h>
#include <vso/client_front_panel_sim/KnobController.h>
#include <vso/client_front_panel_sim/PanelProtocol.h>
#include <vso/client_front_panel_sim/RenodeBridgeClient.h>

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <numbers>
#include <string>
#include <vector>

/* ========================================================================== */
/* Internal Types                                                             */
/* ========================================================================== */

namespace
{

using vso::client_front_panel_sim::backlightOverlayAlpha;
using vso::client_front_panel_sim::FrontPanelInputController;
using vso::client_front_panel_sim::kLcdHeight;
using vso::client_front_panel_sim::kLcdWidth;
using vso::client_front_panel_sim::KnobWidget;
using vso::client_front_panel_sim::PanelCommand;
using vso::client_front_panel_sim::PanelSnapshot;
using vso::client_front_panel_sim::RenodeBridgeClient;

constexpr int kLcdW  = static_cast<int>(kLcdWidth);
constexpr int kLcdH  = static_cast<int>(kLcdHeight);
constexpr int kScale = 2;
constexpr int kWinW  = 700;
constexpr int kWinH  = 692;
constexpr int kLcdX  = (kWinW - (kLcdW * kScale)) / 2;
constexpr int kLcdY  = 36;

} // namespace

/* ========================================================================== */
/* Forward Declarations                                                       */
/* ========================================================================== */

namespace
{

uint16_t parsePortArg(const char *pArg, uint16_t fallback);
void     dispatchCommands(RenodeBridgeClient              &client,
                          const std::vector<PanelCommand> &cmds);
void     drawTextSdl(SDL_Renderer *pRenderer, int x, int y, const char *pText,
                     int scale, SDL_Color col);
void     drawFilledCircle(SDL_Renderer *pRenderer, int cx, int cy, int r,
                          SDL_Color col);
void     drawCircleOutline(SDL_Renderer *pRenderer, int cx, int cy, int r,
                           SDL_Color col);
void     drawKnob(SDL_Renderer *pRenderer, const KnobWidget &knob,
                  SDL_Color accent);
void     saveScreenshotBmp(const std::vector<uint16_t> &fb, const char *pPath);
void handleKeyDown(const SDL_KeyboardEvent &keyEv, RenodeBridgeClient &client,
                   FrontPanelInputController &controls, bool &bQuit);
void handleKeyUp(const SDL_KeyboardEvent &keyEv, RenodeBridgeClient &client,
                 FrontPanelInputController &controls);
void handleSdlEvent(const SDL_Event &ev, RenodeBridgeClient &client,
                    FrontPanelInputController &controls, bool &bQuit);
void renderFrame(SDL_Renderer *pRenderer, SDL_Texture *pLcdTex,
                 const PanelSnapshot             &snap,
                 const FrontPanelInputController &controls);
int  runApp(int argc, const char *const *ppArgv);

} // namespace

/* ========================================================================== */
/* Public Function Implementations                                            */
/* ========================================================================== */

int main(int argc, char **argv) // NOLINT(misc-const-correctness)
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

/* ========================================================================== */
/* Static Function Implementations                                            */
/* ========================================================================== */

namespace
{

uint16_t parsePortArg(const char *pArg, uint16_t fallback)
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

void dispatchCommands(RenodeBridgeClient              &client,
                      const std::vector<PanelCommand> &cmds)
{
    for (const auto &cmd : cmds)
    {
        (void)client.sendCommand(cmd);
    }
}

void drawTextSdl(SDL_Renderer *pRenderer, int x, int y, const char *pText,
                 int scale, SDL_Color col)
{
    SDL_SetRenderDrawColor(pRenderer, col.r, col.g, col.b, col.a);
    int cx = x;
    for (const char *pCh = pText; *pCh != '\0'; ++pCh)
    {
        const uint8_t *pCols = vsoFont5x7Glyph(*pCh);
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

void drawFilledCircle(SDL_Renderer *pRenderer, int cx, int cy, int r,
                      SDL_Color col)
{
    SDL_SetRenderDrawColor(pRenderer, col.r, col.g, col.b, col.a);
    for (int dy = -r; dy <= r; ++dy)
    {
        const int dx = static_cast<int>(
            std::sqrt(static_cast<double>((r * r) - (dy * dy))));
        SDL_RenderDrawLine(pRenderer, cx - dx, cy + dy, cx + dx, cy + dy);
    }
}

void drawCircleOutline(SDL_Renderer *pRenderer, int cx, int cy, int r,
                       SDL_Color col)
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

void drawKnob(SDL_Renderer *pRenderer, const KnobWidget &knob, SDL_Color accent)
{
    const SDL_Color ringCol =
        knob.bPressed ? SDL_Color{.r = 250, .g = 204, .b = 21, .a = 255}
                      : accent;
    drawFilledCircle(pRenderer, knob.cx, knob.cy, knob.radius + 4,
                     SDL_Color{.r = 30, .g = 41, .b = 59, .a = 255});
    drawCircleOutline(pRenderer, knob.cx, knob.cy, knob.radius + 4, ringCol);
    drawCircleOutline(pRenderer, knob.cx, knob.cy, knob.radius + 3, ringCol);

    const SDL_Color capCol =
        knob.bPressed ? SDL_Color{.r = 51, .g = 65, .b = 85, .a = 255}
                      : SDL_Color{.r = 22, .g = 27, .b = 34, .a = 255};
    drawFilledCircle(pRenderer, knob.cx, knob.cy, knob.radius - 4, capCol);
    drawCircleOutline(pRenderer, knob.cx, knob.cy, knob.radius - 4,
                      SDL_Color{.r = 71, .g = 85, .b = 105, .a = 255});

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
    drawTextSdl(pRenderer, knob.cx - (titleW / 2), knob.cy + knob.radius + 14,
                knob.pTitle, 2,
                SDL_Color{.r = 240, .g = 246, .b = 252, .a = 255});

    const int subW = static_cast<int>(std::strlen(knob.pSubtitle)) * 6;
    drawTextSdl(pRenderer, knob.cx - (subW / 2), knob.cy + knob.radius + 34,
                knob.pSubtitle, 1,
                SDL_Color{.r = 139, .g = 148, .b = 158, .a = 255});
}

void saveScreenshotBmp(const std::vector<uint16_t> &fb, const char *pPath)
{
    SDL_Surface *pSurface = SDL_CreateRGBSurfaceWithFormatFrom(
        const_cast<uint16_t *>(fb.data()), kLcdW, kLcdH, 16, kLcdW * 2,
        SDL_PIXELFORMAT_RGB565);
    if (pSurface != nullptr)
    {
        if (SDL_SaveBMP(pSurface, pPath) == 0)
        {
            std::printf("Saved 320x240 screenshot to %s\n", pPath);
        }
        SDL_FreeSurface(pSurface);
    }
}

void handleKeyDown(const SDL_KeyboardEvent &keyEv, RenodeBridgeClient &client,
                   FrontPanelInputController &controls, bool &bQuit)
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
            dispatchCommands(client,
                             controls.triggerK1LongPress(SDL_GetTicks()));
            break;
        case SDLK_F12:
        {
            const PanelSnapshot cur = client.snapshot();
            saveScreenshotBmp(cur.framebuffer, "vso_lcd_capture.bmp");
            break;
        }
        default: break;
    }
}

void handleKeyUp(const SDL_KeyboardEvent &keyEv, RenodeBridgeClient &client,
                 FrontPanelInputController &controls)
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

void handleSdlEvent(const SDL_Event &ev, RenodeBridgeClient &client,
                    FrontPanelInputController &controls, bool &bQuit)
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
            dispatchCommands(client, controls.onMouseDown(
                                         ev.button.x, ev.button.y,
                                         ev.button.button == SDL_BUTTON_LEFT,
                                         ev.button.button == SDL_BUTTON_RIGHT,
                                         SDL_GetTicks()));
            break;

        case SDL_MOUSEMOTION:
            dispatchCommands(client, controls.onMouseMove(ev.motion.y));
            break;

        case SDL_MOUSEBUTTONUP:
            dispatchCommands(client, controls.onMouseUp(ev.button.button ==
                                                        SDL_BUTTON_LEFT));
            break;

        default: break;
    }
}

void renderFrame(SDL_Renderer *pRenderer, SDL_Texture *pLcdTex,
                 const PanelSnapshot             &snap,
                 const FrontPanelInputController &controls)
{
    /* Render enclosure background. */
    SDL_SetRenderDrawColor(pRenderer, 13, 17, 23, 255);
    SDL_RenderClear(pRenderer);

    /* Top status strip. */
    drawTextSdl(pRenderer, 30, 12, "STM32F411CE + GMT020-02 (RENODE ELF)", 1,
                SDL_Color{.r = 139, .g = 148, .b = 158, .a = 255});

    /* PC13 LED indicator. */
    drawFilledCircle(pRenderer, 455, 16, 5,
                     snap.bLedOn
                         ? SDL_Color{.r = 56, .g = 189, .b = 248, .a = 255}
                         : SDL_Color{.r = 30, .g = 41, .b = 59, .a = 255});
    drawTextSdl(pRenderer, 466, 12, "PC13", 1,
                SDL_Color{.r = 139, .g = 148, .b = 158, .a = 255});

    char blBuf[16];
    std::snprintf(blBuf, sizeof(blBuf), "BL:%3u%%",
                  static_cast<unsigned>(snap.backlightPct));
    drawTextSdl(pRenderer, 512, 12, blBuf, 1,
                SDL_Color{.r = 245, .g = 158, .b = 11, .a = 255});

    drawTextSdl(
        pRenderer, 584, 12, snap.bConnected ? "EMU:LIVE" : "EMU:WAIT", 1,
        snap.bConnected ? SDL_Color{.r = 52, .g = 211, .b = 153, .a = 255}
                        : SDL_Color{.r = 239, .g = 68, .b = 68, .a = 255});

    /* LCD Bezel & 2x scaled RGB565 viewport. */
    const SDL_Rect bezel{
        .x = kLcdX - 4,
        .y = kLcdY - 4,
        .w = (kLcdW * kScale) + 8,
        .h = (kLcdH * kScale) + 8,
    };
    SDL_SetRenderDrawColor(pRenderer, 48, 54, 61, 255);
    SDL_RenderDrawRect(pRenderer, &bezel);

    const SDL_Rect lcdDst{
        .x = kLcdX,
        .y = kLcdY,
        .w = kLcdW * kScale,
        .h = kLcdH * kScale,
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
    drawKnob(pRenderer, controls.knob1(),
             SDL_Color{.r = 52, .g = 211, .b = 153, .a = 255});
    drawKnob(pRenderer, controls.knob2(),
             SDL_Color{.r = 167, .g = 139, .b = 250, .a = 255});

    /* Bottom hint bar. */
    drawTextSdl(pRenderer, 175, kWinH - 18,
                "WHEEL/DRAG: ROTATE   CLICK: PUSH   F12: SCREENSHOT", 1,
                SDL_Color{.r = 100, .g = 116, .b = 139, .a = 255});

    SDL_RenderPresent(pRenderer);
}

int runApp(int argc, const char *const *ppArgv)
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
        "VMX Serial Observer — STM32F411CE Virtual Front Panel (Renode)",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, kWinW, kWinH,
        SDL_WINDOW_SHOWN);
    if (pWindow == nullptr)
    {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    SDL_Renderer *pRenderer = SDL_CreateRenderer(
        pWindow, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (pRenderer == nullptr)
    {
        pRenderer = SDL_CreateRenderer(pWindow, -1, SDL_RENDERER_SOFTWARE);
    }
    SDL_SetRenderDrawBlendMode(pRenderer, SDL_BLENDMODE_BLEND);

    SDL_Texture *pLcdTex =
        SDL_CreateTexture(pRenderer, SDL_PIXELFORMAT_RGB565,
                          SDL_TEXTUREACCESS_STREAMING, kLcdW, kLcdH);

    RenodeBridgeClient        client(host, port);
    FrontPanelInputController controls;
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
            SDL_UpdateTexture(pLcdTex, nullptr, snap.framebuffer.data(),
                              kLcdW * 2);
        }

        renderFrame(pRenderer, pLcdTex, snap, controls);
        SDL_Delay(16);
    }

    client.stop();
    SDL_DestroyTexture(pLcdTex);
    SDL_DestroyRenderer(pRenderer);
    SDL_DestroyWindow(pWindow);
    SDL_Quit();
    return 0;
}

} // namespace
