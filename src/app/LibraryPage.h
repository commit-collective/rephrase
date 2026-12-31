// The LIBRARY page: the tracks of the drives in reach, the players' and this unit's own stick, for one to be sampled
// with no deck playing it (Home::loadTrack). The browse knob goes through the tracks, with SHIFT through the drives and
// the playlists of the one chosen. A push or a touch puts the track on INPUT. The pads and the other controls still
// play while it is open. UI thread.
#pragma once

#include "gui/screens/library/LibraryView.h"
#include "hal/Controls.h"
#include "link/Titles.h"

#include <memory>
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
    bool touch(int x, int y); // false when there is nothing of the page's there
    void frame();             // once per frame while open
    bool takeLoaded() noexcept { return std::exchange(loaded_, false); } // a track went to INPUT
    const gui::library::LibraryView& view() const noexcept { return view_; }

private:
    void findDrives();
    void readDrive(const prolink::Drive& drive);
    void choose(int side); // of the rows at the left
    int chosenSide() const noexcept;
    int sideRows() const noexcept;
    int driveIndex() const noexcept;
    std::size_t trackCount() const noexcept;
    const prolink::ListedTrack* trackAt(int row) const noexcept;
    void load(int row);
    void fill();

    Home& home_;
    prolink::Link* link_;
    bool open_ = false, loaded_ = false;
    std::vector<prolink::Drive> drives_;
    prolink::Drive drive_{};                          // the one listed
    std::shared_ptr<const prolink::Listing> listing_; // its tracks, none while they are read
    int playlist_ = -1;                               // of its playlists, -1 for every track
    int focus_ = 0, top_ = 0, sideTop_ = 0;
    gui::library::LibraryView view_;
};
} // namespace app
