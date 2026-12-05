# Firmware Client Development Plan (STM32F411CE + Full-ELF Renode Emulation)

## 1. Objectives & Design Principles

Build a clean, responsive, multi-tasking **STM32F411CE FreeRTOS** audio-mixer controller with:
- **Display:** GMT020-02 2.0" IPS TFT (**ST7789VW**, 4-wire SPI, **320×240 landscape**).
- **Controls:** Two 5-pin rotary encoders with pushbuttons:
  - **Encoder 1 (Nav / Mute):** Rotate to select device/session; push to toggle mute.
  - **Encoder 2 (Volume / Mode):** Rotate to adjust volume (or settings value); push to cycle application modes (long-press for display sleep).
- **Host Serial Link:** **`USART1` (`PA9`/`PA10`)** using circular DMA RX (`IDLE`-line IRQ) + DMA TX — simple, rock-solid, zero extra USB stack complexity, and maps **1-to-1** to Renode's emulated `USART1` socket/PTY bridge.
- **Lean Custom C11 UI — LVGL-Ready Boundary:** Zero-allocation, strip-buffered C11 RGB565 renderer behind a `flush_rect(x0, y0, x1, y1, rgb565_pixels)` display boundary so LVGL v9 can drop in later without rewriting the ST7789 driver, protocol layer, or RTOS tasks.
- **Full-ELF Hardware Emulation (Renode + Virtual Front-Panel):** Run the **exact same `client.elf` binary** on the host inside **Renode** (full Cortex-M4F + FPU + NVIC + SysTick + FreeRTOS scheduler + STM32F4 peripherals), bridged directly to the real `server` binary over `USART1` and rendered live in an interactive desktop front-panel window with a 320×240 display and two virtual rotary knobs.

---

## 2. Proposed Hardware Wiring & Peripheral Allocation

Designed for the **WeAct STM32F411CEU6 Black Pill** (`UFQFPN48`) so that:
- All **6 encoder signal pins (`PB4`–`PB9`)** form one contiguous block on the right header.
- LCD SPI + control pins (**`PA4`, `PA5`, `PA7`, `PB0`, `PB1`**) cluster cleanly on the left header.
- **Zero conflicts** with SWD (`PA13`/`PA14`), `USART1` (`PA9`/`PA10`), USB-C (`PA11`/`PA12` kept free), onboard LED (`PC13`), onboard `KEY` button (`PA0`), `BOOT1` (`PB2`), or crystals (`PH0`/`PH1`, `PC14`/`PC15`).

### 2.1 Pinout Table

| Peripheral | Module Pin | STM32 Pin | Peripheral / AF | Config & Notes |
| :--- | :--- | :---: | :--- | :--- |
| **GMT020-02 LCD** | `VCC` | `3V3` | Power | 3.3 V supply (module is 3.3 V native logic) |
| *(ST7789VW, 320×240)* | `GND` | `GND` | Power | Common ground |
| | `SCL` (SCLK) | **`PA5`** | `SPI1_SCK` (AF5) | 24 MHz default (48 MHz max), Mode 0 (`CPOL=0, CPHA=0`) |
| | `SDA` (MOSI) | **`PA7`** | `SPI1_MOSI` (AF5) | TX-only 4-wire SPI (`DMA2 Stream 3 Ch 3`) |
| | `CS` | **`PA4`** | GPIO Output | Active-low chip select (software-driven) |
| | `DC` (RS) | **`PB0`** | GPIO Output | Low = command, High = pixel data |
| | `RST` | **`PB1`** | GPIO Output | Active-low hardware reset |
| | `BL` (LEDA) | **`PA8`** | `TIM1_CH1` (AF1) | 20 kHz PWM backlight dimming *(omit if 7-pin variant)* |
| **Encoder 1** | `CLK` (A) | **`PB4`** | `TIM3_CH1` (AF2) | Hardware Quadrature Encoder mode, internal pull-up |
| *(Nav / Mute)* | `DT` (B) | **`PB5`** | `TIM3_CH2` (AF2) | Hardware Quadrature Encoder mode, internal pull-up |
| | `SW` | **`PB8`** | GPIO Input | Active-low pushbutton, internal pull-up (polled @ 10 ms) |
| | `+` / `GND` | `3V3` / `GND` | Power | Connect `+` to `3V3` only if module has onboard pull-ups |
| **Encoder 2** | `CLK` (A) | **`PB6`** | `TIM4_CH1` (AF2) | Hardware Quadrature Encoder mode, internal pull-up |
| *(Volume / Mode)* | `DT` (B) | **`PB7`** | `TIM4_CH2` (AF2) | Hardware Quadrature Encoder mode, internal pull-up |
| | `SW` | **`PB9`** | GPIO Input | Active-low pushbutton, internal pull-up (polled @ 10 ms) |
| | `+` / `GND` | `3V3` / `GND` | Power | Connect `+` to `3V3` only if module has onboard pull-ups |
| **Host Serial** | TX / RX | **`PA9`/`PA10`** | `USART1` (AF7) | VSO serial link (USB-TTL adapter, `DMA2 Str 2/7 Ch 4`) |
| **Debug / Status** | SWD / LED | `PA13`/`PA14`, `PC13` | SWD / GPIO Out | Preserved untouched for ST-Link + status LED |

