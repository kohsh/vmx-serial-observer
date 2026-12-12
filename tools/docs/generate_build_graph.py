#!/usr/bin/env python3
"""Deterministic generator for docs/build_dependency_graph.svg.

Produces an accurate, bottom-up orthogonal schematic of every CMake target,
external dependency, deliverable executable, and testing/emulation offshoot
with NO hidden direct CMake links and strictly four legend-enumerated link
semantics:
  - PUBLIC              (solid sky blue):   headers & dependencies propagate upstream
  - INTERFACE           (dotted amber):     header contract / black-box runtime I/O
  - PRIVATE             (dashed pink):      internal impl link (stops inside target)
  - PRIVATE (unit test) (muted dashed violet): explicit vmxdeck_unit_tests links

Unit-test wires are dimmed and painted beneath production wires, and columns are
aligned bottom-up to keep line crossings to an absolute minimum.
"""

from __future__ import annotations

import collections
from dataclasses import dataclass, field
import html
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
OUT_SVG = REPO_ROOT / "docs/build_dependency_graph.svg"

CANVAS_W = 2780
CANVAS_H = 1480
SIDEBAR_W = 164  # Dedicated left tier-label column (zero wire crossings!)


# Strictly 4 connecting line semantics across the entire graph & legend:
# key -> (color, dash_style, width, opacity, legend_label)
LINK_STYLES: dict[str, tuple[str, str, float, float, str]] = {
    "public": ("#38bdf8", "solid", 2.4, 1.0, "PUBLIC — headers &amp; link interface propagate upstream"),
    "interface": ("#f59e0b", "dotted", 2.4, 1.0, "INTERFACE — header contract / black-box runtime I/O"),
    "private": ("#f472b6", "dashed", 2.2, 1.0, "PRIVATE — internal impl link (stops inside target)"),
    "unit_test": ("#a78bfa", "unit_dash", 1.7, 0.68, "PRIVATE (unit test) — linked by vmxdeck_unit_tests"),
}


@dataclass
class Box:
    id: str
    x: int
    y: int
    w: int
    h: int
    title: str
    subtitle: str = ""
    meta: str = ""
    zone: str = "shared"  # external | firmware | shared | host | host_exe | test
    dashed: bool = False

    @property
    def cx(self) -> int:
        return self.x + self.w // 2

    @property
    def cy(self) -> int:
        return self.y + self.h // 2

    @property
    def top(self) -> int:
        return self.y

    @property
    def bottom(self) -> int:
        return self.y + self.h

    @property
    def left(self) -> int:
        return self.x

    @property
    def right(self) -> int:
        return self.x + self.w

    def port_top(self, offset: int = 0) -> tuple[int, int]:
        return (self.cx + offset, self.top)

    def port_bottom(self, offset: int = 0) -> tuple[int, int]:
        return (self.cx + offset, self.bottom)


@dataclass
class Net:
    id: str
    kind: str  # "public" | "interface" | "private" | "unit_test"
    color: str
    style: str
    width: float
    opacity: float = 1.0
    segments: list[tuple[int, int, int, int]] = field(default_factory=list)
    up_arrows: list[tuple[int, int]] = field(default_factory=list)
    left_arrows: list[tuple[int, int]] = field(default_factory=list)
    right_arrows: list[tuple[int, int]] = field(default_factory=list)
    dots: list[tuple[int, int]] = field(default_factory=list)

    def add_seg(self, x1: int, y1: int, x2: int, y2: int) -> None:
        if x1 == x2 and y1 == y2:
            return
        if x1 != x2 and y1 != y2:
            raise ValueError(f"Net {self.id}: non-orthogonal segment {(x1, y1)} -> {(x2, y2)}")
        self.segments.append((x1, y1, x2, y2))

    def connect_up(
        self,
        src: tuple[int, int],
        dst: tuple[int, int],
        bus_y: int | None = None,
        with_arrow: bool = True,
    ) -> None:
        sx, sy = src
        dx, dy = dst
        if sx == dx:
            self.add_seg(sx, sy, dx, dy)
        else:
            if bus_y is None:
                bus_y = (sy + dy) // 2
            self.add_seg(sx, sy, sx, bus_y)
            self.add_seg(sx, bus_y, dx, bus_y)
            self.add_seg(dx, bus_y, dx, dy)
        if with_arrow:
            self.up_arrows.append((dx, dy))

    def route_trunk_up(
        self,
        src: tuple[int, int],
        gutter_x: int,
        bot_y: int,
        top_y: int,
        dst: tuple[int, int],
        with_arrow: bool = True,
    ) -> None:
        sx, sy = src
        dx, dy = dst
        if sx != gutter_x:
            self.add_seg(sx, sy, sx, bot_y)
            self.add_seg(sx, bot_y, gutter_x, bot_y)
            self.add_seg(gutter_x, bot_y, gutter_x, top_y)
        else:
            self.add_seg(sx, sy, gutter_x, top_y)
        if gutter_x != dx:
            self.add_seg(gutter_x, top_y, dx, top_y)
            self.add_seg(dx, top_y, dx, dy)
        else:
            self.add_seg(gutter_x, top_y, dx, dy)
        if with_arrow:
            self.up_arrows.append((dx, dy))


ZONE_COLORS = {
    "external": ("#161b22", "#6e7681", "#334155", "#cbd5e1"),
    "firmware": ("#1f1221", "#db2777", "#831843", "#fbcfe8"),
    "shared": ("#1c1917", "#d97706", "#78350f", "#fde68a"),
    "host": ("#0f1b2e", "#2563eb", "#1e3a8a", "#bfdbfe"),
    "host_exe": ("#132238", "#38bdf8", "#0369a1", "#e0f2fe"),
    "test": ("#181326", "#9333ea", "#581c87", "#e9d5ff"),
}


def pill_width(meta: str) -> int:
    return max(58, int(len(meta) * 6.4) + 14)


