// The LIBRARY page: the tracks of the drives in reach, the players' and this unit's own stick, for one to be sampled
// with no deck playing it (Home::loadTrack). The browse knob, its push and BACK go through the drives, the playlists
// and the tracks (app/LibraryTree.h), and a push or a touch on a track puts it on INPUT. SEARCH opens the on-screen
// keyboard. The place is kept for the next time. The pads and the other controls still play while it is open. UI
// thread.
#pragma once

#include "app/LibraryTree.h"
#include "app/TextEntry.h"
#include "gui/screens/keyboard/KeyboardView.h"
#include "gui/screens/library/LibraryView.h"
#include "hal/Controls.h"

#include <optional>
#include <string>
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
    bool back();                          // closes the keyboard first. False when BACK leaves the page
    bool touch(int x, int y, bool shift); // false when there is nothing of the page's there
    void frame(double nowMs, bool shift); // once per frame while open
    bool takeLoaded() noexcept { return std::exchange(loaded_, false); } // a track went to INPUT
    const gui::library::LibraryView& view() const noexcept { return view_; }
    // The keyboard, in place of the lists while a search is typed, else null
    const gui::keyboard::KeyboardView* keyboard() const noexcept { return typing_ ? &keyboard_ : nullptr; }

private:
    void findDrives();
    void read(); // the open drive
    void act(LibraryTree::Push push);
    void typed(TextEntry::Outcome outcome);
    void fill();
    void fillTracks();
    void fillSide();
    void timeRow(double nowMs);
    std::string nameOf(const LibraryTree::Row& row) const;

    Home& home_;
    prolink::Link* link_;
    bool open_ = false, loaded_ = false;
    LibraryTree tree_;
    std::optional<TextEntry> typing_; // what to search for
    std::string before_;              // and the search it takes the place of
    gui::keyboard::KeyboardView keyboard_;
    std::vector<std::pair<prolink::Drive, std::string>> names_; // of the drives
    int top_ = 0, sideTop_ = 0;
    std::string on_;     // the row the browse knob is on
    double sinceMs_ = 0; // and since when
    gui::library::LibraryView view_;
};
} // namespace app
