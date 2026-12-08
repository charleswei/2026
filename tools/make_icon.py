#!/usr/bin/env python3
"""Draw the meminfo icon and pack a multi-resolution ICO file."""

import struct
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

BLUE = (27, 95, 234, 255)
WHITE = (255, 255, 255, 255)
SIZES = (16, 20, 24, 32, 40, 48, 64, 96, 128, 256)


def find_font():
    candidates = [
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf",
        "/usr/share/fonts/truetype/liberation2/LiberationSans-Bold.ttf",
        "/usr/share/fonts/truetype/freefont/FreeSansBold.ttf",
    ]
    for path in candidates:
        if Path(path).is_file():
            return path
    raise SystemExit("no bold sans font found for the icon")


def draw_master(scale=4):
    size = 256 * scale
    image = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    draw = ImageDraw.Draw(image)
    radius = 56 * scale
    draw.rounded_rectangle((0, 0, size - 1, size - 1), radius=radius, fill=BLUE)

    cx = size / 2
    top = 34 * scale
    width = 150 * scale
    height = 102 * scale
    stroke = 20 * scale
    points = [
        (cx - width * 0.50, top),
        (cx - width * 0.25, top + height),
        (cx, top + height * 0.36),
        (cx + width * 0.25, top + height),
        (cx + width * 0.50, top),
    ]
    cap = stroke / 2
    for start, end in zip(points, points[1:]):
        draw.line((*start, *end), fill=WHITE, width=stroke)
    for x, y in points:
        draw.ellipse((x - cap, y - cap, x + cap, y + cap), fill=WHITE)

    font = ImageFont.truetype(find_font(), 40 * scale)
    text = "meminfo"
    spacing = 1 * scale
    widths = []
    for ch in text:
        box = font.getbbox(ch)
        widths.append(box[2] - box[0])
    total = sum(widths) + spacing * (len(text) - 1)
    x = (size - total) / 2
    text_top = 152 * scale
    for ch, ch_width in zip(text, widths):
        box = font.getbbox(ch)
        draw.text((x - box[0], text_top), ch, font=font, fill=WHITE)
        x += ch_width + spacing

    bar_w = 46 * scale
    bar_h = 12 * scale
    gap = 14 * scale
    bar_top = 210 * scale
    group = bar_w * 3 + gap * 2
    bar_x = (size - group) / 2
    for _ in range(3):
        draw.rounded_rectangle(
            (bar_x, bar_top, bar_x + bar_w, bar_top + bar_h),
            radius=bar_h / 2,
            fill=WHITE,
        )
        bar_x += bar_w + gap
    return image


def dib_from_image(image):
    width, height = image.size
    pixels = image.tobytes()
    xor = bytearray()
    for y in range(height - 1, -1, -1):
        row = pixels[y * width * 4 : (y + 1) * width * 4]
        for i in range(0, len(row), 4):
            red, green, blue, alpha = row[i : i + 4]
            xor.extend((blue, green, red, alpha))
    stride = ((width + 31) // 32) * 4
    mask = bytearray()
    for y in range(height - 1, -1, -1):
        row = bytearray(stride)
        for x in range(width):
            alpha = pixels[(y * width + x) * 4 + 3]
            if alpha < 128:
                row[x // 8] |= 1 << (7 - (x % 8))
        mask.extend(row)
    header = struct.pack(
        "<IIIHHIIIIII",
        40,
        width,
        height * 2,
        1,
        32,
        0,
        len(xor) + len(mask),
        0,
        0,
        0,
        0,
    )
    return header + xor + mask


def pack_ico(images):
    header = struct.pack("<HHH", 0, 1, len(images))
    offset = 6 + 16 * len(images)
    entries = []
    blobs = []
    for image in images:
        blob = dib_from_image(image)
        width = 0 if image.width >= 256 else image.width
        height = 0 if image.height >= 256 else image.height
        entries.append(struct.pack("<BBBBHHII", width, height, 0, 0, 1, 32, len(blob), offset))
        offset += len(blob)
        blobs.append(blob)
    return header + b"".join(entries) + b"".join(blobs)


def white_runs(image, y):
    pixels = image.load()
    runs = 0
    inside = False
    for x in range(image.width):
        red, green, blue, alpha = pixels[x, y]
        is_white = alpha > 200 and red > 230 and green > 230 and blue > 230
        if is_white and not inside:
            runs += 1
            inside = True
        elif not is_white:
            inside = False
    return runs


def assert_design(image):
    pixels = image.load()
    corner = pixels[0, 0]
    if corner[3] != 0:
        raise SystemExit(f"icon corner is not transparent: {corner}")
    center = pixels[image.width // 2, image.height // 2]
    if not (center[2] > center[0] and center[2] > 180 and center[3] == 255):
        raise SystemExit(f"icon center is not blue: {center}")
    bar_row = None
    for y in range(int(image.height * 0.78), int(image.height * 0.92)):
        if white_runs(image, y) == 3:
            bar_row = y
            break
    if bar_row is None:
        raise SystemExit("icon does not contain three side-by-side white bars")
    word_found = False
    for y in range(int(image.height * 0.58), int(image.height * 0.74)):
        if white_runs(image, y) >= 4:
            word_found = True
            break
    if not word_found:
        raise SystemExit("icon is missing the meminfo wordmark")
    mark_found = False
    for y in range(int(image.height * 0.16), int(image.height * 0.48)):
        if white_runs(image, y) >= 1:
            mark_found = True
            break
    if not mark_found:
        raise SystemExit("icon is missing the white W")


def main():
    if len(sys.argv) != 2:
        raise SystemExit("usage: make_icon.py OUTPUT.ico")
    master = draw_master(4)
    preview = master.resize((256, 256), Image.Resampling.LANCZOS)
    assert_design(preview)
    images = [master.resize((size, size), Image.Resampling.LANCZOS) for size in SIZES]
    output = Path(sys.argv[1])
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(pack_ico(images))
    preview_path = output.with_suffix(".preview.png")
    preview.save(preview_path)
    print(f"wrote {output} and {preview_path}")


if __name__ == "__main__":
    main()
