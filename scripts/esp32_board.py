#!/usr/bin/env python3
# Copyright (C) 2026 Slaptyback
# SPDX-License-Identifier: GPL-3.0-or-later
"""
Read an ESP32 board header (firmware/helixscreen-esp32/boards/<name>.h) for the
asset scripts.

The firmware build picks its board with `idf.py -DHELIX_BOARD=<name>` (default
`ktouch`), and the header is the one place a board's panel size is written. The
staging scripts take the same name (`--board`) and read the same header, so the
pictures they size and the image they pack follow the panel the firmware drives,
not a second copy of its numbers.

Only `#define BOARD_<KEY> <value>` lines are read. A value is an integer
(decimal, hex, negative, optionally parenthesised), a string literal, or a
brace list of integers; anything else is skipped.
"""

import re
from pathlib import Path

BOARDS_DIR = Path(__file__).resolve().parent.parent / "firmware" / "helixscreen-esp32" / "boards"
DEFAULT_BOARD = "ktouch"

_DEFINE = re.compile(r"^\s*#\s*define\s+(BOARD_[A-Z0-9_]+)\s+(.*?)\s*(?://.*)?$")
_INT = re.compile(r"^\(?\s*(-?(?:0[xX][0-9a-fA-F]+|\d+))\s*\)?$")
_STRING = re.compile(r'^"([^"]*)"$')
_LIST = re.compile(r"^\{([^}]*)\}$")

# Every header must carry these; the scripts size assets from them.
REQUIRED = ("BOARD_NAME", "BOARD_LCD_H_RES", "BOARD_LCD_V_RES")


def _value(text: str):
    m = _INT.match(text)
    if m:
        return int(m.group(1), 0)
    m = _STRING.match(text)
    if m:
        return m.group(1)
    m = _LIST.match(text)
    if m:
        items = [item.strip() for item in m.group(1).split(",") if item.strip()]
        if all(_INT.match(item) for item in items):
            return tuple(int(_INT.match(item).group(1), 0) for item in items)
    return None


def header_path(name: str, boards_dir: Path = BOARDS_DIR) -> Path:
    return boards_dir / f"{name}.h"


def read_board(name: str, boards_dir: Path = BOARDS_DIR) -> dict:
    """The BOARD_* values of boards/<name>.h. Exits naming the board when the
    header is missing or lacks a REQUIRED key, since sizing assets for a panel
    nobody described would ship the wrong image."""
    path = header_path(name, boards_dir)
    if not path.is_file():
        known = sorted(p.stem for p in boards_dir.glob("*.h")) if boards_dir.is_dir() else []
        raise SystemExit(f"FAIL: no board header {path} for board '{name}' "
                         f"(known: {', '.join(known) or 'none'})")
    values = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        m = _DEFINE.match(line)
        if not m:
            continue
        value = _value(m.group(2))
        if value is not None:
            values[m.group(1)] = value
    missing = [key for key in REQUIRED if key not in values]
    if missing:
        raise SystemExit(f"FAIL: board header {path} has no {', '.join(missing)}")
    return values
