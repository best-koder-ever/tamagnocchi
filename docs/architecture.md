# Architecture: both boards, all the time

> **Status: proposed.** No firmware has been written against this plan yet.

The goal is not "one brain plus a helper". Both processors must be doing useful
work every frame, and each must own the things it is measurably better at.

## 1. Design principles

1. **Latency on the Pico, throughput on the S3.**
   - Pico: deterministic 133 MHz M0+, no OS jitter, no radio → input scan,
     fixed-step simulation, sprite rendering, motion sensing.
   - S3: 240 MHz dual core, 2 MB PSRAM, Wi-Fi → large-area rendering,
     sensor fusion, history, network, storage.
2. **Every screen has an owner.** No screen is slaved to the other board
   through the link, except the link carrying *state*, never pixels.
3. **Two cores per chip, split by job.** Rendering on core 1, I/O and logic on
   core 0, so a slow frame never stalls input.
4. **Graceful degradation.** Unplug either board and the other keeps working
   with reduced features. The link is never a dependency for the toy loop.

## 2. Workload split

| Work | Runs on | Rate | Why that chip |
| --- | --- | --- | --- |
| Pet simulation (hunger/joy/power/HP) | Pico core 0 | 60 Hz fixed step | Deterministic timing; no radio interrupts |
| Input scan (buttons, stick, IMU) | Pico core 0 | 1 kHz | Sub-millisecond reaction, zero link latency |
| 1.8" TFT pet view + animation | Pico core 1 | 30–60 fps | 128×160×2 B = 41 KB/frame ≈ 5 ms at 62.5 MHz SPI |
| Buzzer patterns / audio cues | Pico core 1 | event | PWM timing must not jitter |
| Link encode/decode | both | 30–100 Hz | 32-byte frames, <1 % of link capacity |
| ILI9341 dashboard (charts, menus, history) | S3 core 1 | 10–20 fps | 240×320×2 B = 154 KB/frame; PSRAM framebuffer |
| 0.96" OLED HUD | S3 core 1 | 5–10 fps | I²C only 2 pins — the pin-starved chip's win |
| Environmental sensor fusion | S3 core 0 | 1 Hz | Slow data, cheap to process |
| Wi-Fi / NTP / web dashboard / history | S3 core 0 | continuous | Only the S3 has a radio |
| Storage (NVS/SD saves, logs) | S3 core 0 | on change | Flash + SD live here |

Rough CPU load after this split:

| | Pico | S3 |
| --- | --- | --- |
| Core 0 | input 1 kHz ≈ 2 %, sim 60 Hz ≈ 2 %, link ≈ 2 % | Wi-Fi ≈ 10 %, sensors ≈ 2 %, web ≈ 5 % |
| Core 1 | sprite render 60 fps ≈ 30–40 % | dashboard 15 fps ≈ 35–45 % |
| Headroom | > 50 % | > 40 % |

Both chips are genuinely loaded, and both keep headroom for games.

## 3. Screens and their roles

Default build (the two screens you have):

| Screen | Owner | Content | Rate |
| --- | --- | --- | --- |
| **1.8" ST7735 128×160** | Pico | the pet: animated sprite, hearts, bars, mini-games | 30–60 fps |
| **0.96" SSD1306 128×64** | S3 | always-on HUD: clock, link health, Wi-Fi, pet summary | 5–10 fps |

Optional additions, each fits its owner's spare pins:

| Screen | Owner | Content | Extra pins |
| --- | --- | --- | --- |
| ILI9341 240×320 + SD | S3 | dashboard: numbers, 60-min graphs, scores, menu | 5 (+1 SD) |
| Nokia 5110 84×48 | Pico | retro "stamp": mood icon + age, 1-bit charm | 2 (shares SPI) |

Nothing is mirrored: the HUD is summary, the TFT is character, the dashboard is
detail, the Nokia is flavour.

## 4. Pin maps

### Pico (RP2040, 26 GPIO exposed)

