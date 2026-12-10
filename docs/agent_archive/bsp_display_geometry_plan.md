# Future Plan: BSP-Owned Display Geometry & Late-Bound Client UI

Status: **Executed (2026-12-09).** Originally a follow-up after decoupling `client_front_panel_sim` from `vso::client_core`.

> [!NOTE]
> Schedule this **after** the `src/client` items in [`review_cleanup_plan.md`](review_cleanup_plan.md) (executed). Since task C3 there, the Black Pill pin and display constants live directly in `board_config.c`, so Phase A below extracts `vso::board_spec` from that file.

---

## Motivation & Goals

Today, panel resolution and strip dimensions (`320 x 240`, `24 px` strip height, `10` strips) are compile-time constants (`VSO_UI_WIDTH`, `VSO_UI_HEIGHT`, `VSO_UI_STRIP_H`, `VSO_UI_STRIP_COUNT`) defined inside `src/client_core/include/vso/client_core/gfx.h`. Meanwhile, `client_front_panel_sim` previously pulled in `vso::client_core` (and transitively `vso::wire_protocol`) solely to read `VSO_UI_WIDTH` and `VSO_UI_HEIGHT`, and `vso::client_core` hardcodes pixel layout coordinates for `320 x 240`.

The target architecture establishes a **single source of truth owned by the Board Support Package (BSP)**:

1. **BSP owns display & front-panel geometry (`vso::board_spec`):** Only the active `VSO_BOARD` package knows the attached panel dimensions, pixel format, strip height, orientation, and physical front-panel controls (rotary encoders, buttons, status LED).
2. **`client_front_panel_sim` is BSP-aware without firmware/protocol coupling:** Building `client_front_panel_sim` for any `VSO_BOARD` reads that board's pure geometry/control spec so the window size, framebuffer byte size, aspect ratio, and panel widgets adapt automatically — without pulling STM32 HAL, FreeRTOS, `vso::client_core`, or `vso::wire_protocol`.
3. **`vso::client_core` binds cleanly to BSP-advertised dimensions:** Both the 2D graphics layer (`gfx.c`) and UI layout/renderer (`client_ui.c`) compute strip counts, buffer requirements, header/footer heights, card geometry, and visible list rows from a late-bound (yet statically sized) geometry descriptor provided at initialization time — with zero dynamic allocation (`malloc`-free) and zero circular dependency between `vso::board` and `vso::client_core`.

---

## Target Component Dependency Shape

To keep `vso::board_spec` consumable by **both** `arm-none-eabi-gcc` firmware targets (`vso::board`, `client`) **and** native C++20 host targets (`client_front_panel_sim`, `vso_unit_tests`) without dragging in MCU pinouts, HAL, or FreeRTOS:

```text
  src/client/boards/<VSO_BOARD>/
  ├── include/vso/board/spec.h   <-- Pure C11 INTERFACE library (`vso::board_spec`)
  │                                    Zero HAL, zero RTOS, zero driver deps!
  └── board_*.c                  <-- Firmware-only `vso::board` OBJECT library
                                       Links PRIVATE vso::board_spec

  Downstream consumers of `vso::board_spec`:
  ├── client (firmware)            --> binds BSP strip buffers + `vsoDisplaySpec_t` into `vso::client_core`
  ├── client_front_panel_sim       --> reads `VSO_BOARD_DISPLAY_WIDTH/HEIGHT` & panel layout natively
  └── vso_unit_tests               --> tests multi-resolution `client_core` + `PanelProtocol` variants
```

Notice the dependency direction stays **strictly acyclic**:
- `vso::client_core` does **not** `#include` a concrete board's `spec.h` (it stays board-agnostic, accepting a `const vsoDisplayGeometry_t *` struct and caller-provided strip buffers).
- `vso::board_spec` defines pure constants/structs (`stdint.h` only) for the selected `VSO_BOARD` (configured at CMake configure time with `-DVSO_BOARD=stm32f411ce_blackpill`, default unchanged).
- `client_front_panel_sim` depends `PUBLIC` (or `PRIVATE`) on `vso::board_spec` directly — never `vso::client_core`.
- `client` bridges the two: instantiates statically sized strip buffers from `VSO_BOARD_STRIP_PIXELS` and passes `&pBoard->display` / `kBoardDisplayGeometry` into `vsoUiRender()`.