### 2.2 Timer & DMA Allocation (Conflict-Free)

| Resource | Owner | Purpose |
| :--- | :--- | :--- |
| `SysTick` | FreeRTOS Kernel | 1 kHz RTOS scheduler tick (NVIC priority 15) |
| `TIM11` | STM32 HAL | 1 kHz HAL timebase (NVIC priority 15, already implemented) |
| `TIM1` (`CH1`) | LCD Backlight | 20 kHz PWM dimming on `PA8` |
| `TIM3` (`CH1`/`CH2`) | Encoder 1 | Hardware quadrature counter (`PB4`/`PB5`) |
| `TIM4` (`CH1`/`CH2`) | Encoder 2 | Hardware quadrature counter (`PB6`/`PB7`) |
| `DMA2 Stream 3 Ch 3` | `SPI1_TX` | Asynchronous RGB565 pixel strip flush (NVIC priority 7) |
| `DMA2 Stream 2 Ch 4` | `USART1_RX` | Circular ring-buffer UART RX + `IDLE` IRQ (NVIC priority 6) |
| `DMA2 Stream 7 Ch 4` | `USART1_TX` | Non-blocking UART frame TX (NVIC priority 6) |

### 2.3 Wiring Diagram Deliverable
Produce a publication-grade, color-coded vector schematic at **`docs/wiring_diagram.svg`** showing the WeAct STM32F411CEU6 Black Pill header layout, GMT020-02 8-pin module, USB-TTL UART adapter, and both 5-pin rotary encoders with pin numbers, net labels, and voltage domains — embedded directly in `README.md` and Doxygen documentation.

---

## 3. System Architecture & Full-ELF Renode Testbench

```mermaid
flowchart TB
    subgraph HostServer["Host Process: server (Real CoreAudio/WASAPI or --mock-mixer)"]
        SRV["server --tcp 127.0.0.1:9000 (or --serial PTY)"]
    end

    subgraph Renode["Renode Full-System STM32F411CE Emulator (Runs EXACT client.elf!)"]
        subgraph Firmware["client.elf (ARM Cortex-M4F + FreeRTOS V11.3.3)"]
            Core["vso_client_core (Portable C11)\nProtocol | AudioStore | AppController | 320x240 UI"]
            Tasks["FreeRTOS Tasks\nProtocolTask | InputTask | DisplayTask"]
            Drivers["STM32 HAL Drivers\nUSART1 DMA | SPI1 DMA ST7789 | TIM3/4 Enc | TIM1 BL"]
            Core <--> Tasks <--> Drivers
        end
        subgraph EmulatedHW["Renode Emulated Silicon + Custom C# Peripherals"]
            UART["STM32_UART (USART1)\nTCP/PTY Socket Bridge"]
            ST7789["ST7789VW.cs (ISPIPeripheral)\nDecodes SPI1 + PA4/PB0/PB1"]
            EncHW["STM32_Timer (TIM3 & TIM4)\nBuilt-in Encoder Mode 1-3 + PB8/PB9 GPIO"]
            Bridge["VsoPanelBridge.cs\nLocalhost TCP Pixel Stream & Input Injector"]
            Drivers <--> UART
            Drivers <--> ST7789
            Drivers <--> EncHW
            ST7789 --> Bridge
            Bridge --> EncHW
        end
    end

    subgraph Panel["Host Process: vso_front_panel (C++20 + SDL2)"]
        LCD["320x240 RGB565 Display (2x/3x)\n+ Simulated Backlight Dimming + PC13 LED"]
        Knobs["2 Interactive Rotary Knobs\n(Wheel / Drag / Click / Long-Press + Keys)"]
    end

    SRV <-->|"COBS + CRC-16 VSO Protocol"| UART
    Bridge <-->|"Localhost TCP\n(RGB565 dirty rects ↑ / knob pulses ↓)"| Panel
```

