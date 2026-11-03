# ESP32 firmware on the Waveshare ESP32-S3-Touch-LCD-7B

The native firmware in `firmware/helixscreen-esp32/` builds for a second board, Waveshare's
ESP32-S3-Touch-LCD-7B: the same ESP32-S3 with 8MB of octal PSRAM and 16MB of flash as the BTT
K-Touch, behind a 1024x600 panel, with its resets, panel power and backlight on a CH32V003
I/O expander. The board is a config entry, as `boards/ktouch.h` asks: a sibling header,
`boards/waveshare_7b.h`, chosen at build time. Everything in
[architecture chapter 17](architecture/17-esp32-firmware.md) and
[`ESP32_PORT.md`](ESP32_PORT.md) holds for it; this page covers what differs, the numbers
measured for it, and how it is flashed, set up and put back.

**Status:** running on the owner's board. The expander, the GT911 at 0x5D, touch, WiFi set
up on the panel and the Moonraker connection all work; scan-out runs at 25MHz (below).
Scrolling and panel switches are slow: a full-screen render costs 200-560ms, about the
K-Touch's cost per pixel over 1.5 times the pixels.

## Key files

| Path | Role |
|------|------|
| `firmware/helixscreen-esp32/boards/board.h` | Includes the header `HELIX_BOARD` names and fails the build on a missing key |
| `firmware/helixscreen-esp32/boards/waveshare_7b.h` | The 7B's panel timing, pins, expander lines and buffer sizes |
| `firmware/helixscreen-esp32/boards/ktouch.h` | The K-Touch's, with the same keys |
| `firmware/helixscreen-esp32/main/io_expander_ch32v003.h` | The CH32V003 driver, free of ESP-IDF (GPL-3.0-or-later AND Apache-2.0: ported Apache-2.0 material, `main/NOTICE`) |
| `firmware/helixscreen-esp32/main/board_io.c` | The shared I2C bus, the expander, the panel power-on and the GT911 reset |
| `scripts/esp32_board.py` | Reads a board header for the asset scripts |
| `firmware/helixscreen-esp32/sdkconfig.local.example` | The bench seeds (network, password, printer URL) a repeatedly flashed board starts from |
| `tests/unit/test_esp32_board_*.cpp`, `tests/unit/test_esp32_io_expander_ch32v003.cpp`, `tests/python/test_esp32_board.py` | The host tests |

## Selecting the board

`HELIX_BOARD` is a CMake cache variable (top-level `CMakeLists.txt`), default `ktouch`.
`main/CMakeLists.txt` passes `HELIX_BOARD_HEADER="<board>.h"` to the firmware sources, which
include `board.h` and never a board header by name. Give each board its own build directory,
since the cache keeps the choice:

```bash
idf.py -B build-waveshare_7b -DSDKCONFIG=build-waveshare_7b/sdkconfig -DHELIX_BOARD=waveshare_7b build
```

Built in the `espressif/idf:v5.5.5` container from the firmware directory, as
`ESP32_PORT.md` builds the K-Touch, with the board name on every step (in a
`setup-worktree.sh` tree, also mount the main tree read-only for the symlinked `lib/`, as
`scripts/esp32_build_debug_heap.sh` does):

```bash
docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp -v "$PWD/../..:$PWD/../.." -w "$PWD" espressif/idf:v5.5.5 bash -c '
  . /opt/esp/idf/export.sh >/dev/null && B=build-waveshare_7b
  idf.py -B $B -DSDKCONFIG=$B/sdkconfig -DHELIX_BOARD=waveshare_7b reconfigure || true
  python3 -m venv /tmp/v && /tmp/v/bin/pip install --quiet Pillow==13.0.0 PyYAML==6.0.3
  /tmp/v/bin/python ../../scripts/esp32_stage_assets.py --board waveshare_7b --out $B/littlefs_staging
  /tmp/v/bin/python ../../scripts/esp32_pack_assets.py --staging-dir $B/littlefs_staging --out $B/storage_frogfs.bin
  idf.py -B $B -DSDKCONFIG=$B/sdkconfig -DHELIX_BOARD=waveshare_7b build
  python3 ../../scripts/check_esp32_size.py $B/helixscreen_esp32.bin size_budget.json $B/helixscreen_esp32.map'
```

The asset scripts take the same name: `esp32_printer_images.py --board`,
`esp32_stage_assets.py --board`. Without it they build the K-Touch's assets, so CI and every
existing recipe are unchanged. The K-Touch image built after this change is the one built
before it; how that was checked is under "Measured" below.

## What differs from the K-Touch

| | K-Touch | 7B |
|---|---|---|
| Panel | 800x480, pclk 14.8MHz, DE mode | 1024x600, pclk 25MHz, HSYNC 46 / VSYNC 3 / DE 5 / PCLK 7, timing 162/152/48, 45/13/3 |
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
does, and keeps the byte the chip last accepted. PWM (`ch32v003_set_pwm`) is called only by
the serial console's `pwm` command and the ADC not at all: what the expander's PWM does to this
board's backlight has not been measured, so brightness is on/off.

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

