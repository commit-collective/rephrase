// The PROJECT page: SAVE NEW, SAVE OVER for the session last loaded or saved, then the saved sessions, newest first.
// The browse knob picks one and a push saves or loads it. Saving over asks first. The pads and the other controls still
// play while it is open. UI thread.
#pragma once

#include "app/DeleteHolds.h"
#include "gui/screens/list/ListView.h"
#include "hal/Controls.h"

#include <vector>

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
    void touch(int x, int y, double nowMs);         // a tap on one of the question's choices takes it
    bool dismiss(double nowMs);                     // BACK: closes the question and stays. False when there is none
    void cancelHold() noexcept { holds_.cancel(); } // SHIFT let go, or panel events lost
    void frame(double nowMs);                       // once per frame while open: the list and what is going on
    const gui::list::ListView& view() const noexcept { return view_; }

private:
    static constexpr int kSaveNew = 0, kSaveOver = -1; // the rows that are not a session's
    int rowOf(int item) const;                         // -1 when it is not in the list
    void focus(int row);
    void push(bool shift, double nowMs);
    void answer(bool saveOver);

    Home& home_;
    gui::list::ListView view_;
    bool open_ = false;
    std::vector<int> items_; // the rows: kSaveNew, kSaveOver or a session's number
    int focused_ = kSaveNew; // the one in focus: it stays so when the list changes
    int asked_ = 0;          // the session the question is about saving over, 0 for no question
    bool saveOver_ = false;  // its choice in focus: CANCEL first
    DeleteHolds<1> holds_;   // SHIFT + the push held on a session: deleted after a second
    bool holding_ = false;   // whether the hold note shows
};
} // namespace app
