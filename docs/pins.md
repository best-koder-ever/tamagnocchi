# Pin map — read this before assigning a pin

Single source of truth for what is already used, on both boards. **Update this
file in the same commit as any wiring change.** If a pin is not listed here it
is free.

## Pico (RP2040) — the screen, input and sound board

| GPIO | Physical pin | Used by | Notes |
| --- | --- | --- | --- |
| GP6 | 9 | speaker + / PAM `LIN` | PWM slice 3 channel A. Bare speaker: pair with GP7. Through the PAM: this pin only, GP7 free |
| GP7 | 10 | buzzer / piezo (same audio as the speaker) | PWM slice 3 channel B, driven in phase with GP6's samples: a passive piezo wired pin 10 -> GND plays exactly what the amplifier plays, no extra timer. Free if no buzzer - see hardware.md |
| GP8 | 11 | TFT A backlight PWM | **only live after the module's `LED` pad moves off 3V3** - see hardware.md. 20 kHz, so a dimmed LED does not buzz |
| GP9 | 12 | TFT B backlight PWM | same; the two are always set together |
| GP12 | 16 | SD `MISO` | **SPI1** RX - the card's own bus, never shared with the TFTs |
| GP13 | 17 | SD `CS` | any GPIO; chip select |
| GP14 | 19 | SD `SCK` | SPI1 clock |
| GP15 | 20 | SD `MOSI` | SPI1 TX. Was the `pico_screen` bench supply |
| GP16 | 21 | TFT A+B `A0`/DC | shared by both panels |
| GP17 | 22 | TFT A `CS` | |
| GP18 | 24 | TFT A+B `SCK` | SPI0 clock, shared by both panels. **Not the SD** - the card is on SPI1 (GP12-GP15) precisely so a card read cannot stall a panel |
| GP19 | 25 | TFT A+B `SDA`/MOSI | SPI0 TX, shared by both panels |
| GP20 | 26 | TFT A `RESET` | |
| GP21 | 27 | TFT B `CS` | |
| GP22 | 29 | joystick `SW` + arcade button (parallel) | `INPUT_PULLUP`, LOW when pressed. Both switches are the same input - wired to the same pin, no code change; see hardware.md |
| GP25 | — | onboard LED | heartbeat; on the module, not on the header |
| GP26 | 31 | joystick `VRx` | ADC0 |
| GP27 | 32 | joystick `VRy` | ADC1 |
| GP28 | 34 | TFT B `RESET` | |
| 3V3 | 36 | both TFTs `VCC`, both TFT `LED`/`BLK` pads, stick `+5V`, SD `VCC` | never 5 V. The `LED` wire is the one that may move to GP8/GP9 |
| GND | 38 | all grounds | |

Free on the Pico: GP0–GP5, GP10, GP11 (pins 1, 2, 4-7, 14, 15).

(GP23 and GP24 are **not** brought out to the 40-pin header, and GP25 is the
onboard LED only: those three numbers are not wiring options, however tempting
they look. The line above is the whole free list.)

