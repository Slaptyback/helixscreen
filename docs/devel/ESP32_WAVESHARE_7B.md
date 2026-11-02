# ESP32 firmware on the Waveshare ESP32-S3-Touch-LCD-7B

The native firmware in `firmware/helixscreen-esp32/` builds for a second board, Waveshare's
ESP32-S3-Touch-LCD-7B: the same ESP32-S3 with 8MB of octal PSRAM and 16MB of flash as the BTT
K-Touch, behind a 1024x600 panel, with its resets, panel power and backlight on a CH32V003
I/O expander. The board is a config entry, as `boards/ktouch.h` asks: a sibling header,
`boards/waveshare_7b.h`, chosen at build time. Everything in
[architecture chapter 17](architecture/17-esp32-firmware.md) and
[`ESP32_PORT.md`](ESP32_PORT.md) holds for it; this page covers what differs, the numbers
measured for it, and how it is flashed, set up and put back.

**Status:** built and checked on the host and in the `espressif/idf:v5.5.5` container. It has
not run on a board. The first flash is the test of everything the host cannot see: the
expander bring-up, the GT911 address, scan-out at 30MHz and the boot heap gates.

## Key files

| Path | Role |
|------|------|
| `firmware/helixscreen-esp32/boards/board.h` | Includes the header `HELIX_BOARD` names and fails the build on a missing key |
| `firmware/helixscreen-esp32/boards/waveshare_7b.h` | The 7B's panel timing, pins, expander lines and buffer sizes |
| `firmware/helixscreen-esp32/boards/ktouch.h` | The K-Touch's, with the same keys |
| `firmware/helixscreen-esp32/main/io_expander_ch32v003.h` | The CH32V003 driver, free of ESP-IDF (GPL-3.0-or-later AND Apache-2.0: ported Apache-2.0 material, `main/NOTICE`) |
| `firmware/helixscreen-esp32/main/board_io.c` | The shared I2C bus, the expander, the panel power-on and the GT911 reset |
| `scripts/esp32_board.py` | Reads a board header for the asset scripts |
| `tests/unit/test_esp32_board_*.cpp`, `tests/unit/test_esp32_io_expander_ch32v003.cpp`, `tests/python/test_esp32_board.py` | The host tests |

## Selecting the board

`HELIX_BOARD` is a CMake cache variable (top-level `CMakeLists.txt`), default `ktouch`.
`main/CMakeLists.txt` passes `HELIX_BOARD_HEADER="<board>.h"` to the firmware sources, which
include `board.h` and never a board header by name. Give each board its own build directory,
since the cache keeps the choice:

```bash
idf.py -B build-waveshare_7b -DSDKCONFIG=build-waveshare_7b/sdkconfig -DHELIX_BOARD=waveshare_7b build
```

The asset scripts take the same name: `esp32_printer_images.py --board`,
`esp32_stage_assets.py --board`. Without it they build the K-Touch's assets, so CI and every
existing recipe are unchanged. The K-Touch image built after this change is the one built
before it; how that was checked is under "Measured" below.

## What differs from the K-Touch

| | K-Touch | 7B |
|---|---|---|
| Panel | 800x480, pclk 14.8MHz, DE mode | 1024x600, pclk 30MHz, HSYNC 46 / VSYNC 3 / DE 5 / PCLK 7, timing 162/152/48, 45/13/3 |
| Data D0-D15 | 17 18 48 47 39 11 12 13 14 15 16 6 7 8 9 10 | 14 38 18 17 10 39 0 45 48 47 21 1 2 42 41 40 |
| Panel reset, power | GPIO 46 | expander EXIO3 (reset), EXIO6 (LCD_VDD_EN) |
| Backlight | GPIO 21, LEDC PWM | expander EXIO2 (DISP), on/off only |
| Touch | GT911, I2C SCL 1 / SDA 2, IRQ 40, RST 41 | GT911, I2C SCL 9 / SDA 8, IRQ 4, reset on expander EXIO1 |
| I2C bus | the GT911 alone | shared by the GT911 and the CH32V003 at 0x24 |
| Layout tier | medium (480 narrow axis) | large (600) |
| Frame | 32.3Hz | 32.7Hz |

GPIO 2 is data line D12 on the 7B, not the backlight: the backlight is the expander's DISP
line. `check_esp32_board_invariants()` fails a header that puts one GPIO in two roles.

### The expander and the shared bus

`board_io_i2c_bus()` creates the one I2C master bus on first use; the expander and the GT911
are two devices on it, and nothing deletes it. `board_display_init()` calls
`board_io_panel_power_on()` first: the expander's lines all become outputs and take
`BOARD_EXIO_INITIAL` (`0xDF`: panel powered, backlight on, resets released, SD powered, and
EXIO5 low, which routes GPIO 19/20 to the USB-C port rather than the CAN transceiver), then
the panel's reset is pulsed (10ms low, 100ms settle). `touch_input_init()` then calls
`board_io_touch_reset()`: IRQ driven low, EXIO1 low for 100ms, high, 200ms, IRQ released.
Holding IRQ low through the reset selects the GT911's address 0x5D, and `esp_lcd_touch`,
which has no reset GPIO to pulse (`rst_gpio_num = -1`), finds it there. This is the order of
the panel configuration the lite board firmware ports from Waveshare
(esp_panel_board_custom_conf_7b.h in the mmuhub repository); on the owner's board that
configuration brought the panel up and read the GT911's ID (`911`, config version 91) at the
default address.