The risk is scan-out bandwidth, not memory: at 25MHz a line lasts 55.4us against the
K-Touch's 56.5us, but carries 1024 pixels instead of 800, so the bounce refill ISR reads PSRAM
at about 37MB/s instead of 28MB/s (44MB/s at Waveshare's 30MHz), on the same 80MHz octal
PSRAM. Each refill's window is 831us. Whether that holds under a panel
build or WiFi bring-up is the first thing to read on the board: `[scanout] underruns` and
`[present] late blit` in the log (chapter 17, Crash recovery and diagnostics). What to do if
they show is under "On the board: what to measure" below.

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

### While a print runs

A panel's first opening builds its widget tree on the UI thread: 0.8 to 4s on this board,
during which the print screen and touch wait. So while a print holds the machine, the navbar
opens only Home (the print screen sits over it), and any other panel asks first with a
confirm (`include/print_nav_lock.h`, `NavigationManager::request_panel`). The setting is
`/display/lock_nav_while_printing` in `settings.json`, on by default for the embedded platform
tier, which the firmware always is; it has no Settings row yet. Touch is read by its own task
(`main/touch_input.c`), so a tap made during a long UI cycle arrives late rather than lost.

The print page shows every lane (`ams_mini_status`), and, once Rosetta's printer plugin
reports, a STOP in its header with the stop's state line beside the lanes
(`include/rosetta_stop.h`). The STOP sends `MMUHUB_STOP SOURCE=screen`, one tap and no
confirm, only when the plugin's `mmuhub_printer.relays` lists it; the line is the Rosetta Lua
plugin's `state_line` ported (its dryer rule left out), in the danger colour when STOP cannot
reach Rosetta, did not go out, a unit did not stop or the printer was held. It never pauses
the print itself: the printer plugin holds the printer when Rosetta does not answer.

## On the board: what to measure

### Scan-out at 25MHz

30MHz is Waveshare's pixel clock for this panel, and the lite board firmware brought the panel
up at it. The firmware runs it at **25MHz**: on the board it shows no flicker, and the same six
panel switches over the serial console (`tap`, 4s apart) measured full-screen renders of
217-594ms at 30MHz against 201-557ms at 25MHz (6% less in total), with the presenter's
`[present] late blit` at the bottom band falling from 2-3ms to under 1ms. Flash and PSRAM
share one bus, so scan-out's share of it slows every code fetch that misses the cache. The
render cost itself is CPU, not the bus: lower clocks buy little more. The check is the log over a
first session of about ten minutes: two minutes idle on the home screen, then every panel
opened once, a WiFi association (first boot) and a print file list with thumbnails. The
`[scanout] vsync=... underruns=N (+k/10s)` line prints only in a 10s window that saw new
underruns; idle must print none, and bursts no more often than the K-Touch's measured few per
boot (the bounce-buffer comment in `main/board_display.c`).

The knob is `BOARD_LCD_PCLK_HZ` in `boards/waveshare_7b.h`. 25000000 gives a 27.3Hz frame,
scan-out at about 37MB/s instead of 44, and an 831us refill window instead of 693. Only `main/` rebuilds;
the presenter's beam model (`firmware/helixscreen-esp32/main/lvgl_glue.c#LINE_US_X100`) follows the clock, and the board
test's 25-60Hz frame check still holds. Below 25MHz the frame drops under 25Hz and the panel
may flicker; that, more bounce lines (internal SRAM the boot gates need) or 120MHz PSRAM
(Waveshare's factory firmware runs it; this IDF build does not) are each a decision of their
own, not a fallback.

### Backlight dimming through the expander's PWM

The backlight switches on the expander's DISP line (EXIO2). The expander also has a PWM output
(register 0x05, duty 0-255), which Waveshare's demos call the backlight's dimming and cap at
97 percent "to prevent the screen from completely turning off". That cap suggests a high duty
is dark, but nothing here shows it, so `board_display_backlight()` switches only, and the
driver's `ch32v003_set_pwm()` is reached only from the serial console, to measure it.

The measurement:

1. **What the board needs:** this firmware, whose serial console takes `pwm <0-100>` (the
   expander's PWM duty in percent, through `board_display_backlight_pwm()`; it logs `expander PWM
   N% (duty D of 255)`) and `disp <0|1>` (the DISP line, `board_display_backlight_enable()`; it
   logs `backlight enable line high|low`). The console task only records each request; the UI
   thread writes it, with the panel's other I2C traffic. On a board without them both log
   `ESP_ERR_NOT_SUPPORTED`.
2. **On the board, about ten minutes:** the console open once; with HelixScreen on its home
   screen, `pwm 0`, then up in steps of 10 to `pwm 100` (the driver caps it at 97), about five
   seconds each, then back down; then `disp 0` and `disp 1` at a mid duty. For each step: the
   brightness by eye (or a phone light meter held at one spot), any flicker or hum, and the duty
   where the picture is gone. The owner sees the home screen step brighter and darker, and dark
   at one end of the range; nothing else on the board changes.
3. **What it decides:** the direction of the duty, the lowest duty that still shows a picture,
   and whether DISP must stay high while dimming. `board_display_backlight()` then maps the 0-100
   brightness setting onto that range, and the 7B gets the brightness slider and screen dimming
   the K-Touch has.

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

**First boot, with a bench configuration.** For a board that is flashed again and again,
`firmware/helixscreen-esp32/sdkconfig.local.example` is the template for `sdkconfig.local`
(git-ignored): the network name, its password and the printer's Moonraker URL. Each seeds the
board once, on its first boot, so the board joins the network and connects without the portal;
a later `write-flash @flash_args` keeps what it stored, and an `erase-flash` makes it seed again.
The values are compiled into the image, so the filled file, the build directory's `sdkconfig`
and the image all carry the password: none of them is committed, copied into a bundle or
shared, and a report names the image by its hash only. `sdkconfig.local` applies to every
board built in that directory, and only to a build directory whose `sdkconfig` is created after
it: delete `build-<board>/sdkconfig` after editing it.

**First boot, without one.** With no network stored, the panel opens its own hotspot,
`HelixScreen-XXXX` (no password), and shows its name and a web address. Join it from a phone or
computer, open the address (normally `http://192.168.4.1`), and fill in the network, its
password, the Moonraker host and port 7125: the password is typed on the owner's own device and
goes to the panel's flash, nowhere else. Or tap **Use Settings Instead** and enter both on the
panel.

For Rosetta Hub's tests the 7B is the printer's only screen: it talks to the printer's own
Moonraker, as the Pi's HelixScreen did, and has no connection to the Pi.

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

## An extra component: the Rosetta edge

The image can carry a component from outside this tree, with a console and a thread of its own.
Rosetta Hub's lane manager (its "edge", in the Rosetta Hub repository under `edge/esp32/idf`) is
the one built this way, for the 7B: the lane hardware's driver beside the screen, on one board.

**The hook.** `HELIX_EXTRA_COMPONENT_DIRS` is a cache variable of the top `CMakeLists.txt`, empty
by default; each folder it names is a component, or a folder of components, added to the build:

```bash
idf.py -B build-waveshare_7b -DSDKCONFIG=build-waveshare_7b/sdkconfig -DHELIX_BOARD=waveshare_7b \
       -DHELIX_EXTRA_COMPONENT_DIRS=/path/to/components build
```

With it, `main` links each such component and `main` and `helixapp` compile with
`HELIX_EXTRA_COMPONENT=1`, which switches on three calls (`main/extra_component.h`); the
component defines them:

| Function | Called from | For |
|------|------|------|
| `helix_extra_start()` | `app_main`, right after the UI thread is created | its own thread (a PSRAM stack, `PsramThreadStackScope`); the boot's internal-DRAM gates are claimed first |
| `helix_extra_ui_tick()` | the UI thread, each render-loop pass after `app_boot_tick()` | flash (NVS) and the app's settings: a thread with a PSRAM stack must not run while a flash operation has the cache off; `app_boot_moonraker_address()` gives the printer the screen is set to |
| `helix_extra_console_line(line)` | the console reader task | a typed line this console's grammar does not know, and `help` |

Without the variable nothing of it is compiled: the K-Touch image built after the hook has a
stripped ELF byte-identical to the one built before it.

**The console.** `console_route_line()` (`main/console_command.h`) keeps this console's words
(`snap`, `snapline`, `notes`, `stack`, `tap`, `drag`, `pwm`, `disp`, a malformed one too) here,
sends every other line to the extra handler, and sends `help` to both; this console answers it
with one `screen console:` line from the UI thread. With an extra component `main` builds with
`CONSOLE_LINE_MAX=200` (`main/CMakeLists.txt`; 64 without), so the reader's collector
(`console_line_feed`) holds a line of up to 199 characters and drops a longer one whole, as it
does every line, and its task gets 256 bytes more stack. The handler runs on the reader's small stack:
it copies the line and returns, and the component answers from its own thread on the same console.

**The Rosetta edge's own side** (its priority above the UI and touch tasks, its settings in NVS
through the UI thread, its memory in PSRAM, its log lines) is described in Rosetta Hub's
`<rosetta-hub>/docs/dev/lite-screen-image.md`. Its statics go to PSRAM through ESP-IDF's `extram_bss` scheme, so
the image's `.dram0.bss` and `.dram0.data` stay under `size_budget.json`'s ceilings.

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
| `test_esp32_console_command.cpp` (`[console]`) | The console's grammar, and `console_route_line()`: own words stay, the rest and `help` go to an extra component |
