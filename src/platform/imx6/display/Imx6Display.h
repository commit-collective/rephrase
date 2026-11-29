// The unit's screen (freesp16 v2 platform/imx6/display): the 800 × 480 LCD on /dev/fb0 (RGB565). GLES2 through the
// Vivante GC2000's -fb driver flavour (fbGetDisplayByIndex / fbCreateWindow, FB_MULTI_BUFFER=2 when the frame buffer
// has room for two pages), else the soft renderer: the GUI draws an XRGB8888 back buffer, present() converts the
// damaged areas into the frame buffer. restore() pans the frame buffer back to 0,0 for the next program. The
// backlight is the pwm-backlight class device.
//
// Settings: fb_device=/dev/fb0, backlight=<sysfs dir> (default /sys/class/backlight/pwm-backlight.1, "none" = off).
#pragma once

#include "hal/Display.h"
#include "hal/Platform.h"

#include <cstdint>
#include <memory>
#include <string>

namespace platform::imx6
{
class Imx6Display final : public hal::Display
{
public:
    explicit Imx6Display(const hal::PlatformSettings& settings);
    ~Imx6Display() override;
    Imx6Display(const Imx6Display&) = delete;
    Imx6Display& operator= (const Imx6Display&) = delete;

    hal::DisplayMode mode() const noexcept override { return {size_, 60.0}; }
    base::Result<std::unique_ptr<hal::RenderSurface>> createSurface(hal::RenderBackend backend) override;
    void setBacklight(float level01) override;
    void restore() noexcept override;

    bool hasBacklight() const noexcept { return backlightMax_ > 0; }
    std::string describe() const;

private:
    base::Result<std::unique_ptr<hal::RenderSurface>> createGles2();
    base::Result<std::unique_ptr<hal::RenderSurface>> createSoft();

    std::string fbDevice_, backlightDir_, note_;
    int fb_ = -1; // kept open for restore()
    hal::Size size_ {800, 480};
    int backlightMax_ = 0;
    float level_ = 1.0f;
};
} // namespace platform::imx6
