"""Make a 2 bpp Simplified Chinese LVGL fallback from LVGL's bundled OTF."""
from pathlib import Path
import re
import subprocess
import sys

converter, font, output, hud = map(Path, sys.argv[1:])
if not converter.is_file():
    raise SystemExit("Run npm ci in the repository root before compiling the device firmware.")

# LVGL's precompiled CJK font omits common UI words including 网络, 钥 and 灯.
# Use both character levels, not just the menu strings, for live GLM replies.
han = b"".join(bytes([a, b]) for a in range(0xB0, 0xF8)
               for b in range(0xA1, 0xFF) if a != 0xD7 or b < 0xFA).decode("gb2312")
assert len(han) == 6763
root = Path(__file__).parent
source = "".join((root / name).read_text(encoding="utf-8")
                 for name in ("main.c", "pin_panel.h", "playback_meter.h", "../core/countdown.c"))
ui = set(re.findall(r"[\u3000-\uffef]", source))
ui.update(chr(code) for code in range(32, 127))
ui.update("。，“”‘’、：；？！《》…—·（）【】～°")


def generate(path, name, size, chars):
    symbols = "".join(sorted(chars))
    subprocess.run([converter, "--font", font, "--symbols", symbols, "--size", str(size),
                    "--bpp", "2", "--format", "lvgl", "--no-compress", "--no-prefilter",
                    "--no-kerning", "--lv-include", "lvgl.h", "--lv-font-name", name,
                    "--output", path], check=True)
    glyphs = set(re.findall(r"/\* U\+([0-9A-Fa-f]+) ", path.read_text(encoding="utf-8")))
    missing = sorted(chars - {chr(int(code, 16)) for code in glyphs})
    if missing:
        raise SystemExit(f"Font is missing {len(missing)} glyphs, including {missing[:8]}")


# The smaller face only needs fixed UI text. Both faces have tabular figures.
generate(output, "snow_han", 20, ui | set(han))
generate(hud, "snow_hud", 17, ui)
