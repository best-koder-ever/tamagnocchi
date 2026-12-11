#!/usr/bin/env python3
"""Turn images into a .tbc comic for the tamagnocchi panels.

    tools/make_comic.py --demo data/comics/first-day.tbc
    tools/make_comic.py --images mypages/ --out data/comics/my-comic.tbc
    tools/make_comic.py --emit-c data/comics/first-day.tbc include/app/builtin_comic.h

A page is 128x160 RGB565, run-length encoded, because the card reads at about
1 MB/s and a raw page is 40 960 bytes. Comic art is flat colour and big shapes,
so the runs are long: the four-page sample comes out around 3 KB in total.

Only use images you own or that are licensed for it. The sample comic is drawn
here, by this file, so it belongs to nobody else.
"""

import argparse
import os
import struct
import sys

PANEL_W, PANEL_H = 128, 160
PIXELS = PANEL_W * PANEL_H
MAGIC = b"TBC1"
MAX_PAGES = 64


def rgb565(r, g, b):
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)


def encode_page(pixels):
    """Runs of (colour, count), little-endian, exactly as src/core/comic.cpp reads."""
    out = bytearray()
    i = 0
    while i < len(pixels):
        colour = pixels[i]
        run = 1
        while i + run < len(pixels) and pixels[i + run] == colour and run < 0xFFFF:
            run += 1
        out += struct.pack("<HH", colour, run)
        i += run
    return bytes(out)


def write_comic(path, pages):
    if not pages:
        raise SystemExit("no pages")
    if len(pages) > MAX_PAGES:
        raise SystemExit(f"{len(pages)} pages, the format holds {MAX_PAGES}")
    encoded = [encode_page(p) for p in pages]
    header_len = 12 + 4 * len(encoded)
    offsets = []
    at = header_len
    for page in encoded:
        offsets.append(at)
        at += len(page)
    blob = bytearray()
    blob += MAGIC
    blob += struct.pack("<HHHH", len(encoded), PANEL_W, PANEL_H, 0)
    for off in offsets:
        blob += struct.pack("<I", off)
    for page in encoded:
        blob += page
    os.makedirs(os.path.dirname(path) or ".", exist_ok=True)
    with open(path, "wb") as f:
        f.write(blob)
    print(f"{path}: {len(encoded)} pages, {len(blob)} bytes "
          f"({len(blob) / (len(encoded) * PIXELS * 2) * 100:.1f}% of raw)")


