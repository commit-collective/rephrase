#include "app/LibraryPage.h"

#include "app/Home.h"
#include "base/Log.h"
#include "gui/screens/library/LibraryLayout.h"
#include "link/Link.h"

#include <algorithm>
#include <cstdio>

namespace app
{
using State = prolink::TitleAnswer::State;
using Push = LibraryTree::Push;

void LibraryPage::open()
{
    if (open_)
        return;
    open_ = true;
    loaded_ = false;
    findDrives();
    if (tree_.isOpen())
        read(); // it may have changed since
    else if (names_.size() == 1)
        act(tree_.touchRow(0));
    APP_LOG_INFO("app", "LIBRARY open, %zu drives", names_.size());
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
    names_.clear();
    for (const auto& d : home_.deckDrives())
        names_.emplace_back(d.drive,
                            "DECK " + std::to_string(d.deck) + (d.drive.slot == prolink::kSdSlot ? " SD" : " USB"));
    if (link_ != nullptr && ! link_->titles().stick.empty())
        names_.emplace_back(prolink::kOwnStick, "STICK");
    std::vector<prolink::Drive> drives;
    drives.reserve(names_.size());
    for (const auto& [drive, name] : names_)
        drives.push_back(drive);
    tree_.setDrives(std::move(drives));
}

void LibraryPage::read()
{
    if (link_ != nullptr)
        link_->titles().wantList(home_.linkAddress(), tree_.opened());
}

void LibraryPage::act(Push push)
{
    if (push == Push::Read)
        read();
    else if (push == Push::Load)
        if (const auto* t = tree_.track(tree_.focus()); t != nullptr)
        {
            const auto& d = tree_.opened();
            loaded_ = home_.loadTrack({{d.player, d.slot, t->id}, t->title, t->artist});
        }
}

bool LibraryPage::control(const hal::ControlEvent& e, bool shift)
{
    using K = hal::ControlEvent::Kind;
    using C = hal::Control;
    if (! open_)
        return false;
    if (e.control == C::Selector && e.kind == K::Turn)
        tree_.turn(shift ? e.value * gui::library::kVisibleRows : e.value);
    else if (e.control == C::SelectorPush)
    {
        if (e.kind == K::Press)
            act(tree_.push());
    }
    else
        return false;
    return true;
}

bool LibraryPage::touch(int x, int y)
{
    if (const int side = gui::library::sideAt(view_, x, y); side >= 0)
        act(tree_.touchRow(side));
    else if (const int track = gui::library::trackAt(view_, x, y); track >= 0)
        act(tree_.touchTrack(track));
    else if (const int at = gui::library::barAt(view_, x, y); at >= 0)
        tree_.focusTrack(at);
    else
        return false;
    return true;
}

void LibraryPage::frame()
{
    findDrives();
    fill();
}

void LibraryPage::fill()
{
    auto& v = view_;
    v = {};
    const auto answer = link_ != nullptr && tree_.isOpen() ? link_->titles().list() : prolink::ListAnswer{};
    const bool its = tree_.isOpen() && answer.drive == tree_.opened();
    if (its)
        tree_.setListing(answer.listing);
    if (names_.empty())
        v.status = "NO DRIVE IN REACH";
    else if (its && answer.state == State::Reading)
        v.status = "READING THE DRIVE";
    else if (its && answer.state == State::Failed)
        v.status = "NO REKORDBOX LIBRARY READ FROM IT";
    v.inTracks = tree_.inTracks();
    fillSide();
    fillTracks();
    const bool inside = tree_.cursor() >= 0 && (tree_.onDrive() || tree_.onFolder());
    if (inside && ! v.side.empty() && ! tree_.unfolded(tree_.rows()[static_cast<std::size_t>(tree_.cursor())]))
        v.hint = "PRESS SELECT TO OPEN";
    else if (v.count == 0 && v.status.empty() && ! inside)
        v.hint = "NO TRACKS";
}

void LibraryPage::fillTracks()
{
    using namespace gui::library;
    auto& v = view_;
    v.count = tree_.count();
    v.focus = tree_.focus();
    v.top = top_ = topFor(top_, v.focus, v.count);
    v.total = v.count == 0 ? "" : std::to_string(v.count) + (v.count == 1 ? " TRACK" : " TRACKS");
    const auto& loaded = home_.listedKey();
    for (int i = 0; i < std::min(kVisibleRows, v.count - v.top); ++i)
    {
        TrackRow& r = v.tracks.emplace_back(); // one for each place, as the touches count them
        const auto* t = tree_.track(v.top + i);
        if (t == nullptr)
            continue;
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
        r.loaded = loaded == prolink::TrackKey{tree_.opened().player, tree_.opened().slot, t->id};
    }
}

void LibraryPage::fillSide()
{
    using namespace gui::library;
    auto& v = view_;
    const auto& rows = tree_.rows();
    v.sideCount = static_cast<int>(rows.size());
    v.sideTop = sideTop_ = topFor(sideTop_, tree_.cursor(), v.sideCount);
    for (int i = v.sideTop; i < std::min(v.sideTop + kVisibleRows, v.sideCount); ++i)
    {
        const auto& at = rows[static_cast<std::size_t>(i)];
        SideRow& r = v.side.emplace_back();
        r.chosen = i == tree_.cursor();
        if (at.entry == LibraryTree::kDrive)
        {
            r.drive = true;
            r.name =
                std::find_if(names_.begin(), names_.end(), [&](const auto& n) { return n.first == at.drive; })->second;
        }
        else if (at.entry == LibraryTree::kAll)
            r.name = "ALL TRACKS";
        else
        {
            r.name = tree_.list(at.entry).name;
            r.indent = std::min(tree_.list(at.entry).depth, 3);
        }
        const bool holds = r.drive || tree_.folder(at.entry);
        r.mark = ! holds ? SideRow::Mark::None : tree_.unfolded(at) ? SideRow::Mark::Open : SideRow::Mark::Closed;
        if (const int n = tree_.tracksOf(at); ! holds && n > 0)
            r.count = std::to_string(n);
    }
}
} // namespace app
