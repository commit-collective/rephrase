#include "app/Gui.h"

#include "base/os/Time.h"
#include "gui/render/GlesRenderer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace app
{
namespace
{
constexpr float kAtlasScale = 1.0f; // the 800 × 480 lpx canvas on the 800 × 480 LCD
}

// The software renderer's pixels: an offscreen canvas-sized buffer (persistent, so damage tracking holds), copied
// centred into the surface's back buffer at present.
class Gui::Presenter final : public gui::PixelPresenter
{
public:
    Presenter(hal::RenderSurface& surface, int w, int h)
        : surface_(surface), w_(w), h_(h), px_(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 0u)
    {
    }
    int width() const noexcept override { return w_; }
    int height() const noexcept override { return h_; }
    std::uint32_t* pixels() noexcept override { return px_.data(); }
    int stridePixels() const noexcept override { return w_; }
    bool present() override
    {
        auto* fb = surface_.backBuffer();
        if (fb == nullptr || fb->pixels == nullptr || fb->format != hal::PixelFormat::Xrgb8888)
            return false;
        const int W = fb->size.width, H = fb->size.height;
        const int ox = (W - w_) / 2, oy = (H - h_) / 2;
        const std::uint32_t bg = px_.empty() ? 0u : px_[0]; // the canvas background fills the letterbox
        for (int y = 0; y < H; ++y)
        {
            // The rows start on 32-bit boundaries. Through void* to keep -Wcast-align quiet.
            auto* row = static_cast<std::uint32_t*>(static_cast<void*>( // NOLINT(bugprone-casting-through-void)
                static_cast<std::uint8_t*>(fb->pixels) + static_cast<std::ptrdiff_t>(y) * fb->strideBytes));
            const int sy = y - oy;
            if (sy < 0 || sy >= h_)
            {
                std::fill(row, row + W, bg);
                continue;
            }
            const int x0 = std::max(0, ox), x1 = std::min(W, ox + w_);
            std::fill(row, row + x0, bg);
            if (x1 > x0)
                std::memcpy(row + x0,
                            px_.data() + static_cast<std::size_t>(sy) * static_cast<std::size_t>(w_) +
                                static_cast<std::size_t>(x0 - ox),
                            sizeof(std::uint32_t) * static_cast<std::size_t>(x1 - x0));
            std::fill(row + std::max(x1, x0), row + W, bg);
        }
        surface_.present({});
        return true;
    }
    std::string describe() const override { return "offscreen canvas -> frame buffer"; }

private:
    hal::RenderSurface& surface_;
    int w_, h_;
    std::vector<std::uint32_t> px_;
};

Gui::Gui()
{
    measure_ = [this](gui::TextStyleId s, std::string_view t)
    { return atlas_.loaded() ? atlas_.measure(s, t) / atlas_.scale() : 9.0f * static_cast<float>(t.size()); };
    dl_.reserve(2048, 4096);
}

Gui::~Gui() = default;

bool Gui::open(hal::RenderSurface& surface, std::string& error)
{
    if (! atlas_.loaded() &&
        ! atlas_.loadBytes(gui::GlyphAtlas::embedded(kAtlasScale), kAtlasScale, "embedded atlas", error))
        return false;
    presenter_ = nullptr;
    if (surface.backend() == hal::RenderBackend::Gles2)
    {
        renderer_ = gui::makeGlesRenderer(surface, atlas_, error);
        return renderer_ != nullptr;
    }
    const int w = static_cast<int>(std::lround(800 * kAtlasScale)),
              h = static_cast<int>(std::lround(480 * kAtlasScale));
    auto presenter = std::make_unique<Presenter>(surface, w, h);
    presenter_ = presenter.get();
    renderer_ = gui::makeCpuRenderer(gui::makeSoftRasterizer(atlas_), std::move(presenter), &atlas_);
    if (! renderer_)
    {
        error = "no software renderer";
        return false;
    }
    return true;
}

bool Gui::frame(const std::function<void(gui::DrawList&)>& build)
{
    if (! renderer_)
        return false;
    const auto t0 = base::os::monotonicNs();
    dl_.clear();
    build(dl_);
    const double buildMs = static_cast<double>(base::os::monotonicNs() - t0) / 1e6;
    gui::FrameTiming timing;
    const bool ok = renderer_->render(dl_, timing);
    // The GLES2 swap waits for the screen, so only the soft renderer's present counts.
    frameMs_ = buildMs + timing.rasterMs + (presenter_ != nullptr ? std::max(0.0, timing.presentMs) : 0.0);
    return ok;
}
} // namespace app
