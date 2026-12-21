// Which page the screen shows, and the panel keys that move between them: BACK goes to the page shown before, HOME
// closes the pages over the mode's layout, PROJECT opens or closes the PROJECT page. SHIFT + BACK still quits, in
// Home. The way back is kept by app/Pages.h. UI thread.
#pragma once

#include "app/Pages.h"
#include "hal/Controls.h"

namespace app
{
class Home;
class ProjectPage;
class SettingsPage;

class Navigator
{
public:
    Navigator(Home& home, SettingsPage& settings, ProjectPage& project)
        : home_(home), settings_(settings), project_(project)
    {
    }

    // A panel event the settings page did not take. True when it was a page's.
    bool control(const hal::ControlEvent& e);
    void inputLost() noexcept { shift_ = false; }
    // Once per frame, after the pages': notes the page shown
    void frame() { history_.seen(current()); }
    Page current() const;

private:
    void show(const Page& p);
    void back();

    Home& home_;
    SettingsPage& settings_;
    ProjectPage& project_;
    PageHistory history_;
    bool shift_ = false;
};
} // namespace app
