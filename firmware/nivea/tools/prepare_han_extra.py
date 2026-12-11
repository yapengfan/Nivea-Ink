"""Generate a flash-only, four-level supplement to the original 24 px atlas."""
import hashlib
from pathlib import Path

from PIL import Image, ImageFont

ASSETS = Path(__file__).resolve().parents[1] / "assets"
FONT = ASSETS / "font-source/SourceHanSansCN-Regular.otf"
FONT_SHA = "e2bc8a2e7f37474b774fff8db758681ece40bb6947a90d571bce9dd60671a8e4"


def main():
    if hashlib.sha256(FONT.read_bytes()).hexdigest() != FONT_SHA:
        raise ValueError("Unexpected Source Han Sans font")
    face = ImageFont.truetype(str(FONT), 24, layout_engine=ImageFont.Layout.BASIC)
    base = {int(line.split()[0][2:], 16) for line in
            (ASSETS / "cjk-coverage.txt").read_text(encoding="utf-8").splitlines()}
    missing = bytes(face.getmask("\U0010ffff", mode="L"))
    pixels, records = bytearray(), []
    for cp in range(0x4e00, 0xa000):
        if cp in base:
            continue
        ch = chr(cp)
        mask, (left, top) = face.getmask2(ch, mode="L", anchor="ls")
        if bytes(mask) == missing or not mask.getbbox() or face.getlength(ch) != 24:
            raise ValueError(f"Missing or nonstandard glyph U+{cp:04X}")
        box = mask.getbbox()
        bitmap = Image.frombytes("L", mask.size, bytes(mask)).crop(box)
        width, height = bitmap.size
        left += box[0]
        top += box[1]
        if not (0 < width <= 32 and 0 < height <= 32 and
                -128 <= left <= 127 and -128 <= -top <= 127):
            raise ValueError(f"Invalid metrics U+{cp:04X}")
        records.append((cp, len(pixels), width, height, left, -top))
        # Four pixels per byte, least significant pair first. Rows are byte aligned.
        data = bitmap.tobytes()
        for y in range(height):
            row = data[y * width:(y + 1) * width]
            for x in range(0, width, 4):
                pixels.append(sum(((a + 42) // 85) << (2 * i)
                                  for i, a in enumerate(row[x:x + 4])))
    with (ASSETS / "han-extra-alpha.inc").open("w", encoding="ascii", newline="\n") as out:
        for i in range(0, len(pixels), 32):
            out.write(",".join(map(str, pixels[i:i + 32])) + ",\n")
    with (ASSETS / "han-extra-metrics.inc").open("w", encoding="ascii", newline="\n") as out:
        for cp, offset, width, height, left, top in records:
            out.write(f"{{{offset},{cp},{width},{height},{left},{top}}},\n")
    print(f"{len(records)} additional glyphs, {len(pixels)} alpha bytes, "
          f"{len(records) * 12} metric bytes")


if __name__ == "__main__":
    main()
