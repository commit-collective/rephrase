// Home's part of keeping a set moving: STRIP HOLD and its drop, catching a phrase with every pad full, and the takes
// MAIN has heard for long. What decides is in app/DropGate.h, app/Wear.h and engine/Groove.h.
#include "app/Home.h"
#include "app/SessionRows.h"
#include "app/SnapshotMap.h"
#include "app/TakeNotice.h"

#include "base/Log.h"
#include "engine/Engine.h"
#include "gui/screens/home/CapturePage.h"
#include "gui/screens/home/GrooveView.h"
#include "gui/screens/home/HomeLayout.h"
#include "gui/screens/home/LaneDraw.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdio>
#include <tuple>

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
    if (! sendOnBar(c))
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

int Home::recPad() const
{
    const RecAct a = recAct(snap_.takes, recKey_.retro(shift_) ? -1 : recSlot_, page_);
    if (a.cancel)
        return -1;
    return a.slot >= 0 ? a.slot : reusable();
}

bool Home::recRetro(const std::optional<PastBars::Span>& bars)
{
    return pastKept() && onNextPad("CATCH",
                                   [&](int slot, bool spare)
                                   {
                                       return spare ? again(slot, engine::TakeCommand::Kind::Retro, true, bars)
                                                    : record(slot, true, bars);
                                   });
}

