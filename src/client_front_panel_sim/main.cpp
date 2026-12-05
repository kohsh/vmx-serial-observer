/**
 * @file client_front_panel_sim/main.cpp
 * @brief Interactive SDL2 Virtual Front-Panel GUI for Renode full-ELF STM32F411CE emulation.
 * @ingroup vso_client_front_panel_sim
 *
 * Thin SDL2 presentation shell backed by @ref vso::client_front_panel_sim::RenodeBridgeClient
 * and @ref vso::client_front_panel_sim::FrontPanelInputController. Displays the live
 * 320x240 RGB565 ST7789VW LCD framebuffer (scaled 2x) with simulated TIM2 PWM backlight
 * dimming and PC13 LED state, and injects interactive rotary encoder detents and
 * pushbutton press/release events back into the emulated STM32.
 */

#include <vso/client_core/gfx.h>
#include <vso/client_front_panel_sim/KnobController.h>
#include <vso/client_front_panel_sim/PanelProtocol.h>
#include <vso/client_front_panel_sim/RenodeBridgeClient.h>

#include <SDL.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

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
constexpr int kLcdX  = (kWinW - kLcdW * kScale) / 2;
constexpr int kLcdY  = 36;

void dispatchCommands(RenodeBridgeClient &client, const std::vector<PanelCommand> &cmds)
{
    for (const auto &cmd : cmds)
    {
        (void)client.sendCommand(cmd);
    }
}

void drawTextSdl(
    SDL_Renderer *ren,
    int           x,
    int           y,
    const char   *text,
    int           scale,
    SDL_Color     col)
{
    SDL_SetRenderDrawColor(ren, col.r, col.g, col.b, col.a);
    int cx = x;
    for (const char *p = text; *p != '\0'; ++p)
    {
        const uint8_t *cols = vso_font5x7_glyph(*p);
        for (int c = 0; c < 5; ++c)
        {
            uint8_t bits = cols[c];
            for (int r = 0; r < 7; ++r)
            {
                if ((bits & (1u << r)) != 0u)
                {
                    SDL_Rect px{ cx + c * scale, y + r * scale, scale, scale };
                    SDL_RenderFillRect(ren, &px);
                }
            }
        }
        cx += 6 * scale;
    }
}

void drawFilledCircle(SDL_Renderer *ren, int cx, int cy, int r, SDL_Color col)
{
    SDL_SetRenderDrawColor(ren, col.r, col.g, col.b, col.a);
    for (int dy = -r; dy <= r; ++dy)
    {
        int dx = static_cast<int>(std::sqrt(static_cast<double>(r * r - dy * dy)));
        SDL_RenderDrawLine(ren, cx - dx, cy + dy, cx + dx, cy + dy);
    }
}

void drawCircleOutline(SDL_Renderer *ren, int cx, int cy, int r, SDL_Color col)
{
    SDL_SetRenderDrawColor(ren, col.r, col.g, col.b, col.a);
    for (int deg = 0; deg < 360; ++deg)
    {
        double rad = static_cast<double>(deg) * 3.14159265358979 / 180.0;
        int    px  = cx + static_cast<int>(std::round(std::cos(rad) * r));
        int    py  = cy + static_cast<int>(std::round(std::sin(rad) * r));
        SDL_RenderDrawPoint(ren, px, py);
    }
}

void drawKnob(SDL_Renderer *ren, const KnobWidget &k, SDL_Color accent)
{
    SDL_Color ring_col = k.pressed ? SDL_Color{ 250, 204, 21, 255 } : accent;
    drawFilledCircle(ren, k.cx, k.cy, k.radius + 4, SDL_Color{ 30, 41, 59, 255 });
    drawCircleOutline(ren, k.cx, k.cy, k.radius + 4, ring_col);
    drawCircleOutline(ren, k.cx, k.cy, k.radius + 3, ring_col);

    SDL_Color cap_col = k.pressed ? SDL_Color{ 51, 65, 85, 255 } : SDL_Color{ 22, 27, 34, 255 };
    drawFilledCircle(ren, k.cx, k.cy, k.radius - 4, cap_col);
    drawCircleOutline(ren, k.cx, k.cy, k.radius - 4, SDL_Color{ 71, 85, 105, 255 });

    /* Radial notch line showing rotation angle. */
    int ix0 = k.cx + static_cast<int>(std::round(std::cos(k.angle_rad) * 10.0));
    int iy0 = k.cy + static_cast<int>(std::round(std::sin(k.angle_rad) * 10.0));
    int ix1 = k.cx + static_cast<int>(std::round(std::cos(k.angle_rad) * (k.radius - 9)));
    int iy1 = k.cy + static_cast<int>(std::round(std::sin(k.angle_rad) * (k.radius - 9)));
    SDL_SetRenderDrawColor(ren, ring_col.r, ring_col.g, ring_col.b, 255);
    for (int o = -1; o <= 1; ++o)
    {
        SDL_RenderDrawLine(ren, ix0 + o, iy0, ix1 + o, iy1);
        SDL_RenderDrawLine(ren, ix0, iy0 + o, ix1, iy1 + o);
    }

    int title_w = static_cast<int>(std::strlen(k.title)) * 12;
    drawTextSdl(ren, k.cx - title_w / 2, k.cy + k.radius + 14, k.title, 2, SDL_Color{ 240, 246, 252, 255 });

    int sub_w = static_cast<int>(std::strlen(k.subtitle)) * 6;
    drawTextSdl(ren, k.cx - sub_w / 2, k.cy + k.radius + 34, k.subtitle, 1, SDL_Color{ 139, 148, 158, 255 });
}

