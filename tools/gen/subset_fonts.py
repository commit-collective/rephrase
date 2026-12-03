#!/usr/bin/env python3
"""Writes the font subsets of resources/fonts from the upstream TTF files.

    tools/gen/subset_fonts.py <folder with the upstream TTFs>

Each subset keeps the code points of src/gui/render/Charset.h that the font has, drops the hinting and the layout
tables (the atlas builder draws one glyph at a time) and keeps the name table with the copyright and licence. Needs
fontTools (pip install fonttools).

The upstream files and where they come from (both SIL Open Font License 1.1, the licences are in resources/fonts):

  SpaceGrotesk-Medium.ttf, SpaceGrotesk-Bold.ttf   Space Grotesk 2.0.0
      https://github.com/floriankarsten/space-grotesk/tree/2.0.0/fonts/ttf/static
  JetBrainsMono-Medium.ttf                         JetBrains Mono 2.304
      https://github.com/JetBrains/JetBrainsMono/releases/tag/v2.304 (fonts/ttf in the zip)
"""
import sys
from pathlib import Path

from fontTools import subset
from fontTools.ttLib import TTFont

ROOT = Path(__file__).resolve().parents[2]
FONTS = ["SpaceGrotesk-Medium.ttf", "SpaceGrotesk-Bold.ttf", "JetBrainsMono-Medium.ttf"]

sys.path.insert(0, str(Path(__file__).resolve().parent))
from gen_atlas import charset  # noqa: E402


def main() -> int:
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    src = Path(sys.argv[1])
    ranges, syms = charset()
    wanted = {cp for a, b in ranges for cp in range(a, b + 1)} | set(syms)
    out_dir = ROOT / "resources/fonts"
    for name in FONTS:
        font = TTFont(src / name)
        have = set(font.getBestCmap())
        options = subset.Options()
        options.hinting = False
        options.layout_features = []
        options.drop_tables += ["GSUB", "GPOS", "GDEF", "STAT", "DSIG", "gasp", "prep", "fpgm", "cvt "]
        options.name_IDs = ["*"]
        options.notdef_outline = True
        sub = subset.Subsetter(options)
        sub.populate(unicodes=sorted(wanted & have))
        sub.subset(font)
        out = out_dir / name.replace(".ttf", ".subset.ttf")
        font.save(out)
        print(out.name, len(font.getGlyphOrder()), "glyphs,", len(wanted - have), "code points missing")
    return 0


if __name__ == "__main__":
    sys.exit(main())
