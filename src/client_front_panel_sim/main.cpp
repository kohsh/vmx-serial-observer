/**
 * @file client_front_panel_sim/main.cpp
 * @brief Interactive SDL2 Virtual Front-Panel GUI for Renode full-ELF STM32F411CE emulation.
 *
 * Connects over localhost TCP to `VsoFrontPanel.cs` inside Renode, displays the live
 * 320x240 RGB565 ST7789VW LCD framebuffer (scaled 2x) with simulated TIM1 PWM backlight
 * dimming and PC13 LED state, and injects interactive rotary encoder detents and
 * pushbutton press/release events back into the emulated STM32.
 */

#include <vso/client_core/gfx.h>

#include <SDL.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
using socket_t = SOCKET;
static constexpr socket_t kInvalidSocket = INVALID_SOCKET;
static void closeSocket(socket_t s) { if (s != kInvalidSocket) closesocket(s); }
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>
using socket_t = int;
static constexpr socket_t kInvalidSocket = -1;
static void closeSocket(socket_t s) { if (s != kInvalidSocket) ::close(s); }
#endif

namespace
{

constexpr int kLcdW      = static_cast<int>(VSO_UI_WIDTH);
constexpr int kLcdH      = static_cast<int>(VSO_UI_HEIGHT);
constexpr int kScale     = 2;
constexpr int kWinW      = 700;
constexpr int kWinH      = 692;
constexpr int kLcdX      = (kWinW - kLcdW * kScale) / 2;
constexpr int kLcdY      = 36;

struct KnobWidget
{
    int         id;
    int         cx;
    int         cy;
    int         radius;
    const char *title;
    const char *subtitle;
    float       angle_rad = -1.5707963f;
    bool        pressed   = false;
    bool        dragging  = false;
    int         drag_last_y = 0;
    int         drag_accum  = 0;
};

struct PanelState
{
    std::mutex             mtx;
    std::vector<uint16_t>  fb;
    bool                   fb_dirty      = false;
    bool                   connected     = false;
    bool                   led_on        = false;
    uint8_t                backlight_pct = 100u;

    PanelState() : fb(static_cast<size_t>(kLcdW * kLcdH), 0u) {}
};

bool recvExact(socket_t sock, uint8_t *buf, size_t len)
{
    size_t got = 0;
    while (got < len)
    {
#ifdef _WIN32
        int n = ::recv(sock, reinterpret_cast<char *>(buf + got), static_cast<int>(len - got), 0);
#else
        ssize_t n = ::recv(sock, buf + got, len - got, 0);
#endif
        if (n <= 0)
        {
            return false;
        }
        got += static_cast<size_t>(n);
    }
    return true;
}

bool sendAll(socket_t sock, const uint8_t *buf, size_t len)
{
    size_t sent = 0;
    while (sent < len)
    {
#ifdef _WIN32
        int n = ::send(sock, reinterpret_cast<const char *>(buf + sent), static_cast<int>(len - sent), 0);
#else
        ssize_t n = ::send(sock, buf + sent, len - sent, 0);
#endif
        if (n <= 0)
        {
            return false;
        }
        sent += static_cast<size_t>(n);
    }
    return true;
}

class RenodeClient
{
public:
    RenodeClient(std::string host, uint16_t port, PanelState &state)
        : host_(std::move(host)), port_(port), state_(state)
    {
    }

    ~RenodeClient() { stop(); }

    void start()
    {
        running_.store(true);
        rx_thread_ = std::thread(&RenodeClient::rxLoop, this);
    }

    void stop()
    {
        running_.store(false);
        {
            std::lock_guard<std::mutex> lk(tx_mtx_);
            closeSocket(sock_);
            sock_ = kInvalidSocket;
        }
        if (rx_thread_.joinable())
        {
            rx_thread_.join();
        }
    }

    void sendEncoder(uint8_t enc_id, int8_t detents)
    {
        if (detents == 0) return;
        uint8_t cmd[4] = { static_cast<uint8_t>('E'), enc_id, static_cast<uint8_t>(detents), 0u };
        sendCmd(cmd);
    }