### Why Full-ELF Renode Emulation + Portable `vso_client_core` Is Ideal
1. **True End-to-End RTOS Verification:** Renode runs natively on macOS ARM64 (.NET portable), Linux, and Windows and executes the **exact compiled `client.elf`** — testing real FreeRTOS `SVC`/`PendSV`/`SysTick` context switches, NVIC interrupt priorities, stack overflow checks, `TIM11` HAL ticks, `USART1` DMA/IRQ framing, `SPI1` ST7789 command bytes (`CASET`, `RASET`, `RAMWR`, `MADCTL`, `INVON`), and `TIM3`/`TIM4` hardware quadrature encoder decoding (`Renode` natively implements `STM32_Timer` `EncoderMode1/2/3`!).
2. **Fast Host Unit Tests Still Included:** Keeping protocol, state mirror, input reducer, and 320×240 strip renderer inside a portable C11 static library (`src/client_core/`, linked into both `client.elf` and `vso_unit_tests`) ALSO gives us sub-second GoogleTest + ASan/TSan unit coverage in CI.
3. **Zero Hardware-Build Divergence:** Because `client.elf` has no `#ifdef SIMULATOR` hacks, if it boots, schedules tasks, syncs with `server`, renders all 5 modes, and responds to knobs in Renode, you have very high confidence flashing that exact binary onto the Black Pill.

---

## 4. FreeRTOS Task Topology & STM32 Memory Budget

### 4.1 Tasks & Synchronization

| Task | Priority | Stack | Wake Mechanism | Responsibility |
| :--- | :---: | :---: | :--- | :--- |
| **`ProtocolTask`** | `IDLE + 3` | 512 words (2 KB) | `USART1` `IDLE` / DMA RX notify, TX queue, or 50 ms tick | Feeds `vso_frame_decoder_t`, drives handshake/snapshot/`PING`/timeout reconnect, updates `AudioStateStore` under mutex, sends queued commands & rate-limited volume updates (~25 Hz coalescing). |
| **`InputTask`** | `IDLE + 2` | 256 words (1 KB) | `vTaskDelayUntil` every 10 ms | Samples `TIM3`/`TIM4` hardware quadrature deltas, runs pushbutton debouncer (short press / long press ≥ 700 ms on `PB8`/`PB9`), posts `vso_input_event_t` into `s_inputQueue`. |
| **`DisplayTask`** | `IDLE + 1` | 512 words (2 KB) | `s_inputQueue` drain / dirty notify, capped at 30–60 FPS | Runs `AppController` on input events, snapshots `AudioStateStore` briefly under mutex (never holding the mutex during SPI DMA!), renders dirty 24-px strips into ping-pong buffers, blocks on `s_spiTxDoneSem` during `SPI1` DMA flush. |

### 4.2 STM32F411CE Resource Budget (512 KB Flash / 128 KB SRAM)

| Region | Component | Estimated Size | Notes |
| :--- | :--- | ---: | :--- |
| **SRAM** | Dual RGB565 strip buffers (`2 × 320 × 24 × 2 B`) | `30.0 KB` | Ping-pong DMA (CPU renders band `N+1` while DMA sends band `N`) |
| **SRAM** | FreeRTOS `heap_4` | `24.0 KB` | Task stacks (~5 KB) + queues/semaphores/mutexes (~2 KB) + headroom |
| **SRAM** | `AudioStateStore` (8 devices, 24 sessions) | `~3.5 KB` | Static fixed-capacity tables, zero dynamic allocation |
| **SRAM** | `USART1` DMA RX ring (1 KB) + TX/decoder buffers | `~2.0 KB` | Zero-copy framing with `vso_frame_decoder_t` |
| **SRAM** | MSP main stack + HAL/CMSIS globals | `~4.0 KB` | Interrupt stack + peripheral handles |
| **SRAM Total** | | **`~63.5 KB / 128 KB`** | **~50% used (> 64 KB headroom — plenty even for LVGL later)** |
| **Flash Total** | FreeRTOS + HAL + `vso_protocol` + `vso_client_core` + Fonts | **`~45–65 KB / 512 KB`** | **< 13% of Flash** |

---

## 5. Lean Custom C11 UI & Application Modes (`320×240` Landscape)

