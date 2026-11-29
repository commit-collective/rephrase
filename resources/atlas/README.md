# resources/atlas — the offline glyph atlas

The GUI draws text from a pre-rasterised 8-bit coverage atlas (`src/gui/render/GlyphAtlas.h`); no font engine runs on
the unit.

| file | scale | used for |
|---|---|---|
| `atlas-inter-4.1-0.625.bin` | 0.625 | the SP-16's 800 × 480 LCD (the 1280 × 768 lpx canvas × 0.625) |

The build embeds it in the program (`src/gui/render/EmbeddedAtlas.cpp`), so the app draws text wherever the boot menu
starts it from.

Format: freesp16's atlas format 3 (magic `SXATLAS`, endianness tag, builder key, scale, size, style metrics, per style
the direct table U+0020…U+017F and the sorted symbols of `src/gui/render/Charset.h`, the pixels, an FNV-1a 64
checksum).

Provenance: written by `tools/gen/gen_atlas.py` (Python 3 and Pillow, FreeType underneath) from the text styles of
`resources/design/tokens.json` (`font.style`) and the font subsets in `resources/fonts/` (Inter 4.1, OFL 1.1; DejaVu
Sans 2.37 symbol subset, Bitstream Vera terms; licences there): one Inter face per weight, the symbol font for what
Inter lacks, unhinted advances plus tracking, tabular digits, a 1 px margin, shelf packing, each glyph 8× supersampled.
The file is a font rendering under the same licences as the fonts.

Changing a font, a token text style or the charset means running `tools/gen/gen_atlas.py --scale 0.625` again and
committing the new file.
