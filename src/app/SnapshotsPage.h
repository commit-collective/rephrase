// The snapshots page: the 64 of them, what each holds and the one armed last. The browse knob picks one and its push
// does what the snapshot's step key does (Home::stepDown). The pads and the other controls still play while it is
// open. UI thread.
#pragma once

#include "gui/screens/list/ListView.h"
#include "hal/Controls.h"

namespace app
{
class Home;

class SnapshotsPage
{
public:
    explicit SnapshotsPage(Home& home) : home_(home) {}

    bool isOpen() const noexcept { return open_; }
    void open();
    void close();
    // A panel event, `shift` whether SHIFT is held. True when the page took it: the browse knob, while open.
    bool control(const hal::ControlEvent& e, bool shift, double nowMs);
    void frame(); // once per frame while open
    const gui::list::ListView& view() const noexcept { return view_; }

private:
    Home& home_;
    gui::list::ListView view_;
    bool open_ = false;
    int page_ = 0;    // the step keys' page as the list last had it
    int pushed_ = -1; // the snapshot the push went down on, for its release
};
} // namespace app