### 5.1 Strip-Buffered Rendering Architecture (LVGL-Ready)
- Screen is divided into **10 horizontal strips of `320×24` px** (exact divisor of 240).
- `vso_gfx` clips all 2D primitives (rounded rects, gradient meter bars, `8×12` & `12×20` bitmap fonts, speaker/mute/default/link icons) to `[y0, y0+24)` and writes directly into the RGB565 strip buffer.
- **Dirty-band bitmask (`uint16_t dirty_bands_mask`):** When only peak meters move, only changed bands are flushed over `SPI1` DMA, giving **45–60 FPS** peak-meter responsiveness at 24 MHz SPI.
- **LVGL drop-in path:** `st7789_flush_rect(x0, y0, x1, y1, pixels, done_cb)` matches LVGL v9's `lv_display_set_flush_cb()` contract directly.

### 5.2 Five Application Modes (Cycled via Encoder 2 Push)

| # | Mode | Layout (`320×240`) | Knob 1 (Rotate / Push) | Knob 2 (Rotate / Push) |
| :-: | :--- | :--- | :--- | :--- |
| **1** | **Mixer List** *(Default)* | Header bar (link badge, mode pill, default device) + 5 rows (name, mute icon, volume fill bar + live peak overlay, `%`) + scrollbar. | Scroll selection / Toggle mute | Adjust volume / Next mode |
| **2** | **Focus / Big VU** | Full-screen card for active device/session: large name & parent badge, giant `%`, tall volume bar + wide peak meter with **falling peak-hold tick**, `MUTED` / `READ-ONLY` banner. | Switch target / Toggle mute | Adjust volume / Next mode |
| **3** | **Console Fader Bank** | 4 vertical mixer strips side-by-side (Master + 3 sessions, scrollable), each with vertical fader, live vertical VU bar, mute lamp, and label. | Move active strip / Toggle mute | Adjust fader / Next mode |
| **4** | **Settings** | **Peak Rate** (`20 ms`/`50 ms`/`100 ms`/`Off` → `VSO_MSG_SET_PEAK_PERIOD`), **Vol Step** (`1%`/`2%`/`5%`), **Backlight** (`10%–100%` → `TIM1` PWM), **Manual Resync** (`REQUEST_SNAPSHOT`). | Select setting / Apply | Change value / Next mode |
| **5** | **Link Diagnostics** | Sync state, `session_epoch`, `PING/PONG` RTT, RX/TX frame & CRC error counters, peak period, FreeRTOS free heap & per-task stack high-water marks. | Scroll stats / Manual `PING` | *(unused)* / Next mode |

- **Disconnected Overlay:** Shows "Waiting for VMX Host..." and retries `CLIENT_HELLO` every 1 s automatically.
- **Long-Press Encoder 2 (≥ 700 ms):** Toggles **Display Sleep** (dims backlight to 0% / pauses SPI flushes; any knob turn or push wakes immediately).

---

## 6. Phased Implementation Roadmap

### Phase 1 — Wiring Diagram & `vso_client_core` (Protocol + State + Input Logic)
- Create `src/client/include/board_pinout.h` and vector schematic **`docs/wiring_diagram.svg`**.
- Create **`src/client_core/`** (`vso::client_core`, portable C11 static library built in both `host` and `firmware` presets):
  - `vso_client_state.h/.c`: Fixed-capacity device/session store, deterministic ordering, selection persistence across updates/snapshots, peak-hold ballistics.
  - `vso_client_proto.h/.c`: Handshake (`CLIENT_HELLO`/`SERVER_HELLO`), snapshot assembly, `PING`/`PONG` RTT & timeout reconnect, rate-limited volume coalescing (~25 Hz), `SET_PEAK_PERIOD` / `REQUEST_SNAPSHOT`, diagnostics counters.
  - `vso_client_app.h/.c`: Input event reducer (Select, Volume, Mute, Mode cycle, Long-press sleep, Settings state).
- Add GoogleTest unit suite in `tests/` (verified under Debug, ASan, and TSan).

### Phase 2 — Lean C11 Strip-Buffered UI Renderer (`320×240` Landscape)
- Implement `vso_gfx.h/.c`, bitmap fonts (`8×12`, `12×20`), icons, and `vso_ui.h/.c` inside `src/client_core/`:
  - Strip clipping (`320×24` RGB565), dirty-band culling, and LVGL-compatible `flush_rect` callback.
  - All 5 application modes + Disconnected/Waiting overlay.
- Add headless framebuffer unit tests verifying bounds safety, dirty-band culling, and rendering across all 5 modes.