---

## Design Breakdown

### 1. Toolchain-Agnostic `vso::board_spec` Interface Library

Each board directory `src/client/boards/<VSO_BOARD>/` provides an `INTERFACE` target `vso::board_spec` (registered unconditionally by `cmake/` or `src/CMakeLists.txt` for both `host` and `firmware` toolchains) exposing `<vso/board/spec.h>`:

- **Display geometry macros & constants** (compile-time constant expressions usable in static array sizes on firmware and `constexpr` on C++20 host):
  - `VSO_BOARD_DISPLAY_WIDTH` (e.g. `320U`)
  - `VSO_BOARD_DISPLAY_HEIGHT` (e.g. `240U`)
  - `VSO_BOARD_DISPLAY_STRIP_H` (e.g. `24U`; divisor of `HEIGHT`, at most 16 or 32 strips for bitmask width)
  - `VSO_BOARD_DISPLAY_STRIP_COUNT` (`HEIGHT / STRIP_H`)
  - `VSO_BOARD_DISPLAY_STRIP_PIXELS` (`WIDTH * STRIP_H`)
- **Front-panel metadata** (used by `client_front_panel_sim` & Renode validation):
  - Number/labels of rotary encoders and pushbuttons
  - Presence of status LED / dimmable backlight
- `_Static_assert` guards inside firmware `system_context.c` verify `VSO_BOARD_DISPLAY_HEIGHT % VSO_BOARD_DISPLAY_STRIP_H == 0` and strip count fits cleanly in `uint32_t` dirty masks.

### 2. Making `vso::client_core` Late-Bound (Yet Statically Allocated)

Currently `vso::client_core` embeds `VSO_UI_WIDTH`, `VSO_UI_HEIGHT`, `VSO_UI_STRIP_H`, `VSO_UI_STRIP_COUNT`, and `VSO_UI_ALL_STRIPS_MASK` directly in header macros, and `client_ui.c` hardcodes pixel offsets assuming `320x240`:

- **Separate maximum strip buffer capacity from active display geometry:**
  - `system_context.h` allocates `uint16_t stripBufA[VSO_BOARD_DISPLAY_STRIP_PIXELS]` and `stripBufB[VSO_BOARD_DISPLAY_STRIP_PIXELS]` purely from `vso::board_spec` (exact RAM footprint, zero waste, zero heap allocation).
  - Keep `gfx.h` and `client_ui.h` free of hardcoded dimensions; extend `vsoUiTarget_t` (or a dedicated `vsoUiDisplaySpec_t` field inside `vsoUiTarget_t`):
    ```c
    typedef struct vsoUiDisplaySpec
    {
        uint16_t width;
        uint16_t height;
        uint16_t stripHeight;
    } vsoUiDisplaySpec_t;
    ```
  - Pass `uint32_t dirtyStripsMask` (instead of `uint16_t`) so taller panels with `>16` strips are supported natively, and provide helpers `vsoUiStripCount(const vsoUiDisplaySpec_t *)` / `vsoUiAllStripsMask(const vsoUiDisplaySpec_t *)`.
- **Replace hardcoded layout coordinates in `client_ui.c` with responsive geometry computation:**
  - Compute derived layout metrics (`headerH`, `footerH`, `bodyY`, `bodyH`, `rowH`, `visibleRows`, meter bar widths, split-pane ratios, text truncation widths) from `spec.width` and `spec.height` inside a small helper `s_computeLayout(const vsoUiDisplaySpec_t *pSpec)`.
  - `vsoUiPeakDirtyMask(vsoAppMode_t mode, const vsoUiDisplaySpec_t *pSpec)` derives the meter-region dirty strip mask dynamically from vertical strip overlap `[bodyY, bodyY + bodyH)` rather than fixed strip indices.
  - Guard all inputs gracefully (`width >= 128`, `height >= 128`, `stripHeight > 0`, integer overflow checks on strip pixel counts).

### 3. Making `client_front_panel_sim` & Renode Protocol BSP-Aware

- **Build-time BSP alignment in `PanelProtocol.h`:**
  - Link `vso_client_front_panel_sim_core` against `PRIVATE`/`PUBLIC` `vso::board_spec` (still **zero** `vso::client_core` and **zero** `vso::wire_protocol`).
  - Set default `kDefaultLcdWidth = VSO_BOARD_DISPLAY_WIDTH` and `kDefaultLcdHeight = VSO_BOARD_DISPLAY_HEIGHT`.
