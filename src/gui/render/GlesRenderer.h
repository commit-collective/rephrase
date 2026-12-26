// The GLES2 backend (freesp16 v2 gui/render/GlesRenderer): the platform owns the display, the EGL surface and the
// driver (the Vivante -fb flavour, platform/imx6/display/EglSurface); this file
// only draws, through the surface's hal::Gles2Api table — no GL header or library above the platform.
//
// Drawing: the whole DrawList becomes one vertex array, drawn by one glDrawArrays between waveforms. Rounded rectangles
// and their outlines are quads whose fragment shader evaluates a rounded-box signed distance (anti-aliased, any
// radius); glyphs are quads sampling the 8-bit atlas (an ALPHA texture). A waveform is one quad too, whatever its
// width: its columns go up in one small texture a frame, and a second shader works out its colours and soft edges.
// Client-side vertex arrays, no per-frame allocation after the first frames.
//
// Scale: the canvas (800 × 480 lpx) is drawn at the atlas's scale, centred in the surface. The letterbox takes the
// canvas background (the first full-canvas fill). Glyphs are rasterised offline at that scale, so text stays exact.
// Rect edges are snapped to whole pixels and strokes are whole pixels wide, so lines stay sharp.
//
// Damage: a frame in which nothing changed is neither drawn nor presented (gui/render/Damage.h). A changed frame is
// redrawn in full: the surface does not report the back buffer's age, so partial redraws are not safe.
//
// Render thread = the UI thread, with the surface's context current (makeCurrent at creation and before each frame).
#pragma once

#include "gui/render/Renderer.h"

#include <memory>
#include <string>

namespace hal
{
class RenderSurface;
}

namespace gui
{
class GlyphAtlas;

// Null (and `error` set) when the surface is not a GLES2 one or the GL set-up fails; the caller falls back to soft.
std::unique_ptr<Renderer> makeGlesRenderer(hal::RenderSurface& surface, const GlyphAtlas& atlas, std::string& error);
} // namespace gui
