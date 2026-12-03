// The home screen's behaviour: the LINE IN meter's ballistics, quitting, and the lamps, which stay off. UI thread.
//
//   SHIFT + BACK  quit to the boot menu. POWER (handled by Main) is the boot menu's standby
#pragma once

#include "gui/screens/home/HomeView.h"
#include "hal/Controls.h"
#include "surface/LampRules.h"

#include <array>
#include <string>

namespace engine
{
class Engine;
}

namespace app
{
class Home
{
public:
    explicit Home(engine::Engine& engine);

    void control(const hal::ControlEvent& e, double nowMs);
    void frame(double nowMs); // once per frame: reads the engine's peaks into the view
    void lamps(surface::LampFrame& f) const { f = {}; }

    const gui::home::HomeView& view() const noexcept { return view_; }
    bool quitRequested() const noexcept { return quit_; }
    void setStatus(std::string status) { view_.status = std::move(status); }
    void notify(std::string text) { view_.note = std::move(text); }

private:
    engine::Engine& engine_;
    gui::home::HomeView view_;
    std::array<double, 2> peakAt_ {};
    double lastFrameMs_ = -1;
    bool shift_ = false, quit_ = false;
};
} // namespace app
