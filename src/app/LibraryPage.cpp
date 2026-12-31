#include "app/LibraryPage.h"

#include "app/Home.h"
#include "base/Log.h"
#include "gui/screens/library/LibraryLayout.h"
#include "link/Link.h"

#include <algorithm>
#include <cstdio>

namespace app
{
namespace
{
using State = prolink::TitleAnswer::State;

std::string driveName(const prolink::Drive& d, int deck)
{
    if (d == prolink::kOwnStick)
        return "STICK";
    return "DECK " + std::to_string(deck) + (d.slot == 2 ? " SD" : " USB");
}
} // namespace

void LibraryPage::open()
{
    if (open_)
        return;
    open_ = true;
    loaded_ = false;
    findDrives();
    if (driveIndex() < 0)
        drive_ = {};
    if (drive_ == prolink::Drive{} && ! drives_.empty())
        choose(0);
    else if (! drives_.empty())
        readDrive(drive_); // it may have changed since
    APP_LOG_INFO("app", "LIBRARY open, %zu drives", drives_.size());
    fill();
}

void LibraryPage::close()
{
    if (! open_)
        return;
    open_ = false;
    APP_LOG_INFO("app", "LIBRARY closed");
}

// The decks' drives first, then the stick
void LibraryPage::findDrives()
{
    drives_ = home_.deckDrives();
    if (link_ != nullptr && ! link_->titles().stick.empty())
        drives_.push_back(prolink::kOwnStick);
}

int LibraryPage::driveIndex() const noexcept
{
    const auto it = std::find(drives_.begin(), drives_.end(), drive_);
    return it != drives_.end() ? static_cast<int>(it - drives_.begin()) : -1;
}

void LibraryPage::readDrive(const prolink::Drive& drive)
{
    if (link_ != nullptr)
        link_->titles().wantList(home_.linkAddress(), drive);
}

int LibraryPage::sideRows() const noexcept
{
    return static_cast<int>(drives_.size() + (listing_ ? listing_->playlists.size() : 0));
}

int LibraryPage::chosenSide() const noexcept
{
    const int drive = driveIndex();
    return drive < 0 ? -1 : drive + 1 + playlist_;
}

// The rows: the drives, with the playlists of the one listed under it
void LibraryPage::choose(int side)
{
    side = std::clamp(side, 0, std::max(sideRows() - 1, 0));
    const int drive = driveIndex(), lists = listing_ ? static_cast<int>(listing_->playlists.size()) : 0;
    if (drives_.empty() || (drive >= 0 && side == chosenSide()))
        return;
    focus_ = top_ = 0;
    if (drive >= 0 && side >= drive && side <= drive + lists)
    {
        playlist_ = side - drive - 1;
        return;
    }
    const int other = drive >= 0 && side > drive ? side - lists : side;
    drive_ = drives_[static_cast<std::size_t>(other)];
    listing_.reset();
    playlist_ = -1;
    readDrive(drive_);
}

std::size_t LibraryPage::trackCount() const noexcept
{
    if (! listing_)
        return 0;
    return playlist_ < 0 ? listing_->tracks.size()
                         : listing_->playlists[static_cast<std::size_t>(playlist_)].tracks.size();
}

const prolink::ListedTrack* LibraryPage::trackAt(int row) const noexcept
{
    if (row < 0 || static_cast<std::size_t>(row) >= trackCount())
        return nullptr;
    auto n = static_cast<std::size_t>(row);
    if (playlist_ >= 0)
        n = listing_->playlists[static_cast<std::size_t>(playlist_)].tracks[n];
    return n < listing_->tracks.size() ? &listing_->tracks[n] : nullptr;
}

void LibraryPage::load(int row)
{
    const auto* t = trackAt(row);
    if (t == nullptr)
        return;
    focus_ = row;
    loaded_ = home_.loadTrack({{drive_.player, drive_.slot, t->id}, t->title, t->artist});
}

bool LibraryPage::control(const hal::ControlEvent& e, bool shift)
{
    using K = hal::ControlEvent::Kind;
    using C = hal::Control;
    if (! open_)
        return false;
    if (e.control == C::Selector && e.kind == K::Turn)
    {
        if (shift)
            choose(chosenSide() + e.value);
        else
            focus_ = std::clamp(focus_ + e.value, 0, std::max(static_cast<int>(trackCount()) - 1, 0));
    }
    else if (e.control == C::SelectorPush)
    {
        if (e.kind == K::Press)
            load(focus_);
    }
    else
        return false;
    return true;
}

bool LibraryPage::touch(int x, int y)
{
    if (const int side = gui::library::sideAt(view_, x, y); side >= 0)
    {
        if (side == chosenSide() && playlist_ < 0)
            readDrive(drive_); // the drive again: read it anew
        choose(side);
    }
    else if (const int track = gui::library::trackAt(view_, x, y); track >= 0)
        load(track);
    else if (const int at = gui::library::barAt(view_, x, y); at >= 0)
        focus_ = at;
    else
        return false;
    return true;
}

void LibraryPage::frame()
{
    findDrives();
    if (driveIndex() < 0) // it left with its player
    {
        listing_.reset();
        drive_ = {};
        playlist_ = -1;
        choose(0);
    }
    fill();
}

void LibraryPage::fill()
{
    using namespace gui::library;
    auto& v = view_;
    v = {};
    const auto answer = link_ != nullptr ? link_->titles().list() : prolink::ListAnswer{};
    if (drives_.empty())
        v.status = "NO DRIVE IN REACH";
    else if (answer.drive == drive_)
    {
        if (answer.listing && answer.listing != listing_)
        {
            listing_ = answer.listing;
            if (playlist_ >= static_cast<int>(listing_->playlists.size()))
                playlist_ = -1;
        }
        if (answer.state == State::Reading)
            v.status = "READING THE DRIVE";
        else if (answer.state == State::Failed)
            v.status = "NO REKORDBOX LIBRARY READ FROM IT";
    }

    v.count = static_cast<int>(trackCount());
    focus_ = std::clamp(focus_, 0, std::max(v.count - 1, 0));
    v.focus = focus_;
    v.top = top_ = topFor(top_, focus_, v.count);
    v.total = v.count == 0 ? "" : std::to_string(v.count) + (v.count == 1 ? " TRACK" : " TRACKS");
    const auto& loaded = home_.listedKey();
    for (int i = 0; i < std::min(kVisibleRows, v.count - v.top); ++i)
    {
        const auto* t = trackAt(v.top + i);
        if (t == nullptr)
            continue;
        TrackRow& r = v.tracks.emplace_back();
        r.title = t->title;
        r.artist = t->artist;
        char text[32];
        if (t->bpm > 0)
        {
            std::snprintf(text, sizeof text, "%.1f", t->bpm);
            r.bpm = text;
        }
        const unsigned s = t->durationMs / 1000;
        std::snprintf(text, sizeof text, "%u:%02u", s / 60, s % 60);
        r.length = text;
        r.loaded = loaded == prolink::TrackKey{drive_.player, drive_.slot, t->id};
    }

    v.sideCount = sideRows();
    v.sideTop = sideTop_ = topFor(sideTop_, chosenSide(), v.sideCount);
    const int drive = driveIndex(), lists = v.sideCount - static_cast<int>(drives_.size());
    for (int i = v.sideTop; i < std::min(v.sideTop + kVisibleRows, v.sideCount); ++i)
    {
        SideRow& r = v.side.emplace_back();
        r.chosen = i == chosenSide();
        if (i > drive && i <= drive + lists)
        {
            const auto& p = listing_->playlists[static_cast<std::size_t>(i - drive - 1)];
            r.name = p.name;
            r.indent = std::min(p.depth, 3);
            continue;
        }
        const auto& d = drives_[static_cast<std::size_t>(i > drive ? i - lists : i)];
        r.drive = true;
        r.name = driveName(d, home_.deckOf(d));
    }
}
} // namespace app