def build_diagram() -> tuple[list[Box], list[Net], list[tuple[str, str, int, int, int, int, str, str]]]:
    boxes: list[Box] = []

    def add(box: Box) -> Box:
        boxes.append(box)
        return box

    # Tier bands: (tier_code, tier_sub, x, y, w, h, color, style)
    band_w = CANVAS_W - 56
    tier_bands = [
        ("TIER 5", "Testing & HIL\nOffshoots", 28, 114, band_w, 118, "#a855f7", "dotted"),
        ("TIER 4", "Executables &\nFirmware ELF", 28, 378, band_w, 112, "#38bdf8", "solid"),
        ("TIER 3", "BSP, Drivers &\nSim Core", 28, 608, band_w, 112, "#ea580c", "solid"),
        ("TIER 2", "HAL / OS Impl &\nCore Libraries", 28, 840, band_w, 112, "#d97706", "solid"),
        ("TIER 1", "Interfaces, Proto &\nTransport", 28, 1072, band_w, 112, "#ca8a04", "solid"),
        ("TIER 0", "External Libs &\nToolchains", 28, 1290, band_w, 112, "#64748b", "dashed"),
    ]

    # ---- Tier 0: External Libraries & Toolchains (y = 1304, h = 84) ---------
    # Col 1 (OS) | Col 2 (STM32) | Host Libraries aligned right under consumers
    ext_rtos = add(Box("ext_rtos", 196, 1304, 210, 84, "FreeRTOS-Kernel V11.3.3", "GCC_ARM_CM4F · heap_4", "EXT (FW)", "external", True))
    ext_stm = add(Box("ext_stm", 448, 1304, 222, 84, "STM32CubeF4 & CMSIS", "stm32-cmake · arm-none-eabi-gcc", "EXT (FW)", "external", True))
    ext_sdl = add(Box("ext_sdl", 1310, 1304, 148, 84, "SDL2 2.32.10", "Desktop GUI (or Sys)", "EXT (HOST)", "external", True))
    ext_vmx = add(Box("ext_vmx", 1470, 1304, 208, 84, "vmx v0.2.0 (vmx::core)", "CoreAudio · WASAPI bridge", "EXT (HOST)", "external", True))
    ext_asio = add(Box("ext_asio", 1690, 1304, 206, 84, "Standalone Asio 1.36.0", "Threads · IOKit / setupapi", "EXT (HOST)", "external", True))
    ext_cli = add(Box("ext_cli", 1908, 1304, 166, 84, "CLI11 & fmt", "v2.7.2 · 12.2.1 (shared)", "EXT (HOST)", "external", True))
    ext_ftxui = add(Box("ext_ftxui", 2086, 1304, 148, 84, "FTXUI v6.1.9", "Interactive TUI", "EXT (HOST)", "external", True))

    # ---- Tier 1: Interfaces, Wire Protocol & Transport (y = 1086, h = 84) ---
    os_if = add(Box("os_if", 248, 1086, 198, 84, "vmxdeck::client_os_if", "os.h (RTOS contract)", "INTERFACE (C11)", "shared"))
    hal_start = add(Box("hal_start", 458, 1086, 220, 84, "vmxdeck::client_hal_startup", "CMSIS::STM32::F411CE | NoSys", "INTERFACE (FW)", "firmware"))
    hal_if = add(Box("hal_if", 780, 1086, 232, 84, "vmxdeck::client_hal_if", "gpio | pwm | qtim | spi | uart | usb", "INTERFACE (C11)", "shared"))
    wp = add(Box("wp", 1048, 1086, 255, 84, "vmxdeck::wire_protocol", "cobs · crc16 · frame · codec · vmx_if", "STATIC (C11)", "shared"))
    transport = add(Box("transport", 1518, 1086, 250, 84, "vmxdeck::server_transport", "TcpListener · Serial · PortWatcher", "STATIC (C++20)", "host"))
    mixer_host = add(Box("mixer_host", 2280, 1086, 230, 84, "vmxdeck::mixer_host", "MixerHost · PeakRateRequest", "STATIC (C++20)", "host"))
    mixer_mock = add(Box("mixer_mock", 2530, 1086, 220, 84, "vmxdeck::mixer_mock", "MockVolumeMixer (--mock-mixer)", "STATIC (C++20)", "host"))

    # ---- Tier 2: Concrete Backends & Core Libraries (y = 854, h = 84) -------
    client_os = add(Box("client_os", 196, 854, 202, 84, "vmxdeck::client_os", "os_freertos.c (zero HAL)", "STATIC (FW)", "firmware"))
    client_hal = add(Box("client_hal", 740, 854, 212, 84, "vmxdeck::client_hal", "stm32f4/* | host_hal_stub", "STATIC (C11)", "shared"))
    client_core = add(Box("client_core", 1048, 854, 255, 84, "vmxdeck::client_core", "state · proto · app · gfx · ui", "STATIC (C11)", "shared"))
    server_core = add(Box("server_core", 1482, 854, 280, 84, "vmxdeck::server_core", "VmxBridge · ServerSession", "STATIC (C++20)", "host"))
    test_cli_core = add(Box("test_cli_core", 1824, 854, 305, 84, "vmxdeck::server_test_client", "vmxdeck_server_test_client_core (ClientModel)", "STATIC (C++20)", "host"))
    local_mixer = add(Box("local_mixer", 2280, 854, 190, 84, "vmxdeck::local_mixer", "LocalMixerObserver (apps)", "STATIC (C++20)", "host"))

    # ---- Tier 3: BSP, Drivers & Headless Sim Core (y = 622, h = 84) ---------
    board = add(Box("board", 482, 622, 248, 84, "vmxdeck::board (BSP OBJECT)", "stm32f411ce_blackpill (IRQs via hook)", "OBJECT (FW)", "firmware"))
    drivers = add(Box("drivers", 756, 622, 272, 84, "vmxdeck::client_drivers (6)", "led · backlight · enc · st7789 · uart · usb", "INTERFACE (C11)", "shared"))
    fp_core = add(Box("fp_core", 1168, 622, 268, 84, "vmxdeck::client_front_panel_sim", "_core: PanelProtocol · KnobCtrl · Bridge", "STATIC (C++20)", "host"))
    host_service = add(Box("host_service", 1572, 622, 190, 84, "vmxdeck::host_service", "ClientHost · status", "STATIC (C++20)", "host"))

    # ---- Tier 4: Runnable Executables (y = 392, h = 84) ---------------------
    client_elf = add(Box("client_elf", 196, 392, 650, 84, "client (client.elf)", "main.c · system_context · tasks/*", "EXECUTABLE (FW)", "firmware"))
    fp_exe = add(Box("fp_exe", 1168, 392, 268, 84, "client_front_panel_sim", "main.cpp (Virtual Hardware Panel GUI)", "EXECUTABLE", "host_exe"))
    server_exe = add(Box("server_exe", 1482, 392, 280, 84, "server", "server/main.cpp (WASAPI/CoreAudio/Mock)", "EXECUTABLE", "host_exe"))
    test_cli_exe = add(Box("test_cli_exe", 1824, 392, 305, 84, "server_test_client", "main · HeadlessRunner · InteractiveRunner", "EXECUTABLE", "host_exe"))

    # ---- Tier 5: Testing & Verification Offshoots (y = 130, h = 86) ---------
    ext_renode = add(Box("ext_renode", 196, 130, 224, 86, "Renode v1.17.1", "STM32F411CE + VmxDeckFrontPanel.cs", "EXT HIL", "external", True))
    renode_hil = add(Box("renode_hil", 446, 130, 320, 86, "Tier 5: Renode Full-ELF HIL", "sim/renode/run_e2e.py (7 checks) · run_emulator.py", "END-TO-END", "test"))
    ext_py = add(Box("ext_py", 1072, 130, 220, 86, "Python 3 & CTest", "OS subprocess + POSIX PTY", "EXT TEST", "external", True))
    int_tests = add(Box("int_tests", 1316, 130, 344, 86, "Tier 4: Two-Process Integration", "test_tcp_lifecycle.py · test_serial_pty.py", "INTEGRATION", "test"))
    unit_tests = add(Box("unit_tests", 1712, 130, 316, 86, "vmxdeck_unit_tests (Tiers 1–3)", "GoogleTest / GMock across all core libs", "UNIT SUITE", "test"))
    ext_gtest = add(Box("ext_gtest", 2048, 130, 196, 86, "GoogleTest v1.17.0", "GTest::gtest_main · gmock", "EXT TEST", "external", True))

    # =========================================================================
    # ROUTING NETS — 100% orthogonal, dimmed unit-test bus, minimal line jumps
    # =========================================================================
    nets: list[Net] = []

    def new_net(net_id: str, kind: str) -> Net:
        color, style, width, opacity, _ = LINK_STYLES[kind]
        n = Net(net_id, kind, color, style, width, opacity)
        nets.append(n)
        return n

    # --- 1. Tier 0 -> Tier 1 / Tier 2 / Tier 4 -------------------------------
    # FreeRTOS-Kernel -> vmxdeck::client_os (PRIVATE, straight up left of os_if)
    n_rtos = new_net("rtos_to_os", "private")
    n_rtos.connect_up((218, ext_rtos.top), (218, client_os.bottom))

    # STM32CubeF4 -> vmxdeck::client_hal_startup (INTERFACE, straight up)
    n_stm_start = new_net("stm32_to_startup", "interface")
    n_stm_start.connect_up((568, ext_stm.top), (568, hal_start.bottom))

    # STM32CubeF4 -> vmxdeck::client_hal (PRIVATE HAL::STM32::F4*, clean gap between hal_start & hal_if)
    n_stm_hal = new_net("stm32_to_hal", "private")
    n_stm_hal.route_trunk_up((648, ext_stm.top), 758, 1244, 1244, (758, client_hal.bottom))

    # vmx::core -> vmxdeck::server_core (PUBLIC, clean left of transport)
    n_vmx = new_net("vmx_to_server_core", "public")
    n_vmx.connect_up((1496, ext_vmx.top), (1496, server_core.bottom))
    n_vmx.connect_up((1600, ext_vmx.top), (2300, mixer_host.bottom), bus_y=1262)
    n_vmx.dots.append((2300, 1262))
    n_vmx.add_seg(2300, 1262, 2640, 1262)
    n_vmx.add_seg(2640, 1262, 2640, mixer_mock.bottom)
    n_vmx.up_arrows.append((2640, mixer_mock.bottom))

    # Standalone Asio -> vmxdeck::server_transport (PRIVATE, straight up)
    n_asio = new_net("asio_to_transport", "private")
    n_asio.connect_up((1720, ext_asio.top), (1720, transport.bottom))

    # SDL2 -> client_front_panel_sim EXE (PRIVATE, rises cleanly in 1436..1460 corridor)
    n_sdl = new_net("sdl_to_fp_exe", "private")
    n_sdl.route_trunk_up((1384, ext_sdl.top), 1448, 1244, 520, (1402, fp_exe.bottom))

    # CLI11 & fmt -> server & server_test_client EXEs (PRIVATE, center gutter x=1818? No, 1794 right of server_core 1762 & left of test_cli_core 1824)
    n_cli = new_net("cli_to_exes", "private")
    n_cli.route_trunk_up((1936, ext_cli.top), 1796, 1244, 524, (1716, server_exe.bottom))
    n_cli.dots.append((1796, 524))
    n_cli.add_seg(1796, 524, 1862, 524)
    n_cli.add_seg(1862, 524, 1862, test_cli_exe.bottom)
    n_cli.up_arrows.append((1862, test_cli_exe.bottom))

    # FTXUI -> server_test_client EXE (PRIVATE, x=2142 cleanly inside unit_tests trunk x=2182)
    n_ftx = new_net("ftxui_to_test_cli_exe", "private")
    n_ftx.route_trunk_up((2142, ext_ftxui.top), 2142, 1244, 524, (2096, test_cli_exe.bottom))

    # --- 2. Tier 1 -> Tier 2 / Tier 3 / Tier 4 -------------------------------
    # vmxdeck::client_os_if -> vmxdeck::client_os & vmxdeck::client_drivers (PUBLIC)
    n_os_if = new_net("os_if_pub", "public")
    n_os_if.connect_up((322, os_if.top), (322, client_os.bottom))
    n_os_if.connect_up((432, os_if.top), (710, 994), bus_y=994, with_arrow=False)
    n_os_if.add_seg(710, 994, 710, 748)
    n_os_if.add_seg(710, 748, 774, 748)
    n_os_if.add_seg(774, 748, 774, drivers.bottom)
    n_os_if.up_arrows.append((774, drivers.bottom))

    # vmxdeck::client_hal_startup -> client.elf (PRIVATE, left of board)
    n_start_elf = new_net("hal_start_to_elf", "private")
    n_start_elf.connect_up((466, hal_start.top), (466, client_elf.bottom))

    # vmxdeck::client_hal_if -> vmxdeck::client_hal & vmxdeck::client_drivers (PUBLIC, straight up)
    n_hal_if = new_net("hal_if_pub", "public")
    n_hal_if.connect_up((858, hal_if.top), (858, client_hal.bottom))
    n_hal_if.connect_up((988, hal_if.top), (988, drivers.bottom))

    # vmxdeck::wire_protocol -> client_core, server_core & test_cli_core (PUBLIC)
    n_wp_pub = new_net("wp_pub", "public")
    n_wp_pub.connect_up((wp.cx, wp.top), (wp.cx, client_core.bottom))
    n_wp_pub.connect_up((1262, wp.top), (1592, server_core.bottom), bus_y=1022)
    n_wp_pub.dots.append((1592, 1022))
    n_wp_pub.add_seg(1592, 1022, 2005, 1022)
    n_wp_pub.add_seg(2005, 1022, 2005, test_cli_core.bottom)
    n_wp_pub.up_arrows.append((2005, test_cli_core.bottom))

    # vmxdeck::server_transport -> server_core & test_cli_core (PUBLIC)
    # Note: lands LEFT of wp_pub on test_cli_core (1910 < 2005) -> 0 crossings between wp & transport!
    n_tr_pub = new_net("transport_pub", "public")
    n_tr_pub.connect_up((transport.cx, transport.top), (1682, server_core.bottom), bus_y=994)
    n_tr_pub.dots.append((transport.cx, 994))
    n_tr_pub.add_seg(transport.cx, 994, 1910, 994)
    n_tr_pub.add_seg(1910, 994, 1910, test_cli_core.bottom)
    n_tr_pub.up_arrows.append((1910, test_cli_core.bottom))

    # --- 3. Tier 2 -> Tier 3 / Tier 4 (Explicit Direct Links) ----------------
    # vmxdeck::client_os -> client.elf (PRIVATE, straight up on far left)
    n_os_elf = new_net("client_os_to_elf", "private")
    n_os_elf.connect_up((296, client_os.top), (296, client_elf.bottom))

    # vmxdeck::client_hal -> vmxdeck::client_drivers & vmxdeck::board (PRIVATE)
    n_hal_priv = new_net("client_hal_priv", "private")
    n_hal_priv.connect_up((858, client_hal.top), (858, drivers.bottom))
    n_hal_priv.dots.append((858, 778))
    n_hal_priv.add_seg(858, 778, 646, 778)
    n_hal_priv.add_seg(646, 778, 646, board.bottom)
    n_hal_priv.up_arrows.append((646, board.bottom))

    # vmxdeck::client_drivers -> vmxdeck::board & client.elf (PRIVATE, zero crossing between board & drivers)
    n_drv_priv = new_net("drivers_priv", "private")
    n_drv_priv.add_seg(drivers.left, drivers.cy, board.right, board.cy)
    n_drv_priv.left_arrows.append((board.right, board.cy))
    n_drv_priv.connect_up((780, drivers.top), (780, client_elf.bottom))

    # vmxdeck::client_core -> client.elf DIRECTLY (PRIVATE — cleanly decoupled from vmxdeck::board!)
    n_cc_elf = new_net("client_core_to_elf", "private")
    n_cc_elf.connect_up((1120, client_core.top), (822, client_elf.bottom), bus_y=518)

    # vmxdeck::server_core -> server EXE (PRIVATE, straight up)
    n_srv_exe = new_net("server_core_to_exe", "private")
    n_srv_exe.connect_up((1515, server_core.top), (1515, server_exe.bottom))

    # vmxdeck::server_core -> vmxdeck::host_service (PUBLIC, straight up)
    n_srv_hs = new_net("server_core_to_host_service", "public")
    n_srv_hs.connect_up((1650, server_core.top), (1650, host_service.bottom))

    # vmxdeck::server_transport -> vmxdeck::host_service (PUBLIC, via the 1762..1824 gap)
    n_tr_hs = new_net("transport_to_host_service", "public")
    n_tr_hs.dots.append((1780, 994))
    n_tr_hs.add_seg(1780, 994, 1780, 780)
    n_tr_hs.add_seg(1780, 780, 1735, 780)
    n_tr_hs.add_seg(1735, 780, 1735, host_service.bottom)
    n_tr_hs.up_arrows.append((1735, host_service.bottom))

    # vmxdeck::mixer_host -> local_mixer, server_core & host_service (PUBLIC)
    n_mh = new_net("mixer_host_pub", "public")
    n_mh.connect_up((2300, mixer_host.top), (2300, local_mixer.bottom))
    n_mh.dots.append((2300, 1050))
    n_mh.add_seg(2300, 1050, 1740, 1050)
    n_mh.add_seg(1740, 1050, 1740, server_core.bottom)
    n_mh.up_arrows.append((1740, server_core.bottom))
    n_mh.dots.append((2300, 1006))
    n_mh.add_seg(2300, 1006, 1812, 1006)
    n_mh.add_seg(1812, 1006, 1812, 760)
    n_mh.add_seg(1812, 760, 1752, 760)
    n_mh.add_seg(1752, 760, 1752, host_service.bottom)
    n_mh.up_arrows.append((1752, host_service.bottom))

    # vmxdeck::host_service -> server EXE (PRIVATE, straight up)
    n_hs_exe = new_net("host_service_to_exe", "private")
    n_hs_exe.connect_up((1650, host_service.top), (1650, server_exe.bottom))

    # vmxdeck::mixer_mock -> server EXE (PRIVATE, over the unit-test bus)
    n_mock_exe = new_net("mixer_mock_to_exe", "private")
    n_mock_exe.connect_up((2700, mixer_mock.top), (1745, server_exe.bottom), bus_y=500)

    # vmxdeck::server_test_client -> server_test_client EXE (PRIVATE, straight up)
    n_cli_exe = new_net("test_cli_core_to_exe", "private")
    n_cli_exe.connect_up((1965, test_cli_core.top), (1965, test_cli_exe.bottom))

    # --- 4. Tier 3 -> Tier 4 -------------------------------------------------
    # vmxdeck::board -> client.elf (PRIVATE, straight up)
    n_brd_elf = new_net("board_to_elf", "private")
    n_brd_elf.connect_up((board.cx, board.top), (board.cx, client_elf.bottom))

    # vmxdeck::client_front_panel_sim_core -> client_front_panel_sim EXE (PRIVATE, straight up)
    n_fp_exe = new_net("fp_core_to_exe", "private")
    n_fp_exe.connect_up((1302, fp_core.top), (1302, fp_exe.bottom))

    # --- 5. Tier 4 -> Tier 5 Runtime Interfaces (INTERFACE — 0 crossings!) ---
    n_hil = new_net("renode_hil_if", "interface")
    n_hil.connect_up((520, client_elf.top), (520, renode_hil.bottom))
    n_hil.connect_up((1236, fp_exe.top), (620, renode_hil.bottom), bus_y=316)
    n_hil.connect_up((1546, server_exe.top), (710, renode_hil.bottom), bus_y=294)

    n_int = new_net("integration_if", "interface")
    n_int.connect_up((1600, server_exe.top), (1600, int_tests.bottom))
    n_int.connect_up((1892, test_cli_exe.top), (1648, int_tests.bottom), bus_y=340)

    # Tier 5 External Test Tools (PRIVATE / unit_test)
    n_ext_t = new_net("ext_test_tools", "private")
    n_ext_t.add_seg(ext_renode.right, ext_renode.cy, renode_hil.left, renode_hil.cy)
    n_ext_t.right_arrows.append((renode_hil.left, renode_hil.cy))
    n_ext_t.add_seg(ext_py.right, ext_py.cy, int_tests.left, int_tests.cy)
    n_ext_t.right_arrows.append((int_tests.left, int_tests.cy))

    n_ut_gtest = new_net("unit_tests_gtest", "unit_test")
    n_ut_gtest.add_seg(ext_gtest.left, ext_gtest.cy, unit_tests.right, unit_tests.cy)
    n_ut_gtest.left_arrows.append((unit_tests.right, unit_tests.cy))

    # --- 6. Muted vmxdeck_unit_tests Bus (unit_test, painted behind prod lines) ---
    # Explicitly collects all 11 testable core libs:
    #   client_drivers, wire_protocol, client_core, client_front_panel_sim,
    #   server_transport, server_core, server_test_client, host_service,
    #   local_mixer, mixer_host, mixer_mock
    # Merged along y=546, rising up far-right gutter x=2158 (outside ALL Tier 4->5 lines!).
    n_ut = new_net("unit_tests_bus", "unit_test")
    n_ut.add_seg(995, drivers.top, 995, 546)  # client_drivers
    n_ut.route_trunk_up((1076, wp.top), 1038, 1044, 546, (1038, 546), with_arrow=False)  # wire_protocol
    n_ut.dots.append((1038, 546))
    n_ut.add_seg(1152, client_core.top, 1152, 546)  # client_core
    n_ut.dots.append((1152, 546))
    n_ut.add_seg(1240, fp_core.top, 1240, 546)  # client_front_panel_sim
    n_ut.dots.append((1240, 546))
    n_ut.route_trunk_up((1572, transport.top), 1464, 966, 546, (1464, 546), with_arrow=False)  # server_transport
    n_ut.dots.append((1464, 546))
    n_ut.add_seg(1542, server_core.top, 1542, 546)  # server_core
    n_ut.dots.append((1542, 546))
    n_ut.add_seg(2056, test_cli_core.top, 2056, 546)  # server_test_client
    n_ut.dots.append((2056, 546))
    n_ut.add_seg(1590, host_service.top, 1590, 546)  # host_service
    n_ut.dots.append((1590, 546))
    n_ut.add_seg(2440, local_mixer.top, 2440, 546)  # local_mixer
    n_ut.dots.append((2440, 546))
    n_ut.add_seg(2490, mixer_host.top, 2490, 546)  # mixer_host
    n_ut.dots.append((2490, 546))
    n_ut.add_seg(2560, mixer_mock.top, 2560, 546)  # mixer_mock
    n_ut.dots.append((2182, 546))
    n_ut.add_seg(995, 546, 2560, 546)
    n_ut.route_trunk_up((2182, 546), 2182, 546, 256, (1940, unit_tests.bottom))

    return boxes, nets, tier_bands