### Phase 3 — STM32F411CE Peripheral Drivers & FreeRTOS Application (`client.elf`)
- Implement `src/client/drivers/`:
  - `serial_uart_dma.c`: `USART1` (`PA9`/`PA10`) circular DMA RX (`DMA2 Stream 2`) + `IDLE` IRQ + DMA TX (`DMA2 Stream 7`), with clean `vso_fw_serial_t` abstraction.
  - `st7789.c`: `SPI1` (`PA5`/`PA7`) + `CS`/`DC`/`RST` (`PA4`/`PB0`/`PB1`) GMT020-02 init (`MADCTL` horizontal 320×240, RGB565, `INVON`) + async `DMA2 Stream 3` `st7789_flush_rect(...)` synchronized via FreeRTOS semaphore.
  - `encoder.c`: `TIM3` (`PB4`/`PB5`) + `TIM4` (`PB6`/`PB7`) hardware quadrature counters + 10 ms debouncer for `PB8`/`PB9` (short & long press).
  - `backlight.c`: `TIM1_CH1` (`PA8`) 20 kHz PWM brightness control.
- Integrate `ProtocolTask`, `InputTask`, and `DisplayTask` in `src/client/main.c` with real FreeRTOS stack/heap telemetry feeding Diagnostics mode.
- Verify `firmware-debug` and `firmware-release` build cleanly with zero warnings and verified vector/DMA symbol tables.

### Phase 4 — Full-ELF Renode Emulation + Virtual Front-Panel GUI (`sim/`)
- Create **`sim/renode/`**:
  - `stm32f411ce_vso.repl`: Accurate STM32F411CE platform (512 KB Flash, 128 KB SRAM, RCC, NVIC, `TIM1/3/4/11`, `SPI1`, `DMA2`, `USART1`, `GPIOA/B/C`) wiring `ST7789VW` onto `SPI1` + `PA4`/`PB0`/`PB1` and virtual quadrature encoders onto `TIM3`/`TIM4` + `PB8`/`PB9`.
  - `ST7789VW.cs` & `VsoPanelBridge.cs`: Custom C# Renode peripherals loaded at runtime — decodes actual ST7789 SPI commands/pixels, reads `PC13` LED & `TIM1` PWM duty, streams dirty RGB565 rects over localhost TCP, and injects real quadrature A/B pulses + button GPIO transitions back into the emulated STM32.
  - `vso_client.resc`: One-command launcher that loads `build/firmware-debug/src/client/client.elf`, bridges emulated `USART1` to a TCP/PTY socket for `server`, and starts the panel bridge.
- Create **`src/front_panel/`** (lightweight C++20 + SDL2 host executable `vso_front_panel`, optional via CMake flag):
  - Displays the live 320×240 RGB565 LCD (scaled 2×/3×, backlight dimming overlay, `PC13` status LED).
  - Two interactive virtual rotary knobs (mouse wheel / drag / click / right-click or hold for long-press) + keyboard shortcuts + `F12` screenshot export.
- End-to-end live verification: `server` ↔ **Renode (`client.elf` running real FreeRTOS)** ↔ `vso_front_panel`!

### Phase 5 — Headless Renode E2E Testing, Docs & CI Polish
- Add a headless Renode test script (`sim/renode/run_e2e.py`) that boots `client.elf` against `server --mock-mixer` and verifies FreeRTOS startup, `CLIENT_HELLO`/`SERVER_HELLO` handshake, snapshot sync, simulated encoder turns → volume commands, mute push → mute commands, mode cycling, and valid ST7789 SPI display output.
- Embed `docs/wiring_diagram.svg` and a live emulator screenshot/GIF in `README.md` and Doxygen (`Doxyfile` updated to cover `src/client_core/` and `src/client/`).
- Verify all CI jobs (`host-*`, `firmware-*`, `Docs`) pass green.

---

## 7. Verification Strategy & Hardware Bring-Up Notes
- **Renode DMA Verification:** During Phase 4, explicitly validate Renode's `STM32DMA` request routing for `USART1` (`IDLE` + circular DMA) and `SPI1_TX` DMA against `client.elf` so there are zero emulation stalls or divergence from silicon behavior.
- **Unit Tests (Host CI):** `vso_unit_tests` tests `vso_client_core` under Debug, ASan, and TSan on every push.
- **Full-ELF Emulation (Local + Scripted E2E):** Renode runs the real `client.elf` binary with FreeRTOS, NVIC, timers, SPI, and UART end-to-end against `server`.
- **Real Hardware Bring-Up:** Flash the exact same `client.elf` via ST-Link/DFU onto the Black Pill, attach USB-TTL on `PA9`/`PA10`, and verify display orientation/colors, encoder detent direction, PWM backlight, and live audio control against `server --serial`.