| Function | GPIO | Notes |
| --- | --- | --- |
| Link TX / RX | 0 / 1 | `Serial1` (UART0), 921600 |
| Buttons A–H | 2, 3, 6, 7, 8, 9, 10, 11 | 8 direct, scanned at 1 kHz |
| IMU I²C (SDA/SCL) | 4 / 5 | MPU-6050 class, 400 kHz |
| Joystick X / Y | 26 / 27 | ADC0 / ADC1 |
| Joystick button | 12 | `INPUT_PULLUP` |
| Buzzer | 13 | PWM |
| TFT SPI0 SCK / MOSI | 18 / 19 | hardware SPI + DMA |
| TFT CS / DC | 17 / 16 | RST tied to RUN |
| Nokia CE / DC | 20 / 21 | shares SCK/MOSI, RST tied to RUN |
| Free | 14, 15, 22, 28 | encoder, extra button, LED |

Used: 22 of 26. **No expander needed.**

### S3 SuperMini (~12 usable GPIO)

| Function | GPIO | Notes |
| --- | --- | --- |
| Link TX / RX | 17 / 18 | `Serial1` (UART1), 921600 |
| SPI SCK / MOSI / MISO | 12 / 11 / 13 | MISO only needed for SD |
| TFT CS / DC | 10 / 9 | RST tied to EN |
| SD_CS | 8 | optional |
| I²C SDA / SCL | 4 / 5 | OLED + all environmental sensors |
| Free | 1, 2, 3 | spare / status LED |

Used: 9–10 of ~12. Unavailable: 0/45/46 (strapping), 19/20 (USB), 26–37 (flash).

## 5. Wiring

```
        Pico                                  S3 SuperMini
   GP0 TX ─────────────────────────────────► GPIO18 RX
   GP1 RX ◄───────────────────────────────── GPIO17 TX
        GND ───────────────────────────────── GND
        VSYS ◄── 5 V rail ──────────────────► 5 V
```

- Both 3.3 V logic: **no level shifters**, no dividers.
- Common 5 V supply and **common ground**; 3.3 V buck ≥1 A feeds both.
- Backlight total ≈ 160 mA with all four screens — well inside a 1 A buck.

## 6. Input plan ("most buttons")

| Tier | Buttons | Path | Latency |
| --- | --- | --- | --- |
| Gameplay | 8 + stick + stick-click | Pico GPIO, 1 kHz scan | < 1 ms |
| Menus / extras | up to 16 more | PCF8574/MCP23017 on Pico I²C | < 2 ms |
| Wireless | any HID pad | S3 USB host or BLE → `CMD`/`EVENT` frames | 5–15 ms |

Rule: anything that affects a running game stays local to the Pico. Expanders
and gamepads are for menus and slow actions — never for jumps or shooting.

## 7. Sensor plan

| Sensor | Board | Rate | Game effect |
| --- | --- | --- | --- |
| IMU (accel/gyro) | Pico | 100 Hz | tilt to steer mini-games, shake to wake/annoy the pet |
| Temperature / humidity / pressure | S3 | 1 Hz | "too cold/hot" mood modifier, weather on the dashboard |
| Ambient light | S3 | 1 Hz | day/night cycle, screen brightness, sleep schedule |
| Wi-Fi (NTP + weather) | S3 | 60 s | real age across power cycles, outdoor conditions |

Motion is on the Pico because jitter matters; environment is on the S3 because
it is slow and pairs naturally with the dashboard.

## 8. Link v2 — binary, bidirectional

The v1 ASCII line protocol is fine for telemetry but wasteful for 100 Hz
motion and 60 Hz state. Replace it with:

```
A5 5A | ver:4 type:4 | seq:8 | len:8 | payload[len] | crc8
```

