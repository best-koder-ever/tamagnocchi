# Pin map — read this before assigning a pin

Single source of truth for what is already used, on both boards. **Update this
file in the same commit as any wiring change.** If a pin is not listed here it
is free.

## Pico (RP2040) — the screen, input and sound board

| GPIO | Physical pin | Used by | Notes |
| --- | --- | --- | --- |
| GP6 | 9 | speaker + / PAM `LIN` | PWM slice 3 channel A. Bare speaker: pair with GP7. Through the PAM: this pin only, GP7 free |
| GP7 | 10 | speaker - | PWM slice 3 channel B, inverted: no DC across the coil. Unused once an amplifier is in place |
| GP12 | 16 | SD `MISO` | planned, shares the TFT SPI bus |
| GP13 | 17 | SD `CS` | planned |
| GP15 | 20 | test source | `pico_screen` drives it 3.3 V as a bench supply |
| GP16 | 21 | TFT A+B `A0`/DC | shared by both panels |
| GP17 | 22 | TFT A `CS` | |
| GP18 | 24 | TFT A+B `SCK` | SPI0 clock, shared by both panels and the SD |
| GP19 | 25 | TFT A+B `SDA`/MOSI | SPI0 TX, shared |
| GP20 | 26 | TFT A `RESET` | |
| GP21 | 27 | TFT B `CS` | |
| GP22 | 29 | joystick `SW` | `INPUT_PULLUP`, LOW when pressed |
| GP25 | 37 | onboard LED | heartbeat |
| GP26 | 31 | joystick `VRx` | ADC0 |
| GP27 | 32 | joystick `VRy` | ADC1 |
| GP28 | 34 | TFT B `RESET` | |
| 3V3 | 36 | both TFTs `VCC`/`LED+`, stick `+5V`, SD `VCC` | never 5 V |
| GND | 38 | all grounds | |

Free on the Pico: GP0–GP5, GP8–GP11, GP14, GP23, GP24.

## ESP32-S3 SuperMini — the network and time board

| GPIO | Pad label | Used by | Notes |
| --- | --- | --- | --- |
| 1, 2, 3 | 1, 2, 3 | buttons A/B/C | `INPUT_PULLUP`, to GND |
| 4 | 4 | sound sensor | reserved, ADC1_CH3 |
| 5, 6 | 4, 5 | OLED `SDA`/`SCL` | pad numbers run one lower than GPIO |
| 7 | 6 | passive piezo | |
| 8, 9, 10 | 7, 8, 9 | I2S `DIN`, `BCLK`, `LRC` | MAX98357A |

ADC1 is GPIO1–10 only, and ADC2 cannot be used while Wi-Fi is on, which is why
the joystick lives on the Pico.

## Conventions

- **GPIO number ≠ physical pin number.** GP26 is pin 31; pin 26 is GP20.
- `3V3` is pin 36 (5th from the USB end of the right row). Pin 37 is `3V3_EN`,
  an input that powers nothing.
- `VBUS` is pin 40: the 5 V that the USB cable supplies. It powers the PAM8403
  amplifier and is only live while the Pico is plugged in.
- Two modules may share a pad (the TFTs share `SCK`, `SDA` and `A0`), but check
  the current budget before stacking a third.
