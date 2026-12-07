"""Build a four-page sample PDF with no third-party libraries."""

from pathlib import Path


COLORS = (
    (0.553, 0.227, 0.169),
    (0.180, 0.349, 0.278),
    (0.149, 0.220, 0.380),
    (0.549, 0.400, 0.122),
)
TITLES = (
    "First page. Turn downward for the next page.",
    "Second page. The band color changes each page.",
    "Third page. At 200 percent this page scrolls.",
    "Last page. Next page stops here.",
)


def content_for(index: int) -> bytes:
    red, green, blue = COLORS[index]
    number = index + 1
    commands = [
        f"{red:.3f} {green:.3f} {blue:.3f} rg",
        "0 818 595 24 re f",
        "1 1 1 rg",
        "BT /F1 11 Tf 36 826 Td (ZHI JIAN SAMPLE) Tj ET",
        f"BT /F1 11 Tf 470 826 Td (PAGE {number} OF 4) Tj ET",
        "0.141 0.110 0.086 rg",
        f"BT /F1 78 Tf 36 724 Td ({number}) Tj ET",
        f"BT /F1 13 Tf 120 748 Td ({TITLES[index]}) Tj ET",
        "BT",
        "/F1 11 Tf",
        "36 680 Td",
        "16 TL",
    ]
    for line in range(1, 37):
        text = f"Line {line:02d}    A reading line so the page can scroll when enlarged."
        commands.append(f"({text}) Tj T*")
    commands.append("ET")
    return ("\n".join(commands) + "\n").encode("ascii")


def stream(payload: bytes) -> bytes:
    return b"<< /Length %d >>\nstream\n" % len(payload) + payload + b"endstream"


def build() -> bytes:
    contents = [content_for(index) for index in range(4)]
    # 1 catalog, 2 page tree, 3-6 pages, 7-10 content streams, 11 font, 12 info.
    ordered: list[bytes] = [
        b"<< /Type /Catalog /Pages 2 0 R >>",
        b"<< /Type /Pages /Count 4 /Kids [3 0 R 4 0 R 5 0 R 6 0 R] >>",
    ]
    for offset in range(4):
        content_id = 7 + offset
        ordered.append(
            b"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 595 842] "
            + f"/Contents {content_id} 0 R ".encode("ascii")
            + b"/Resources << /Font << /F1 11 0 R >> >> >>"
        )
    for payload in contents:
        ordered.append(stream(payload))
    ordered.append(b"<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>")
    ordered.append(b"<< /Title (Zhi Jian sample) /Producer (Zhi Jian) >>")

    out = bytearray(b"%PDF-1.4\n")
    offsets = []
    for number, body in enumerate(ordered, start=1):
        offsets.append(len(out))
        out += f"{number} 0 obj\n".encode("ascii")
        out += body
        out += b"\nendobj\n"
    xref = len(out)
    out += f"xref\n0 {len(ordered) + 1}\n".encode("ascii")
    out += b"0000000000 65535 f \n"
    for offset in offsets:
        out += f"{offset:010d} 00000 n \n".encode("ascii")
    out += (
        f"trailer << /Size {len(ordered) + 1} /Root 1 0 R /Info 12 0 R >>\n".encode("ascii")
    )
    out += f"startxref\n{xref}\n%%EOF\n".encode("ascii")
    return bytes(out)


def main() -> None:
    destination = Path(__file__).resolve().parents[1] / "samples" / "sample.pdf"
    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_bytes(build())
    print(destination, destination.stat().st_size)


if __name__ == "__main__":
    main()
