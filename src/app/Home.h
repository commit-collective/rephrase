// The home screen's behaviour: the player it follows on Pro DJ Link, the LINE IN meter's ballistics, quitting, and the
// lamps, which stay off. UI thread.
//
//   SELECT (turn)  the player to follow: AUTO (the tempo master), then each player on the link by number
//   SHIFT + BACK   quit to the boot menu. POWER (handled by Main) is the boot menu's standby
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

namespace prolink
{
class Link;
}

namespace app
{
class Home
{
public:
    // `link` is null when the app is not on Pro DJ Link.
    Home(engine::Engine& engine, prolink::Link* link);

    void control(const hal::ControlEvent& e, double nowMs);
    void frame(double nowMs); // once per frame: reads the engine's peaks and the link into the view
    void lamps(surface::LampFrame& f) const { f = {}; }

    const gui::home::HomeView& view() const noexcept { return view_; }
    bool quitRequested() const noexcept { return quit_; }
    void setStatus(std::string status) { view_.status = std::move(status); }
    void notify(std::string text) { view_.note = std::move(text); }

private:
    void pick(int steps);
    void readLink();

    engine::Engine& engine_;
    prolink::Link* link_;
    gui::home::HomeView view_;
    std::array<double, 2> peakAt_ {};
    double lastFrameMs_ = -1;
    int picked_ = 0; // the player picked with SELECT, 0 for AUTO
    bool shift_ = false, quit_ = false;
};
} // namespace app
