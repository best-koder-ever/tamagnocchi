# Two boards: Pico brain, S3 radio

Both boards you own, each doing the job it is uniquely good at.

## Who does what

| Job | Pico (RP2040) | ESP32-S3 SuperMini |
| --- | --- | --- |
| Pet simulation, mini-games | ✅ | |
| OLED + 1.8" TFT rendering | ✅ 2 SPI buses, 26 pins | only ~12 pins |
| Joystick + buttons + buzzer | ✅ 3 ADC, plenty of GPIO | too few pins |
| Real time (NTP), so age survives power cycles | ❌ no Wi-Fi | ✅ |
| Serial logging / dashboard / OTA | ❌ | ✅ |
| USB or BLE gamepad host | ⚠️ needs Pico-PIO-USB | ✅ native USB host |

The S3 is **not** a second brain — it is the radio, clock and optional input
source. All real-time behaviour stays on the Pico so the toy still works with
the S3 unplugged.

## Wiring

Three wires plus a shared ground. Both boards are 3.3 V, so there is **no
level shifting**.

| Pico | ESP32-S3 | Note |
| --- | --- | --- |
| GP0 (TX) | GPIO18 (RX) | Pico `Serial1` TX |
| GP1 (RX) | GPIO17 (TX) | S3 `Serial1` TX |
| GND | GND | common ground is mandatory |
| VSYS (5 V) / micro-USB | 5 V / USB-C | power either way, share GND |

GP4/GP5 stay free for the OLED I²C; GP0/GP1 are `Serial1` (UART0) on the Pico.

## Protocol

Line oriented, ASCII, checksummed so a noisy wire cannot feed garbage into the
parser:

```
<payload>*HH\n
```

- `HH` — two hex digits, 8-bit sum of the payload bytes.
- Example: `PING*2E` (`'P'`+`'I'`+`'N'`+`'G'` = 302 = 0x2E).

| Direction | Payload | Meaning |
| --- | --- | --- |
| Pico → S3 | `PET;<mood>;<hunger>;<joy>;<pwr>;<hp>;<ageSec>` | every 5 s |
| S3 → Pico | `TIME;<unixSeconds>` | every 60 s once NTP is set |
| S3 → Pico | `PAD;<x>;<y>;<buttons>` | gamepad, −100..100, bitmask |
| Either | `PING` / `PONG` | link check |

`PET;0;42;88;71;100;1234` means: happy, hunger 42, joy 88, power 71, HP 100,
age 1234 s.

The parser (`tama::link`) enforces a 96-byte line limit and drops an oversized
line at its newline, so a garbled burst cannot wedge the receiver.

## Behaviour when one board is missing

| Setup | Result |
| --- | --- |
| Pico only | Fully playable; telemetry is written to a UART nobody reads |
| S3 only | Syncs time, logs its own state, notices nothing arriving |
| Both | Time sync + pet telemetry on the S3 console |

That is deliberate: the link is an **enhancement**, never a dependency.

## Firmware

```bash
# Pico: the toy itself
pio run -e pico
# copy .pio/build/pico/firmware.uf2 to the RPI-RP2 drive

# S3: the bridge
cp src/bridge/secrets.example.h src/bridge/secrets.h   # fill in Wi-Fi
pio run -e s3_bridge -t upload
pio device monitor -e s3_bridge
```

`secrets.h` is git-ignored. Without it the bridge runs in offline mode and
still forwards whatever the Pico sends.

## Next steps this unlocks

1. **Persistent age** — the bridge sends `TIME`; the Pico stores a boot epoch
   so the pet keeps ageing while powered off, instead of resetting to zero.
2. **Gamepad** — a USB pad on the S3 (needs an OTG adapter/hub on the
   SuperMini) or a BLE pad, forwarded as `PAD` frames. No GPIO on the Pico.
3. **Dashboard** — publish `PET` frames to MQTT/HTTP so you can check on the
   pet from your phone.

## Guardrails

- Keep drawing and the game loop on the Pico; the S3 only adds network and
  time. Moving logic to the S3 makes the toy dependent on a second board.
- 460800 baud is deliberate: plenty of headroom for telemetry, still reliable
  over 10–20 cm of jumper wire. Drop to 115200 if you see checksum errors.