The card lives on **SPI1** (GP12-GP15) so a card read can never stall a
pixel. If a module ever turns out to wire its socket to the display
internally, the fallback is `MISO` on GP0 (SPI0's read pin) with `CS` on
GP13 - and GP0/GP1 are only taken if the S3 link comes back.

## ESP32-S3 SuperMini — the network and time board

**Not in this build.** `architecture.md` opens with "The ESP32-S3 is not part of
this build ... the S3 half never will" exist. The table is kept so that the pins
are on record if the board ever comes back, and so nothing on the Pico side
quietly assumes they are free. Do not wire to this board today.

| GPIO | Pad label | Used by | Notes |
| --- | --- | --- | --- |
| 1, 2, 3 | 1, 2, 3 | buttons A/B/C | `INPUT_PULLUP`, to GND |
| 4 | 4 | sound sensor | reserved, ADC1_CH3 |
| 5, 6 | 4, 5 | OLED `SDA`/`SCL` | pad numbers run one lower than GPIO |
| 7 | 6 | S3 audio out to the amp | PDM 1-3 MHz, summed into `L` through its own 4k7 + 1 uF. Was the passive piezo |
| 8, 9, 10 | 7, 8, 9 | I2S `DIN`, `BCLK`, `LRC` | MAX98357A |

ADC1 is GPIO1–10 only, and ADC2 cannot be used while Wi-Fi is on, which is why
the joystick lives on the Pico.

## Planned, not wired yet

Reserved so nothing above gets taken by accident. Add a line here when you buy a
part, move it into the table above when it is soldered.

| Pico | Used by | Note |
| --- | --- | --- |
| GP0 / GP1 | S3 link TX / RX | UART0, 3 wires with GND |
| GP2 | vibration motor | PWM for intensity, through one transistor |
| GP3 | shake / tilt switch | `INPUT_PULLUP`, wired to GND |
| GP4 / GP5 | sensor I2C | IMU, light sensor, barometer share it |
| GP10 | NeoPixel data | PIO driven - was GP8 before the backlight claimed it |
| GP11 | IR LED | later, two pets meeting. Its receiver has no header pin yet: GP23 is not on the header |
| — | spare | GP24 is not on the 40-pin header either. Every header pin that is not in the table above is spoken for in these rows. **GP14 is not free** - it is the card's `SCK` |

| S3 | Used by | Note |
| --- | --- | --- |
| 11 / 12 | link TX / RX | to Pico GP1 and GP0 |
| 8 / 9 / 10 | I2S microphone | **shared**: INMP441 `SCK`/`WS` ride the MAX98357A's `BCLK`/`LRC` above, which is what an I2S bus is for. Its `SD` is a second data wire and has **no pin** - see below |
| 13 | spare | status LED, or a wake button - **not** audio: it is next to the link on 12 |

### The microphone has nowhere to put its data line

An I2S bus shares the clock and the word select and gives each device its own
data wire, so the INMP441 above needs exactly one GPIO the speaker amp does not
have. There is none in that table: everything is claimed.

Two things are in the way of finding one, and neither is this file's to decide:

- GPIO7 is still listed as "S3 audio out to the amp" with PDM on it, while
  GPIO 8-10 are also listed as the amp's I2S feed. The same amplifier cannot be
  fed both ways, so one of those two rows is history. Whichever it is, it frees
  a pin.
- GPIO13 is the only spare, and it is next to the link on 12, which the note
  says is why it is not audio.

Until that is settled, adding the microphone means displacing something. This is
the kind of row that used to read "8 / 9 / 10 - I2S microphone" as though those
pins were free.

## Conventions

- **GPIO number ≠ physical pin number.** GP26 is pin 31; pin 26 is GP20.
- `3V3` is pin 36 (5th from the USB end of the right row). Pin 37 is `3V3_EN`,
  an input that powers nothing.
- `VBUS` is pin 40: the 5 V that the USB cable supplies. It powers the PAM8403
  amplifier and is only live while the Pico is plugged in. A music on/off switch
  goes in the branch from pin 40 to the amp's `VCC` - never in the USB feed
  itself: [hardware.md](hardware.md#switching-the-music-off-a-mechanical-onoff-for-the-amp).
- Two modules may share a pad (the TFTs share `SCK`, `SDA` and `A0`), but check
  the current budget before stacking a third.

## Per-panel rotation and offset

The two modules are not guaranteed to be the same part, and one may be mounted
the other way up. Rather than hard-coding an assumption, each panel carries its
own rotation (1 or 3, both portrait) and a pixel offset applied after the
library computes from its tab type. Adjust it live from the serial port (`A`/`B`
to choose a panel, `t` to flip, `[` `]` `{` `}` to nudge, `p` to print); the
values are stored in `/tama/display.txt` and reloaded at boot.
