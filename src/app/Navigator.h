// Which page the screen shows, and the panel keys that move between them: BACK goes to the page shown before, HOME
// closes the pages over the mode's layout. A page's key opens it, and pressed again it shows the layout. Only the key
// of the page on the screen is lit. SHIFT + BACK still quits, in Home. The way back is kept by app/Pages.h. UI thread.
#pragma once

#include "app/Pages.h"
#include "hal/Controls.h"
#include "surface/LampRules.h"

namespace app
{
class Home;
class ProjectPage;
class ScenePage;
class SettingsPage;

class Navigator
{
public:
    Navigator(Home& home, SettingsPage& settings, ProjectPage& project, ScenePage& scene)
        : home_(home), settings_(settings), project_(project), scene_(scene)
    {
    }

    // A panel event the settings page did not take. True when it was a page's.
    bool control(const hal::ControlEvent& e, double nowMs);
    void inputLost() noexcept;
    // Once per frame, after the pages': notes the page shown
    void frame() { history_.seen(current()); }
    Page current() const;
    // Home's lamps are in `f`: the page keys' become those of the page shown
    void lamps(surface::LampFrame& f) const;
    bool shiftHeld() const noexcept { return shift_; }

private:
    void show(const Page& p);
    void back();
    void toggle(PageKind kind);

    Home& home_;
    SettingsPage& settings_;
    ProjectPage& project_;
    ScenePage& scene_;
    PageHistory history_;
    bool shift_ = false;
};
} // namespace app
