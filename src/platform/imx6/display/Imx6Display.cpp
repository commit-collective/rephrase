// The unit's screen (see Imx6Display.h).
#include "platform/imx6/display/Imx6Display.h"

#include "base/Log.h"
#include "platform/imx6/Settings.h"
#include "platform/imx6/display/EglSurface.h"
#include "platform/imx6/io/ScreenMath.h"

#include <fcntl.h>
#include <linux/fb.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <vector>

namespace platform::imx6
{

namespace
{
constexpr gl::GlDriver kVivanteFb{"vivante-fb", "libGAL-fb.so", "libEGL-fb.so", "libGLESv2-fb.so.2.0.0"};

int readInt(const std::string& path, int fallback)
{
    std::ifstream in(path);
    int v = fallback;
    if (in >> v)
        return v;
    return fallback;
}

// The soft surface: the GUI's XRGB8888 back buffer, converted into the mapped RGB565 frame buffer on present().
class FbSoftSurface final : public hal::RenderSurface
{
public:
    FbSoftSurface(int fd, void* map, std::size_t mapBytes, int strideBytes, hal::Size size)
        : fd_(fd), map_(static_cast<std::uint16_t*>(map)), mapBytes_(mapBytes), stridePixels_(strideBytes / 2),
          size_(size), pixels_(static_cast<std::size_t>(size.width) * static_cast<std::size_t>(size.height))
    {
        back_.pixels = pixels_.data();
        back_.strideBytes = size.width * 4;
        back_.size = size;
        back_.format = hal::PixelFormat::Xrgb8888;
    }
    ~FbSoftSurface() override { ::munmap(map_, mapBytes_); }

