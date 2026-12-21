// The PROJECT page: SAVE NEW, then the saved sessions, newest first. The browse knob picks one and a push saves or
// loads it. The pads and the other controls still play while it is open. UI thread.
#pragma once

#include "app/DeleteHolds.h"
#include "gui/screens/list/ListView.h"
#include "hal/Controls.h"

namespace app
{
class Home;

class ProjectPage
{
public:
    explicit ProjectPage(Home& home) : home_(home) {}

    bool isOpen() const noexcept { return open_; }
    void open();
    void close();
    // A panel event, `shift` whether SHIFT is held. True when the page took it: the browse knob, while open.
    bool control(const hal::ControlEvent& e, bool shift, double nowMs);
    void cancelHold() noexcept { holds_.cancel(); } // SHIFT let go, or panel events lost
    void frame(double nowMs);                       // once per frame while open: the list and what is going on
    const gui::list::ListView& view() const noexcept { return view_; }

private:
    void focus(int row);

    Home& home_;
    gui::list::ListView view_;
    bool open_ = false;
    int focusNumber_ = 0;  // the session in focus, 0 for SAVE NEW: it stays in focus when the list changes
    DeleteHolds<1> holds_; // SHIFT + the push held on a session: deleted after a second
    bool holding_ = false; // whether the hold note shows
};
} // namespace app