| Type | Name | Direction | Rate | Payload |
| --- | --- | --- | --- | --- |
| 1 | HELLO | both | on boot | protocol version, capabilities |
| 2 | PET_STATE | Pico → S3 | 30 Hz | mood, hunger, joy, power, hp, age, flags |
| 3 | IMU | Pico → S3 | 100 Hz | ax, ay, az, gx, gy, gz (int16) |
| 4 | ENV | S3 → Pico | 1 Hz | temp, humidity, pressure, lux |
| 5 | TIME | S3 → Pico | 60 s | unix seconds |
| 6 | EVENT | both | as needed | button/game/notification id |
| 7 | CMD | S3 → Pico | as needed | start game, set mode, reset |
| 8 | ACK | both | per command | type + seq |

Frame overhead 6 bytes; CRC-8 (poly 0x07). A receiver that sees a bad length or
CRC drops to the next `A5 5A` sync pair.

## 9. Timing and bandwidth budget

| Traffic | Bytes/s |
| --- | --- |
| PET_STATE 30 Hz × 32 B | 960 |
| IMU 100 Hz × 18 B | 1 800 |
| ENV 1 Hz × 20 B | 20 |
| TIME / events / acks | ~200 |
| **Total** | **≈ 3 KB/s** |

At 921600 baud (≈ 92 KB/s) that is **3 % utilisation** — 30× headroom, so
games can burst without ever competing for the wire.

Worst-case one-way latency: 32 B ≈ 0.35 ms transfer + <0.5 ms handling.

## 10. Firmware layout (to be written after sign-off)

```
include/          pet, input, snake, link (shared, host-tested)
src/              Pico firmware: real-time loop, TFT + Nokia renderers
src/dashboard/    S3 firmware: OLED HUD, Wi-Fi, sensors, storage
test/host/        unit tests for all shared logic
```

PlatformIO environments: `pico`, `s3_dashboard` (replacing `s3_bridge`).

## 11. Failure modes

| Failure | Behaviour |
| --- | --- |
| Link cable unplugged | Pico plays on; S3 shows `LINK LOST`, keeps clock/sensors |
| Link CRC storm | Both drop frames independently; no crash, no blocking |
| S3 Wi-Fi down | Time freezes at last value; everything else runs |
| Pico reset mid-game | S3 notices `seq` restart via HELLO, keeps history |
| S3 crash | Pico unaffected — it owns the toy loop |

## 12. Power

| Load | Current |
| --- | --- |
| Pico + IMU + buzzer | ≈ 40 mA |
| S3 + Wi-Fi peaks | ≈ 150 mA (burst) |
| 1.8" TFT backlight | ≈ 40 mA |
| OLED | ≈ 20 mA |
| ILI9341 (optional) | ≈ 80 mA |
| Nokia (optional) | ≈ 20 mA |
| **Total** | **≈ 350 mA peak** |

5 V input, 3.3 V buck ≥ 1 A, common ground. No power from one board's
regulator into the other.

## 13. Phases and acceptance criteria

| Phase | Work | Done when |
| --- | --- | --- |
| P0 | Link v2 + HELLO/PING, link health on OLED | 10 min at 921600, zero CRC errors, both boards log hello |
| P1 | Pico renders pet to the 1.8" TFT; S3 renders HUD from PET_STATE | 30 fps sustained, < 2 frames of lag, both cores < 50 % |
| P2 | S3 Wi-Fi: NTP age + web dashboard | phone shows live stats with < 1 s latency; age survives reboot |
| P3 | Sensors: IMU on Pico, environment on S3 | tilt steers a game; darkness puts the pet to sleep |
| P4 | Buttons: 8 direct + expander to 16 | every button reacts in < 5 ms |
| P5 | Mini-games on Pico, scores/history on S3 | Snake playable at 60 fps, high score persists |
| P6 | Optional ILI9341 dashboard + Nokia stamp | 10–20 fps dashboard, no frame drops in games |

## 14. Open decisions

1. **Screen assignment** — default is TFT on Pico, OLED on S3 (both are then
   continuously rendering). Swap only if you want the big dashboard on the S3
   from day one.
2. **Sensors you already own** — IMU? BME280/BH1750? If none, P3 needs a
   shopping list before it can be built.
3. **Button target** — 8 direct (fast, no parts) or 16 with an expander.
4. **Optional screens** — include the ILI9341 and Nokia now, or after P5.
