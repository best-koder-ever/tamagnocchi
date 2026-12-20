#!/usr/bin/env bash
# Prepare the microSD card: wipe, one FAT32 partition, and the content tree.
#
# DESTRUCTIVE. This erases the whole device you point it at. It refuses to run
# without an explicit device node and a typed confirmation, and it refuses any
# device that looks like a system disk.
#
#   tools/prepare-sd.sh /dev/sdX            # dry run: show the plan
#   tools/prepare-sd.sh /dev/sdX --commit   # actually do it
#
# NOTE: this needs a card reader. The product's card sits on the Pico's SPI1 and
# never appears as a host block device, so on the real hardware use
# `pio run -e sdprep -t upload` instead - it formats and builds the same tree
# from the board, which also proves the wiring.
set -euo pipefail

DEV=${1:-}
COMMIT=${2:-}

if [[ -z "$DEV" ]]; then
  echo "usage: $0 <device> [--commit]"
  echo
  echo "Removable candidates:"
  lsblk -dno NAME,SIZE,TRAN,MODEL | awk '$3=="usb"'
  exit 1
fi
[[ -b "$DEV" ]] || { echo "not a block device: $DEV"; exit 1; }

# --- refusals ---------------------------------------------------------------
ROOT_SRC=$(findmnt -no SOURCE /)
if [[ "$ROOT_SRC" == "$DEV"* ]]; then
  echo "REFUSING: $DEV holds the root filesystem"; exit 1
fi
if grep -q "^$DEV" /proc/mounts; then
  echo "REFUSING: $DEV has something mounted on it"; exit 1
fi
TRAN=$(lsblk -dno TRAN "$DEV" || true)
SIZE=$(lsblk -dno SIZE "$DEV" || true)
echo "Target : $DEV  ($SIZE, transport=${TRAN:-unknown})"
lsblk -o NAME,SIZE,FSTYPE,LABEL "$DEV" || true
echo

if [[ "$COMMIT" != "--commit" ]]; then
  echo "DRY RUN. Nothing changed. Re-run with --commit to proceed."
  echo "Before that: copy anything you want off the card, and check the node is right."
  exit 0
fi

echo "This ERASES $DEV completely and irreversibly."
read -r -p "Type ERASE to continue: " reply
[[ "$reply" == "ERASE" ]] || { echo "aborted"; exit 1; }
[[ -n "${SUDO_ASKPASS:-}" ]] || echo "(sudo will ask for your password)"

# --- wipe, partition, format ------------------------------------------------
sudo -v
sudo wipefs -a "$DEV"
sudo parted -s "$DEV" mklabel msdos mkpart primary fat32 1MiB 100%
PART="${DEV}1"
# The kernel needs a moment to publish the new partition node.
for _ in $(seq 1 20); do [[ -b "$PART" ]] && break; sleep 0.25; done
sudo mkfs.vfat -F 32 -n TAMA "$PART"
sudo fsck.vfat -n "$PART"

# --- content tree -----------------------------------------------------------
MNT=$(mktemp -d)
sudo mount -o uid="$(id -u)",gid="$(id -g)" "$PART" "$MNT"
for d in slot0 slot1 slot2 backup sprites levels music comics stories svg themes; do
  mkdir -p "$MNT/tama/$d"
done
cat > "$MNT/tama/README.txt" <<'TXT'
tamagnocchi content card

slot0..slot2   three independent pets (save.a / save.b in each)
backup/        timestamped save copies you can restore
sprites/       *.spr   compiled sprites  (svgc)
levels/        *.lvl   minigame levels
music/         *.tam   chiptune tracks
comics/        *.cmx   comic pages
stories/       *.story Little Book stories (docs/stories.md)
svg/           *.svg   SVG-Tiny, hot-loaded
themes/        *.pal   palettes

Do not rename the folders. Files are validated on scan; broken ones show up
in the diagnostics screen rather than being silently ignored.
TXT
sync

# --- verify: write, unmount, remount, read back -----------------------------
MARK="tamagnocchi-$(date +%s)-$RANDOM"
printf '%s\n' "$MARK" > "$MNT/tama/.selftest"
sync
umount "$MNT"

sudo mount -o uid="$(id -u)",gid="$(id -g)" "$PART" "$MNT"
BACK=$(cat "$MNT/tama/.selftest")
rm -f "$MNT/tama/.selftest"
sync
umount "$MNT"
rmdir "$MNT"

if [[ "$BACK" == "$MARK" ]]; then
  echo "verify: PASS (write-unmount-remount-read round-tripped)"
else
  echo "verify: FAIL (read back '$BACK', expected '$MARK')"
  exit 1
fi

echo
echo "done. $PART is FAT32, labelled TAMA, with the content tree in place."
sudo blkid "$PART"
