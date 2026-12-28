// The SNAPSHOTS page: a page of the step keys' snapshots as cards. The browse knob or a touch picks one, and its push
// or the buttons under the cards do what the snapshot's step key does (Home::stepDown). The pads, the step keys and
// the other controls still play while it is open. UI thread.
#pragma once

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
    bool touch(int x, int y, double nowMs); // false when there is nothing of the page's there
    void frame();                           // once per frame while open
    int focus() const noexcept;             // the card in focus, 0 to 15

private:
    Home& home_;
    bool open_ = false;
    int focus_ = 0;   // of all the snapshots
    int page_ = 0;    // the step keys' page as this one last had it
    int pushed_ = -1; // the snapshot the push went down on, for its release
};
} // namespace app