- **Runtime geometry support in `PanelProtocol` & SDL2 window:**
  - Parameterize `FrameParser` (and optionally read header-advertised dimensions from `VsoFrontPanel.cs` / CLI override flags) against `(width, height)` so `FrameHeader` validation checks `hdr.width` / `hdr.height` cleanly without baked-in `320x240` constants.
  - Size the SDL2 streaming texture (`SDL_CreateTexture`) and window proportions dynamically from the active panel geometry.
- **Renode C# peripheral (`sim/renode/peripherals/VsoFrontPanel.cs`):**
  - Parameterize constructor/platform properties (`Width`, `Height`) in `VsoFrontPanel.cs` and configure them in `stm32f411ce_blackpill.repl` so Renode, STM32 firmware, and `client_front_panel_sim` share the exact same board dimensions.

---

## Incremental Migration Phases

| Phase | Scope | Verification Gate |
| :--- | :--- | :--- |
| **Phase A** *(done)* | Extract `vso::board_spec` (`<vso/board/spec.h>`) from `board_config.c` for `stm32f411ce_blackpill`; make `vso::board` and `client_front_panel_sim` consume it. | Host + firmware builds clean; `client_front_panel_sim` still has zero `vso::client_core` dependency. |
| **Phase B** *(done)* | Add `vsoUiDisplaySpec_t` to `client_ui.h`, widen strip masks to `uint32_t`, and convert `client_ui.c` + `vsoUiPeakDirtyMask()` to responsive geometry helpers (retaining `320x240` defaults initially). | Existing `ClientCoreTest` / `ClientUiTest` pass plus new parameterized tests for non-`320x240` geometries (e.g. `240x240` square and `480x320` larger LCD). |
| **Phase C** *(done)* | Parameterize `PanelProtocol` / `main.cpp` SDL2 texture sizing and `VsoFrontPanel.cs` properties against board geometry. | `ClientFrontPanelSimTest` multi-resolution parser cases + `run_e2e.py` Renode HIL suite pass end-to-end. |

### Phase B as built

- **Reflow, not scaling.** Header, footer, font and card sizes stay fixed in pixels and are anchored to the panel or body edges; taller panels gain Mixer List rows and wider ones Fader Bank columns. The 320x240 output is pixel-identical to the old hard-coded layout, pinned by `ClientUiGoldenTest`.
- **Supported sizes** are 240x240 up to 1024x1024 with at most 32 strips (`vsoUiDisplaySpecIsValid()`), not the `>= 128` floor sketched above. The Focus VU card alone needs 180 px of body height.
- **Scrolling follows the layout** through `vsoClientAppSetViewport()`, which the firmware feeds from `vsoUiMixerListRows()` and `vsoUiFaderBankColumns()`.
- **Peak-only rate limiting** in `task_display.c` now tests "every dirty strip is a peak strip" instead of "not all strips", because coarse strips can make the peak mask cover the whole panel.

### Phase C as built

- **Simulator:** `computePanelLayout()` (`PanelLayout.h`) derives the SDL window, LCD viewport and knob positions from the board panel size, and is unit-tested to reproduce the original 700x692 enclosure at 320x240. `FrameStreamParser(width, height)` and `parseFrameHeader(..., width, height)` take the size at run time, defaulting to the board's. There is no CLI override: the board spec is the single source.
- **Renode:** `VsoFrontPanel.cs` takes `width` / `height` constructor properties, set on the panel in `stm32f411ce_vso.repl`.
- **Consistency check instead of code sharing:** the `.repl` cannot include a C header, so `run_e2e.py` reads the board's `spec.h` through `tools/board/board_spec.py` and fails with an explicit message when Renode's frame headers advertise a different size.
- **Not adapted:** `tools/media/record_emulator_gif.py` draws its own Pillow enclosure for 320x240; it now refuses to run, with a clear message, for any other board panel size.

### Execution Record

| Phase | Commit(s) |
| :-- | :-- |
| A | `3a5706a` |
| B | `616eed5` (golden 320x240 hashes, taken first), `a297175` |
| C | `02f6489` (simulator), `8fff8ea` (Renode panel size and E2E check) |
