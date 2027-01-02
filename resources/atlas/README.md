# resources/atlas: the offline glyph atlas

The GUI draws text from a pre-rasterised 8-bit coverage atlas (`src/gui/render/GlyphAtlas.h`). No font engine runs on
the unit.

| file | scale | used for |
|---|---|---|
| `atlas-spacegrotesk-jetbrainsmono-1.bin` | 1 | the 800 × 480 LCD (the 800 × 480 lpx canvas, one lpx a pixel) |

The build embeds it in the program (`src/gui/render/EmbeddedAtlas.cpp`), so the app draws text wherever the boot menu
starts it from.

Format: freesp16's atlas format 3 (magic `SXATLAS`, endianness tag, builder key, scale, size, style metrics, per style
the direct table U+0020…U+017F and the sorted symbols of `src/gui/render/Charset.h`, the pixels, an FNV-1a 64
checksum).

Provenance: written by `tools/gen/gen_atlas.py` (Python 3 and Pillow, FreeType underneath) from the text styles of
`resources/design/tokens.json` (`font.style`) and the font subsets in `resources/fonts/`. Each style is drawn in its
family, Space Grotesk for text and JetBrains Mono for labels and values, and the other family fills in the symbols the
first one lacks. Advances are unhinted plus tracking, digits are tabular where the style asks, glyphs have a 1 px
margin, are shelf packed and are drawn 8× supersampled. A style with `letters` has those alone. The file is a font rendering under the fonts' licence.

The fonts, both under the SIL Open Font License 1.1 (the licence files are in `resources/fonts/`):

| Font | Version | Source |
|---|---|---|
| Space Grotesk Medium and Bold | 2.0.0 | https://github.com/floriankarsten/space-grotesk/tree/2.0.0/fonts/ttf/static |
| JetBrains Mono Medium | 2.304 | https://github.com/JetBrains/JetBrainsMono/releases/tag/v2.304 |

`tools/gen/subset_fonts.py` cuts them down to the code points of `Charset.h`. Changing a font, a token text style or
the charset means running `tools/gen/subset_fonts.py` and `tools/gen/gen_atlas.py` again and
committing the new files.