    void sendButton(uint8_t btn_id, bool pressed)
    {
        uint8_t cmd[4] = { static_cast<uint8_t>('B'), btn_id, static_cast<uint8_t>(pressed ? 1u : 0u), 0u };
        sendCmd(cmd);
    }

private:
    void sendCmd(const uint8_t cmd[4])
    {
        std::lock_guard<std::mutex> lk(tx_mtx_);
        if (sock_ != kInvalidSocket)
        {
            (void)sendAll(sock_, cmd, 4u);
        }
    }

    void rxLoop()
    {
        std::vector<uint8_t> frame_buf(static_cast<size_t>(kLcdW * kLcdH * 2));
        uint8_t hdr[8];

        while (running_.load())
        {
            socket_t s = ::socket(AF_INET, SOCK_STREAM, 0);
            if (s == kInvalidSocket)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(250));
                continue;
            }

            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_port   = htons(port_);
            if (::inet_pton(AF_INET, host_.c_str(), &addr.sin_addr) != 1 ||
                ::connect(s, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0)
            {
                closeSocket(s);
                {
                    std::lock_guard<std::mutex> lk(state_.mtx);
                    state_.connected = false;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(300));
                continue;
            }

            int one = 1;
            setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char *>(&one), sizeof(one));

            {
                std::lock_guard<std::mutex> lk(tx_mtx_);
                sock_ = s;
            }
            {
                std::lock_guard<std::mutex> lk(state_.mtx);
                state_.connected = true;
            }

            while (running_.load())
            {
                if (!recvExact(s, hdr, sizeof(hdr)))
                {
                    break;
                }
                if (hdr[0] != 'V' || hdr[1] != 'F')
                {
                    break;
                }

                uint16_t w = static_cast<uint16_t>(hdr[4] | (hdr[5] << 8));
                uint16_t h = static_cast<uint16_t>(hdr[6] | (hdr[7] << 8));
                if (w != kLcdW || h != kLcdH)
                {
                    break;
                }

                if (!recvExact(s, frame_buf.data(), frame_buf.size()))
                {
                    break;
                }

                std::lock_guard<std::mutex> lk(state_.mtx);
                state_.led_on        = (hdr[2] != 0u);
                state_.backlight_pct = hdr[3];
                std::memcpy(state_.fb.data(), frame_buf.data(), frame_buf.size());
                state_.fb_dirty = true;
            }

            {
                std::lock_guard<std::mutex> lk(tx_mtx_);
                if (sock_ == s)
                {
                    closeSocket(sock_);
                    sock_ = kInvalidSocket;
                }
            }
            {
                std::lock_guard<std::mutex> lk(state_.mtx);
                state_.connected = false;
            }
        }
    }

    std::string       host_;
    uint16_t          port_;
    PanelState       &state_;
    std::atomic<bool> running_{ false };
    std::mutex        tx_mtx_;
    socket_t          sock_ = kInvalidSocket;
    std::thread       rx_thread_;
};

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

