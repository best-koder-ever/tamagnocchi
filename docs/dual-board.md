# Two boards: Pico brain, S3 radio

> **This design was dropped.** It is kept because the reasoning about links,
> audio summing and power is still worth reading, and because
> `architecture.md` quotes parts of it. The build is a single Pico. Anything
> below that reads as instructions describes work that was not done and is not
> planned.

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
| GP0 (pin 1), TX | GPIO12 (RX) | Pico `Serial1` TX |
| GP1 (pin 2), RX | GPIO11 (TX) | S3 UART TX, any pin via the GPIO matrix |
| GND (pin 3) | GND | common ground is mandatory |
| - | - | power stays separate until the LiPo rail exists |

**The S3 pins changed: 17/18 are not broken out on a SuperMini.** Only GPIO 1-13
reach the edge, so the link has to live there. 11 and 12 are the two that are
free once the buttons (1-3), the mic (4), the OLED (5-6), the piezo (7) and the
I2S pins (8-10) have taken theirs. 13 stays spare.

GP0/GP1 are UART0 on the Pico and both are free; the OLED is on the S3, so
nothing on the Pico competes for them.

**Never join the two 5 V pins while both are on USB.** Two supplies back-feeding
each other through a jumper is how one of them dies. Power comes from one rail
only, and only once the boost converter exists (see
[architecture.md](architecture.md) section 12).

## Protocol

Binary, framed and CRC-checked, implemented in `include/protocol.h`:

```
A5 5A | ver:4 type:4 | seq | len | payload[len] | crc8
```

- `crc8` is CCITT (poly 0x07, init 0x00) over the three header bytes and the
  payload, so a corrupted frame is dropped instead of being acted on.
- The receiver is a byte-at-a-time state machine: it resynchronises on the next
  `A5 5A` and cannot be wedged by garbage or a truncated frame.

| Type | Message | Direction | Rate | Payload |
| --- | --- | --- | --- | --- |
| 1 | `HELLO` | both | boot | version, capabilities |
| 2 | `PET_STATE` | Pico → S3 | 30 Hz | mood, hunger, joy, power, hp, flags, age (10 B) |
| 3 | `IMU` | Pico → S3 | 100 Hz | 6 × int16 (12 B) |
| 4 | `ENV` | S3 → Pico | 1 Hz | temp, humidity, pressure, lux (10 B) |
| 5 | `TIME` | S3 → Pico | 60 s | unix seconds (4 B) |
| 6 | `EVENT` | both | as needed | id + int16 |
| 7 | `CMD` | S3 → Pico | as needed | id + int16, acknowledged |
| 8 | `ACK` | both | per command | acked type + seq |

All multi-byte fields are little-endian. Bandwidth at the planned rates:
PET_STATE 480 B/s + IMU 1.8 KB/s ≈ **2.3 KB/s**, about 2.5 % of a 921600 baud
link, leaving room for bursts.

Example PET_STATE frame (16 bytes total):

```
A5 5A 12 09 0A | 00 2A 58 47 63 00 | 78 56 34 12 | CRC
   sync  ver1/PetState  seq  len   mood .. flags   age LE
```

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
