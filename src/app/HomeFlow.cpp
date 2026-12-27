// Home's part of keeping a set moving: STRIP HOLD and its drop, catching a phrase with every pad full, and the takes
// MAIN has heard for long. What decides is in app/DropGate.h, app/Wear.h and engine/Groove.h.
#include "app/Home.h"
#include "app/SnapshotMap.h"
#include "app/TakeNotice.h"

#include "base/Log.h"
#include "engine/Engine.h"
#include "gui/screens/home/GrooveView.h"
#include "gui/screens/home/HomeLayout.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdio>

namespace app
{
void Home::stripHold()
{
    if (gate_.on())
        drop();
    else
    {
        gate_.open();
        APP_LOG_INFO("takes", "HOLD on");
    }
}

// Only what is still there as it was pressed goes with the drop
void Home::checkHold()
{
    if (! gate_.on())
        return;
    std::array<std::uint32_t, DropGate::kPads> ids{};
    for (std::size_t i = 0; i < ids.size(); ++i)
        ids[i] = snap_.takes[i].id;
    const int stacked = gate_.stack().snapshot;
    const DropStack left =
        gate_.leaveChanged(ids, stacked < 0 ? nullptr : steps_.snapshots().at(static_cast<std::size_t>(stacked)));
    if (left.snapshot >= 0)
        notify("SNAPSHOT " + std::to_string(left.snapshot + 1) + " CHANGED: OUT OF THE DROP");
    if (left.pads != 0)
        notify("TAKE " + std::to_string(std::countr_zero(left.pads) + 1) + " CHANGED: OUT OF THE DROP");
    if (left != DropStack{})
        APP_LOG_INFO("takes", "HOLD lets go of pads %04x, snapshot %d", static_cast<unsigned>(left.pads),
                     left.snapshot + 1);
}

void Home::endHold()
{
    if (gate_.on())
    {
        APP_LOG_INFO("takes", "HOLD off");
        stripFx_.end();
    }
    (void)gate_.close();
    sendMainFx();
}

// Where a pad is headed: a drop that has not landed yet counts
bool Home::headedToMain(const engine::TakeInfo& t) noexcept
{
    return t.onMain ? ! t.stopWait : t.startWait;
}

// The pads and MAIN's effect are one command, so they land on the same frame
void Home::drop()
{
    checkHold();
    // A snapshot that cannot switch in now, while a take records for one, waits on with the rest
    if (const int stacked = gate_.stack().snapshot; stacked >= 0 && ! snapshotReady(stacked))
    {
        APP_LOG_INFO("takes", "HOLD stays on, snapshot %d cannot switch in", stacked + 1);
        return;
    }
    const engine::FxSlot was = mainFxNow();
    const bool played = mainFxPlays();
    const DropStack stack = gate_.close();
    const bool fxChanges = stack.fxOff || stripFx_.playing();
    stripFx_.end();
    mainFxOn_ = mainFxOn_ && ! stack.fxOff;
    if (stack.pads == 0 && stack.snapshot < 0 && ! fxChanges)
    {
        APP_LOG_INFO("takes", "HOLD off");
        return;
    }
    if (played && fxChanges)
        leavingFx_ = was;
    if (stack.snapshot >= 0 && arm(stack.snapshot, true))
    {
        APP_LOG_INFO("takes", "DROP with snapshot %d", stack.snapshot + 1);
        return;
    }
    engine::TakeCommand c = mainFxCommand(engine::TakeCommand::Kind::Drop);
    for (std::size_t i = 0; i < snap_.takes.size(); ++i)
    {
        const std::uint32_t bit = 1u << i;
        const auto& t = snap_.takes[i];
        // One that went where it was going meanwhile, or whose take is gone, stays as it is
        if ((stack.pads & bit) != 0 && t.state == engine::TakeState::Playing && ! t.clearing && ! t.switching &&
            headedToMain(t) != ((stack.main & bit) != 0))
            c.pads |= bit;
    }
    if (! engine_.send(c))
    {
        notify("TOO MANY PRESSES AT ONCE");
        mainFxSent_ = false; // the effect ends all the same
    }
    APP_LOG_INFO("takes", "DROP with pads %04x", static_cast<unsigned>(c.pads));
}

// What MAIN's effect is now: the strip's height takes the place of FX LEVEL while it plays, and until a drop lands
// the effect is as it was
bool Home::mainFxPlays() const noexcept
{
    return mainFxOn_ || stripFx_.playing() || leavingFx_.type != engine::FxType::None;
}

engine::FxSlot Home::mainFxNow() const noexcept
{
    if (leavingFx_.type != engine::FxType::None && ! stripFx_.playing())
        return leavingFx_;
    engine::FxSlot fx = mainFx_.chosen();
    if (stripFx_.playing())
        fx.value[engine::kFxAmount] = static_cast<std::int16_t>(stripFx_.percent());
    return fx;
}

engine::TakeCommand Home::mainFxCommand(engine::TakeCommand::Kind kind) const noexcept
{
    engine::TakeCommand c;
    c.kind = kind;
    c.fx = mainFx_.chosen();
    if (stripFx_.playing())
        c.fx.value[engine::kFxAmount] = static_cast<std::int16_t>(stripFx_.percent());
    c.fxOn = mainFxOn_ || stripFx_.playing();
    return c;
}

void Home::fillGate()
{
    auto& v = view_.gate;
    v.on = gate_.on();
    v.dropping = snap_.dropping;
    v.snapshot = gate_.stack().snapshot;
    const auto fx = mainFxNow();
    auto& m = view_.mainFx;
    m.name = engine::fxDef(fx.type).name;
    m.percent = fx.value[engine::kFxAmount];
    m.on = mainFxPlays();
    m.leaving = mainFxLeaves();
    for (std::size_t i = 0; i < view_.takes.cells.size(); ++i)
        view_.takes.cells[i].stacked = (gate_.stack().pads & (1u << i)) != 0;
}

void Home::fillSnapshots()
{
    auto& v = view_.snapshots;
    static_assert(gui::home::SnapshotsView::kKeys == kSnapshotsPerPage);
    static_assert(gui::home::SnapshotsView::kPages == kSnapshotPages);
    v = {};
    v.page = snapshotPage_;
    v.current = scene_;
    v.armed = gate_.stack().snapshot;
    v.drops = v.armed >= 0;
    if (! v.drops && switching() && switchFor_ == SwitchFor::Snapshot && waiting_.index >= 0)
    {
        v.armed = scene_;
        v.current = waiting_.scene;
        for (const auto& t : snap_.takes)
            v.waitBeats = std::max(v.waitBeats, t.switchBeats);
    }
    const auto& all = steps_.snapshots();
    for (std::size_t i = 0; i < all.size(); ++i)
        if (all[i] != nullptr)
            v.any[i / kSnapshotsPerPage] = true;
    for (std::size_t key = 0; key < v.cells.size(); ++key)
        if (const auto& snapshot = all[static_cast<std::size_t>(snapshotPage_ * kSnapshotsPerPage) + key])
            v.cells[key] = snapshotCell(*snapshot, snap_.takes);
}

int Home::reusable() const
{
    std::uint32_t stored = 0, kept = gate_.stack().pads;
    for (std::size_t i = 0; i < snap_.takes.size(); ++i)
    {
        const std::uint32_t bit = 1u << i;
        for (const auto& s : steps_.snapshots())
            if (s != nullptr && ! s->pads[i].empty() && s->pads[i].id == snap_.takes[i].id)
                stored |= bit;
        if (recordedFrom(static_cast<int>(i)) || applying(static_cast<int>(i), snap_))
            kept |= bit;
    }
    return padToReuse(snap_.takes, page_, wear_, stored, kept);
}

void Home::recRetro()
{
    if (gui::home::internalInput(picked_))
    {
        notify("RETRO TAKES ARE FROM LINE IN");
        return;
    }
    if (const RecAct a = recAct(snap_.takes, -1, page_); a.slot >= 0)
    {
        if (record(a.slot, true))
            view_.takes.selected = a.slot;
        return;
    }
    const int slot = reusable();
    if (slot < 0)
    {
        notify("NO PAD CAN GIVE WAY");
        return;
    }
    if (again(slot, engine::TakeCommand::Kind::Retro, true))
    {
        view_.takes.selected = slot;
        notify("RETRO OVER TAKE " + std::to_string(slot + 1));
        APP_LOG_INFO("takes", "TAKE %d gives way to a retro take", slot + 1);
    }
}

void Home::wear(double nowMs)
{
    const double ms = lastFrameMs_ < 0 ? 0 : std::clamp(nowMs - lastFrameMs_, 0.0, 1000.0);
    const bool plays = view_.transport.state == gui::home::TransportView::State::Playing;
    const auto beats = static_cast<float>(plays && masterBeats_.valid ? ms / 60000.0 * masterBeats_.bpm : 0);
    const auto inBar = static_cast<float>(fxNow(nowMs).beat);
    for (int i = 0; i < engine::kTakes; ++i)
    {
        const auto k = static_cast<std::size_t>(i);
        const auto& t = snap_.takes[k];
        if (applying(i, snap_)) // its controls are ahead of what plays
            continue;
        const bool there = t.state == engine::TakeState::Playing && ! t.clearing;
        const Wear::Heard heard = there ? Wear::Heard{t.id, t.groove, controls_[k].stems} : Wear::Heard{};
        // In CUE the room hears MAIN's loop, not this
        wear_.update(i, heard, t.onMain && view_.cue != gui::home::Cue::On && plays && masterBeats_.valid, beats,
                     inBar);
        view_.takes.cells[k].heardBars = static_cast<int>(wear_.beats(i) / 4);
        view_.takes.cells[k].stale = wear_.stale(i);
    }
}

void Home::pickSnapshotPage(int page)
{
    setSnapshotPage(page);
    stepHolds_.spend(stepHolds_.down());
    const int first = page * kSnapshotsPerPage + 1;
    notify("STEPS: SNAPSHOTS " + std::to_string(first) + " TO " + std::to_string(first + kSnapshotsPerPage - 1));
    APP_LOG_INFO("app", "SNAPSHOT PAGE %d", page + 1);
}

void Home::copyPad(int from, int to)
{
    holds_.spend(from);
    if (! canStep("COPY"))
        return;
    const Session was = steps_.current();
    const auto& take = was.at(static_cast<std::size_t>(from));
    if (take.empty())
    {
        notify("TAKE " + std::to_string(from + 1) + " IS GONE, NOTHING COPIED");
        return;
    }
    Session with = was;
    auto& copy = with.at(static_cast<std::size_t>(to));
    copy = take;
    copy.id = snap_.lastId + 1 == 0 ? 1 : snap_.lastId + 1; // no take records, so none is given it meanwhile
    apply(was, with, true);
    if (! applying(to, snap_)) // it did not go, and says so
        return;
    view_.takes.selected = to;
    if (recSlot_ == to)
        recSlot_ = -1;
    notify("TAKE " + std::to_string(from + 1) + " COPIED TO " + std::to_string(to + 1));
    APP_LOG_INFO("takes", "TAKE %d copied to %d", from + 1, to + 1);
}

void Home::vary(double nowMs)
{
    std::uint32_t among = 0;
    for (std::size_t i = 0; i < snap_.takes.size(); ++i)
        if (const auto& t = snap_.takes[i]; t.state == engine::TakeState::Playing && ! t.clearing && ! t.switching &&
                                            t.onMain && ! t.stopWait && view_.takes.cells[i].markerBeats > 0)
            among |= 1u << i;
    const int slot = wear_.most(among);
    if (slot < 0)
    {
        notify("NO TAKE ON MAIN TO VARY");
        return;
    }
    if (switchWaits(slot))
        return;
    varyRoll_ = varyRoll_ * 1664525u + 1013904223u + static_cast<std::uint32_t>(nowMs);
    const engine::Groove was = shownControls(slot).groove, to = engine::varied(was, varyRoll_ >> 8);
    setGroove(slot, kVaryEdit, to);
    view_.takes.selected = slot;
    for (std::size_t row = 0; row < to.pick.size(); ++row)
        if (to.pick[row] != 0 && to.pick[row] != was.pick[row])
            notify("TAKE " + std::to_string(slot + 1) + ": " + gui::home::kGrooveLook[row].name + " " +
                   std::to_string(to.pick[row]));
    APP_LOG_INFO("takes", "TAKE %d varied", slot + 1);
}
} // namespace app
