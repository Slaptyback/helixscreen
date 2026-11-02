#!/usr/bin/env python3
# Copyright (C) 2026 Slaptyback
# SPDX-License-Identifier: GPL-3.0-or-later
"""
The ESP32 board selection on the asset side: the staging scripts read the panel
size from the board header the firmware is built against
(firmware/helixscreen-esp32/boards/<name>.h), size the printer pictures from it,
and keep each board's renditions apart.
"""

import sys
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(REPO_ROOT / "scripts"))

import esp32_board  # noqa: E402
import esp32_printer_images  # noqa: E402
from esp32_stage_assets import stage_printer_images  # noqa: E402


def test_read_board_ktouch():
    board = esp32_board.read_board("ktouch")
    assert board["BOARD_NAME"] == "btt-ktouch"
    assert board["BOARD_LCD_H_RES"] == 800
    assert board["BOARD_LCD_V_RES"] == 480
    assert board["BOARD_LCD_PIN_HSYNC"] == -1
    assert board["BOARD_LCD_DATA_PINS"] == (17, 18, 48, 47, 39, 11, 12, 13, 14, 15, 16, 6, 7, 8,
                                            9, 10)


def test_read_board_waveshare_7b():
    board = esp32_board.read_board("waveshare_7b")
    assert board["BOARD_LCD_H_RES"] == 1024
    assert board["BOARD_LCD_V_RES"] == 600
    assert board["BOARD_IO_EXPANDER_I2C_ADDR"] == 0x24


def test_read_board_parses_a_header(tmp_path):
    (tmp_path / "x.h").write_text(
        '#pragma once\n'
        '#define BOARD_NAME "x"\n'
        '#define BOARD_LCD_H_RES 640 // trailing comment\n'
        '#define BOARD_LCD_V_RES (360)\n'
        '#define BOARD_PIN -1\n'
        '#define BOARD_ADDR 0x5D\n'
        '#define BOARD_PINS {1, 2,3}\n'
        '#define NOT_A_BOARD_KEY 9\n')
    board = esp32_board.read_board("x", boards_dir=tmp_path)
    assert board == {
        "BOARD_NAME": "x",
        "BOARD_LCD_H_RES": 640,
        "BOARD_LCD_V_RES": 360,
        "BOARD_PIN": -1,
        "BOARD_ADDR": 0x5D,
        "BOARD_PINS": (1, 2, 3),
    }


def test_read_board_refuses_an_unknown_board(tmp_path):
    with pytest.raises(SystemExit) as exc:
        esp32_board.read_board("nope", boards_dir=tmp_path)
    assert "nope" in str(exc.value)


def test_read_board_refuses_a_header_without_the_panel_size(tmp_path):
    (tmp_path / "x.h").write_text('#define BOARD_NAME "x"\n')
    with pytest.raises(SystemExit) as exc:
        esp32_board.read_board("x", boards_dir=tmp_path)
    assert "BOARD_LCD_V_RES" in str(exc.value)


def test_printer_image_box_scales_with_the_narrow_axis():
    # 200 px is the K-Touch's box (its home cell is about 230x210 at 800x480).
    assert esp32_printer_images.target_box(esp32_board.read_board("ktouch")) == 200
    assert esp32_printer_images.target_box(esp32_board.read_board("waveshare_7b")) == 250
    assert esp32_printer_images.target_box({"BOARD_LCD_H_RES": 480,
                                            "BOARD_LCD_V_RES": 800}) == 200


def test_renditions_dir_is_per_board():
    assert esp32_printer_images.renditions_dir("ktouch") == esp32_printer_images.DEFAULT_OUT
    seven = esp32_printer_images.renditions_dir("waveshare_7b")
    assert seven != esp32_printer_images.DEFAULT_OUT
    assert seven.parent == esp32_printer_images.DEFAULT_OUT.parent
    assert "waveshare_7b" in seven.name


def test_generate_fits_the_board_box(tmp_path):
    pil = pytest.importorskip("PIL.Image")
    out = tmp_path / "renditions"
    assert esp32_printer_images.generate(out, box=250) == 0
    sizes = {p.name: pil.open(p).size for p in out.glob("*.png")}
    assert len(sizes) == len(esp32_printer_images.ESP32_PRINTERS)
    assert {max(size) for size in sizes.values()} == {250}


def test_stage_printer_images_passes_the_box_on(tmp_path, monkeypatch):
    calls = []

    def fake_generate(out, box=esp32_printer_images.TARGET_BOX):
        calls.append((out, box))
        return 1

    monkeypatch.setattr(esp32_printer_images, "generate", fake_generate)
    renditions = tmp_path / "renditions"
    with pytest.raises(SystemExit):
        stage_printer_images(tmp_path / "out", renditions, box=250)
    assert calls == [(renditions, 250)]


def test_renditions_go_stale_when_the_board_header_changes(tmp_path):
    renditions = tmp_path / "renditions"
    renditions.mkdir()
    for name in esp32_printer_images.ESP32_PRINTERS:
        (renditions / f"{name}.png").write_bytes(b"png")
    header = tmp_path / "board.h"
    header.write_text("#define BOARD_LCD_V_RES 600\n")
    import os
    old = min(p.stat().st_mtime for p in renditions.iterdir()) - 100
    os.utime(header, (old, old))
    assert esp32_printer_images.is_fresh(renditions, extra_inputs=(header,))
    new = max(p.stat().st_mtime for p in renditions.iterdir()) + 100
    os.utime(header, (new, new))
    assert not esp32_printer_images.is_fresh(renditions, extra_inputs=(header,))
