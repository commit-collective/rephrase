// The PROJECT page: SAVE NEW, then the saved sessions, newest first. The browse knob picks one and a push saves or
// loads it. The pads and the other controls still play while it is open. UI thread.
#pragma once

#include "gui/screens/project/ProjectView.h"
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
    // A panel event. True when the page took it: the browse knob, while open.
    bool control(const hal::ControlEvent& e);
    void frame(); // once per frame while open: the list and what is going on
    const gui::project::ProjectView& view() const noexcept { return view_; }

private:
    void focus(int row);

    Home& home_;
    gui::project::ProjectView view_;
    bool open_ = false;
    int focusNumber_ = 0; // the session in focus, 0 for SAVE NEW: it stays in focus when the list changes
};
} // namespace app
