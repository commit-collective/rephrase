// The LIBRARY page: the tracks of the drives in reach, the players' and this unit's own stick, for one to be sampled
// with no deck playing it (Home::loadTrack). The browse knob, its push and BACK go through the drives, the playlists
// and the tracks (app/LibraryTree.h), and a push or a touch on a track puts it on INPUT. The place is kept for the
// next time. The pads and the other controls still play while it is open. UI thread.
#pragma once

#include "app/LibraryTree.h"
#include "gui/screens/library/LibraryView.h"
#include "hal/Controls.h"

#include <utility>
#include <vector>

namespace prolink
{
class Link;
}

namespace app
{
class Home;

class LibraryPage
{
public:
    LibraryPage(Home& home, prolink::Link* link) : home_(home), link_(link) {} // no link: nothing to list

    bool isOpen() const noexcept { return open_; }
    void open();
    void close();
    // A panel event, `shift` whether SHIFT is held. True when the page took it: the browse knob, while open.
    bool control(const hal::ControlEvent& e, bool shift);
    bool back() noexcept { return open_ && tree_.back(); } // false when BACK leaves the page
    bool touch(int x, int y);                              // false when there is nothing of the page's there
    void frame();                                          // once per frame while open
    bool takeLoaded() noexcept { return std::exchange(loaded_, false); } // a track went to INPUT
    const gui::library::LibraryView& view() const noexcept { return view_; }

private:
    void findDrives();
    void read(); // the open drive
    void act(LibraryTree::Push push);
    void fill();
    void fillTracks();
    void fillSide();

    Home& home_;
    prolink::Link* link_;
    bool open_ = false, loaded_ = false;
    LibraryTree tree_;
    std::vector<std::pair<prolink::Drive, std::string>> names_; // of the drives
    int top_ = 0, sideTop_ = 0;
    gui::library::LibraryView view_;
};
} // namespace app
