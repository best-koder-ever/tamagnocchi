# Copilot instructions — tamagnocchi

**Read `AGENTS.md` at the repo root first.** It contains hardware facts and
failure modes that were verified on the real boards; ignoring them leads to
regressions we have already fixed once.

## Hard rules (verified on hardware, 2026-12-02)

- **ESP32-S3 SuperMini** (QFN56 rev v0.2, 4 MB XMC flash, 2 MB PSRAM):
  - must build with `board_build.flash_mode = dio` and `f_flash = 80000000L`
    (QIO causes `IllegalInstruction` at boot),
  - must define `-DARDUINO_USB_CDC_ON_BOOT=1` or `Serial` goes to UART0 and
    the USB port stays silent,
  - must use `board_upload.flash_size = 4MB` + `board_build.partitions = default.csv`,
  - exposes roughly GPIO 1–13; I²C is **5/6 (verified)**, buttons 1/2/3, buzzer 7,
  - has **no USB auto-reset**: after upload, press RESET; the port may become
    `ttyACM1`; in download mode use
    `esptool --before no-reset --after watchdog-reset flash-id`.

- **RP2040 Pico** must use the Philhower core
  (`platform = https://github.com/maxgerhardt/platform-raspberrypi.git`,
  `board_build.core = earlephilhower`); the official platform only ships Mbed
  and fails on `Arduino.h`. Use `Wire.setSDA()/setSCL()`, not `begin(sda, scl)`.

- **Never toggle DTR/RTS when reading serial** — it puts the S3 into download
  mode. Never hardcode `/dev/ttyACM0`; glob `/dev/ttyACM*`.

- **Power**: micro-Lipo is charger-only; the green 0.8–20 V 3 A board is a
  *buck* and cannot boost 3.7 V→5 V; a Schottky is required before the S3 `5V`
  pin; KY-023 joystick runs at **3V3**, not 5 V.

## Multi-firmware repo

`src/` contains three entry points. Every env needs `build_src_filter`
(`+<*> -<bridge/> -<selftest/>` for the toy, `+<bridge/> +<protocol.cpp>` for
the bridge, `+<selftest/>` for bring-up) or the link fails on duplicate
`setup()`/`loop()`.

## Verification bar

Do not claim success from a successful compile or a successful flash alone.
Run `pio run` (6 envs), the three host suites, and for hardware work capture
real serial output and quote it.
