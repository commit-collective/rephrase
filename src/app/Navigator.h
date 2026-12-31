// Which page the screen shows, and the panel keys that move between them: BACK goes to the page shown before, HOME
// closes every page, SAMPLING and the start page for the layout picked last, and SHIFT + HOME opens the start page. A
// page's key opens it, and pressed again it shows the layout. Only the key of the page on the screen is lit. SHIFT +
// BACK still quits, in Home. The way back is kept by app/Pages.h. UI thread.
#pragma once

#include "app/Pages.h"
#include "hal/Controls.h"
#include "surface/LampRules.h"

namespace app
{
class Home;
class LibraryPage;
class ProjectPage;
class SnapshotsPage;
class SettingsPage;

class Navigator
{
public:
    Navigator(Home& home, SettingsPage& settings, ProjectPage& project, SnapshotsPage& snapshots, LibraryPage& library)
        : home_(home), settings_(settings), project_(project), snapshots_(snapshots), library_(library)
    {
    }

    // A panel event the settings page did not take. True when it was a page's.
    bool control(const hal::ControlEvent& e, double nowMs);
    // A touch on Home's screen. True when it opened a page.
    bool touch(int x, int y);
    // A page picked by name: a view or SAMPLING, or a page over the layout there is
    void open(const Page& p);
    void inputLost() noexcept;
    // Once per frame, after the pages': notes the page shown
    void frame();
    Page current() const;
    // Home's lamps are in `f`: the page keys' become those of the page shown
    void lamps(surface::LampFrame& f) const;
    bool shiftHeld() const noexcept { return shift_; }

private:
    void show(const Page& p);
    void back();
    void home();
    void toggle(PageKind kind);
    bool picksTrack() const;

    Home& home_;
    SettingsPage& settings_;
    ProjectPage& project_;
    SnapshotsPage& snapshots_;
    LibraryPage& library_;
    PageHistory history_;
    bool shift_ = false;
};
} // namespace app