void saveScreenshotBmp(const std::vector<uint16_t> &fb, const char *path)
{
    SDL_Surface *surf = SDL_CreateRGBSurfaceWithFormatFrom(
        const_cast<uint16_t *>(fb.data()),
        kLcdW,
        kLcdH,
        16,
        kLcdW * 2,
        SDL_PIXELFORMAT_RGB565);
    if (surf != nullptr)
    {
        if (SDL_SaveBMP(surf, path) == 0)
        {
            std::printf("Saved 320x240 screenshot to %s\n", path);
        }
        SDL_FreeSurface(surf);
    }
}

} // namespace

int main(int argc, char **argv)
{
    std::string host = "127.0.0.1";
    uint16_t    port = 9100u;

    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--host") == 0 && i + 1 < argc)
        {
            host = argv[++i];
        }
        else if (std::strcmp(argv[i], "--port") == 0 && i + 1 < argc)
        {
            port = static_cast<uint16_t>(std::atoi(argv[++i]));
        }
    }

    if (SDL_Init(SDL_INIT_VIDEO) != 0)
    {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");

    SDL_Window *win = SDL_CreateWindow(
        "VMX Serial Observer — STM32F411CE Virtual Front Panel (Renode)",
        SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED,
        kWinW,
        kWinH,
        SDL_WINDOW_SHOWN);
    if (win == nullptr)
    {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    SDL_Renderer *ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (ren == nullptr)
    {
        ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    }
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);

    SDL_Texture *lcd_tex = SDL_CreateTexture(
        ren,
        SDL_PIXELFORMAT_RGB565,
        SDL_TEXTUREACCESS_STREAMING,
        kLcdW,
        kLcdH);

    RenodeBridgeClient        client(host, port);
    FrontPanelInputController controls;
    PanelSnapshot             snap;

    client.start();

    bool quit = false;
    while (!quit)
    {
        const uint32_t now_ms = SDL_GetTicks();
        dispatchCommands(client, controls.tick(now_ms));

        SDL_Event ev;
        while (SDL_PollEvent(&ev))
        {
            switch (ev.type)
            {
                case SDL_QUIT:
                    quit = true;
                    break;

                case SDL_KEYDOWN:
                    if (ev.key.repeat &&
                        (ev.key.keysym.sym == SDLK_m || ev.key.keysym.sym == SDLK_SPACE ||
                         ev.key.keysym.sym == SDLK_TAB || ev.key.keysym.sym == SDLK_RETURN ||
                         ev.key.keysym.sym == SDLK_l))
                    {
                        break;
                    }
                    switch (ev.key.keysym.sym)
                    {
                        case SDLK_ESCAPE:
                        case SDLK_q:
                            quit = true;
                            break;
                        case SDLK_UP:
                        case SDLK_w:
                            dispatchCommands(client, controls.rotateEncoder(1u, -1));
                            break;
                        case SDLK_DOWN:
                        case SDLK_s:
                            dispatchCommands(client, controls.rotateEncoder(1u, 1));
                            break;
                        case SDLK_LEFT:
                        case SDLK_a:
                            dispatchCommands(client, controls.rotateEncoder(2u, -1));
                            break;
                        case SDLK_RIGHT:
                        case SDLK_d:
                            dispatchCommands(client, controls.rotateEncoder(2u, 1));
                            break;
                        case SDLK_m:
                        case SDLK_SPACE:
                            dispatchCommands(client, controls.setButton(1u, true));
                            break;
                        case SDLK_TAB:
                        case SDLK_RETURN:
                            dispatchCommands(client, controls.setButton(2u, true));
                            break;
                        case SDLK_l:
                            dispatchCommands(client, controls.triggerK2LongPress(SDL_GetTicks()));
                            break;
                        case SDLK_F12:
                        {
                            const PanelSnapshot cur = client.snapshot();
                            saveScreenshotBmp(cur.framebuffer, "vso_lcd_capture.bmp");
                            break;
                        }
                        default:
                            break;
                    }
                    break;

                case SDL_KEYUP:
                    if (ev.key.keysym.sym == SDLK_m || ev.key.keysym.sym == SDLK_SPACE)
                    {
                        dispatchCommands(client, controls.setButton(1u, false));
                    }
                    else if (ev.key.keysym.sym == SDLK_TAB || ev.key.keysym.sym == SDLK_RETURN)
                    {
                        dispatchCommands(client, controls.setButton(2u, false));
                    }
                    break;

                case SDL_MOUSEWHEEL:
                {
                    int mx = 0, my = 0;
                    SDL_GetMouseState(&mx, &my);
                    dispatchCommands(client, controls.onMouseWheel(mx, my, ev.wheel.y));
                    break;
                }

                case SDL_MOUSEBUTTONDOWN:
                    dispatchCommands(
                        client,
                        controls.onMouseDown(
                            ev.button.x,
                            ev.button.y,
                            ev.button.button == SDL_BUTTON_LEFT,
                            ev.button.button == SDL_BUTTON_RIGHT,
                            SDL_GetTicks()));
                    break;

                case SDL_MOUSEMOTION:
                    dispatchCommands(client, controls.onMouseMove(ev.motion.y));
                    break;

                case SDL_MOUSEBUTTONUP:
                    dispatchCommands(client, controls.onMouseUp(ev.button.button == SDL_BUTTON_LEFT));
                    break;

                default:
                    break;
            }
        }

        if (client.consumeFrame(snap))
        {
            SDL_UpdateTexture(lcd_tex, nullptr, snap.framebuffer.data(), kLcdW * 2);
        }

        /* Render enclosure background. */
        SDL_SetRenderDrawColor(ren, 13, 17, 23, 255);
        SDL_RenderClear(ren);

        /* Top status strip. */
        drawTextSdl(ren, 30, 12, "STM32F411CE + GMT020-02 (RENODE ELF)", 1, SDL_Color{ 139, 148, 158, 255 });

        /* PC13 LED indicator. */
        drawFilledCircle(ren, 455, 16, 5, snap.led_on ? SDL_Color{ 56, 189, 248, 255 } : SDL_Color{ 30, 41, 59, 255 });
        drawTextSdl(ren, 466, 12, "PC13", 1, SDL_Color{ 139, 148, 158, 255 });

        char bl_buf[16];
        std::snprintf(bl_buf, sizeof(bl_buf), "BL:%3u%%", static_cast<unsigned>(snap.backlight_pct));
        drawTextSdl(ren, 512, 12, bl_buf, 1, SDL_Color{ 245, 158, 11, 255 });

        drawTextSdl(
            ren,
            584,
            12,
            snap.connected ? "EMU:LIVE" : "EMU:WAIT",
            1,
            snap.connected ? SDL_Color{ 52, 211, 153, 255 } : SDL_Color{ 239, 68, 68, 255 });

        /* LCD Bezel & 2x scaled RGB565 viewport. */
        SDL_Rect bezel{ kLcdX - 4, kLcdY - 4, kLcdW * kScale + 8, kLcdH * kScale + 8 };
        SDL_SetRenderDrawColor(ren, 48, 54, 61, 255);
        SDL_RenderDrawRect(ren, &bezel);

        SDL_Rect lcd_dst{ kLcdX, kLcdY, kLcdW * kScale, kLcdH * kScale };
        SDL_RenderCopy(ren, lcd_tex, nullptr, &lcd_dst);

        /* Simulate TIM2_CH2 PWM backlight dimming overlay. */
        const uint8_t alpha = backlightOverlayAlpha(snap.backlight_pct);
        if (alpha > 0u)
        {
            SDL_SetRenderDrawColor(ren, 0, 0, 0, alpha);
            SDL_RenderFillRect(ren, &lcd_dst);
        }

        /* Draw interactive virtual encoder knobs. */
        drawKnob(ren, controls.knob1(), SDL_Color{ 52, 211, 153, 255 });
        drawKnob(ren, controls.knob2(), SDL_Color{ 167, 139, 250, 255 });

        /* Bottom hint bar. */
        drawTextSdl(
            ren,
            175,
            kWinH - 18,
            "WHEEL/DRAG: ROTATE   CLICK: PUSH   F12: SCREENSHOT",
            1,
            SDL_Color{ 100, 116, 139, 255 });

        SDL_RenderPresent(ren);
        SDL_Delay(16);
    }

    client.stop();
    SDL_DestroyTexture(lcd_tex);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