An expander that does not answer is logged and not fatal: the panel stays dark, but the UI
and the serial console come up, so the log says what happened instead of a boot loop hiding
it. A failed touch reset leaves the panel display-only, as a failed GT911 probe does on the
K-Touch.

The driver writes the whole output byte on every change, as Waveshare's `IO_EXTENSION_Output`
does, and keeps the byte the chip last accepted. PWM (`ch32v003_set_pwm`) and the ADC are
ported but not called: what the expander's PWM does to this board's backlight has not been
measured, so brightness is on/off.

### Internal SRAM: the same bytes, not the same lines

The SoC is the K-Touch's, and so is its internal SRAM, which chapter 17 calls the scarce
resource. At the K-Touch's line counts the 7B's wider rows would take 33KB more of it, so
`waveshare_7b.h` sizes each buffer to at most the K-Touch's bytes, and the 7B board test
checks it:

| Buffer (internal SRAM) | K-Touch | 7B |
|---|---|---|
| RGB bounce, two | 20 lines, 64,000 B | 15 lines, 61,440 B |
| LVGL draw buffer (`.dram0.bss`) | 24 lines, 38,400 B | 18 lines, 36,864 B |
| Presenter band | 10 lines, 16,000 B | 7 lines, 14,336 B |

15 lines split the 600-line frame into 40 refills, an even count, which esp_lcd's bounce ring
needs. PSRAM takes the size instead: the scan-out framebuffer and the shadow are 1,228,800 B
each (768,000 on the K-Touch). The lite board measured 5,925,092 B of PSRAM free with two
1024x600 framebuffers up, against the one framebuffer and one shadow here.

The risk is scan-out bandwidth, not memory: at 30MHz a line lasts 46.2us against the
K-Touch's 56.5us, so the bounce refill ISR reads PSRAM at about 44MB/s instead of 28MB/s, on
the same 80MHz octal PSRAM. Each refill's window is 693us. Whether that holds under a panel
build or WiFi bring-up is the first thing to read on the board: `[scanout] underruns` and
`[present] late blit` in the log (chapter 17, Crash recovery and diagnostics). If they show,
the knobs are a lower pclk (Waveshare's 7-inch 800x480 runs 16MHz), more bounce lines (at the
cost of the internal bytes above), or 120MHz PSRAM, which Waveshare's factory firmware uses
and this IDF build does not.

### Layout and fonts

1024x600 is the large layout tier (`include/ui_breakpoint.h`), which the desktop app renders
already; the firmware's XML is the shared XML. The image ships the medium tier's 11 font faces
only, and aliases every other face to `noto_sans_18`. For a board with `BOARD_UI_LARGE_TIER`,
`helix_fonts_register()` points the large tier's missing faces at the nearest shipped face no
larger than them, in the same weight: `noto_sans_28` (headings, jog keys) at `noto_sans_26`,
`noto_sans_light_18` at `noto_sans_light_16`, `noto_sans_light_14` at `noto_sans_light_12`.
Shipping the large tier's real faces would cost storage-partition space (not measured).

Printer pictures are sized from the board header: the K-Touch's 200px box scaled by the
narrow axis, 250px on the 7B, rendered into `build/esp32_printer_images-waveshare_7b/` so the
two boards' pictures never mix. The board header is an input of both the renditions'
freshness and the build's asset-staleness check.

## Measured

Container builds (`espressif/idf:v5.5.5`, its arm64 image, xtensa-esp-elf 14.2.0), 2 November
2026, `check_esp32_size.py` against the one `size_budget.json`:

| | K-Touch | 7B |
|---|---:|---:|
| App image (budget 6,610,944) | 6,435,936 B (97.4%) | 6,430,832 B (97.3%) |
| `.dram0.bss` (ceiling 100,208) | 98,448 B | 96,944 B |
| `.dram0.data` (ceiling 22,392) | 20,872 B | 20,856 B |
| `s_draw_buf1` | 38,400 B | 36,864 B |
| Printer pictures, 26 renditions | 258,732 B at 200px | 346,695 B at 250px |
| Packed asset image (partition 2,883,584) | 1,898,880 B | 1,986,852 B (69%) |

The 7B image is the smaller one: it has no LEDC backlight code, and the expander code costs
less. Its `.dram0.bss` is 1,504 B under the K-Touch's: 1,536 B less draw buffer, 32 B more for
the bus and expander state.

