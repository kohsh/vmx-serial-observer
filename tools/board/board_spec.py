"""Read a board package's display geometry from its ``<vmxdeck/board/spec.h>``.

The firmware and ``client_front_panel_sim`` take the panel size from
``src/client/boards/<board>/include/vmxdeck/board/spec.h``; Python tooling (the
Renode E2E suite, the README GIF recorder) reads the same header here so it
never carries its own copy of the numbers.
"""

from __future__ import annotations

import re
from dataclasses import dataclass
from pathlib import Path

DEFAULT_BOARD = "stm32f411ce_blackpill"


@dataclass(frozen=True)
class DisplaySpec:
    """Panel width, height and strip height in pixels."""

    width: int
    height: int
    strip_height: int

    @property
    def frame_bytes(self) -> int:
        """Size of one full RGB565 frame."""
        return self.width * self.height * 2


def read_display_spec(repo: Path, board: str = DEFAULT_BOARD) -> DisplaySpec:
    """Parse ``VMXDECK_BOARD_DISPLAY_{WIDTH,HEIGHT,STRIP_H}`` for ``board``."""
    path = repo / "src/client/boards" / board / "include/vmxdeck/board/spec.h"
    text = path.read_text(encoding="utf-8")

    def value(name: str) -> int:
        match = re.search(rf"#define\s+{name}\s+\(?\s*(\d+)U?\s*\)?", text)
        if match is None:
            raise ValueError(f"{path}: missing #define {name}")
        return int(match.group(1))

    return DisplaySpec(
        width=value("VMXDECK_BOARD_DISPLAY_WIDTH"),
        height=value("VMXDECK_BOARD_DISPLAY_HEIGHT"),
        strip_height=value("VMXDECK_BOARD_DISPLAY_STRIP_H"),
    )