bool hitKnob(const KnobWidget &k, int mx, int my)
{
    int dx = mx - k.cx;
    int dy = my - k.cy;
    return (dx * dx + dy * dy) <= ((k.radius + 8) * (k.radius + 8));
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

#ifdef _WIN32
    WSADATA wsa{};
    WSAStartup(MAKEWORD(2, 2), &wsa);
#endif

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

    PanelState   state;
    RenodeClient client(host, port, state);
    client.start();

    KnobWidget knob1{ 1, 185, 586, 42, "K1: NAV", "W/S TURN  M/CLICK: MUTE" };
    KnobWidget knob2{ 2, 515, 586, 42, "K2: VOL", "A/D TURN  TAB: MODE  L: SLEEP" };

    /* Timed release helper for convenience long-press shortcut ('L' or right-click K2). */
    bool     k2_timed_hold = false;
    uint32_t k2_release_at = 0u;

    bool quit = false;
    while (!quit)
    {
        uint32_t now_ms = SDL_GetTicks();
        if (k2_timed_hold && now_ms >= k2_release_at)
        {
            k2_timed_hold = false;
            knob2.pressed = false;
            client.sendButton(2u, false);
        }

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
                            knob1.angle_rad -= 0.35f;
                            client.sendEncoder(1u, -1);
                            break;
                        case SDLK_DOWN:
                        case SDLK_s:
                            knob1.angle_rad += 0.35f;
                            client.sendEncoder(1u, 1);
                            break;
                        case SDLK_LEFT:
                        case SDLK_a:
                            knob2.angle_rad -= 0.35f;
                            client.sendEncoder(2u, -1);
                            break;
                        case SDLK_RIGHT:
                        case SDLK_d:
                            knob2.angle_rad += 0.35f;
                            client.sendEncoder(2u, 1);
                            break;
                        case SDLK_m:
                        case SDLK_SPACE:
                            knob1.pressed = true;
                            client.sendButton(1u, true);
                            break;
                        case SDLK_TAB:
                        case SDLK_RETURN:
                            knob2.pressed = true;
                            client.sendButton(2u, true);
                            break;
                        case SDLK_l:
                            knob2.pressed = true;
                            k2_timed_hold = true;
                            k2_release_at = SDL_GetTicks() + 850u;
                            client.sendButton(2u, true);
                            break;
                        case SDLK_F12:
                        {
                            std::lock_guard<std::mutex> lk(state.mtx);
                            saveScreenshotBmp(state.fb, "vso_lcd_capture.bmp");
                            break;
                        }
                        default:
                            break;
                    }
                    break;

                case SDL_KEYUP:
                    if (ev.key.keysym.sym == SDLK_m || ev.key.keysym.sym == SDLK_SPACE)
                    {
                        knob1.pressed = false;
                        client.sendButton(1u, false);
                    }
                    else if (ev.key.keysym.sym == SDLK_TAB || ev.key.keysym.sym == SDLK_RETURN)
                    {
                        knob2.pressed = false;
                        client.sendButton(2u, false);
                    }
                    break;

                case SDL_MOUSEWHEEL:
                {
                    int mx = 0, my = 0;
                    SDL_GetMouseState(&mx, &my);
                    int8_t step = (ev.wheel.y > 0) ? 1 : ((ev.wheel.y < 0) ? -1 : 0);
                    if (step != 0)
                    {
                        if (hitKnob(knob1, mx, my))
                        {
                            knob1.angle_rad += static_cast<float>(-step) * 0.35f;
                            client.sendEncoder(1u, static_cast<int8_t>(-step));
                        }
                        else if (hitKnob(knob2, mx, my))
                        {
                            knob2.angle_rad += static_cast<float>(step) * 0.35f;
                            client.sendEncoder(2u, step);
                        }
                    }
                    break;
                }

                case SDL_MOUSEBUTTONDOWN:
                {
                    int mx = ev.button.x;
                    int my = ev.button.y;
                    if (ev.button.button == SDL_BUTTON_LEFT)
                    {
                        if (hitKnob(knob1, mx, my))
                        {
                            knob1.pressed     = true;
                            knob1.dragging    = true;
                            knob1.drag_last_y = my;
                            knob1.drag_accum  = 0;
                            client.sendButton(1u, true);
                        }
                        else if (hitKnob(knob2, mx, my))
                        {
                            knob2.pressed     = true;
                            knob2.dragging    = true;
                            knob2.drag_last_y = my;
                            knob2.drag_accum  = 0;
                            client.sendButton(2u, true);
                        }
                    }
                    else if (ev.button.button == SDL_BUTTON_RIGHT && hitKnob(knob2, mx, my))
                    {
                        knob2.pressed = true;
                        k2_timed_hold = true;
                        k2_release_at = SDL_GetTicks() + 850u;
                        client.sendButton(2u, true);
                    }
                    break;
                }

                case SDL_MOUSEMOTION:
                {
                    auto handleDrag = [&](KnobWidget &k, int sign) {
                        if (!k.dragging) return;
                        int dy = ev.motion.y - k.drag_last_y;
                        k.drag_last_y = ev.motion.y;
                        k.drag_accum += dy;
                        if (std::abs(k.drag_accum) >= 12)
                        {
                            /* If user drags knob, release click first so it acts purely as rotation. */
                            if (k.pressed)
                            {
                                k.pressed = false;
                                client.sendButton(static_cast<uint8_t>(k.id), false);
                            }
                            int detents = (k.drag_accum / 12) * sign;
                            k.drag_accum %= 12;
                            k.angle_rad += static_cast<float>(detents) * 0.35f;
                            client.sendEncoder(static_cast<uint8_t>(k.id), static_cast<int8_t>(detents));
                        }
                    };
                    handleDrag(knob1, 1);
                    handleDrag(knob2, -1);
                    break;
                }

                case SDL_MOUSEBUTTONUP:
                    if (ev.button.button == SDL_BUTTON_LEFT)
                    {
                        if (knob1.pressed)
                        {
                            knob1.pressed = false;
                            client.sendButton(1u, false);
                        }
                        knob1.dragging = false;

                        if (knob2.pressed && !k2_timed_hold)
                        {
                            knob2.pressed = false;
                            client.sendButton(2u, false);
                        }
                        knob2.dragging = false;
                    }
                    break;

                default:
                    break;
            }
        }

        /* Pull latest framebuffer + LED/backlight telemetry. */
        bool    connected = false;
        bool    led_on    = false;
        uint8_t bl_pct    = 100u;
        {
            std::lock_guard<std::mutex> lk(state.mtx);
            connected = state.connected;
            led_on    = state.led_on;
            bl_pct    = state.backlight_pct;
            if (state.fb_dirty)
            {
                SDL_UpdateTexture(lcd_tex, nullptr, state.fb.data(), kLcdW * 2);
                state.fb_dirty = false;
            }
        }

        /* Render enclosure background. */
        SDL_SetRenderDrawColor(ren, 13, 17, 23, 255);
        SDL_RenderClear(ren);

        /* Top status strip. */
        drawTextSdl(ren, 30, 12, "STM32F411CE + GMT020-02 (RENODE ELF)", 1, SDL_Color{ 139, 148, 158, 255 });

        /* PC13 LED indicator. */
        drawFilledCircle(ren, 455, 16, 5, led_on ? SDL_Color{ 56, 189, 248, 255 } : SDL_Color{ 30, 41, 59, 255 });
        drawTextSdl(ren, 466, 12, "PC13", 1, SDL_Color{ 139, 148, 158, 255 });

        char bl_buf[16];
        std::snprintf(bl_buf, sizeof(bl_buf), "BL:%3u%%", static_cast<unsigned>(bl_pct));
        drawTextSdl(ren, 512, 12, bl_buf, 1, SDL_Color{ 245, 158, 11, 255 });

        drawTextSdl(
            ren,
            584,
            12,
            connected ? "EMU:LIVE" : "EMU:WAIT",
            1,
            connected ? SDL_Color{ 52, 211, 153, 255 } : SDL_Color{ 239, 68, 68, 255 });

        /* LCD Bezel & 2x scaled RGB565 viewport. */
        SDL_Rect bezel{ kLcdX - 4, kLcdY - 4, kLcdW * kScale + 8, kLcdH * kScale + 8 };
        SDL_SetRenderDrawColor(ren, 48, 54, 61, 255);
        SDL_RenderDrawRect(ren, &bezel);

        SDL_Rect lcd_dst{ kLcdX, kLcdY, kLcdW * kScale, kLcdH * kScale };
        SDL_RenderCopy(ren, lcd_tex, nullptr, &lcd_dst);

        /* Simulate TIM1_CH1 PWM backlight dimming overlay. */
        if (bl_pct < 100u)
        {
            uint8_t alpha = static_cast<uint8_t>(((100u - bl_pct) * 255u) / 100u);
            SDL_SetRenderDrawColor(ren, 0, 0, 0, alpha);
            SDL_RenderFillRect(ren, &lcd_dst);
        }

        /* Draw interactive virtual encoder knobs. */
        drawKnob(ren, knob1, SDL_Color{ 52, 211, 153, 255 });
        drawKnob(ren, knob2, SDL_Color{ 167, 139, 250, 255 });

        /* Bottom hint bar. */
        drawTextSdl(ren, 175, kWinH - 18, "WHEEL/DRAG: ROTATE   CLICK: PUSH   F12: SCREENSHOT", 1,
                    SDL_Color{ 100, 116, 139, 255 });

        SDL_RenderPresent(ren);
        SDL_Delay(16);
    }

    client.stop();
    SDL_DestroyTexture(lcd_tex);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
#ifdef _WIN32
    WSACleanup();
#endif
    return 0;
}