// A take on the first empty pad, or over the one that gives way (`spare`), which then says what went over it
bool Home::onNextPad(const char* what, const std::function<bool(int slot, bool spare)>& take)
{
    const int empty = recAct(snap_.takes, -1, page_).slot;
    const bool spare = empty < 0;
    const int slot = spare ? reusable() : empty;
    if (slot < 0)
    {
        notify("NO PAD CAN GIVE WAY");
        return false;
    }
    if (! take(slot, spare))
        return false;
    view_.takes.selected = slot;
    if (spare)
    {
        notify(std::string(what) + " OVER TAKE " + std::to_string(slot + 1));
        APP_LOG_INFO("takes", "TAKE %d gives way to a new take", slot + 1);
    }
    return true;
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

// The browse knob turned: view B goes through the snapshot pages, view C zooms its timeline, in to the right
void Home::browse(int clicks)
{
    const auto frame = gui::home::frameOf(view_);
    if (frame == gui::home::Frame::Start)
        startFocus_ = std::clamp(startFocus_ + clicks, 0, std::max(startSessions() - 1, 0));
    else if (frame == gui::home::Frame::Grid)
        zoom_ = std::clamp(zoom_ - clicks, kZoomMin, kZoomMax);
    else if (frame == gui::home::Frame::Capture)
        moveWindow(clicks, shift_);
    else if (const int page = std::clamp(snapshotPage_ + clicks, 0, kSnapshotPages - 1);
             frame == gui::home::Frame::Pads && page != snapshotPage_)
        pickSnapshotPage(page);
}

// SELECT and WINDOW: by the window's own length, or by GRID
void Home::moveWindow(int clicks, bool fine) noexcept
{
    if (window_.on())
        window_.move(clicks * (fine ? view_.takes.gridBeats : window_.beats()));
    else if (pastWindow())
        past_.move(clicks * (fine ? view_.takes.gridBeats : past_.beats()));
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
    rollGroove(slot, kVaryEdit, nowMs);
    view_.takes.selected = slot;
}

void Home::rollGroove(int slot, int what, double nowMs)
{
    varyRoll_ = varyRoll_ * 1664525u + 1013904223u + static_cast<std::uint32_t>(nowMs);
    const engine::Groove was = shownControls(slot).groove, to = engine::varied(was, varyRoll_ >> 8);
    setGroove(slot, what, to);
    for (std::size_t row = 0; row < to.pick.size(); ++row)
        if (to.pick[row] != 0 && to.pick[row] != was.pick[row])
            notify("TAKE " + std::to_string(slot + 1) + ": " + gui::home::kGrooveLook[row].name + " " +
                   std::to_string(to.pick[row]));
    APP_LOG_INFO("takes", "TAKE %d varied", slot + 1);
}

Home::GrooveRoll Home::grooveRoll(int slot) const
{
    return {slot, seen_[static_cast<std::size_t>(slot)], shownControls(slot).groove.pick};
}

Home::StemRoll Home::stemRoll(const StemPads& pads) const
{
    StemRoll r;
    r.takes = pads.main & pads.split;
    for (std::size_t i = 0; i < r.on.size(); ++i)
        if ((r.takes & (1u << i)) != 0)
        {
            r.ids[i] = seen_[i];
            r.on[i] = pads.on[i];
        }
    return r;
}

void Home::random(double nowMs)
{
    if (groovePage())
    {
        const int slot = view_.takes.selected;
        if (! view_.groove.ready)
        {
            notify("HOLD MUTE + PAD: SELECT A TAKE");
            return;
        }
        if (switchWaits(slot))
            return;
        const GrooveRoll was = grooveRoll(slot);
        rollGroove(slot, kRandomEdit, nowMs);
        grooveBack_.rolled(was, grooveRoll(slot));
    }
    else if (stemsPage())
    {
        if (switching())
        {
            notify(switchText());
            return;
        }
        const StemPads was = stemPads();
        for (std::size_t i = 0; i < snap_.takes.size(); ++i)
            if (const auto& t = snap_.takes[i]; (was.split & (1u << i)) != 0 && (t.startWait || t.stopWait))
                return notify("WAIT, TAKE " + std::to_string(i + 1) + (t.startWait ? " STARTS" : " STOPS"));
        if ((was.main & was.split) == 0)
        {
            notify("NO SPLIT TAKE ON MAIN TO MIX");
            return;
        }
        varyRoll_ += static_cast<std::uint32_t>(nowMs);
        const StemPads to = mixStems(was, varyRoll_);
        varyRoll_ = varyRoll_ * 1664525u + 1013904223u;
        if (! beginEdit(std::countr_zero(was.main & was.split), kStemMixEdit))
            return;
        setStems(to, was);
        stemsBack_.rolled(stemRoll(was), stemRoll(to));
        APP_LOG_INFO("stems", "STEMS mixed at random");
    }
}

void Home::randomBack()
{
    constexpr auto kNothing = "NOTHING TO GO BACK TO";
    if (groovePage())
    {
        const int slot = view_.takes.selected;
        if (! view_.groove.ready || switchWaits(slot))
            return;
        const auto to = grooveBack_.back(grooveRoll(slot));
        if (! to)
            return notify(kNothing);
        engine::Groove g = shownControls(slot).groove;
        g.pick = to->pick;
        setGroove(slot, kRandomEdit, g);
        notify("TAKE " + std::to_string(slot + 1) + ": AS IT WAS");
    }
    else if (stemsPage())
    {
        if (switching())
            return notify(switchText());
        const StemPads was = stemPads();
        const auto to = stemsBack_.back(stemRoll(was));
        if (! to)
            return notify(kNothing);
        StemPads with = was;
        for (std::size_t i = 0; i < with.on.size(); ++i)
            if ((to->takes & (1u << i)) != 0)
                with.on[i] = to->on[i];
        if (beginEdit(std::countr_zero(to->takes), kStemMixEdit))
            setStems(with, was);
    }
}

bool Home::ownSound() const noexcept
{
    return gui::home::internalInput(picked_) && ! fromLibrary();
}

bool Home::pastWindow() const noexcept
{
    return ownSound() && gui::home::frameOf(view_) == gui::home::Frame::Capture;
}

// PHONES go round a window on what MAIN or a take played once it is moved, as they do on a track (hearTrack)
void Home::hearPast()
{
    std::int64_t from = 0, to = 0;
    if (view_.inputMonitor && past_.pinned())
        if (const auto s = past_.span())
        {
            from = static_cast<std::int64_t>(s->startMs * 1e6);
            to = static_cast<std::int64_t>(s->endMs * 1e6);
        }
    if (from == heardPastNs_ && to == heardPastEndNs_)
        return;
    engine::TakeCommand c;
    c.kind = engine::TakeCommand::Kind::HearPast;
    c.startNs = from;
    c.endNs = to;
    c.beatNs = to != 0 ? static_cast<std::int64_t>(past_.turnMs() * 1e6) : 0;
    if (! engine_.send(c)) // the next frame sends it again
        return;
    heardPastNs_ = from;
    heardPastEndNs_ = to;
}

void Home::followPast(double nowMs)
{
    const auto& t = view_.takes;
    PastBars::Input in;
    in.nowMs = nowMs;
    in.source = picked_;
    in.clock = {beats_.valid, beats_.beatMs, beats_.barBeat, beats_.bpm};
    in.trackBeat = beats_.trackBeat;
    in.loopBeats = beats_.loopBeats;
    in.loopFirst = beats_.loopFirst;
    in.deck = beats_.deck;
    in.track = beats_.track;
    in.lengthBeats = engine::takeBeats(t.learnLength ? static_cast<std::uint32_t>(t.loopBeats) : 0, t.lengthBeats);
    if (pastWindow())
    {
        constexpr double kSpareMs = 1000; // the ring moves on while a take is cut from its oldest part
        in.windowGrid = t.gridBeats;
        const auto& loop = view_.loop;
        if (picked_ == gui::home::kInputMain && t.learnLength && loop.over() &&
            std::lround(loop.to - loop.from) == in.lengthBeats)
            in.sinceLoop = static_cast<double>(loop.loopBeat - loop.from);
        in.heldMs = std::max(nowMs - engine_.pastMs() + kSpareMs, sourceMs_);
    }
    past_.follow(in);
    hearPast();
    view_.shift = shift_;
    view_.capture.takeBeats = in.lengthBeats;
    const auto frame = gui::home::frameOf(view_);
    if (frame != gui::home::Frame::Capture)
        past_.letGo(); // a pad would keep bars that no longer show
    if (frame == gui::home::Frame::Capture || frame == gui::home::Frame::Start)
        fillCapture(nowMs);
}

// The bars that just played, which a retro take keeps, in the input's beats from now. Both 0 when there are none
std::pair<float, float> Home::lastBars() const noexcept
{
    const auto& t = view_.timeline;
    if (! t.retroShown)
        return {0.0f, 0.0f};
    const float scale = std::max(view_.capture.beatScale, 0.01f); // the timeline's beats are the master's
    return {t.retroFrom / scale, t.retroTo / scale};
}

void Home::fillStart(double nowMs)
{
    using Input = gui::home::StartView::Input;
    constexpr double kQuietMs = 5000; // a break in the track is not silence yet
    auto& v = view_.start;
    const bool sound = view_.link.fromTrack
                           ? view_.link.direct
                           : gui::home::internalInput(picked_) || (soundMs_ >= 0 && nowMs - soundMs_ < kQuietMs);
    const auto& link = view_.link;
    const Input nobody = link.connecting()                                   ? Input::Connecting
                         : link.phase == gui::home::LinkView::Phase::NoCable ? Input::NoCable
                                                                             : Input::NoPlayers;
    v.input = ! sound                 ? link.playerCount == 0 ? nobody
                                        : link.fromTrack      ? Input::NoTrack
                                                              : Input::Silent
              : ! view_.capture.beats ? Input::NoBeats
                                      : Input::Ready;
    v.progress = sessions_.progress();
    v.sessions.clear();
    for (int i = 0; i < startSessions(); ++i)
        v.sessions.push_back(sessionRow(sessions_, sessions_.numbers()[static_cast<std::size_t>(i)]));
    v.focus = startFocus_;
    v.message = ! sessions_.available()  ? "No stick to read sessions from"
                : sessions_.listFailed() ? "The sessions could not be read"
                : ! sessions_.listed()   ? "Reading the sessions"
                : v.sessions.empty()     ? "No sessions yet"
                                         : "";
}

// How many sessions the start page lists: those used last
int Home::startSessions() const noexcept
{
    return std::min(static_cast<int>(sessions_.numbers().size()), gui::home::kStartSessions);
}

void Home::loadShown(int row)
{
    if (row < startSessions())
        loadSession(sessions_.numbers()[static_cast<std::size_t>(row)]);
}

void Home::fillCapture(double nowMs)
{
    using View = gui::home::CaptureView;
    auto& v = view_.capture;
    past_.fill(v);
    v.track = view_.link.fromTrack;
    v.heard = v.track || view_.lineIn || gui::home::internalInput(picked_);
    v.missing = v.track && ! window_.on() ? trackState().why : "";
    const auto* lane = ownSound() ? nullptr : gui::home::inputLane(view_.timeline);
    v.beatScale = lane != nullptr ? lane->beatScale : 1.0f;
    fillLoop(nowMs);
    v.window = v.pinned = v.phones = false;
    v.now = 0;

    const int focus = view_.takes.focus;
    v.recording = page_.padOf(focus);
    v.recPad = view_.sampling ? page_.padOf(recPad()) : -1;
    v.recHeld = recKey_.down();
    v.held = holds_.down() >= 0 && holds_.held(holds_.down()) ? page_.padOf(holds_.down()) : -1;
    v.heldShare = static_cast<float>(holds_.share(holds_.down(), nowMs));
    const View::Bars next = nextBars(nowMs, focus);
    if (window_.on())
        return fillWindow();
    if (pastWindow()) // the window alone, where past_ put it
    {
        v.pinned = past_.pinned();
        v.phones = heardPastEndNs_ != 0;
        v.phonesAt = static_cast<float>(past_.playing());
        v.other = {};
        v.round = false;
        return;
    }
    if (fromLibrary()) // nothing to take yet
    {
        v.kept = v.other = {};
        v.round = false;
        return;
    }
    View::Bars last{View::Mark::Chosen};
    std::tie(last.from, last.to) = lastBars();
    if (view_.sampling && recKey_.retro(shift_) && last.shown()) // what a pad keeps with SHIFT held
    {
        v.kept = last;
        v.other = next;
    }
    else if (v.kept.mark == View::Mark::Chosen)
        v.other = next;
    else
    {
        v.kept = next;
        if (next.mark != View::Mark::Recording)
            v.other = last;
    }
    // The waveform is the track's, where a deck in a loop goes back: the next bars and the last ones are both in there
    const bool looping = v.track && v.loopTo > v.loopFrom && v.kept.mark != View::Mark::Recording;
    const bool further = v.kept.mark == View::Mark::Chosen && ! v.kept.recent(); // picked before the loop
    v.round = looping && ! further;
    if (v.round)
    {
        v.kept = v.inLoop(v.kept);
        v.other = {};
    }
    else if (looping)
        v.other = v.inLoop(v.other);
}

// The window alone, with places counted from the middle of what shows. A take that records says so on its pad.
void Home::fillWindow()
{
    auto& v = view_.capture;
    const auto n = trackPlace();
    const auto& wave = *waves_[n];
    const double centre = window_.centre();
    v.window = v.beats = true;
    v.pinned = window_.pinned();
    v.now = static_cast<float>(window_.now() - centre);
    v.takeBeats = window_.beats();
    v.kept = {gui::home::CaptureView::Mark::Window, static_cast<float>(window_.first() - centre),
              static_cast<float>(window_.first() + window_.beats() - centre)};
    v.other = {};
    v.round = false;
    v.loopFrom += v.now;
    v.loopTo += v.now;
    // The whole track, under it
    const double columns = static_cast<double>(std::max(wave.columns.size(), std::size_t{1}));
    const auto share = [&](double beat)
    { return static_cast<float>(std::clamp(msAt(wave.grid, beat) / 1000 * wave.perSecond / columns, 0.0, 1.0)); };
    v.wholeFrom = share(window_.first());
    v.wholeTo = share(window_.first() + window_.beats());
    v.wholeNow = share(window_.now());
    v.phones = heardBeat_ >= 0;
    v.phonesAt = static_cast<float>(heardBeat_ - centre);
    v.wholePhones = share(heardBeat_);
    if (wholeOf_ == keys_[n])
        return;
    wholeOf_ = keys_[n];
    const double perPx = columns / static_cast<double>(v.whole.size());
    for (std::size_t i = 0; i < v.whole.size(); ++i)
        v.whole[i] = base::loudest(wave.columns, base::columnAt(static_cast<double>(i) * perPx),
                                   base::columnAt(static_cast<double>(i + 1) * perPx));
}

// The bars that come next, or the ones that record on the pad in focus
gui::home::CaptureView::Bars Home::nextBars(double nowMs, int focus)
{
    using View = gui::home::CaptureView;
    using S = gui::home::TakeCell::State;
    auto& v = view_.capture;
    const View::Bars coming = comingBars(nowMs);
    if (focus < 0)
        return coming;
    const auto& c = view_.takes.cells[static_cast<std::size_t>(focus)];
    const bool over = c.state == S::Playing; // the new take of a playing pad
    if ((over ? c.next : c.state) != S::Recording)
        return coming;
    v.beatsTotal = over ? c.nextBeats : c.beats;
    const float done = std::clamp(over ? c.nextProgress : c.progress, 0.0f, 1.0f) * static_cast<float>(v.beatsTotal);
    v.beatsDone = std::min(static_cast<int>(done) + 1, v.beatsTotal);
    return {View::Mark::Recording, -done, static_cast<float>(v.beatsTotal) - done};
}

// The loop the input is in: MAIN's own, or the deck's when its place is known
void Home::fillLoop(double nowMs)
{
    auto& v = view_.capture;
    v.loopFrom = v.loopTo = 0;
    if (const auto& loop = view_.loop; picked_ == gui::home::kInputMain && loop.over())
    {
        v.loopFrom = loop.from - loop.loopBeat;
        v.loopTo = loop.to - loop.loopBeat;
        return;
    }
    if (gui::home::internalInput(picked_))
        return;
    const auto loop = loopFromNow({beats_.valid, beats_.beatMs, beats_.barBeat, beats_.bpm},
                                  {beats_.trackBeat, beats_.loopBeats, beats_.loopFirst}, nowMs);
    v.loopFrom = static_cast<float>(loop.from);
    v.loopTo = static_cast<float>(loop.to);
}

// What the next take records, from the boundary it would wait for
gui::home::CaptureView::Bars Home::comingBars(double nowMs) const
{
    const auto& v = view_.capture;
    const engine::Grid grid = inputGrid();
    if (! v.beats || ! grid.valid)
        return {};
    float from = v.loopTo;
    const bool learnsMain = view_.takes.learnLength && picked_ == gui::home::kInputMain && v.loopTo > v.loopFrom;
    if (! learnsMain)
    {
        const auto start = engine::nextStart(grid, nowMs, view_.takes.gridBeats);
        if (! start)
            return {};
        from = static_cast<float>((start->frame - nowMs) / grid.framesPerBeat);
    }
    return {gui::home::CaptureView::Mark::Coming, from, from + static_cast<float>(v.takeBeats)};
}

// A track of the library has no past to keep
bool Home::pastKept()
{
    if (! fromLibrary())
        return true;
    refuseTrack();
    return false;
}

constexpr auto kTooShort = "NOT ENOUGH AUDIO YET";

// The name of the other bars chooses those. Else before now, a touch chooses the bars from there, and after it, what
// comes next is recorded again.
void Home::touchWave(int x, int y)
{
    if (window_.on())
    {
        const auto& wave = *waves_[trackPlace()];
        const double seconds = static_cast<double>(wave.columns.size()) / std::max<double>(wave.perSecond, 1);
        window_.pick(gui::home::wholeTrackAt(y)
                         ? beatAt(wave.grid, static_cast<double>(gui::home::captureShareAt(x)) * seconds * 1000)
                         : window_.centre() + static_cast<double>(gui::home::captureBeatAt(view_, x)));
        return;
    }
    if (pastWindow())
    {
        if (! past_.chosen())
            notify(kTooShort);
        past_.pick(static_cast<double>(gui::home::captureBeatAt(view_, x)));
        return;
    }
    if (gui::home::otherTagAt(view_, x, y))
    {
        if (view_.capture.other.mark == gui::home::CaptureView::Mark::Chosen)
            chooseLast();
        else
            past_.letGo();
        return;
    }
    const float beats = gui::home::captureBeatAt(view_, x);
    if (beats > 0)
        past_.letGo();
    else if (pastKept() && ! past_.touch(beats))
        notify(kTooShort);
}

void Home::chooseLast()
{
    if (pastKept() && ! past_.last())
        notify(kTooShort);
}

bool Home::retro(int slot, const std::optional<PastBars::Span>& bars)
{
    if (! pastKept())
        return false;
    const bool empty = snap_.takes[static_cast<std::size_t>(slot)].state == engine::TakeState::Empty;
    return empty ? record(slot, true, bars) : again(slot, engine::TakeCommand::Kind::Retro, false, bars);
}

void Home::keepBars(int slot)
{
    if (window_.on())
    {
        if (slot < 0)
            onNextPad("SAMPLE", [this](int pad, bool spare) { return takeWindow(pad, spare); });
        else if (takeWindow(slot, false))
            view_.takes.selected = slot;
        return;
    }
    const auto bars = past_.span();
    if (pastWindow() && ! bars)
        return notify(kTooShort);
    bool kept = false;
    if (slot < 0)
        kept = recRetro(bars);
    else
    {
        kept = retro(slot, bars);
        if (kept)
            view_.takes.selected = slot;
    }
    if (kept && ! pastWindow())
        past_.letGo();
}
} // namespace app
