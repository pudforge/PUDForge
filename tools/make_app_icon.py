"""The program's icons from the pixel-art scroll in tools/app-icon (scroll-16.png, scroll-32.png): the Windows app icon
and .pud file icon (src/PUDForgeApp/res/pudforge.ico, pudforge-document.ico), then the macOS .icns and the Linux
icons from them (tools/make_icns.py, tools/make_linux_icons.py), and src/PUDForgeApp/res/app_icon.h, the pixels of the two pictures
pixels for the About window.

usage: python -I tools/make_app_icon.py

The scroll is the only PUDForge mark: never redraw or smooth it. Each size is one of the two pictures enlarged by a
whole number with nearest neighbour, the one that fills the most of the size (the 32 px one on a tie), centred on a
clear square when the size is not an exact multiple. The .pud files show the same scroll. Needs Pillow.
"""

import io
import struct
import subprocess
import sys
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "tools" / "app-icon"
RES = ROOT / "src" / "PUDForgeApp" / "res"
SIZES = [16, 20, 24, 32, 40, 48, 64, 128, 256]


def picture(art: dict, size: int) -> Image.Image:
    best = max(art, key=lambda s: ((size // s) * s, s))
    k = max(1, size // best)
    big = art[best].resize((best * k, best * k), Image.NEAREST)
    out = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    off = (size - big.width) // 2
    out.paste(big, (off, off))
    return out


def ico(pics: list) -> bytes:
    pngs = []
    for img in pics:
        buf = io.BytesIO()
        img.save(buf, "PNG", optimize=True)
        pngs.append((img.width, buf.getvalue()))
    head = struct.pack("<HHH", 0, 1, len(pngs))
    offset = 6 + 16 * len(pngs)
    dirs, body = b"", b""
    for w, png in pngs:
        dirs += struct.pack("<BBBBHHII", w % 256, w % 256, 0, 0, 1, 32, len(png), offset + len(body))
        body += png
    return head + dirs + body


def main() -> int:
    art = {s: Image.open(SRC / f"scroll-{s}.png").convert("RGBA") for s in (16, 32)}
    data = ico([picture(art, s) for s in SIZES])
    for name in ("pudforge.ico", "pudforge-document.ico"):
        (RES / name).write_bytes(data)
        print(f"wrote {(RES / name).relative_to(ROOT)} ({len(data)} bytes)")
    lines = ["// The app icon's pixel art (tools/app-icon), for the About window. Made by tools/make_app_icon.py. Do not edit.",
             "#pragma once", "#include <cstdint>", "", "namespace pfapp {", ""]
    for size, img in art.items():
        px = [r | g << 8 | b << 16 | a << 24 for r, g, b, a in img.getdata()]  # (0xAABBGGRR, as draw::Bitmap)
        lines.append(f"inline constexpr uint32_t kAppIcon{size}[{size} * {size}] = {{")
        for i in range(0, len(px), 8):
            lines.append("    " + ", ".join(f"0x{v:08x}" for v in px[i:i + 8]) + ",")
        lines += ["};", ""]
    lines += ["}  // namespace pfapp", ""]
    (RES / "app_icon.h").write_text("\n".join(lines), encoding="utf-8", newline="\n")
    print(f"wrote {(RES / 'app_icon.h').relative_to(ROOT)}")
    for tool in ("make_icns.py", "make_linux_icons.py"):
        subprocess.run([sys.executable, "-I", str(ROOT / "tools" / tool)], check=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
