#!/usr/bin/env bash
# Flash a UF2 to a BOOTSEL'd Pico and then watch its serial output.
#
# The board has to be put into bootloader mode by hand: hold BOOTSEL and replug.
# A sketch that has hung cannot be reset from the host at all - see
# docs/hardware.md, "The Pico's USB dies with the main loop".
#
# Usage:
#   tools/flash-and-watch.sh [env]        # env defaults to sd_test
#
# It waits for the RPI-RP2 drive, copies the firmware, then opens the serial
# port, raises DTR, sends a newline (the sd_test build waits for a keypress so
# that USB is proven alive before it touches the card) and prints everything.
set -euo pipefail

ENV="${1:-sd_test}"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
UF2="$ROOT/.pio/build/$ENV/firmware.uf2"
BOOT_DIR="${BOOT_DIR:-/media/$USER/RPI-RP2}"
WAIT_SECS="${WAIT_SECS:-300}"

[[ -f "$UF2" ]] || { echo "no $UF2 - build it first: pio run -e $ENV" >&2; exit 1; }

if [[ ! -d "$BOOT_DIR" ]]; then
  echo "Waiting up to ${WAIT_SECS}s for $BOOT_DIR"
  echo "  -> hold BOOTSEL, plug the Pico in, then release it"
  for ((i = 0; i < WAIT_SECS; i++)); do
    [[ -d "$BOOT_DIR" ]] && break
    sleep 1
  done
fi

if [[ ! -d "$BOOT_DIR" ]]; then
  echo "Timed out - the bootloader drive never appeared." >&2
  echo "Check the cable is a data cable, then try BOOTSEL + replug again." >&2
  exit 1
fi

echo "Copying $(basename "$UF2") ($(stat -c%s "$UF2") bytes) to $BOOT_DIR"
cp "$UF2" "$BOOT_DIR/"
sync
echo "Flashed. The board reboots on its own in a second or two."

# Wait for the application to re-enumerate, then read it.
PORT=""
for ((i = 0; i < 40; i++)); do
  for p in /dev/ttyACM*; do
    [[ -e "$p" ]] && PORT="$p" && break
  done
  [[ -n "$PORT" ]] && break
  sleep 0.5
done

if [[ -z "$PORT" ]]; then
  echo "The board did not come back as a serial port." >&2
  exit 1
fi

echo "Watching $PORT - Ctrl-C to stop"
exec python3 -u - "$PORT" <<'PY'
import fcntl, os, select, struct, sys, termios

port = sys.argv[1]
fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
a = termios.tcgetattr(fd)
a[0] = 0                                    # no iflag
a[1] = 0                                    # no oflag: send raw bytes
a[2] = termios.CLOCAL | termios.CREAD | termios.CS8
a[3] = 0
a[4] = a[5] = termios.B115200
a[6][termios.VMIN] = 0
a[6][termios.VTIME] = 0
termios.tcsetattr(fd, termios.TCSANOW, a)
fcntl.ioctl(fd, 0x5416, struct.pack("I", 0x002 | 0x004))   # TIOCMBIS: DTR | RTS

os.write(fd, b"\r")   # release the keypress gate in the sd_test build

while True:
    r, _, _ = select.select([fd], [], [], 1.0)
    if not r:
        continue
    try:
        data = os.read(fd, 65536)
    except BlockingIOError:
        continue
    if not data:
        print("\n[host] board went away - replug it if that was not expected")
        break
    sys.stdout.write(data.decode("utf-8", "replace"))
    sys.stdout.flush()
PY
