// The SCENE page: the 16 snapshots, what each holds and the one armed last. The browse knob picks one, a push arms
// it and SHIFT + push stores the pads in it, as the step keys do. The pads and the other controls still play while
// it is open. UI thread.
#pragma once

#include "gui/screens/list/ListView.h"
#include "hal/Controls.h"

namespace app
{
class Home;

class ScenePage
{
public:
    explicit ScenePage(Home& home) : home_(home) {}

    bool isOpen() const noexcept { return open_; }
    void open();
    void close();
    // A panel event, `shift` whether SHIFT is held. True when the page took it: the browse knob, while open.
    bool control(const hal::ControlEvent& e, bool shift);
    void frame(); // once per frame while open
    const gui::list::ListView& view() const noexcept { return view_; }

private:
    Home& home_;
    gui::list::ListView view_;
    bool open_ = false;
};
} // namespace app