def validate_geometry(boxes: list[Box], nets: list[Net]) -> None:
    # 1. Strict 4-link-type legend invariant
    allowed_styles = {
        k: (col, st, op) for k, (col, st, _, op, _) in LINK_STYLES.items()
    }
    for net in nets:
        if net.kind not in allowed_styles:
            raise RuntimeError(f"Net {net.id}: invalid kind '{net.kind}' not in {list(allowed_styles)}")
        if (net.color, net.style, net.opacity) != allowed_styles[net.kind]:
            raise RuntimeError(
                f"Net {net.id}: style {(net.color, net.style, net.opacity)} mismatches LINK_STYLES[{net.kind}]"
            )

    # 2. No box overlaps or sidebar infringement
    for i, a in enumerate(boxes):
        for b in boxes[i + 1 :]:
            if a.left < b.right and a.right > b.left and a.top < b.bottom and a.bottom > b.top:
                raise RuntimeError(f"Box overlap: {a.id} and {b.id}")
        if a.left <= SIDEBAR_W:
            raise RuntimeError(f"Box {a.id} infringes left tier sidebar (x={a.left} <= {SIDEBAR_W})")

    # 3. Text fit checks (title + subtitle)
    for b in boxes:
        if b.meta:
            title_need = len(b.title) * 8.2 + 20
            if title_need > b.w:
                raise RuntimeError(f"Box {b.id} too narrow ({b.w}px) for title '{b.title}' (~{title_need:.0f}px)")
        if b.subtitle:
            sub_need = len(b.subtitle) * 5.9 + 16
            if sub_need > b.w:
                raise RuntimeError(f"Box {b.id} too narrow ({b.w}px) for subtitle '{b.subtitle}' (~{sub_need:.0f}px)")

    # 4. No wire enters sidebar or cuts through boxes
    pad = 2
    for net in nets:
        for (x1, y1, x2, y2) in net.segments:
            hx1, hx2 = min(x1, x2), max(x1, x2)
            hy1, hy2 = min(y1, y2), max(y1, y2)
            if hx1 <= SIDEBAR_W or hx2 <= SIDEBAR_W:
                raise RuntimeError(f"Wire {net.id} enters sidebar ({hx1}..{hx2} <= {SIDEBAR_W})")
            for box in boxes:
                if hy1 == hy2:
                    if (box.top + pad) < hy1 < (box.bottom - pad) and hx2 > (box.left + pad) and hx1 < (box.right - pad):
                        raise RuntimeError(f"Horizontal segment {net.id} ({hx1}..{hx2}, y={hy1}) cuts through box {box.id}")
                else:
                    if (box.left + pad) < hx1 < (box.right - pad) and hy2 > (box.top + pad) and hy1 < (box.bottom - pad):
                        raise RuntimeError(f"Vertical segment {net.id} (x={hx1}, {hy1}..{hy2}) cuts through box {box.id}")

    # 5. No horizontal track or vertical gutter overlap across distinct nets
    for i, na in enumerate(nets):
        for nb in nets[i + 1 :]:
            for (ax1, ay1, ax2, ay2) in na.segments:
                ahx1, ahx2 = min(ax1, ax2), max(ax1, ax2)
                ahy1, ahy2 = min(ay1, ay2), max(ay1, ay2)
                for (bx1, by1, bx2, by2) in nb.segments:
                    bhx1, bhx2 = min(bx1, bx2), max(bx1, bx2)
                    bhy1, bhy2 = min(by1, by2), max(by1, by2)
                    if ahy1 == ahy2 and bhy1 == bhy2 and abs(ahy1 - bhy1) < 6:
                        if ahx1 < bhx2 and bhx1 < ahx2:
                            raise RuntimeError(f"Horizontal track collision: {na.id} (y={ahy1}) and {nb.id} (y={bhy1})")
                    if ahx1 == ahx2 and bhx1 == bhx2 and abs(ahx1 - bhx1) < 6:
                        if ahy1 < bhy2 and bhy1 < ahy2:
                            raise RuntimeError(f"Vertical gutter collision: {na.id} (x={ahx1}) and {nb.id} (x={bhx1})")