def image_to_pixels(img):
    """Any size in, 128x160 out, letterboxed on the comic's own paper colour."""
    from PIL import Image

    img = img.convert("RGB")
    scale = min(PANEL_W / img.width, PANEL_H / img.height)
    size = (max(1, round(img.width * scale)), max(1, round(img.height * scale)))
    img = img.resize(size, Image.LANCZOS)
    page = Image.new("RGB", (PANEL_W, PANEL_H), (26, 24, 30))
    page.paste(img, ((PANEL_W - size[0]) // 2, (PANEL_H - size[1]) // 2))
    return [rgb565(r, g, b) for r, g, b in page.getdata()]


def pages_from_images(folder):
    from PIL import Image

    names = sorted(
        n for n in os.listdir(folder) if n.lower().endswith((".png", ".jpg", ".jpeg", ".bmp", ".gif"))
    )
    if not names:
        raise SystemExit(f"no images in {folder}")
    pages = []
    for name in names:
        with Image.open(os.path.join(folder, name)) as img:
            pages.append(image_to_pixels(img))
        print(f"  {name}")
    return pages


# --- the sample comic -------------------------------------------------------
# Drawn here rather than copied from anywhere: it is the rat's first day, in
# four pages, and it is this project's own art.

PAPER = (246, 240, 226)
INK = (38, 32, 34)
COAT = (206, 186, 172)
EAR = (232, 158, 168)
CHEESE = (248, 206, 92)


def draw_rat(d, x, y, scale=1.0, eyes="open", blush=False):
    def s(v):
        return int(round(v * scale))

    d.ellipse([x - s(26), y - s(22), x + s(26), y + s(24)], fill=COAT, outline=INK)
    d.ellipse([x - s(30), y - s(30), x - s(12), y - s(10)], fill=EAR, outline=INK)
    d.ellipse([x + s(12), y - s(30), x + s(30), y - s(10)], fill=EAR, outline=INK)
    if eyes == "open":
        d.ellipse([x - s(12), y - s(6), x - s(5), y + s(2)], fill=INK)
        d.ellipse([x + s(5), y - s(6), x + s(12), y + s(2)], fill=INK)
    elif eyes == "happy":
        d.arc([x - s(13), y - s(8), x - s(4), y + s(2)], 200, 340, fill=INK, width=max(1, s(2)))
        d.arc([x + s(4), y - s(8), x + s(13), y + s(2)], 200, 340, fill=INK, width=max(1, s(2)))
    elif eyes == "closed":
        d.line([x - s(12), y - s(2), x - s(5), y - s(2)], fill=INK, width=max(1, s(2)))
        d.line([x + s(5), y - s(2), x + s(12), y - s(2)], fill=INK, width=max(1, s(2)))
    d.ellipse([x - s(4), y + s(6), x + s(4), y + s(11)], fill=(232, 158, 168))
    d.line([x - s(18), y + s(10), x - s(34), y + s(6)], fill=INK, width=max(1, s(1)))
    d.line([x - s(18), y + s(13), x - s(34), y + s(14)], fill=INK, width=max(1, s(1)))
    d.line([x + s(18), y + s(10), x + s(34), y + s(6)], fill=INK, width=max(1, s(1)))
    d.line([x + s(18), y + s(13), x + s(34), y + s(14)], fill=INK, width=max(1, s(1)))
    if blush:
        d.ellipse([x - s(22), y + s(1), x - s(14), y + s(6)], fill=(240, 170, 175))
        d.ellipse([x + s(14), y + s(1), x + s(22), y + s(6)], fill=(240, 170, 175))


def draw_cheese(d, x, y, r=10):
    d.polygon([(x - r, y - r // 2), (x + r, y - r // 3), (x - r, y + r)], fill=CHEESE, outline=INK)
    d.ellipse([x - r // 2, y, x - r // 6, y + r // 4], fill=(214, 168, 60))


def bubble(d, text, x, y, w=86):
    from PIL import ImageFont

    font = ImageFont.load_default()
    d.rounded_rectangle([x, y, x + w, y + 26], radius=8, fill=PAPER, outline=INK)
    d.polygon([(x + 16, y + 26), (x + 34, y + 26), (x + 20, y + 36)], fill=PAPER, outline=INK)
    d.text((x + 7, y + 9), text, fill=INK, font=font)


def sample_pages():
    from PIL import Image, ImageDraw

    pages = []

    # 1: hello
    img = Image.new("RGB", (PANEL_W, PANEL_H), (206, 214, 226))
    d = ImageDraw.Draw(img)
    d.rectangle([0, 118, PANEL_W, PANEL_H], fill=(178, 198, 178))
    draw_rat(d, 64, 96, 1.0, eyes="open")
    bubble(d, "hi! i am tama.", 20, 14)
    pages.append([rgb565(*px) for px in img.getdata()])

    # 2: the cheese appears
    img = Image.new("RGB", (PANEL_W, PANEL_H), (208, 214, 222))
    d = ImageDraw.Draw(img)
    d.rectangle([0, 118, PANEL_W, PANEL_H], fill=(178, 198, 178))
    draw_rat(d, 44, 100, 0.92, eyes="open")
    draw_cheese(d, 96, 108, 14)
    bubble(d, "what is that?", 14, 12, 96)
    pages.append([rgb565(*px) for px in img.getdata()])

    # 3: eating
    img = Image.new("RGB", (PANEL_W, PANEL_H), (204, 210, 218))
    d = ImageDraw.Draw(img)
    d.rectangle([0, 118, PANEL_W, PANEL_H], fill=(172, 192, 172))
    draw_rat(d, 64, 96, 1.0, eyes="closed")
    draw_cheese(d, 92, 104, 8)
    for cx, cy in ((38, 112), (48, 118), (78, 116)):
        d.ellipse([cx - 2, cy - 2, cx + 2, cy + 2], fill=(214, 168, 60))
    bubble(d, "crunch crunch", 14, 12, 96)
    pages.append([rgb565(*px) for px in img.getdata()])

    # 4: yum
    img = Image.new("RGB", (PANEL_W, PANEL_H), (226, 222, 214))
    d = ImageDraw.Draw(img)
    d.rectangle([0, 118, PANEL_W, PANEL_H], fill=(186, 204, 184))
    draw_rat(d, 64, 94, 1.0, eyes="happy", blush=True)
    for hx, hy in ((30, 40), (100, 34)):
        d.ellipse([hx - 6, hy - 5, hx, hy + 1], fill=(230, 96, 120))
        d.ellipse([hx, hy - 5, hx + 6, hy + 1], fill=(230, 96, 120))
        d.polygon([(hx - 6, hy), (hx + 6, hy), (hx, hy + 9)], fill=(230, 96, 120))
    bubble(d, "yum!", 24, 14, 60)
    pages.append([rgb565(*px) for px in img.getdata()])
    return pages


def emit_c(tbc_path, header_path, name):
    with open(tbc_path, "rb") as f:
        blob = f.read()
    guard = "TAMA_" + name.upper().replace("-", "_") + "_H"
    lines = [
        f"// Generated by tools/make_comic.py from {os.path.basename(tbc_path)}.",
        "// Do not edit: rerun the tool. It is the same .tbc the card gets, so the",
        "// reader has exactly one code path whether a page comes from flash or SD.",
        f"#pragma once",
        "",
        "#include <cstdint>",
        "",
        "namespace tama {",
        "",
        f"constexpr uint32_t kBuiltinComicBytes = {len(blob)};",
        f"constexpr const char* kBuiltinComicFile = \"{name}.tbc\";",
        "constexpr uint8_t kBuiltinComic[] = {",
    ]
    for i in range(0, len(blob), 16):
        chunk = ", ".join(f"0x{b:02X}" for b in blob[i:i + 16])
        lines.append("    " + chunk + ",")
    lines += ["};", "", "}  // namespace tama", ""]
    os.makedirs(os.path.dirname(header_path) or ".", exist_ok=True)
    with open(header_path, "w") as f:
        f.write("\n".join(lines))
    print(f"{header_path}: {len(blob)} bytes of comic in flash")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--demo", metavar="OUT.tbc", help="draw the built-in sample comic")
    ap.add_argument("--images", metavar="DIR", help="a folder of images, sorted by name")
    ap.add_argument("--out", metavar="OUT.tbc", help="where --images writes its comic")
    ap.add_argument("--emit-c", nargs=2, metavar=("TBC", "HEADER"), help="write a C array")
    args = ap.parse_args()

    wrote = False
    if args.demo:
        write_comic(args.demo, sample_pages())
        wrote = True
    if args.images:
        if not args.out:
            raise SystemExit("--images needs --out OUT.tbc")
        write_comic(args.out, pages_from_images(args.images))
        wrote = True
    if args.emit_c:
        tbc, header = args.emit_c
        emit_c(tbc, header, os.path.splitext(os.path.basename(tbc))[0])
        wrote = True
    if not wrote:
        ap.print_help()


if __name__ == "__main__":
    main()
