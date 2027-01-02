// The LIBRARY page's place (app/LibraryTree.h): a push goes in, BACK goes out, and what a drive that leaves or is read
// again does to it.
#include "app/LibraryTree.h"

#include <cstdio>

namespace
{
int failures = 0;
#define CHECK(x)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (! (x))                                                                                                     \
        {                                                                                                              \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x);                                                   \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (0)

using Tree = app::LibraryTree;
using Push = Tree::Push;
const prolink::Drive usb{{169, 254, 1, 1}, 3}, sd{{169, 254, 1, 2}, 2}, stick = prolink::kOwnStick;

// Five tracks, then: HOUSE (folder) with DEEP and CLUB (folder) with LATE, and WARM UP
std::shared_ptr<prolink::Listing> listing()
{
    auto l = std::make_shared<prolink::Listing>();
    for (std::uint32_t i = 0; i < 5; ++i)
        l->tracks.push_back({100 + i, "T", "A", 120, 1000});
    l->playlists = {{"HOUSE", 0, true, {}},
                    {"DEEP", 1, false, {4, 2}},
                    {"CLUB", 1, true, {}},
                    {"LATE", 2, false, {1}},
                    {"WARM UP", 0, false, {}}};
    return l;
}

void inAndOut()
{
    Tree t;
    CHECK(t.rows().empty() && t.cursor() == -1 && t.push() == Push::None && ! t.back());
    t.setDrives({usb, sd, stick});
    CHECK(t.rows().size() == 3 && t.cursor() == 0 && t.onDrive() && ! t.isOpen());
    t.turn(1);
    CHECK(t.push() == Push::Read && t.opened() == sd); // on ALL TRACKS, whose list is not there yet
    CHECK(t.rows().size() == 5 && t.cursor() == 3 && t.count() == 0);
    CHECK(t.push() == Push::None && ! t.inTracks());
    t.setListing(listing());
    CHECK(t.rows().size() == 7 && t.count() == 5); // the folder is closed
    CHECK(t.push() == Push::None && t.inTracks());
    t.turn(3);
    CHECK(t.focus() == 3 && t.track(3)->id == 103 && t.push() == Push::Load);
    t.turn(9);
    CHECK(t.focus() == 4);
    CHECK(t.back() && ! t.inTracks() && t.cursor() == 3 && t.focus() == 4); // still shown where it was

    t.turn(1);
    CHECK(t.onFolder() && ! t.unfolded(t.rows()[4]) && t.count() == 0);
    CHECK(t.push() == Push::None && t.unfolded(t.rows()[4]) && t.rows().size() == 9);
    t.turn(1);
    CHECK(t.count() == 2 && t.track(0)->id == 104 && t.track(1)->id == 102 && t.focus() == 0);
    t.turn(1);
    CHECK(t.push() == Push::None && t.rows().size() == 10);
    t.turn(1);
    CHECK(t.list(t.rows()[static_cast<std::size_t>(t.cursor())].entry).name == "LATE");
    const auto path = t.path(); // the drive, HOUSE, CLUB, LATE
    CHECK(path.size() == 4 && path[0].entry == Tree::kDrive && path[1].entry == 0 && path[2].entry == 2 &&
          path[3].entry == 3);
    CHECK(t.back() && t.onFolder() && t.cursor() == 6); // CLUB
    CHECK(t.back() && t.cursor() == 4);                 // HOUSE
    CHECK(t.push() == Push::None && t.rows().size() == 7);
    CHECK(t.back() && t.onDrive() && t.cursor() == 1);
    CHECK(t.path().size() == 1);
    CHECK(! t.back()); // leaves the page
    t.turn(4);         // WARM UP, without tracks
    CHECK(t.push() == Push::None && ! t.inTracks());
    t.turn(1); // the stick: opening it closes the other
    CHECK(t.onDrive() && t.push() == Push::Read && t.opened() == stick && t.rows().size() == 5);
    CHECK(t.back() && t.push() == Push::None && ! t.isOpen() && t.rows().size() == 3);
}

void touches()
{
    Tree t;
    t.setDrives({usb});
    CHECK(t.touchRow(7) == Push::None && t.touchTrack(0) == Push::None);
    CHECK(t.touchRow(0) == Push::Read);
    t.setListing(listing());
    CHECK(t.touchTrack(2) == Push::Load && t.focus() == 2 && t.inTracks());
    CHECK(t.touchRow(3) == Push::None && t.rows().size() == 7 && ! t.inTracks()); // the folder opens
    CHECK(t.touchRow(4) == Push::None && t.inTracks() && t.count() == 2);
    t.focusTrack(1);
    CHECK(t.focus() == 1);
}

void changes()
{
    Tree t;
    t.setDrives({usb, sd});
    t.touchRow(0);
    t.setListing(listing());
    t.touchRow(3);
    t.touchRow(4);
    t.turn(1);
    t.setDrives({usb}); // the other one left
    t.setListing(listing());
    CHECK(t.inTracks() && t.count() == 2 && t.focus() == 1); // read again, as it was
    auto other = listing();
    other->playlists.pop_back();
    t.setListing(other);
    CHECK(! t.inTracks() && t.cursor() == 2 && t.count() == 5 && t.rows().size() == 4); // ALL TRACKS, folders closed
    auto none = std::make_shared<prolink::Listing>();
    t.touchTrack(1);
    t.setListing(none);
    CHECK(! t.inTracks() && t.count() == 0);
    t.setDrives({sd}); // the open one left
    CHECK(! t.isOpen() && t.onDrive() && t.cursor() == 0 && t.rows().size() == 1);
    t.setListing(listing()); // late
    CHECK(t.rows().size() == 1);
    t.setDrives({});
    CHECK(t.rows().empty() && t.cursor() == -1);
}

void searches()
{
    auto l = std::make_shared<prolink::Listing>();
    l->tracks = {{1, "Halo", "Beyonc\xC3\xA9", 120, 1000},
                 {2, "No Halo", "Some One", 120, 1000},
                 {3,
                  "STRA\xC3\x9F"
                  "E",
                  "\xC3\x98ne \xC3\xBF", 120, 1000}};
    l->playlists = {{"HOUSE", 0, false, {0}}};
    Tree t;
    t.setDrives({usb, sd});
    t.touchRow(0);
    CHECK(t.touchRow(1) == Push::None); // nothing to search yet
    t.setListing(l);
    CHECK(t.onSearch() && t.count() == 0 && t.push() == Push::Type);
    t.search("halo");
    CHECK(t.count() == 2 && t.track(1)->id == 2);
    t.search(" HALO  beyonce ");
    CHECK(t.count() == 1 && t.track(0)->id == 1);
    t.search("beyonc\xC3\x89");
    CHECK(t.found() == 1);
    t.search("strase one y");
    CHECK(t.count() == 1 && t.track(0)->id == 3);
    t.search("loso"); // not across the title and the artist
    CHECK(t.count() == 0);
    t.toFound();
    CHECK(t.onSearch() && ! t.inTracks()); // nothing found
    t.search("halo");
    t.toFound();
    t.turn(1);
    CHECK(t.inTracks() && t.push() == Push::Load && t.track(t.focus())->id == 2);
    // Read again, with a track less
    auto less = std::make_shared<prolink::Listing>(*l);
    less->tracks.pop_back();
    less->tracks.pop_back();
    t.setListing(less);
    CHECK(t.searched() == "halo" && t.count() == 1 && t.focus() == 0);
    CHECK(t.back() && t.onSearch() && t.push() == Push::Type); // another search
    CHECK(t.back() && t.onDrive());
    t.search(" ");
    CHECK(t.found() == 0);
    t.touchRow(static_cast<int>(t.rows().size()) - 1); // another drive
    CHECK(t.opened() == sd && t.searched().empty() && t.found() == 0);
}
} // namespace

int main()
{
    searches();
    inAndOut();
    touches();
    changes();
    if (failures == 0)
        std::puts("library tree: ok");
    return failures == 0 ? 0 : 1;
}