def compute_crossings(nets: list[Net]) -> dict[tuple[str, int], list[int]]:
    crossings: dict[tuple[str, int], list[int]] = collections.defaultdict(list)
    v_segs: list[tuple[str, int, int, int]] = []
    for net in nets:
        for (x1, y1, x2, y2) in net.segments:
            if x1 == x2:
                v_segs.append((net.id, x1, min(y1, y2), max(y1, y2)))

    for net in nets:
        for idx, (x1, y1, x2, y2) in enumerate(net.segments):
            if y1 != y2:
                continue
            hx1, hx2 = min(x1, x2), max(x1, x2)
            hy = y1
            for (v_id, vx, vy1, vy2) in v_segs:
                if v_id == net.id:
                    continue
                if (hx1 + 7) < vx < (hx2 - 7) and (vy1 + 3) < hy < (vy2 - 3):
                    crossings[(net.id, idx)].append(vx)

    for key in crossings:
        crossings[key] = sorted(set(crossings[key]))
    return crossings


def dash_attr(style: str) -> str:
    if style == "dashed":
        return ' stroke-dasharray="8 5"'
    if style == "unit_dash":
        return ' stroke-dasharray="5 5"'
    if style == "dotted":
        return ' stroke-dasharray="3 5"'
    return ""


def opacity_attr(opacity: float, attr: str = "stroke-opacity") -> str:
    if opacity < 0.999:
        return f' {attr}="{opacity:.2f}"'
    return ""


