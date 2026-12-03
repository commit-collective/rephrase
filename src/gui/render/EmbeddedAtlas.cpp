// GlyphAtlas::embedded: the atlas built into the program. APP_EMBED_ATLAS_1 (set by src/gui/CMakeLists.txt for
// the unit's build) names the scale 1 atlas file, which the assembler includes as read-only data; other builds carry
// none and load resources/atlas from disk.
#include "gui/render/GlyphAtlas.h"

#if defined(APP_EMBED_ATLAS_1)
asm(".section .rodata\n"
    ".balign 16\n"
    "freesp16_atlas_1_begin:\n"
    ".incbin \"" APP_EMBED_ATLAS_1 "\"\n"
    "freesp16_atlas_1_end:\n"
    ".previous\n");
extern "C" const unsigned char freesp16_atlas_1_begin[];
extern "C" const unsigned char freesp16_atlas_1_end[];
#endif

namespace gui
{
std::span<const unsigned char> GlyphAtlas::embedded(float scale) noexcept
{
#if defined(APP_EMBED_ATLAS_1)
    if (scale == 1.0f)
        return {freesp16_atlas_1_begin, freesp16_atlas_1_end};
#endif
    (void) scale;
    return {};
}
} // namespace gui