    hal::RenderBackend backend() const noexcept override { return hal::RenderBackend::Soft; }
    hal::Size size() const noexcept override { return size_; }
    hal::FrameBuffer* backBuffer() noexcept override { return &back_; }
    void present(std::span<const hal::Rect> damage) override
    {
        const hal::Rect whole{0, 0, size_.width, size_.height};
        const std::span<const hal::Rect> rects = damage.empty() ? std::span<const hal::Rect>(&whole, 1) : damage;
        int arg = 0;
        (void)::ioctl(fd_, FBIO_WAITFORVSYNC, &arg); // best effort: copy right after the vertical blank
        for (const auto& r : rects)
        {
            const int x0 = std::clamp(r.x, 0, size_.width), x1 = std::clamp(r.x + r.width, 0, size_.width);
            const int y0 = std::clamp(r.y, 0, size_.height), y1 = std::clamp(r.y + r.height, 0, size_.height);
            for (int y = y0; y < y1; ++y)
                io::toRgb565(pixels_.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(size_.width) +
                                 static_cast<std::size_t>(x0),
                             map_ + static_cast<std::size_t>(y) * static_cast<std::size_t>(stridePixels_) + x0,
                             x1 - x0);
        }
    }

private:
    int fd_;
    std::uint16_t* map_; // the frame buffer: RGB565, line_length / 2 pixels per row
    std::size_t mapBytes_;
    int stridePixels_;
    hal::Size size_;
    std::vector<std::uint32_t> pixels_;
    hal::FrameBuffer back_;
};
} // namespace

Imx6Display::Imx6Display(const hal::PlatformSettings& settings)
    : fbDevice_(setting(settings, "fb_device", "/dev/fb0")),
      backlightDir_(setting(settings, "backlight", "/sys/class/backlight/pwm-backlight.1"))
{
    fb_ = ::open(fbDevice_.c_str(), O_RDWR | O_CLOEXEC);
    fb_var_screeninfo var{};
    if (fb_ >= 0 && ::ioctl(fb_, FBIOGET_VSCREENINFO, &var) == 0 && var.xres > 0 && var.yres > 0)
        size_ = {static_cast<int>(var.xres), static_cast<int>(var.yres)};
    if (backlightDir_ != "none")
        backlightMax_ = readInt(backlightDir_ + "/max_brightness", 0);
}

Imx6Display::~Imx6Display()
{
    if (fb_ >= 0)
        ::close(fb_);
}

std::string Imx6Display::describe() const
{
    return fbDevice_ + " " + std::to_string(size_.width) + "x" + std::to_string(size_.height) +
           (note_.empty() ? "" : " (" + note_ + ")") + (backlightMax_ > 0 ? ", backlight" : ", no backlight");
}

base::Result<std::unique_ptr<hal::RenderSurface>> Imx6Display::createSurface(hal::RenderBackend backend)
{
    if (backend == hal::RenderBackend::Gles2)
        return createGles2();
    return createSoft();
}

base::Result<std::unique_ptr<hal::RenderSurface>> Imx6Display::createGles2()
{
    using R = base::Result<std::unique_ptr<hal::RenderSurface>>;
    // Two pages (vsynced flips) only when video memory already has room; a value set in the environment wins. Always
    // set, as the boot menu does: the driver's own default is not relied upon.
    fb_var_screeninfo var{};
    fb_fix_screeninfo fix{};
    const bool two = fb_ >= 0 && ::ioctl(fb_, FBIOGET_VSCREENINFO, &var) == 0 &&
                     ::ioctl(fb_, FBIOGET_FSCREENINFO, &fix) == 0 && var.yres_virtual >= 2 * var.yres &&
                     fix.smem_len >= 2u * fix.line_length * var.yres;
    ::setenv("FB_MULTI_BUFFER", two ? "2" : "1", 0);
    APP_LOG_INFO("display", "GLES2: fb %ux%u %ubpp virtual %ux%u, FB_MULTI_BUFFER=%s", var.xres, var.yres,
                 var.bits_per_pixel, var.xres_virtual, var.yres_virtual, std::getenv("FB_MULTI_BUFFER"));
    if (auto r = gl::loadDriver(kVivanteFb); ! r)
        return r.error();
    using GetDisplayByIndex = void* (*)(int);
    using GetDisplayGeometry = void (*)(void*, int*, int*);
    using CreateWindow = void* (*)(void*, int, int, int, int);
    const auto getDisplayByIndex = reinterpret_cast<GetDisplayByIndex>(gl::eglSymbol("fbGetDisplayByIndex"));
    const auto getDisplayGeometry = reinterpret_cast<GetDisplayGeometry>(gl::eglSymbol("fbGetDisplayGeometry"));
    const auto createWindow = reinterpret_cast<CreateWindow>(gl::eglSymbol("fbCreateWindow"));
    if (getDisplayByIndex == nullptr || createWindow == nullptr)
        return R::failure("The graphics driver has no frame buffer windows", kVivanteFb.egl);
    void* display = getDisplayByIndex(0);
    int w = size_.width, h = size_.height;
    if (display != nullptr && getDisplayGeometry != nullptr)
        getDisplayGeometry(display, &w, &h);
    void* window = display != nullptr ? createWindow(display, 0, 0, w, h) : nullptr;
    if (window == nullptr)
        return R::failure("Cannot open the frame buffer for GLES2", fbDevice_);
    APP_LOG_INFO("display", "GLES2: frame buffer window %dx%d", w, h);
    gl::EglTarget target;
    target.nativeDisplay = display;
    target.nativeWindow = reinterpret_cast<std::uintptr_t>(window);
    const hal::Size size{w, h};
    target.size = [size] { return size; };
    target.rgb565 = true;
    auto s = gl::makeEglSurface(target, kVivanteFb);
    if (s)
        note_ = std::string("GLES2 ") + kVivanteFb.flavour + (two ? ", 2 pages" : "");
    return s;
}

base::Result<std::unique_ptr<hal::RenderSurface>> Imx6Display::createSoft()
{
    using R = base::Result<std::unique_ptr<hal::RenderSurface>>;
    if (fb_ < 0)
        return R::failure("No frame buffer", fbDevice_);
    fb_var_screeninfo var{};
    fb_fix_screeninfo fix{};
    if (::ioctl(fb_, FBIOGET_VSCREENINFO, &var) != 0 || ::ioctl(fb_, FBIOGET_FSCREENINFO, &fix) != 0)
        return R::failure("Cannot read the frame buffer's mode", fbDevice_);
    if (var.bits_per_pixel != 16)
        return R::failure("The frame buffer is not RGB565", std::to_string(var.bits_per_pixel) + " bits per pixel");
    restore(); // draw on page 0
    void* map = ::mmap(nullptr, fix.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fb_, 0);
    if (map == MAP_FAILED)
        return R::failure("Cannot map the frame buffer", fbDevice_);
    note_ = "soft RGB565";
    return std::unique_ptr<hal::RenderSurface>(
        std::make_unique<FbSoftSurface>(fb_, map, fix.smem_len, static_cast<int>(fix.line_length), size_));
}

void Imx6Display::setBacklight(float level01)
{
    level_ = std::clamp(level01, 0.0f, 1.0f);
    if (backlightMax_ <= 0)
        return;
    std::ofstream out(backlightDir_ + "/brightness");
    out << io::backlightValue(level_, backlightMax_) << '\n';
    if (! out)
        APP_LOG_WARN("display", "backlight: cannot write %s/brightness", backlightDir_.c_str());
}

void Imx6Display::restore() noexcept
{
    if (fb_ < 0)
        return;
    fb_var_screeninfo var{};
    if (::ioctl(fb_, FBIOGET_VSCREENINFO, &var) != 0 || (var.xoffset == 0 && var.yoffset == 0))
        return;
    var.xoffset = 0;
    var.yoffset = 0;
    (void)::ioctl(fb_, FBIOPAN_DISPLAY, &var);
}
} // namespace platform::imx6
