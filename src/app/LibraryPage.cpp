#include "app/LibraryPage.h"

#include "app/Home.h"
#include "base/Log.h"
#include "gui/screens/keyboard/KeyboardLayout.h"
#include "gui/screens/library/LibraryLayout.h"
#include "link/Link.h"

#include <algorithm>
#include <cstdio>
#include <utility>

namespace app
{
namespace
{
std::string tracksText(int n)
{
    return std::to_string(n) + (n == 1 ? " TRACK" : " TRACKS");
}
} // namespace

using State = prolink::TitleAnswer::State;
using Push = LibraryTree::Push;

void LibraryPage::open()
{
    if (open_)
        return;
    open_ = true;
    on_.clear();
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
    (void)(typing_ && back());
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
    else if (push == Push::Type)
    {
        before_ = tree_.searched();
        typing_.emplace(before_);
        home_.notify({}); // an older message would sit under the keys
    }
    else if (push == Push::Load)
        if (const auto* t = tree_.track(tree_.focus()); t != nullptr)
        {
            const auto& d = tree_.opened();
            loaded_ = home_.loadTrack({{d.player, d.slot, t->id}, t->title, t->artist});
        }
}

// The tracks are searched as it is typed
void LibraryPage::typed(TextEntry::Outcome outcome)
{
    if (outcome == TextEntry::Outcome::Cancelled)
    {
        (void)back();
        return;
    }
    if (typing_->text() != tree_.searched())
        tree_.search(typing_->text());
    if (outcome == TextEntry::Outcome::Typing)
        return;
    typing_.reset();
    tree_.toFound();
}

bool LibraryPage::back()
{
    if (! typing_)
        return open_ && tree_.back();
    typing_.reset();
    tree_.search(before_);
    return true;
}

bool LibraryPage::control(const hal::ControlEvent& e, bool shift)
{
    using K = hal::ControlEvent::Kind;
    using C = hal::Control;
    if (! open_)
        return false;
    if (e.control == C::Selector && e.kind == K::Turn && typing_)
        typing_->turn(e.value);
    else if (e.control == C::Selector && e.kind == K::Turn)
        tree_.turn(shift ? e.value * gui::library::kVisibleRows : e.value);
    else if (e.control == C::SelectorPush)
    {
        if (e.kind == K::Press && typing_)
            typed(typing_->push(shift));
        else if (e.kind == K::Press)
            act(tree_.push());
    }
    else
        return false;
    return true;
}

bool LibraryPage::touch(int x, int y, bool shift)
{
    if (typing_)
    {
        const int key = gui::keyboard::keyAt(x, y);
        if (key >= 0)
            typed(typing_->press(key, shift));
        return key >= 0;
    }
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

void LibraryPage::frame(double nowMs, bool shift)
{
    findDrives();
    if (! tree_.isOpen())
        typing_.reset(); // its drive left
    fill();
    timeRow(nowMs);
    if (typing_)
        keyboard_ = typing_->view(typing_->text().empty() ? "SEARCH" : "SEARCH: " + tracksText(tree_.found()),
                                  "TITLE OR ARTIST", shift);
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
    else if (tree_.onSearch() && tree_.searched().empty() && v.status.empty())
        v.hint = "PRESS SELECT TO SEARCH";
    else if (v.count == 0 && v.status.empty() && ! inside)
        v.hint = "NO TRACKS";
}

// A name scrolls from its start when the browse knob comes to it
void LibraryPage::timeRow(double nowMs)
{
    const auto* t = tree_.inTracks() ? tree_.track(tree_.focus()) : nullptr;
    std::string on = tree_.inTracks() ? "T" + std::to_string(tree_.focus()) : "S" + std::to_string(tree_.cursor());
    on += t != nullptr ? t->title : view_.path.empty() ? std::string() : view_.path.back();
    if (on != on_)
    {
        on_ = std::move(on);
        sinceMs_ = nowMs;
    }
    view_.sinceMs = sinceMs_;
}

void LibraryPage::fillTracks()
{
    using namespace gui::library;
    auto& v = view_;
    v.count = tree_.count();
    v.focus = tree_.focus();
    v.top = top_ = topFor(top_, v.focus, v.count);
    v.total = v.count == 0 ? "" : tracksText(v.count);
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

std::string LibraryPage::nameOf(const LibraryTree::Row& row) const
{
    if (row.entry == LibraryTree::kDrive)
        return std::find_if(names_.begin(), names_.end(), [&](const auto& n) { return n.first == row.drive; })->second;
    if (row.entry == LibraryTree::kSearch)
        return tree_.searched().empty() ? "SEARCH" : "SEARCH: " + tree_.searched();
    if (row.entry == LibraryTree::kAll)
        return "ALL TRACKS";
    return tree_.list(row.entry).name;
}

void LibraryPage::fillSide()
{
    using namespace gui::library;
    auto& v = view_;
    const auto& rows = tree_.rows();
    v.sideCount = static_cast<int>(rows.size());
    for (const auto& at : tree_.path())
        v.path.push_back(nameOf(at));
    v.sideTop = sideTop_ = topFor(sideTop_, tree_.cursor(), v.sideCount);
    for (int i = v.sideTop; i < std::min(v.sideTop + kVisibleRows, v.sideCount); ++i)
    {
        const auto& at = rows[static_cast<std::size_t>(i)];
        SideRow& r = v.side.emplace_back();
        r.chosen = i == tree_.cursor();
        r.name = nameOf(at);
        r.drive = at.entry == LibraryTree::kDrive;
        if (at.entry >= 0)
            r.indent = std::min(tree_.list(at.entry).depth, 3);
        const bool holds = r.drive || tree_.folder(at.entry);
        r.mark = ! holds ? SideRow::Mark::None : tree_.unfolded(at) ? SideRow::Mark::Open : SideRow::Mark::Closed;
        if (const int n = tree_.tracksOf(at); ! holds && n > 0)
            r.count = std::to_string(n);
    }
}
} // namespace app