**The K-Touch image is unchanged by the board selection.** Built from `rosetta/deploy` before
the change and from this branch after it, in one tree at one path: the bootloader, partition
table, `otadata` and asset image are byte-identical, and the app images differ in exactly two
places, the 32-byte `app_elf_sha256` field of the app descriptor and the image's trailing
checksum and SHA-256 that cover it. The ELFs with debug info stripped
(`xtensa-esp32s3-elf-objcopy --strip-debug`) are byte-identical: what moved is the line table
of the edited sources, which the descriptor's ELF hash includes.

## Flashing, first boot and putting the lite board firmware back

The board's USB-C port marked UART is a CH343 (USB VID 0x1A86, PID 0x55D3); macOS names it
`/dev/cu.usbmodem<serial>`. The **UART selection** slide switch (SW1) routes the chip's UART0
either to that CH343 or to the 3-pin UART header: set it to the CH343 side, or esptool reports
"No serial data received" and the console stays silent. The auto-download circuit (DTR/RTS to
EN and IO0) is present, so esptool resets the chip into its bootloader on its own.

Claim the board first (`scripts/helix-claim take device:<name> ...`, root `CLAUDE.md`). From
the 7B's build directory (`firmware/helixscreen-esp32/build-waveshare_7b`):

```bash
python -m esptool --chip esp32s3 -p /dev/cu.usbmodem<serial> -b 460800 read-flash 0 0x1000000 backup-16mb.bin
```

```bash
python -m esptool --chip esp32s3 -p /dev/cu.usbmodem<serial> -b 460800 erase-flash
```

```bash
python -m esptool --chip esp32s3 -p /dev/cu.usbmodem<serial> -b 460800 --before default-reset --after hard-reset write-flash @flash_args
```

The first command keeps the whole flash as it is now, so it can be put back exactly. The erase
clears whatever the previous firmware left in the regions `flash_args` does not write (`nvs`,
`cfg`); HelixScreen's own reflashes never need it. 460800 baud is what the lite board round
flashed this board at; esptool 5 spells its commands with hyphens.

**First boot.** With no network stored, the panel opens its own hotspot, `HelixScreen-XXXX`
(no password), and shows its name and a web address. Join it from a phone or computer, open
the address (normally `http://192.168.4.1`), and fill in the network, its password, the
Moonraker host and port 7125: the password is typed into that form on the owner's own device
and goes to the panel's flash, nowhere else. Or tap **Use Settings Instead** and enter both on
the panel. For Rosetta Hub the Moonraker host is the printer the Pi's HelixScreen points at.
Never put a WiFi password in `sdkconfig.local` for a shared tree.

**Serial console.** One open per capture, as `ESP32_PORT.md` says; never a reader that reopens
on disconnect. The CH343 is not the K-Touch's CH340: the lite board round reports a reset on
port open is needed to start a capture (an RTS pulse or the RESET button), and that the Mac
lost the USB device once under load. The lines to read on first boot: `I/O expander up at
0x24`, `GT911 indev registered`, `heap before pthread`, `internal heap before rgb panel`,
`esp_psram: Speed: 80MHz`, then `[scanout]` and `[present]` over the first minutes.

**Putting the lite board firmware back.** Either the backup:

```bash
python -m esptool --chip esp32s3 -p /dev/cu.usbmodem<serial> -b 460800 write-flash 0x0 backup-16mb.bin
```

or the lite board firmware's merged image, a full 16MB image written at 0x0
(edge/esp32/lite_board/deployed/lite_board.ino.merged.bin on the lite board round's branch
of the mmuhub repository):

```bash
python -m esptool --chip esp32s3 -p /dev/cu.usbmodem<serial> -b 460800 write-flash 0x0 lite_board.ino.merged.bin
```

The merged image carries an empty `nvs`, so the lite firmware's own settings are entered again
after it; the backup keeps them.

## Gates

The K-Touch's gates (`ESP32_PORT.md`) cover the 7B, and `check_esp32_size.py` reads the same
`size_budget.json`: the 7B's internal buffers are no larger than the K-Touch's, so its ceilings
are the K-Touch's. The host tests:

| Test | What |
|------|------|
| `test_esp32_board_ktouch.cpp` (`[esp32_board]`) | The K-Touch table, and `check_esp32_board_invariants()`: no GPIO in two roles, no flash, PSRAM or UART0 pin, bounce lines dividing the frame evenly, a 25-60Hz frame, the layout-tier flag matching `breakpoint_for()` |
| `test_esp32_board_waveshare_7b.cpp` (`[esp32_board]`) | The 7B's measured table, its expander lines and start byte, the invariants, and its internal buffers within the K-Touch's |
| `test_esp32_io_expander_ch32v003.cpp` (`[ch32v003]`) | The driver against a recording I2C stand-in: init, whole-byte writes, a failed write, refused lines, inputs, ADC, PWM |
| `tests/python/test_esp32_board.py` | The header reader, the picture box per board, per-board renditions, staleness on a header change |
