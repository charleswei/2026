#!/usr/bin/env python3
"""Extract the largest icon image stored in a PE file's RT_ICON resources."""

import struct
import sys
from pathlib import Path

from PIL import Image


def u16(data, offset):
    return struct.unpack_from("<H", data, offset)[0]


def u32(data, offset):
    return struct.unpack_from("<I", data, offset)[0]


def i32(data, offset):
    return struct.unpack_from("<i", data, offset)[0]


def rva_to_offset(sections, rva):
    for virtual, raw, raw_size, virtual_size in sections:
        span = max(raw_size, virtual_size)
        if virtual <= rva < virtual + span:
            return raw + (rva - virtual)
    raise ValueError(f"RVA 0x{rva:x} is outside the section table")


def read_entries(data, offset):
    named = u16(data, offset + 12)
    ids = u16(data, offset + 14)
    entries = []
    cursor = offset + 16
    for _ in range(named + ids):
        entries.append((u32(data, cursor), u32(data, cursor + 4)))
        cursor += 8
    return entries


def walk_icons(data, sections, resource_rva):
    root = rva_to_offset(sections, resource_rva)

    def directory(relative):
        return read_entries(data, root + relative)

    icons = []
    for type_id, type_offset in directory(0):
        if type_id & 0x80000000 or type_id != 3 or (type_offset & 0x80000000) == 0:
            continue
        for name_id, name_offset in directory(type_offset & 0x7FFFFFFF):
            if name_offset & 0x80000000 == 0:
                continue
            for _lang, leaf_offset in directory(name_offset & 0x7FFFFFFF):
                if leaf_offset & 0x80000000:
                    continue
                leaf = root + leaf_offset
                data_rva = u32(data, leaf)
                size = u32(data, leaf + 4)
                blob = data[rva_to_offset(sections, data_rva) : rva_to_offset(sections, data_rva) + size]
                icons.append((name_id, blob))
    return icons


def image_from_icon(blob):
    if blob.startswith(b"\x89PNG\r\n\x1a\n"):
        from io import BytesIO

        return Image.open(BytesIO(blob)).convert("RGBA")
    if len(blob) < 40:
        return None
    header = u32(blob, 0)
    if header < 40:
        return None
    width = i32(blob, 4)
    height = i32(blob, 8)
    bit_count = u16(blob, 14)
    if width <= 0 or height <= 0 or bit_count != 32:
        return None
    pixel_height = height // 2
    pixels = blob[header : header + width * pixel_height * 4]
    if len(pixels) < width * pixel_height * 4:
        return None
    image = Image.new("RGBA", (width, pixel_height))
    out = bytearray()
    for y in range(pixel_height - 1, -1, -1):
        row = pixels[y * width * 4 : (y + 1) * width * 4]
        for i in range(0, len(row), 4):
            blue, green, red, alpha = row[i : i + 4]
            out.extend((red, green, blue, alpha))
    image.frombytes(bytes(out))
    return image


def main():
    if len(sys.argv) != 3:
        raise SystemExit("usage: extract_icon.py PROGRAM.exe OUTPUT.png")
    data = Path(sys.argv[1]).read_bytes()
    if data[:2] != b"MZ":
        raise SystemExit("not a PE file")
    pe = u32(data, 0x3C)
    if data[pe : pe + 4] != b"PE\0\0":
        raise SystemExit("missing PE signature")
    section_count = u16(data, pe + 6)
    optional_size = u16(data, pe + 20)
    optional = pe + 24
    if u16(data, optional) != 0x20B:
        raise SystemExit("expected a PE32+ executable")
    resource_rva = u32(data, optional + 112 + 16)
    if resource_rva == 0:
        raise SystemExit("executable has no resource directory")
    section_table = optional + optional_size
    sections = []
    for index in range(section_count):
        base = section_table + index * 40
        sections.append((u32(data, base + 12), u32(data, base + 20), u32(data, base + 16), u32(data, base + 8)))
    icons = walk_icons(data, sections, resource_rva)
    if not icons:
        raise SystemExit("no RT_ICON resources found")
    images = []
    for _name, blob in icons:
        image = image_from_icon(blob)
        if image is not None:
            images.append(image)
    if not images:
        raise SystemExit("icon resources could not be decoded")
    images.sort(key=lambda item: item.width, reverse=True)
    output = Path(sys.argv[2])
    output.parent.mkdir(parents=True, exist_ok=True)
    images[0].save(output)
    strip_height = max(item.height for item in images)
    strip = Image.new("RGBA", (sum(item.width for item in images) + 8 * (len(images) - 1), strip_height), (0, 0, 0, 0))
    x = 0
    for image in images:
        strip.paste(image, (x, strip_height - image.height))
        x += image.width + 8
    strip_path = output.with_name(output.stem + "_sizes.png")
    strip.save(strip_path)
    print(f"exported {images[0].width}x{images[0].height} from {len(images)} RT_ICON images")
    print(output)
    print(strip_path)


if __name__ == "__main__":
    main()
