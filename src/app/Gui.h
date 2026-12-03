// The display side of the app (freesp16 v2 app/GuiHost, reduced to one screen): the glyph atlas built into the
// program (scale 1: the 800 × 480 LCD), the renderer for the surface the platform gave (GLES2 on the Vivante GC2000, or
// the software rasteriser into the soft surface's back buffer), and one DrawList per frame. UI thread.
#pragma once

#include "gui/render/DrawList.h"
#include "gui/render/GlyphAtlas.h"
#include "gui/render/Renderer.h"
#include "gui/core/Widget.h"
#include "hal/Display.h"

#include <functional>
#include <memory>
#include <string>

namespace app
{
class Gui
{
public:
    Gui();
    ~Gui();

    // Loads the atlas and makes the renderer for `surface`; false (and `error`) when neither is possible.
    bool open(hal::RenderSurface& surface, std::string& error);
    std::string_view rendererName() const noexcept { return renderer_ ? renderer_->name() : std::string_view {"none"}; }
    std::string describe() const { return renderer_ ? renderer_->describe() : std::string {}; }

    // Text measurement in canvas lpx for the widgets.
    const gui::TextMeasure& measure() const noexcept { return measure_; }
    // Builds the frame with `build` and draws it (an unchanged frame is skipped by the renderer). False: the surface
    // is lost.
    bool frame(const std::function<void(gui::DrawList&)>& build);
    // The last frame's drawing time in ms: building it, drawing it, and the soft renderer's copy to the screen.
    double lastFrameMs() const noexcept { return frameMs_; }
    void close() noexcept { renderer_.reset(); } // before the surface goes

private:
    class Presenter;
    gui::GlyphAtlas atlas_;
    gui::TextMeasure measure_;
    gui::DrawList dl_;
    std::unique_ptr<gui::Renderer> renderer_;
    Presenter* presenter_ = nullptr; // owned by renderer_ (soft only)
    double frameMs_ = 0;
};
} // namespace app