def render_svg(
    boxes: list[Box],
    nets: list[Net],
    tier_bands: list[tuple[str, str, int, int, int, int, str, str]],
) -> tuple[str, int]:
    crossings = compute_crossings(nets)
    total_jumps = sum(len(xs) for xs in crossings.values())

    # Render muted unit_test nets FIRST so bright production wires sit on top!
    ordered_nets = [n for n in nets if n.kind == "unit_test"] + [n for n in nets if n.kind != "unit_test"]

    parts: list[str] = []
    parts.append(
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {CANVAS_W} {CANVAS_H}" '
        f'width="{CANVAS_W}" height="{CANVAS_H}" role="img" '
        'aria-label="VMX Deck Bottom-Up Component Dependency Graph">'
    )
    parts.append(
        """  <defs>
    <style>
      .bg { fill: #0d1117; }
      .title { font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, Helvetica, Arial, sans-serif; font-size: 24px; font-weight: 700; fill: #f0f6fc; }
      .subtitle { font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, Helvetica, Arial, sans-serif; font-size: 13.5px; fill: #8b949e; }
      .tier-num { font-family: ui-monospace, SFMono-Regular, Menlo, Consolas, monospace; font-size: 13px; font-weight: 800; letter-spacing: 0.8px; }
      .tier-sub { font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, Helvetica, Arial, sans-serif; font-size: 11.5px; font-weight: 600; fill: #cbd5e1; }
      .box-title { font-family: ui-monospace, SFMono-Regular, Menlo, Consolas, monospace; font-size: 13.5px; font-weight: 700; }
      .box-sub { font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, Helvetica, Arial, sans-serif; font-size: 11.5px; fill: #cbd5e1; }
      .box-meta { font-family: ui-monospace, SFMono-Regular, Menlo, Consolas, monospace; font-size: 9.5px; font-weight: 700; fill: #f8fafc; }
      .legend-txt { font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, Helvetica, Arial, sans-serif; font-size: 12.2px; fill: #e6edf3; }
      .band-lbl { font-family: ui-monospace, SFMono-Regular, Menlo, Consolas, monospace; font-size: 11px; font-weight: 700; letter-spacing: 0.7px; }
      .wire { fill: none; stroke-linecap: round; stroke-linejoin: round; }
      .halo { fill: none; stroke: #0d1117; stroke-linecap: round; stroke-linejoin: round; }
    </style>
    <pattern id="smallGrid" width="20" height="20" patternUnits="userSpaceOnUse">
      <path d="M 20 0 L 0 0 0 20" fill="none" stroke="#161b22" stroke-width="1"/>
    </pattern>
  </defs>"""
    )

    parts.append(f'  <rect width="{CANVAS_W}" height="{CANVAS_H}" class="bg" rx="12"/>')
    parts.append(f'  <rect width="{CANVAS_W}" height="{CANVAS_H}" fill="url(#smallGrid)" rx="12"/>')

    parts.append('  <text x="36" y="42" class="title">VMX Deck — Bottom-Up Component &amp; Test Dependency Graph</text>')
    parts.append(
        '  <text x="36" y="66" class="subtitle">'
        'Strict bottom-up dependency flow with explicit CMake links, dimmed unit-test offshoots, and minimal crossings'
        '</text>'
    )
    parts.append(f'  <line x1="36" y1="84" x2="{CANVAS_W - 36}" y2="84" stroke="#30363d" stroke-width="1.2"/>')

    # Tier bands + dedicated left sidebar cards
    parts.append("  <!-- ======================== TIER BANDS & SIDEBAR ======================== -->")
    for tier_code, tier_sub, x, y, w, h, color, style in tier_bands:
        d = ' stroke-dasharray="6 4"' if style != "solid" else ""
        parts.append(
            f'  <rect x="{x}" y="{y}" width="{w}" height="{h}" rx="8" '
            f'fill="{color}" fill-opacity="0.04" stroke="{color}" stroke-opacity="0.28" stroke-width="1.4"{d}/>'
        )
        parts.append(
            f'  <rect x="{x}" y="{y}" width="{SIDEBAR_W - x + 10}" height="{h}" rx="8" '
            f'fill="{color}" fill-opacity="0.11" stroke="{color}" stroke-opacity="0.4" stroke-width="1.2"/>'
        )
        cx_sb = (x + SIDEBAR_W + 10) // 2
        parts.append(f'  <text x="{cx_sb}" y="{y + 34}" text-anchor="middle" class="tier-num" fill="{color}">{html.escape(tier_code)}</text>')
        for si, sline in enumerate(tier_sub.split("\n")):
            parts.append(
                f'  <text x="{cx_sb}" y="{y + 56 + si * 16}" text-anchor="middle" class="tier-sub">{html.escape(sline)}</text>'
            )

    # Bottom-up direction indicator
    parts.append('  <line x1="20" y1="1380" x2="20" y2="128" stroke="#475569" stroke-width="2" stroke-dasharray="4 4"/>')
    parts.append('  <polygon points="20,120 15,131 25,131" fill="#64748b"/>')

    # Wires pass 1: Vertical segments (unit_test painted first)
    parts.append("  <!-- ======================== WIRE ROUTING (VERTICAL) ======================== -->")
    for net in ordered_nets:
        da = dash_attr(net.style)
        oa = opacity_attr(net.opacity, "stroke-opacity")
        for (x1, y1, x2, y2) in net.segments:
            if x1 == x2:
                parts.append(
                    f'  <path d="M {x1} {y1} L {x2} {y2}" class="wire" stroke="{net.color}" stroke-width="{net.width}"{da}{oa}/>'
                )

    # Wires pass 2: Horizontal segments with semicircle line-jump arcs
    parts.append("  <!-- ======================== WIRE ROUTING (HORIZONTAL + LINE JUMPS) ======================== -->")
    r = 6
    for net in ordered_nets:
        da = dash_attr(net.style)
        oa = opacity_attr(net.opacity, "stroke-opacity")
        for idx, (x1, y1, x2, y2) in enumerate(net.segments):
            if y1 != y2:
                continue
            sx, ex = min(x1, x2), max(x1, x2)
            hy = y1
            jumps = crossings.get((net.id, idx), [])
            if not jumps:
                parts.append(
                    f'  <path d="M {sx} {hy} L {ex} {hy}" class="wire" stroke="{net.color}" stroke-width="{net.width}"{da}{oa}/>'
                )
            else:
                d_cmds = [f"M {sx} {hy}"]
                halo_paths = []
                for jx in jumps:
                    if jx - r <= sx or jx + r >= ex:
                        continue
                    d_cmds.append(f"L {jx - r} {hy}")
                    d_cmds.append(f"A {r} {r} 0 0 1 {jx + r} {hy}")
                    halo_paths.append(f"M {jx - r} {hy} A {r} {r} 0 0 1 {jx + r} {hy}")
                d_cmds.append(f"L {ex} {hy}")
                for hp in halo_paths:
                    parts.append(f'  <path d="{hp}" class="halo" stroke-width="{net.width + 3.8}"/>')
                parts.append(
                    f'  <path d="{" ".join(d_cmds)}" class="wire" stroke="{net.color}" stroke-width="{net.width}"{da}{oa}/>'
                )

    # Junction dots & arrowheads
    parts.append("  <!-- ======================== JUNCTIONS & ARROWHEADS ======================== -->")
    for net in ordered_nets:
        fo = opacity_attr(net.opacity, "fill-opacity")
        so = opacity_attr(net.opacity, "stroke-opacity")
        for (dx, dy) in net.dots:
            parts.append(f'  <circle cx="{dx}" cy="{dy}" r="4.0" fill="{net.color}"{fo} stroke="#0d1117"{so} stroke-width="1.4"/>')
        for (ax, ay) in net.up_arrows:
            parts.append(f'  <polygon points="{ax},{ay} {ax - 5},{ay + 9} {ax + 5},{ay + 9}" fill="{net.color}"{fo}/>')
        for (ax, ay) in net.left_arrows:
            parts.append(f'  <polygon points="{ax},{ay} {ax + 9},{ay - 5} {ax + 9},{ay + 5}" fill="{net.color}"{fo}/>')
        for (ax, ay) in net.right_arrows:
            parts.append(f'  <polygon points="{ax},{ay} {ax - 9},{ay - 5} {ax - 9},{ay + 5}" fill="{net.color}"{fo}/>')

    # Component Boxes
    parts.append("  <!-- ======================== COMPONENT BOXES ======================== -->")
    for b in boxes:
        fill, stroke, pill_bg, title_col = ZONE_COLORS[b.zone]
        da = ' stroke-dasharray="5 4"' if b.dashed else ""
        parts.append(
            f'  <rect x="{b.x}" y="{b.y}" width="{b.w}" height="{b.h}" rx="8" '
            f'fill="{fill}" stroke="{stroke}" stroke-width="2"{da}/>'
        )
        if b.meta:
            pw = pill_width(b.meta)
            px = b.x + b.w - pw - 8
            py = b.y + 7
            parts.append(f'  <rect x="{px}" y="{py}" width="{pw}" height="17" rx="4" fill="{pill_bg}" fill-opacity="0.9"/>')
            parts.append(
                f'  <text x="{px + pw // 2}" y="{py + 12}" text-anchor="middle" class="box-meta">{html.escape(b.meta)}</text>'
            )
            title_y = b.y + 44
            sub_y = b.y + 66
        else:
            title_y = b.y + 34
            sub_y = b.y + 58

        parts.append(
            f'  <text x="{b.cx}" y="{title_y}" text-anchor="middle" class="box-title" fill="{title_col}">{html.escape(b.title)}</text>'
        )
        if b.subtitle:
            parts.append(
                f'  <text x="{b.cx}" y="{sub_y}" text-anchor="middle" class="box-sub">{html.escape(b.subtitle)}</text>'
            )

    # Legend bar — 1-to-1 strictly matching LINK_STYLES & ZONE_COLORS!
    ly = 1412
    parts.append(f'  <rect x="28" y="{ly}" width="{CANVAS_W - 56}" height="56" rx="8" fill="#161b22" stroke="#30363d" stroke-width="1.5"/>')
    parts.append(f'  <text x="52" y="{ly + 24}" class="band-lbl" fill="#94a3b8">LEGEND</text>')

    legend_links = [
        (130, "public"),
        (580, "interface"),
        (1065, "private"),
        (1515, "unit_test"),
    ]
    for ix, kind in legend_links:
        col, st, sw, op, label = LINK_STYLES[kind]
        da = dash_attr(st)
        oa = opacity_attr(op, "stroke-opacity")
        parts.append(f'  <line x1="{ix}" y1="{ly + 19}" x2="{ix + 36}" y2="{ly + 19}" stroke="{col}" stroke-width="{max(2.2, sw):.1f}"{da}{oa}/>')
        parts.append(f'  <text x="{ix + 44}" y="{ly + 23}" class="legend-txt">{label}</text>')

    jx = 1970
    jy = ly + 19
    parts.append(f'  <path d="M {jx} {jy} L {jx + 12} {jy} A 6 6 0 0 1 {jx + 24} {jy} L {jx + 36} {jy}" class="wire" stroke="#cbd5e1" stroke-width="2.4"/>')
    parts.append(f'  <text x="{jx + 44}" y="{jy + 4}" class="legend-txt">Line jump (crossing)</text>')

    zones_legend = [
        (130, "#db2777", "Firmware only (arm-none-eabi-gcc)"),
        (485, "#d97706", "Shared C11 (host &amp; firmware)"),
        (825, "#2563eb", "Host C++20 UI-free libs"),
        (1145, "#38bdf8", "Runnable Executables"),
        (1450, "#9333ea", "Test / Verification Targets"),
        (1810, "#6e7681", "External / FetchContent"),
    ]
    for zx, zcol, zlbl in zones_legend:
        parts.append(f'  <rect x="{zx}" y="{ly + 35}" width="13" height="13" rx="3" fill="{zcol}" fill-opacity="0.3" stroke="{zcol}" stroke-width="1.6"/>')
        parts.append(f'  <text x="{zx + 21}" y="{ly + 46}" class="legend-txt">{zlbl}</text>')

    parts.append("</svg>")
    return "\n".join(parts) + "\n", total_jumps


def main() -> int:
    boxes, nets, tier_bands = build_diagram()
    validate_geometry(boxes, nets)
    svg_text, total_jumps = render_svg(boxes, nets, tier_bands)
    OUT_SVG.write_text(svg_text, encoding="utf-8")
    print(f"Generated {OUT_SVG} ({len(boxes)} boxes, {len(nets)} nets, {total_jumps} line jumps, 0 overlaps).")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
