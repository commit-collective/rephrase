#include "app/Home.h"
#include "app/Sequence.h"

#include "gui/screens/home/GrooveView.h"
#include "gui/screens/home/HomeLayout.h"
#include "gui/screens/home/LoopView.h"
#include "gui/screens/home/StemsView.h"
#include "gui/screens/home/TakeShares.h"

#include "base/Log.h"
#include "base/os/Time.h"
#include "engine/Engine.h"
#include "gui/theme/Theme.h"
#include "link/Link.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <span>
#include <utility>

namespace app
{
namespace
{
float toDb(float linear) noexcept
{
    return linear > 1e-6f ? 20.0f * std::log10(linear) : gui::home::kSilentDb;
}

constexpr std::uint32_t kOverviewFramesPerTurn = 1 << 15; // about 0.7 s of a take, a few ms on the unit
constexpr float kHeardDb = -50;                           // LINE IN over this is a track, not hiss
constexpr double kMainFxRestMs = 2000;                    // MAIN's effects are kept once their knobs rest that long
static_assert(gui::home::kGrooveRows == engine::kGrooveRows && gui::home::kGroovePicks == engine::kGroovePicks);
static_assert(gui::home::kStemTypes == engine::kStems);
constexpr double kBeatLitMs = 90; // how long MASTER is lit on each beat
constexpr char kNoStemsComputer[] = "STEMS NEED A COMPUTER. SEE THE MANUAL";
constexpr double kEditRestMs = 600; // a knob resting that long ends its turn: one step of the undo history

// A pad's take that another pad records from, refused to be deleted or taken again. It is named as INPUT names it.
std::string heldText(int slot)
{
    return "RECORDING FROM TAKE " + std::to_string(slot + 1);
}

const char* eventName(engine::TakeEvent::Kind k) noexcept
{
    using K = engine::TakeEvent::Kind;
    switch (k)
    {
    case K::Started:
        return "started";
    case K::Finished:
        return "finished";
    case K::Cancelled:
        return "cancelled";
    case K::Lost:
        return "lost";
    case K::Realigned:
        return "moved back in line";
    case K::OnAir:
        return "on air";
    case K::Refused:
        return "refused";
    case K::Transport:
        return "transport";
    case K::Bar:
        return "bar";
    }
    return "?";
}

// Where a whole take's hits fall against its beats, to check the cut: for each beat, the first sample within an
// eighth of a beat round it (round the end too, the take loops) that reaches a quarter of the take's peak. The
// downbeat's, and the median of all, later when positive. A take cut on time has them near 0. The peak comes from
// the take's overview, which has read every frame already.
void logHits(int slot, const float* frames, std::uint32_t n, int beats, double rate, float peak)
{
    if (frames == nullptr || n == 0 || beats <= 0)
        return;
    const auto level = [&](std::int64_t i)
    {
        const auto at = static_cast<std::size_t>(((i % n) + n) % n);
        return std::max(std::fabs(frames[2 * at]), std::fabs(frames[2 * at + 1]));
    };
    if (peak < 1e-3f)
    {
        APP_LOG_INFO("takes", "TAKE %d is silent", slot + 1);
        return;
    }
    const double perBeat = static_cast<double>(n) / beats;
    const auto reach = static_cast<std::int64_t>(perBeat / 8);
    std::vector<double> off;
    double downbeat = 0;
    bool found = false;
    for (int k = 0; k < beats; ++k)
    {
        const auto centre = static_cast<std::int64_t>(std::llround(k * perBeat));
        for (std::int64_t i = centre - reach; i <= centre + reach; ++i)
            if (level(i) >= 0.25f * peak)
            {
                off.push_back(static_cast<double>(i - centre));
                if (k == 0)
                {
                    downbeat = static_cast<double>(i - centre);
                    found = true;
                }
                break;
            }
    }
    double median = 0;
    if (! off.empty())
    {
        std::sort(off.begin(), off.end());
        median = off[off.size() / 2];
    }
    // The loudest sample within half a beat of the start: where the downbeat is when it is far off.
    std::int64_t loudest = 0;
    const auto half = static_cast<std::int64_t>(perBeat / 2);
    for (std::int64_t i = -half; i < half; ++i)
        if (level(i) > level(loudest))
            loudest = i;
    APP_LOG_INFO("takes", "TAKE %d hits: downbeat %s%+.1f ms, %zu of %d beats, median %+.1f ms, loudest %+.1f ms",
                 slot + 1, found ? "" : "none ", downbeat * 1000.0 / rate, off.size(), beats, median * 1000.0 / rate,
                 static_cast<double>(loudest) * 1000.0 / rate);
}
} // namespace

Home::Home(engine::Engine& engine, prolink::Link* link, const HomeSettings& defaults, FileWriter& files,
           std::unique_ptr<StemSplitter> splitter, std::unique_ptr<TrackReader> reader)
    : engine_(engine), link_(link), splitter_(std::move(splitter)), reader_(std::move(reader)),
      sessions_(defaults.sessionsFolder, files, audio_,
                static_cast<std::uint32_t>(std::lround(defaults.sampleRate > 0 ? defaults.sampleRate : 44100))),
      mix_(defaults.arrangementsFolder, files, sessions_.rate())
{
    takeName_ = defaults.takeName;
    view_.name = APP_DISPLAY_NAME;
    view_.version = APP_VERSION;
    auto& t = view_.takes;
    sampleRate_ = defaults.sampleRate > 0 ? defaults.sampleRate : 44100;
    halfDouble_ = defaults.halfDouble;
    view_.waveStyle = defaults.waveStyle;
    view_.takes.showSelected = defaults.showSelected;
    launchBeats_ = defaults.launchBeats;
    cueQuantize_ = defaults.cueQuantize;
    warp_ = defaults.warp;
    stemsAhead_ = defaults.stemsAhead;
    syncSource_ = defaults.syncSource;
    mainFx_ = defaults.mainFx;
    // The settings' values, set as any edit sets them. LENGTH starts on the deck's loop: set, then put back to LOOP,
    // so take_length is its length without a loop. GRID and OFFSET start where a tap puts them back.
    edit({ParamId::Length, kNextTakes, ParamEdit::Kind::Set, defaults.lengthBeats, false});
    edit({ParamId::Length, kNextTakes, ParamEdit::Kind::Reset, 0, false});
    edit({ParamId::Grid, kNextTakes, ParamEdit::Kind::Set, defaults.gridBeats, false});
    edit({ParamId::Offset, kNextTakes, ParamEdit::Kind::Set, defaults.offsetMs, false});
    startGrid_ = t.gridBeats;
    startOffsetMs_ = t.offsetMs;
    backBars_ = std::clamp(defaults.timelineBackBars, 1, 16);
    view_.layout = defaults.layout;
    sessions_.setUsed(defaults.lastSessions);
    aheadBars_ = std::clamp(defaults.timelineAheadBars, 1, 16);
    askTrack();
    engine_.setPhonesTakes(! view_.sampling);
    setPitchRange(defaults.pitchRange);
    view_.inputMonitor = defaults.inputMonitor;
    engine_.setInputMonitor(view_.inputMonitor);
    sendSettings();
}

void Home::control(const hal::ControlEvent& e, double nowMs)
{
    using H = HomeCommand::Kind;
    const HomeCommand c = homeCommand(e, shift_);
    switch (c.kind)
    {
    case H::None:
        break;
    case H::Shift:
        shift_ = c.value != 0;
        if (! shift_) // whichever key goes up first, a step tapped with SHIFT stores and a NUDGE held with it ends
        {
            ownClock_.nudge(0, nowMs);
            for (int i = 0; i < engine::kTakes; ++i)
                padLetGo(i, nowMs);
            holds_.cancel();
            for (int i = 0; i < kSnapshots; ++i)
                stepUp(i, nowMs);
        }
        break;
    case H::Quit:
        if (sessions_.writing())
            notify("WAIT, A SESSION IS BEING WRITTEN");
        else
            quit_ = true;
        break;
    case H::Undo:
    case H::Redo:
        step(c.kind == H::Redo);
        break;
    case H::Browse:
        browse(c.value);
        break;
    case H::BrowsePush:
        if (gui::home::frameOf(view_) == gui::home::Frame::Grid)
            zoom_ = 0;
        else if (onStart())
            loadShown(startFocus_);
        else
        {
            window_.release();
            past_.release();
        }
        break;
    case H::Layout:
        if (fxPage())
            fxTile_ = c.value;
        else
            pickLayout(c.value);
        break;
    case H::SnapshotPage:
        pickSnapshotPage(c.value);
        break;
    case H::Sampling:
        setMode(samplingPress({view_.sampling, view_.inputMonitor}, shift_));
        break;
    case H::Play:
        transport(engine::TakeCommand::Kind::Play);
        break;
    case H::Stop:
    {
        const bool keepCue = gate_.on() || arranging(); // this STOP has something to end already
        endHold();
        clockTapped_ = false;
        if (transport(engine::TakeCommand::Kind::Stop, keepCue))
        {
            cancelLaunches();
            stopArranger();
        }
        break;
    }
    case H::Arrange:
        playArrangement();
        break;
    case H::Cue:
    {
        engine::TakeCommand cue;
        cue.kind = engine::TakeCommand::Kind::Cue;
        if (! engine_.send(cue))
            notify("TOO MANY PRESSES AT ONCE");
        break;
    }
    case H::CueDrop:
        dropCue();
        break;
    case H::Track:
        c.value != 0 ? track_.press(nowMs) : track_.release(nowMs);
        break;
    case H::StripFx:
        if (stripFx_.touch(c.value)) // not when the finger stayed on after the drop
            sendMainFx();
        break;
    case H::StripUp:
        if (stripFx_.lift(gate_.on()))
            sendMainFx();
        break;
    case H::StripHold:
        stripHold();
        break;
    case H::Pad:
        track_.pad();
        if (recKey_.down() && ! groovePads() && ! loopPage()) // there the pads are no takes
            recPad(page_.slotOf(c.value));
        else if (track_.on() && ! shift_) // selected only: nothing is launched, recorded or switched
            selectTake(page_.slotOf(c.value));
        else if (groovePads())
            groovePad(c.value, nowMs);
        else if (stemsPage())
            stemPad(page_.slotOf(c.value), nowMs);
        else if (loopPage())
            loopPress(loopBeatOf(c.value));
        else
            pad(page_.slotOf(c.value), nowMs);
        break;
    case H::PadUp:
        groovePadUp(c.value, nowMs);
        loopRelease(loopBeatOf(c.value));
        padLetGo(page_.slotOf(c.value), nowMs);
        break;
    case H::Knob:
        turn(c.knob, c.value);
        break;
    case H::Rec: // on the arranger page, what its RECORD button does
        arrangerPage() ? recordArrangement() : recPress(false);
        break;
    case H::RecRetro:
        recPress(true);
        break;
    case H::RecUp:
        recLetGo();
        break;
    case H::Vary:
        vary(nowMs);
        break;
    case H::Random:
        random(nowMs);
        break;
    case H::RandomBack:
        randomBack();
        break;
    case H::Step:
    case H::StepHold:
        stepDown(snapshotPage_ * kSnapshotsPerPage + c.value, c.kind == H::StepHold, nowMs);
        break;
    case H::StepUp:
        for (int page = 0; page < kSnapshotPages; ++page) // the page may have changed since the press
            stepUp(page * kSnapshotsPerPage + c.value, nowMs);
        break;
    case H::TempoFader:
        if (! ownClock_.fader(c.value, nowMs))
        {
            char text[48];
            std::snprintf(text, sizeof text, "TEMPO TAKES HOLD AT %.1f BPM", ownClock_.tempo());
            notify(text);
        }
        break;
    case H::TempoRange:
        notify(ownClock_.nextRange() ? "TEMPO RANGE " + std::to_string(ownClock_.range()) + "%"
                                     : "TEMPO TOO FAR FOR A SMALLER RANGE");
        break;
    case H::TempoReset:
        ownClock_.reset(nowMs);
        break;
    case H::Sync:
        ownClock_.setSynced(! ownClock_.synced());
        APP_LOG_INFO("takes", "SYNC %s", ownClock_.synced() ? "on" : "off");
        break;
    case H::Tap:
        tapTempo(nowMs);
        break;
    case H::UsbStop: // the boot menu holds the stick while Rephrase runs, and lets go of it on POWER
        notify(writesStick() ? "WAIT, THE STICK IS BEING WRITTEN"
               : unsaved()   ? "SAVE THE SESSION, THEN PRESS POWER"
                             : "PRESS POWER, THEN TAKE THE STICK OUT");
        break;
    case H::Nudge:
        ownClock_.nudge(c.value, nowMs);
        break;
    case H::FxOn:
        if (mainFxOn_ && gate_.on()) // off with the drop
        {
            gate_.stackFxOff();
            notify(std::string(engine::fxDef(mainFx_.chosen().type).name) +
                   (gate_.stack().fxOff ? " OFF WITH THE DROP" : " STAYS ON MAIN"));
            break;
        }
        mainFxOn_ = ! mainFxOn_;
        sendMainFx();
        notify(std::string(engine::fxDef(mainFx_.chosen().type).name) + (mainFxOn_ ? " ON MAIN" : " OFF"));
        APP_LOG_INFO("takes", "MAIN FX %s", mainFxOn_ ? "on" : "off");
        break;
    case H::FxPick:
    {
        MainFx to = mainFx_;
        to.choose(1, true);
        changeMainFx(to);
        notify(std::string("MAIN EFFECT: ") + engine::fxDef(mainFx_.chosen().type).name);
        break;
    }
    case H::FxLevel:
    {
        MainFx to = mainFx_;
        to.setAmount((c.value * 100 + 511) / 1023);
        stripFx_.level(to.chosen().value[engine::kFxAmount]);
        changeMainFx(to);
        break;
    }
    }
}

// REC: the first empty pad is armed, as a press on it in SAMPLING. Again while that take waits or records: cancelled
void Home::rec()
{
    const auto& takes = snap_.takes;
    const RecAct a = recAct(takes, recSlot_, page_);
    if (barsChosen() && ! a.cancel)
    {
        keepBars(a.slot);
        return;
    }
    if (a.slot < 0)
    {
        if (const int slot = reusable(); slot < 0)
            notify("NO PAD CAN GIVE WAY");
        else if (again(slot, engine::TakeCommand::Kind::Arm, true))
        {
            view_.takes.selected = recSlot_ = slot;
            notify("REC OVER TAKE " + std::to_string(slot + 1));
        }
        return;
    }
    view_.takes.selected = a.slot;
    if (a.cancel)
    {
        cancelTake(a.slot);
        return;
    }
    if (record(a.slot, false))
        recSlot_ = a.slot;
}

void Home::cancelTake(int slot)
{
    if (cancelDirect(slot))
        return;
    engine::TakeCommand c;
    c.kind = engine::TakeCommand::Kind::Cancel;
    c.slot = slot;
    if (! engine_.send(c))
        notify("TOO MANY PRESSES AT ONCE");
}

constexpr auto kBarsGone = "THE CHOSEN BARS ARE GONE";

// The REC key. It arms the next empty pad once it is let go, unless a pad took the recording meanwhile (recPad)
void Home::recPress(bool retro)
{
    recMs_ = lastFrameMs_;
    recKey_.press(retro, barsChosen(), ! retro && recAct(snap_.takes, recSlot_, page_).cancel);
}

void Home::recLetGo()
{
    switch (recKey_.release(shift_, barsChosen()))
    {
    case RecKey::Late::None:
        break;
    case RecKey::Late::Arm:
        if (lastFrameMs_ - recMs_ < kRecTapMs)
            askedMs_ = recMs_;
        rec();
        askedMs_ = -1;
        break;
    case RecKey::Late::Retro:
        if (windowed()) // SHIFT or not, it is what shows
            keepBars(-1);
        else
            recRetro();
        break;
    case RecKey::Late::Keep:
        keepBars(-1);
        break;
    case RecKey::Late::Gone:
        notify(kBarsGone);
        break;
    case RecKey::Late::Cancel:
        if (const RecAct a = recAct(snap_.takes, recSlot_, page_); a.cancel) // it may be whole by now
            cancelTake(a.slot);
        break;
    }
}

void Home::recPad(int slot)
{
    recKey_.pad(); // a pad that refuses it too: letting go of REC then arms nothing
    if (slot < 0 || slot >= engine::kTakes || switchWaits(slot))
        return;
    if (recordedFrom(slot))
    {
        notify(heldText(slot));
        return;
    }
    if (recKey_.gone(shift_, barsChosen()))
    {
        notify(kBarsGone);
        return;
    }
    view_.takes.selected = slot;
    const PadAct what = recPadAct(snap_.takes[static_cast<std::size_t>(slot)], recKey_.retro(shift_), barsChosen());
    recSlot_ = what == PadAct::Record || what == PadAct::Again ? slot : -1;
    act(what, slot);
}

void Home::groovePad(int pad, double nowMs)
{
    const int slot = view_.takes.selected;
    if (! view_.groove.ready)
    {
        notify("HOLD MUTE + PAD: SELECT A TAKE");
        return;
    }
    if (switchWaits(slot))
        return;
    setGroove(slot, kGrooveEdit + grooveRow(pad),
              groovePads_.press(pad, {slot, seen_[static_cast<std::size_t>(slot)]}, nowMs, shownControls(slot).groove));
}

void Home::groovePadUp(int pad, double nowMs)
{
    const auto take = groovePads_.release(pad, nowMs);
    if (take && take->id == seen_[static_cast<std::size_t>(take->slot)])
        setGroove(take->slot, kGrooveEdit + grooveRow(pad), groovePads_.back(pad, shownControls(take->slot).groove));
}

void Home::setGroove(int slot, int what, const engine::Groove& g)
{
    if (! beginEdit(slot, what))
        return;
    auto k = shownControls(slot);
    k.groove = g;
    setControls(slot, k);
}

// The type the page's pads switch. The one chosen, pressed again, is let go.
void Home::pickStemType(int type)
{
    view_.stemType = view_.stemType == type ? -1 : type;
    askTrack();
    APP_LOG_INFO("stems", "TYPE %s",
                 view_.stemType < 0 ? "none" : gui::home::kStemLook[static_cast<std::size_t>(type)].name);
}

bool Home::splitting(AudioPool::Handle asset) const noexcept
{
    return std::find(splits_.begin(), splits_.end(), asset) != splits_.end();
}

// A press that only selects: TRACK's pads, and a tap on the screen. The selected take is let go, but
// not on a page that is about it alone. An empty pad leaves the take that is selected.
void Home::selectTake(int slot)
{
    if (slot < 0 || view_.takes.cells[static_cast<std::size_t>(slot)].state == gui::home::TakeCell::State::Empty)
        return;
    if (slot != view_.takes.selected)
        view_.takes.selected = slot;
    else if (! takePage())
        view_.takes.selected = -1;
}

// With no type chosen a pad launches as on the other pages, once TRACK is off, and SHIFT splits its take
void Home::stemPad(int slot, double nowMs)
{
    if (slot < 0)
        return;
    const bool picked = view_.stemType >= 0;
    if (! picked && ! shift_)
    {
        pad(slot, nowMs);
        return;
    }
    const auto i = static_cast<std::size_t>(slot);
    const auto state = view_.stems[i].state;
    if (state == gui::home::TakeStems::State::NoTake)
        return;
    view_.takes.selected = slot;
    if (! picked || state != gui::home::TakeStems::State::Split)
        splitTake(slot);
    else
        swapStem(slot, static_cast<engine::Stem>(view_.stemType), shift_ ? StemPress::Add : StemPress::Swap);
}

StemPads Home::stemPads() const noexcept
{
    StemPads p;
    for (int slot = 0; slot < engine::kTakes; ++slot)
    {
        const auto i = static_cast<std::size_t>(slot);
        const auto& t = snap_.takes[i];
        if (t.state != engine::TakeState::Playing || t.clearing)
            continue;
        const std::uint32_t bit = 1u << i;
        p.on[i] = shownControls(slot).stems;
        if (audio_.stems(padAudio_[i].asset) != nullptr)
            p.split |= bit;
        if (t.onMain && ! t.stopWait)
            p.heard |= bit;
        p.main |= (t.switching || applying(slot, snap_) ? switchMain_ : p.heard) & bit;
    }
    return p;
}

// At once when no take has to come to MAIN for it. Otherwise the take launches on the launch quantize and the others
// drop the stem on the same beat, and what is pressed until then joins them.
void Home::swapStem(int slot, engine::Stem stem, StemPress how)
{
    const bool waits = switching();
    if (waits && switchFor_ != SwitchFor::Stems)
    {
        notify(switchText());
        return;
    }
    const StemPads was = stemPads(), to = pressStem(was, slot, stem, how);
    std::uint32_t which = was.main ^ to.main;
    for (std::size_t i = 0; i < to.on.size(); ++i)
        if (to.on[i] != was.on[i])
            which |= 1u << i;
    if (! waits && to.main == was.main)
    {
        if (! beginEdit(slot, kStemEdit + static_cast<int>(stem)))
            return;
        setStems(to, was);
    }
    else
    {
        constexpr auto kWhat = "STEM LAUNCH";
        if (waits ? recordingHolds(kWhat) : ! canStep(kWhat))
            return;
        // The pads as they are now: one that joins what waits may have had a knob turned since
        const Session from = steps_.current(), now = session(snap_);
        Session pads = from;
        for (std::size_t i = 0; i < pads.size(); ++i)
            if ((which & (1u << i)) != 0)
            {
                if (now[i].empty() || now[i].id != from[i].id) // recorded since
                {
                    notify("WAIT, THE TAKE IS NOT READY");
                    return;
                }
                pads[i] = now[i];
                pads[i].controls.stems = to.on[i];
            }
        if (! switchPads(from, pads, to.main, which))
            return;
        switchFor_ = SwitchFor::Stems;
        // One step for all that comes in on the same beat
        const bool amends = waits && stemStep_;
        stemLaunched_ = ((amends ? stemLaunched_ : 0) | (to.main & ~was.main)) & to.main;
        stemStep_ = amends ? steps_.amend(pads, engine_.sent(), stemLaunched_)
                           : steps_.commit(pads, engine_.sent(), stemLaunched_);
        APP_LOG_INFO("stems", "STEMS wait for the launch of take %d", slot + 1);
    }
    const bool on = (to.on[static_cast<std::size_t>(slot)] & engine::stemBit(stem)) != 0;
    if (const std::uint32_t whole = to.main & ~to.split; on && how == StemPress::Swap && whole != 0)
        notify("TAKE " + std::to_string(std::countr_zero(whole) + 1) + " IS NOT SPLIT, IT PLAYS WHOLE");
}

void Home::setStems(const StemPads& to, const StemPads& was)
{
    for (int slot = 0; slot < engine::kTakes; ++slot)
        if (const auto i = static_cast<std::size_t>(slot); to.on[i] != was.on[i])
        {
            auto k = shownControls(slot);
            k.stems = to.on[i];
            setControls(slot, k);
        }
}

void Home::splitTake(int slot)
{
    const auto i = static_cast<std::size_t>(slot);
    const auto& take = snap_.takes.at(i);
    const auto asset = padAudio_[i].asset;
    if (take.state != engine::TakeState::Playing || take.clearing)
        return;
    if (splitter_ == nullptr || ! splitter_->available())
    {
        notify(kNoStemsComputer);
        return;
    }
    if (! asset.valid() || padAudio_[i].id != take.id || applying(slot, snap_))
    {
        notify("WAIT, THE TAKE IS NOT READY");
        return;
    }
    if (audio_.stems(asset) != nullptr || splitting(asset))
    {
        notify(splitting(asset) ? "WAIT, THE TAKE IS BEING SPLIT" : "THE TAKE IS SPLIT ALREADY");
        return;
    }
    const std::uint32_t length = audio_.length(asset);
    if (length > StemSplitter::kMaxSeconds * sampleRate_)
    {
        notify("ONLY " + std::to_string(StemSplitter::kMaxSeconds) + " SECONDS CAN BE SPLIT");
        return;
    }
    while (! audio_.reserveStems(asset))
        if (! freeHistory())
        {
            notify("NOT ENOUGH MEMORY TO SPLIT IT");
            return;
        }
    audio_.retain(asset);
    splits_.push_back(asset);
    splitter_->split(splitJob(slot, asset));
    APP_LOG_INFO("stems", "SPLIT take %d, %.1f s", slot + 1, length / sampleRate_);
}

StemSplitter::Job Home::splitJob(int slot, AudioPool::Handle asset)
{
    return {asset, audio_.frames(asset), audio_.length(asset), static_cast<std::uint32_t>(std::lround(sampleRate_)),
            names_[static_cast<std::size_t>(slot)]};
}

void Home::splitAhead(int slot, AudioPool::Handle asset)
{
    if (! stemsAhead_ || audio_.length(asset) > StemSplitter::kMaxSeconds * sampleRate_)
        return;
    if (splitter_ == nullptr || ! splitter_->available())
    {
        if (std::exchange(aheadError_, kNoStemsComputer) != kNoStemsComputer)
            notify(kNoStemsComputer);
        return;
    }
    audio_.retain(asset);
    ++sending_;
    splitter_->sendAhead(splitJob(slot, asset));
}

void Home::readAhead(const StemSplitter::Result& r)
{
    --sending_;
    if (r.error.empty())
    {
        ahead_.push_back(r.asset);
        APP_LOG_INFO("stems", "AHEAD, %d takes at the computer", static_cast<int>(ahead_.size()));
    }
    else
    {
        APP_LOG_WARN("stems", "AHEAD failed: %s", r.error.c_str());
        if (r.error != aheadError_)
            notify(r.error);
    }
    aheadError_ = r.error;
    audio_.release(r.asset, engine_.sent());
}

// The stems that came go to the take's audio, and keepAudio() has the engine play it from them
void Home::readSplits()
{
    std::erase_if(ahead_,
                  [this](AudioPool::Handle h)
                  {
                      const bool gone = audio_.length(h) == 0;
                      if (gone)
                          splitter_->forget(h);
                      return gone;
                  });
    if (splits_.empty() && sending_ == 0)
        return;
    for (StemSplitter::Result r; splitter_->popResult(r);)
    {
        if (r.ahead)
        {
            readAhead(r);
            continue;
        }
        audio_.unreserveStems(r.asset);
        if (r.stems != nullptr)
        {
            const std::size_t bytes = AudioPool::stemBytes(audio_.length(r.asset));
            while (! audio_.fits(bytes) && freeHistory())
            {
            }
            if (! audio_.attachStems(r.asset, std::move(r.stems)))
                r.error = StemSplitter::kNoMemory;
        }
        if (r.error.empty())
            std::erase(ahead_, r.asset);
        if (r.error.empty())
            APP_LOG_INFO("stems", "SPLIT done, %.1f MiB of assets",
                         static_cast<double>(audio_.assetBytes()) / (1024.0 * 1024.0));
        else
            APP_LOG_WARN("stems", "SPLIT failed: %s", r.error.c_str());
        notify(r.error.empty() ? "THE TAKE IS SPLIT" : std::move(r.error));
        std::erase(splits_, r.asset);
        audio_.release(r.asset, engine_.sent());
    }
}

void Home::fillStems()
{
    if (! stemsPage())
        return;
    using State = gui::home::TakeStems::State;
    const auto now = splits_.empty() ? StemSplitter::Progress{} : splitter_->progress();
    const StemPads pads = stemPads();
    for (std::size_t i = 0; i < view_.stems.size(); ++i)
    {
        auto& v = view_.stems[i];
        v = {};
        if (view_.takes.cells[i].state != gui::home::TakeCell::State::Playing)
            continue;
        const auto asset = padAudio_[i].asset;
        v.state = audio_.stems(asset) != nullptr          ? State::Split
                  : ! asset.valid() || ! splitting(asset) ? State::Whole
                  : now.asset == asset                    ? State::Splitting
                                                          : State::Queued;
        if (v.state == State::Splitting)
            v.percent = now.percent;
        v.main = (pads.main >> i & 1) != 0;
        v.waiting = ((pads.main ^ pads.heard) >> i & 1) != 0;
        const auto levels = shownControls(static_cast<int>(i)).stemLevels;
        for (std::size_t stem = 0; stem < v.on.size(); ++stem)
        {
            v.on[stem] = (pads.on[i] >> stem & 1) != 0;
            v.level[stem] = 1 - static_cast<float>(levels[stem]) / engine::kLevelOff;
            v.gain[stem] = engine::stemGain(pads.on[i], levels, static_cast<int>(stem));
        }
    }
}

// The stem page's waveforms, a few parts a turn as the overviews. They are read before the page opens, slower than on
// it, from what the overviews leave of the turn.
void Home::readStemWaves(std::uint32_t budget)
{
    if (! stemsPage())
        budget /= 2;
    for (std::size_t i = 0; i < stemReads_.size(); ++i)
    {
        const auto asset = padAudio_[i].asset;
        const float* stems = audio_.stems(asset);
        if (stems == nullptr)
            continue;
        auto& at = stemReads_[i];
        auto& waves = view_.stemWaves[i];
        if (at.of != asset)
        {
            at = {asset, 0};
            waves = {};
        }
        readStemParts(stems, audio_.length(asset), waves, at.next, budget);
    }
}

// What the selected take's slices play, worked out once a frame for the screen as the engine does for the sound
void Home::fillGroove()
{
    auto& v = view_.groove;
    v = {};
    v.pads = groovePads(); // with no take selected too: the pads never launch one here
    const int slot = view_.takes.selected;
    if (! slicePages() || slot < 0 || slot >= engine::kTakes)
        return;
    const auto& c = view_.takes.cells[static_cast<std::size_t>(slot)];
    v.ready = c.state == gui::home::TakeCell::State::Playing;
    const engine::TakeControls k = shownControls(slot);
    if (! v.ready || c.stepBeats <= 0)
        return;
    // With VARY, what it plays now can be a variation of its own. A change on its way shows at once
    const engine::Groove heard =
        k.groove.varyBars == 0 || applying(slot, snap_) ? k.groove : snap_.takes[static_cast<std::size_t>(slot)].groove;
    std::copy(k.groove.pick.begin(), k.groove.pick.end(), v.pick.begin());
    std::copy(heard.pick.begin(), heard.pick.end(), v.heard.begin());
    if (! heard.on())
        return;
    const int slices = std::max(static_cast<int>(std::ceil(c.roundBeats / c.stepBeats - 0.001f)), 1);
    const int perBeat = static_cast<int>(1 / c.stepBeats);
    for (int i = 0; i < std::min(slices, gui::home::GrooveView::kMaxSlices); ++i)
    {
        using R = engine::GrooveRow;
        const engine::SliceStep s = engine::sliceStep(heard, i, slices, perBeat);
        const int row = s.silent      ? static_cast<int>(R::Mute)
                        : s.back      ? static_cast<int>(R::Reverse)
                        : s.roll      ? static_cast<int>(R::Stutter)
                        : s.from != i ? static_cast<int>(R::Shuffle)
                                      : -1;
        v.slices[static_cast<std::size_t>(i)] = {static_cast<std::uint8_t>(s.from), static_cast<std::uint8_t>(s.parts),
                                                 s.silent, s.back, static_cast<std::int8_t>(row)};
    }
}

void Home::padLetGo(int slot, double nowMs)
{
    const bool tap = holds_.held(slot) && ! holds_.over(slot, nowMs);
    if (! holds_.letGo(slot, nowMs))
    {
        if (tap && view_.sampling && ! switchWaits(slot))
            act(tapAct(snap_.takes[static_cast<std::size_t>(slot)]), slot);
        return;
    }
    if (recordedFrom(slot)) // a take started recording from it while the pad was held
    {
        notify(heldText(slot));
        return;
    }
    if (switchWaits(slot))
        return;
    engine::TakeCommand c;
    c.kind = engine::TakeCommand::Kind::Clear;
    c.slot = slot;
    const bool sent = engine_.send(c);
    notify("TAKE " + std::to_string(slot + 1) + (sent ? " DELETED" : " NOT DELETED"));
}

void Home::pad(int slot, double nowMs)
{
    if (slot < 0 || slot >= engine::kTakes)
        return;
    if (const int from = holds_.down();
        shift_ && from >= 0 && snap_.takes[static_cast<std::size_t>(slot)].state == engine::TakeState::Empty)
    {
        copyPad(from, slot);
        return;
    }
    view_.takes.selected = slot;
    if (slot == recSlot_)
        recSlot_ = -1; // the pad acts on its take now: REC arms the next empty pad
    if (switchWaits(slot))
        return;
    const PadAct what = padAct(snap_.takes[static_cast<std::size_t>(slot)], view_.sampling, shift_, barsChosen());
    if (what != PadAct::HoldToDelete)
        return act(what, slot);
    if (recordedFrom(slot))
    {
        notify(heldText(slot));
        return;
    }
    holds_.press(slot, nowMs); // deleted when let go after a second (padLetGo)
    overTold_ = -1;
    if (! view_.sampling) // its page says it
        notify("TAKE " + std::to_string(page_.padOf(slot) + 1) + ": HOLD DELETES, AN EMPTY PAD COPIES");
}

// What a pad press does, but for the hold that deletes
void Home::act(PadAct what, int slot)
{
    using C = engine::TakeCommand::Kind;
    const auto& take = snap_.takes[static_cast<std::size_t>(slot)];
    engine::TakeCommand c;
    c.slot = slot;
    switch (what)
    {
    case PadAct::Nothing:
    case PadAct::HoldToDelete:
        return;
    case PadAct::Keep:
        keepBars(slot);
        return;
    case PadAct::CancelAgain:
        if (cancelDirect(slot))
            return;
        c.kind = C::Cancel;
        break;
    case PadAct::Again:
        again(slot);
        return;
    case PadAct::Record:
        record(slot, false);
        return;
    case PadAct::Retro:
        if (windowed())
            keepBars(slot);
        else
            retro(slot);
        return;
    case PadAct::Main:
        if (gate_.on()) // it goes with the drop
        {
            gate_.stackPad(slot, headedToMain(take), take.id);
            return;
        }
        c.kind = C::Main;
        break;
    case PadAct::Cancel:
        if (cancelDirect(slot))
            return;
        c.kind = C::Cancel;
        break;
    }
    if (! (c.kind == C::Main ? sendOnBar(c) : engine_.send(c)))
        notify("TOO MANY PRESSES AT ONCE");
}

// No memory for a new take once the history is let go: the snapshots that hold takes the pads do not are named
std::string Home::memoryNote(std::uint64_t holding)
{
    if (holding == 0)
        return "NO MEMORY LEFT FOR A TAKE";
    constexpr int kNamed = 6; // as many as the notice has room for
    std::string note = "NO MEMORY: TAKES IN SNAPSHOT";
    int count = 0;
    for (int i = 0; i < kSnapshots; ++i)
        if ((holding >> i & 1) != 0 && ++count <= kNamed)
            note += " " + std::to_string(i + 1);
    if (count > kNamed)
        note += " AND " + std::to_string(count - kNamed) + " MORE";
    return note;
}

namespace
{
// The beats a retro take is made of, when they are not those up to the last boundary
void setBars(engine::TakeCommand& c, const std::optional<PastBars::Span>& bars) noexcept
{
    if (! bars)
        return;
    c.startNs = static_cast<std::int64_t>(bars->startMs * 1e6);
    c.endNs = static_cast<std::int64_t>(bars->endMs * 1e6);
    c.beatNs = static_cast<std::int64_t>(bars->lastMs * 1e6);
    c.beatsAfter = bars->after;
    c.lengthBeats = bars->beats;
    c.barBeat = bars->barBeat;
    c.trackBeat = bars->track[0];
}
} // namespace

bool Home::again(int slot, engine::TakeCommand::Kind kind, bool spare, const std::optional<PastBars::Span>& bars)
{
    if (view_.link.fromTrack)
        return takePlayed(slot, kind == engine::TakeCommand::Kind::Retro, spare, bars);
    if (! inputSent()) // the engine would cut it from the old source or on the old deck's beats
    {
        notify("TOO MANY PRESSES AT ONCE");
        return false;
    }
    engine::TakeCommand c;
    c.kind = kind;
    c.slot = slot;
    c.spare = spare;
    setBars(c, bars);
    c.buffer = takeFrames(slot);
    if (c.buffer == nullptr)
        return false;
    c.capacity = engine_.takeCapacity();
    const bool sent = kind == engine::TakeCommand::Kind::Arm ? sendArm(c) : engine_.send(c);
    if (sent)
        armSent_ = engine_.sent();
    else
        notify("TOO MANY PRESSES AT ONCE");
    logMade();
    return sent;
}

// A new take on an empty slot: armed, or retro, cut from what the input already played. False when it is refused
bool Home::record(int slot, bool retro, const std::optional<PastBars::Span>& bars)
{
    if (retro && ! pastKept())
        return false;
    if (switchWaits(slot))
        return false;
    if (view_.link.fromTrack)
        return takePlayed(slot, retro, false, bars);
    if (! inputSent()) // the engine would cut it from the old source or on the old deck's beats
    {
        notify("TOO MANY PRESSES AT ONCE");
        return false;
    }
    controls_[static_cast<std::size_t>(slot)] = engine::freshControls(warp_); // its knobs at rest
    seen_[static_cast<std::size_t>(slot)] = 0;
    engine::TakeCommand c;
    c.slot = slot;
    c.buffer = takeFrames(slot);
    if (c.buffer == nullptr)
        return false;
    c.kind = retro ? engine::TakeCommand::Kind::Retro : engine::TakeCommand::Kind::Arm;
    setBars(c, bars);
    c.capacity = engine_.takeCapacity();
    const bool sent = retro ? engine_.send(c) : sendArm(c);
    if (! sent)
        notify("TOO MANY PRESSES AT ONCE");
    else
        armSent_ = engine_.sent();
    logMade();
    return sent;
}

float* Home::takeFrames(int slot)
{
    const int made = audio_.made();
    const auto start = base::os::monotonicNs();
    const auto floats = 2 * static_cast<std::size_t>(engine_.takeCapacity());
    float* frames = audio_.recording(snap_, floats, engine_.sent());
    while (frames == nullptr && freeHistory()) // live recording comes first
        frames = audio_.recording(snap_, floats, engine_.sent());
    if (audio_.made() != made)
    {
        madeSlot_ = slot;
        madeMs_ = static_cast<double>(base::os::monotonicNs() - start) / 1e6;
    }
    if (frames == nullptr)
        notify(steps_.holding() == 0 && steps_.arrangementHolds() ? "NO MEMORY: TAKES IN THE ARRANGEMENT"
                                                                  : memoryNote(steps_.holding()));
    return frames;
}

void Home::logMade()
{
    if (madeSlot_ < 0)
        return;
    APP_LOG_INFO("takes", "TAKE %d frames made in %.1f ms", madeSlot_ + 1, madeMs_);
    madeSlot_ = -1;
}

// What the knobs are on the page shown, and whose: the takes to come or the selected take
const std::array<ParamId, 6>& Home::knobs() const noexcept
{
    return groovePage()   ? kGrooveKnobs
           : slicePages() ? kSliceKnobs
           : stemsPage()  ? kStemKnobs
           : nextTakes()  ? samplingKnobs()
                          : kTakeKnobs;
}
const std::array<ParamId, 6>& Home::samplingKnobs() const noexcept
{
    return pastWindow() ? kPastKnobs : window_.on() || fromLibrary() ? kWindowKnobs : kSamplingKnobs;
}
int Home::knobTarget() const noexcept
{
    return nextTakes() && ! takePage() ? kNextTakes : view_.takes.selected;
}

void Home::turn(int knob, int steps)
{
    if (fxPage())
        return editFx(knob, ParamEdit::Kind::Step, steps, shift_);
    if (loopPage())
        return editLoop(knob, ParamEdit::Kind::Step, steps);
    if (onStart()) // it does not show them
        return;
    const ParamId id = knobParam(knobs(), knob);
    if (id == ParamId::None)
        return;
    // A fast turn moves a parameter that accelerates further, never with SHIFT: its fine step a click
    auto& last = turnMs_[static_cast<std::size_t>(knob - 1)];
    const double since = last < 0 ? 1e9 : lastFrameMs_ - last;
    last = lastFrameMs_;
    if (! shift_)
        steps = accelerated(param(id), steps, since);
    edit({id, knobTarget(), ParamEdit::Kind::Step, steps, shift_});
}

bool Home::stemsReady(int slot)
{
    if (slot < 0)
        return false;
    const auto asset = padAudio_[static_cast<std::size_t>(slot)].asset;
    if (audio_.stems(asset) != nullptr)
        return true;
    notify(asset.valid() && splitting(asset) ? "WAIT, ITS STEMS ARE NOT READY" : "SHIFT + PAD SPLITS THE TAKE");
    return false;
}

bool Home::beginEdit(int slot, int what)
{
    if (slot < 0 || slot >= engine::kTakes ||
        view_.takes.cells[static_cast<std::size_t>(slot)].state != gui::home::TakeCell::State::Playing)
        return false;
    if (editMs_ >= 0 && (slot != editSlot_ || what != editWhat_))
    {
        editMs_ = -1; // another setting: the last one's turn is a step of its own
        keepSteps(lastFrameMs_);
    }
    editSlot_ = slot;
    editWhat_ = what;
    return true;
}

// The FX page's knobs, on the effect of the tile chosen: one of the selected take's, or MAIN's
void Home::editFx(int knob, ParamEdit::Kind kind, int value, bool fine)
{
    if (fxTile_ == gui::home::kFxMainTile)
    {
        MainFx to = mainFx_;
        to.edit(knob, kind, value, fine);
        changeMainFx(to);
        return;
    }
    const int slot = view_.takes.selected;
    if (! beginEdit(slot, kFxEdit + fxTile_ * (kFxAmountKnob + 1) + knob))
        return;
    auto k = shownControls(slot);
    auto& fx = k.fx[static_cast<std::size_t>(fxTile_)];
    if (knob != kFxPickKnob)
        fx = editFxValue(fx, knob, kind, value, fine);
    else // another effect starts with its knobs at rest
    {
        const auto type = kind == ParamEdit::Kind::Step ? stepFx(fx.type, value, false, false) : engine::FxType::None;
        if (type != fx.type)
            fx = engine::freshFx(type);
    }
    setControls(slot, k);
}

void Home::changeMainFx(const MainFx& to)
{
    if (to == mainFx_)
        return;
    mainFx_ = to;
    mainFxMs_ = lastFrameMs_;
    sendMainFx();
}

void Home::sendMainFx()
{
    if (mainFxOn_ || stripFx_.playing()) // one on its way out with a drop stays
        leavingFx_ = {};
    // The queue holds 64: full only if the audio stopped. frame() sends it again
    mainFxSent_ = engine_.send(mainFxCommand(engine::TakeCommand::Kind::MainFx));
}

// Where the beat the effects follow is now
FxNow Home::fxNow(double nowMs) const
{
    FxNow now;
    now.seconds = lastFrameMs_ < 0 ? 0 : (nowMs - lastFrameMs_) / 1000.0;
    if (const auto& m = masterBeats_; m.valid && m.bpm > 0)
    {
        now.beatsPerSecond = m.bpm / 60.0;
        now.beat = std::fmod(m.barBeat - 1 + std::max(0.0, nowMs - m.beatMs) / 1000.0 * now.beatsPerSecond, 4.0);
    }
    return now;
}

// The FX page's tiles, and the knobs of the one chosen
void Home::fillFx(double nowMs)
{
    const auto& t = view_.takes;
    const bool take =
        t.selected >= 0 && t.cells[static_cast<std::size_t>(t.selected)].state != gui::home::TakeCell::State::Empty;
    const engine::FxSlots fx = take ? shownControls(t.selected).fx : engine::FxSlots{};
    const FxNow now = fxNow(nowMs);
    for (std::size_t i = 0; i < fx.size(); ++i)
        fxPictures_.show(view_.fx[i], i, fx[i], now);
    fxPictures_.show(view_.fx[gui::home::kFxMainTile], gui::home::kFxMainTile, mainFxNow(), now);
    view_.fxTile = fxTile_;
    const bool main = fxTile_ == gui::home::kFxMainTile;
    if (! main && ! take)
        return;
    const auto& s = main ? mainFx_.chosen() : fx[static_cast<std::size_t>(fxTile_)];
    for (int knob = kFxPickKnob; knob <= kFxAmountKnob; ++knob)
        view_.encoders[static_cast<std::size_t>(knob - 1)] = fxEncoder(s, knob);
    if (main)
        view_.encoders[kFxAmountKnob - 1].name = "FX LEVEL"; // the panel's own knob: this one does nothing
}

// Every change of a parameter: SAMPLING's on the takes to come, performing mode's on a playing take
void Home::edit(const ParamEdit& e)
{
    auto& t = view_.takes;
    if (e.target != kNextTakes)
    {
        const int slot = e.target;
        if ((stemOf(e.id) >= 0 && ! stemsReady(slot)) || ! beginEdit(slot, static_cast<int>(e.id)))
            return;
        ParamContext ctx = context();
        ctx.beats = t.cells[static_cast<std::size_t>(slot)].beats;
        setControls(slot, editControl(shownControls(slot), e, ctx));
        return;
    }
    const ParamContext ctx = context();
    switch (e.id)
    {
    case ParamId::Input:
        if (e.kind == ParamEdit::Kind::Step)
            selectInput(e.value);
        else
            setInput(e.kind == ParamEdit::Kind::Set ? std::clamp(e.value, param(e.id).min, param(e.id).max)
                                                    : resetParam(e.id, 0));
        return;
    case ParamId::Length: // LENGTH wins over the deck's loop. At 0 (LOOP), it learns from the loop again
    {
        const int v = editParam(e, t.learnLength ? 0 : t.lengthBeats, 0, ctx);
        t.learnLength = v == 0;
        if (v != 0)
            t.lengthBeats = v;
        break;
    }
    case ParamId::Grid:
        t.gridBeats = editParam(e, t.gridBeats, startGrid_, ctx);
        break;
    case ParamId::Offset:
        t.offsetMs = editParam(e, t.offsetMs, startOffsetMs_, ctx);
        break;
    case ParamId::Window:
        if (e.kind == ParamEdit::Kind::Step)
            moveWindow(e.value, e.fine);
        else if (e.kind == ParamEdit::Kind::Reset)
        {
            window_.release();
            past_.release();
        }
        return;
    case ParamId::Jump:
        if (e.kind != ParamEdit::Kind::Step)
            return;
        if (window_.on())
            window_.jump(e.value, param(e.id).def);
        else if (pastWindow())
            past_.move(e.value * param(e.id).def);
        return;
    default:
        return;
    }
    sendSettings();
}

ParamContext Home::context() const noexcept
{
    const auto& t = view_.takes;
    ParamContext c;
    c.pitchRange = pitchRange_;
    c.loopBeats = t.loopBeats;
    c.lengthBeats = t.lengthBeats;
    c.sampleRate = sampleRate_;
    c.warp = warp_;
    if (t.selected >= 0 && t.selected < engine::kTakes)
        c.beats = t.cells[static_cast<std::size_t>(t.selected)].beats;
    return c;
}

// The encoder strip: what each knob does on the page and its value. SAMPLING sets the takes to come, performing
// shows the selected take.
void Home::fillEncoders(double nowMs)
{
    const auto& t = view_.takes;
    auto& e = view_.encoders;
    e = {};
    if (fxPage())
        return fillFx(nowMs);
    if (loopPage())
        return fillLoopKnobs();
    ParamContext ctx = context();
    if (! nextTakes() || takePage())
    {
        if (t.selected < 0 || t.cells[static_cast<std::size_t>(t.selected)].state == gui::home::TakeCell::State::Empty)
            return;
        const auto k = shownControls(t.selected);
        ctx.markerQuarters = k.warp.markerQuarters;
        const bool split = audio_.stems(padAudio_[static_cast<std::size_t>(t.selected)].asset) != nullptr;
        for (int knob = 1; knob <= 6; ++knob)
            if (const ParamId id = knobParam(knobs(), knob); id != ParamId::None)
            {
                auto& view = e[static_cast<std::size_t>(knob - 1)];
                view = encoderView(id, takeValue(k, id), ctx, takeStart(id, ctx));
                if (stemOf(id) >= 0 && ! split) // it plays all of its stems, and its knobs do nothing yet
                    view.value = "WHOLE", view.dim = true;
                view.mark =
                    id == ParamId::SliceGap && gui::home::fillsGaps(t.cells[static_cast<std::size_t>(t.selected)]);
            }
        return;
    }
    for (int knob = 1; knob <= 6; ++knob)
    {
        const ParamId id = knobParam(samplingKnobs(), knob);
        if ((id == ParamId::Window || id == ParamId::Jump) && ! windowed()) // the library has no track yet
            continue;
        int value = 0, start = 0;
        switch (id)
        {
        case ParamId::Input:
            value = picked_;
            break;
        case ParamId::Length:
            value = t.learnLength ? 0 : t.lengthBeats;
            break; // LOOP when the deck's loop sets it
        case ParamId::Grid:
            value = t.gridBeats;
            start = startGrid_;
            break;
        case ParamId::Offset:
            value = t.offsetMs;
            start = startOffsetMs_;
            break;
        case ParamId::Window:
            value = window_.fromBarOne();
            break;
        case ParamId::Jump:
            value = param(id).def;
            break;
        default:
            continue;
        }
        auto& view = e[static_cast<std::size_t>(knob - 1)];
        view = encoderView(id, value, ctx, start);
        if (id == ParamId::Window) // gray while it goes with the input
            view.dim = ! window_.pinned() && ! past_.pinned();
        if (id == ParamId::Window && pastWindow())
            view.value = showBack(past_.beatsBack());
        view.internal = id == ParamId::Input && gui::home::internalInput(value); // MAIN or a take: violet
        // Darker while it cannot move
        view.held = id == ParamId::Input && ! gui::home::deckInput(value) && recording();
    }
}

void Home::sendSettings()
{
    engine::TakeCommand c;
    c.kind = engine::TakeCommand::Kind::Settings;
    c.lengthBeats = view_.takes.lengthBeats;
    c.learnLength = view_.takes.learnLength;
    c.gridBeats = view_.takes.gridBeats;
    c.offsetMs = view_.takes.offsetMs;
    c.halfDouble = halfDouble_;
    c.launchBeats = launchBeats_;
    c.cueQuantize = cueQuantize_;
    c.warp = warp_;
    settingsSent_ = engine_.send(c); // the queue holds 64: full only if the audio stopped. frame() sends it again
}

// The followed deck's last beat to the engine, when it changed.
// The input deck's beats, where takes are cut, and the master's, where they play.
void Home::sendGrid(double nowMs)
{
    const auto send = [this, nowMs](engine::TakeCommand::Kind kind, const Beats& b, Sent& sent)
    {
        if (sent.once && b == sent.beats)
            return;
        // When a deck's beats start or stop counting: an armed take waits for them
        const char* which = kind == engine::TakeCommand::Kind::Grid ? "INPUT" : "MASTER";
        if (b.valid && ! sent.beats.valid)
            APP_LOG_INFO("takes", "GRID %s deck %d: beats at %.2f BPM", which, b.deck, b.bpm);
        else if (! b.valid && sent.beats.valid)
            APP_LOG_INFO("takes", "GRID %s deck %d: no beats, the last %.0f ms ago", which, sent.beats.deck,
                         nowMs - sent.beats.beatMs);
        engine::TakeCommand c;
        c.kind = kind;
        c.valid = b.valid;
        c.beatNs = static_cast<std::int64_t>(b.beatMs * 1e6);
        c.barBeat = b.barBeat;
        c.trackBeat = b.trackBeat;
        c.bpm = b.bpm;
        c.loopBeats = b.loopBeats;
        c.loopFirst = b.loopFirst;
        c.deck = b.deck;
        c.track = b.track;
        if (engine_.send(c))
            sent = {b, true};
    };
    send(engine::TakeCommand::Kind::Grid, beats_, sentInput_);
    send(engine::TakeCommand::Kind::MasterGrid, masterBeats_, sentMaster_);
}

// What the engine cuts the takes armed from now on from: LINE IN, or with INPUT inside Rephrase its MAIN or a take
void Home::sendSource()
{
    using gui::home::kInputMain, gui::home::kInputTake;
    engine::TakeCommand c;
    c.kind = engine::TakeCommand::Kind::Source;
    c.source = picked_ == kInputMain   ? engine::kSourceMain
               : picked_ >= kInputTake ? engine::kSourceTake + picked_ - kInputTake
                                       : engine::kSourceLineIn;
    constexpr double kTakesEffectMs = 50;
    sourceMs_ = lastFrameMs_ + kTakesEffectMs;
    heardPastNs_ = heardPastEndNs_ = 0; // the engine lets go of it with the source
    sourceSent_ = engine_.send(c);      // the queue holds 64: full only if the audio stopped. frame() sends it again
    sourceAt_ = engine_.sent();
    takeColumnsStale_ = true;
}

bool Home::inputSent() const noexcept
{
    return sourceSent_ && sentInput_.once && sentInput_.beats == beats_;
}

// A take armed or recording, or a new one of a playing pad. While one is, INPUT does not move into or out of Rephrase:
// the take would be cut from two sources.
bool Home::recording() const noexcept
{
    using S = engine::TakeState;
    const auto& snap = snap_;
    if (static_cast<std::int32_t>(armSent_ - snap.applied) > 0) // sent, not in the snapshot yet
        return true;
    for (const auto& t : snap.takes)
        if (t.state == S::Armed || t.state == S::Recording || t.next == S::Armed || t.next == S::Recording)
            return true;
    return false;
}

// The take INPUT is on while another pad records from it: it stays as it is, neither deleted nor taken again, until
// that take is whole. Taken again over itself, it plays on until the new one is whole.
bool Home::recordedFrom(int slot) const noexcept
{
    using S = engine::TakeState;
    if (picked_ - gui::home::kInputTake != slot)
        return false;
    const auto& takes = snap_.takes;
    for (std::size_t i = 0; i < takes.size(); ++i)
    {
        const auto& t = takes[i];
        if (static_cast<int>(i) != slot &&
            (t.state == S::Armed || t.state == S::Recording || t.next == S::Armed || t.next == S::Recording))
            return true;
    }
    return false;
}

// MASTER, then the players on the link by number. A picked player that left stays in the list until another is picked.
// KNOB 1: MASTER, the deck the input follows, 1 to 4, then LINE IN, LIBRARY, MAIN and the takes (InputPick.h).
void Home::selectInput(int steps)
{
    setInput(knobInput(picked_, view_.link.followed, steps));
}

// The deck the input follows (0: MASTER), LINE IN, or a source inside Rephrase. A deck of 1 to 4 fires input.select for
// the MIDI mapping. In MASTER, readLink fires it with each new master. Without a deck, the takes are cut on the
// master's beats, and the engine is told what they are cut from.
void Home::setInput(int number)
{
    using gui::home::kInputMain, gui::home::kInputTake, gui::home::deckInput;
    if (number == picked_)
        return;
    if (recording() && (! deckInput(number) || ! deckInput(picked_)))
    {
        notify("INPUT IS HELD WHILE A TAKE RECORDS");
        return;
    }
    picked_ = number;
    startsOnLine_ = false;
    if (number == 0)
    {
        autoSelect_.enter();
        APP_LOG_INFO("takes", "INPUT MASTER: follows the tempo master");
    }
    else if (! deckInput(number))
        APP_LOG_INFO("takes", "INPUT %s", gui::home::inputText(number).c_str());
    else
        APP_LOG_INFO("takes", "INPUT deck %d", number);
    if (number >= 1 && number <= 4)
        fire({"input.select", number});
    past_.letGo(); // they were the old input's
    takeHistory_.clear();
    sendSource();
    followLink(lastFrameMs_); // before any take on the new deck
    openWindow();             // the old input's is gone for the next press
}

void Home::tapTempo(double nowMs)
{
    if (! ownClock_.leads())
        return notify(view_.link.clock == gui::home::LinkView::Clock::Midi
                          ? "THE MIDI CLOCK SETS THE TEMPO. TURN SYNC OFF TO TAP"
                          : "THE MASTER DECK SETS THE TEMPO. TURN SYNC OFF TO TAP");
    const auto beat = taps_.tap(nowMs);
    char text[48];
    if (beat)
    {
        ownClock_.tapped(beat->bpm, beat->beatMs, beat->barBeat, nowMs);
        clockTapped_ = true;
        std::snprintf(text, sizeof text, "TEMPO %.1f BPM", ownClock_.tempo());
        APP_LOG_INFO("takes", "TAPPED %.1f BPM, beat %d", ownClock_.tempo(), beat->barBeat);
    }
    else
        std::snprintf(text, sizeof text, "TAP %d OF %d", taps_.count(), TapTempo::kNeeded);
    notify(text);
}

void Home::followLink(double nowMs)
{
    readLink(nowMs);
    leadClock(nowMs);
    sendGrid(nowMs);
}

void Home::readLink(double nowMs)
{
    using Phase = gui::home::LinkView::Phase;
    auto& v = view_.link;
    const int internal = gui::home::internalInput(picked_) ? picked_ : 0;
    if (link_ == nullptr)
    {
        v = {};
        v.internal = internal;
        beats_ = masterBeats_ = {};
        prepareDirect();
        return;
    }
    v.internal = internal;
    const auto& s = link_->read();
    using LP = prolink::LinkState::Phase;
    switch (s.state.phase)
    {
    case LP::Off:
        v.phase = Phase::Off;
        break;
    case LP::NoNetwork:
        v.phase = Phase::NoNetwork;
        break;
    case LP::NoCable:
        v.phase = Phase::NoCable;
        break;
    case LP::Addressing:
        v.phase = Phase::Addressing;
        break;
    case LP::Listening:
        v.phase = Phase::Listening;
        break;
    case LP::On:
        v.phase = Phase::On;
        break;
    case LP::NoNumber:
        v.phase = Phase::NoNumber;
        break;
    }
    if (s.state.onTrial && v.phase == Phase::On) // a number on an address it may drop is not a place on the link yet
        v.phase = Phase::Listening;
    v.hadCable = v.hadCable || v.connecting() || v.phase == Phase::On;
    v.number = s.state.number;
    v.address = s.state.address;
    v.devices = s.link.devices;

    v.playerCount = 0;
    int master = 0;
    for (int n = 1; n <= prolink::kMaxPlayer; ++n)
    {
        const auto& p = s.link.players[static_cast<std::size_t>(n)];
        if (! p.present)
            continue;
        v.players[static_cast<std::size_t>(v.playerCount++)] = {n, p.master, p.onAir, p.playing};
        if (p.master && master == 0)
            master = n;
    }
    v.masterNumber = master;
    // With SYNC SOURCE on a MIDI clock the tempo master gives the takes no beats
    const int leader = syncSource_ == SyncSource::Link ? master : 0;
    v.masterTempo = master != 0 ? s.link.players[static_cast<std::size_t>(master)].tempo : 0;
    for (int n = 1; n <= 4; ++n)
    {
        const auto& p = s.link.players[static_cast<std::size_t>(n)];
        auto& d = v.decks[static_cast<std::size_t>(n - 1)];
        d = {};
        if (! p.present)
            continue;
        d.present = true;
        d.hasStatus = p.hasStatus;
        d.playing = p.playing;
        d.master = p.master;
        d.onAir = p.onAir;
        d.sync = p.sync;
        d.tempo = p.tempo;
        d.barBeat = p.barBeat;
        d.looping = p.looping;
        d.loopBeats = p.loopBeats;
        d.model = p.name;
    }
    v.autoPick = picked_ == 0;
    v.followed = internal != 0 ? leader : v.autoPick ? master : picked_ == gui::home::kInputLine ? 0 : picked_;
    if (v.autoPick)
        if (const int deck = autoSelect_.follow(master); deck != 0)
        {
            APP_LOG_INFO("takes", "INPUT MASTER deck %d", deck);
            fire({"input.select", deck});
        }

    const auto& p = s.link.players[static_cast<std::size_t>(v.followed)]; // [0] is never present
    v.present = p.present;
    v.model = p.name;
    v.hasStatus = p.hasStatus;
    v.hasTrack = p.hasTrack;
    v.playing = p.playing;
    v.onAir = p.onAir;
    v.master = p.master;
    v.sync = p.sync;
    v.looping = p.looping;
    v.tempo = p.tempo;
    v.pitch = p.pitch;
    v.beat = p.beat;
    v.barBeat = p.barBeat;
    v.loopBeats = p.loopBeats;
    v.loopFirst = p.loopFirst;

    beats_ = beatsOf(p, v.followed, nowMs);
    if (const int deck = internal != 0 ? 0 : v.followed; deck != inputDeck_) // to another deck: marked on its lane
    {
        if (inputDeck_ != 0 && deck != 0)
        {
            switches_[static_cast<std::size_t>(nextSwitch_)] = {nowMs, deck};
            nextSwitch_ = (nextSwitch_ + 1) % static_cast<int>(switches_.size());
        }
        inputDeck_ = deck;
    }
    auto& titles = link_->titles();
    for (std::size_t n = 1; n < driveIn_.size(); ++n) // a drive put in may be another than the one there was
    {
        const auto& player = s.link.players[n];
        const std::array<bool, 2> in{player.present && player.usb, player.present && player.sd};
        for (std::size_t i = 0; i < in.size(); ++i)
            if (! std::exchange(driveIn_[n][i], in[i]) && in[i])
                titles.recheck({player.address, i == 0 ? prolink::kUsbSlot : prolink::kSdSlot});
    }
    // The decks' tracks' waveforms, read from the drives they are on
    auto& keys = keys_;
    keys = {};
    for (int n = 1; n <= 4; ++n)
    {
        const auto& d = s.link.players[static_cast<std::size_t>(n)];
        if (! d.present || d.trackId == 0 || d.trackSource < 1 || d.trackSource > prolink::kMaxPlayer)
            continue;
        const auto& source = s.link.players[static_cast<std::size_t>(d.trackSource)];
        if (source.present)
            keys[static_cast<std::size_t>(n - 1)] = {source.address, d.trackSlot, d.trackId};
    }
    if (const auto a = titles.wave(prolink::Titles::kListedWave); a.gone && a.key == listed_.key)
        listed_ = {}; // its drive was swapped for another
    keys[prolink::Titles::kListedWave] = listed_.key;
    titles.wantWaves(base::os::Ipv4{s.state.address}, keys);
    for (std::size_t i = 0; i < waves_.size(); ++i)
    {
        const auto a = titles.wave(static_cast<int>(i));
        waves_[i] = a.key == keys[i] && a.key.id != 0 ? a.wave : nullptr;
    }
    libraryClock_ = {};
    libraryClock_.number = 1;
    libraryClock_.input = true;
    libraryClock_.wave = waves_[prolink::Titles::kListedWave].get();
    for (int n = 1; n <= 4; ++n) // the decks of SAMPLING and view C
    {
        const auto& d = s.link.players[static_cast<std::size_t>(n)];
        auto& c = deckClocks_[static_cast<std::size_t>(n - 1)];
        const auto& wave = waves_[static_cast<std::size_t>(n - 1)];
        c = {};
        if (! d.present)
            continue;
        if (wave)
        {
            // Where it is: its last beat in the grid, and what it played since
            const bool packet = d.beatTrack != 0;
            const double since = d.playing ? nowMs - (packet ? d.beatMs : d.barBeatMs) : 0;
            c.wave = wave.get();
            c.positionMs = prolink::positionMs(*wave, packet ? d.beatTrack : d.beat, since, d.pitch);
            c.rate = 1 + d.pitch / 100;
        }
        const auto b = beatsOf(d, n, nowMs);
        c.number = n;
        c.clock = {b.valid, b.beatMs, b.barBeat, b.bpm};
        c.loop = {b.trackBeat, b.loopBeats, b.loopFirst};
        c.master = d.master;
        c.input = n == v.followed && internal == 0;
        c.playing = d.playing;
        c.onAir = d.onAir;
        c.model = d.name;
    }
    masterBeats_ = beatsOf(s.link.players[static_cast<std::size_t>(leader)], leader, nowMs);
    prepareDirect();
}

void Home::playOn(const ClockBeat& beat) noexcept
{
    masterBeats_ = {};
    masterBeats_.valid = true;
    masterBeats_.beatMs = beat.beatMs;
    masterBeats_.barBeat = beat.barBeat;
    masterBeats_.trackBeat = beat.trackBeat;
    masterBeats_.bpm = beat.bpm;
    view_.link.masterTempo = beat.bpm;
}

void Home::leadClock(double nowMs)
{
    using Clock = gui::home::LinkView::Clock;
    auto& v = view_.link;
    const bool fromMidi = syncSource_ == SyncSource::Midi;
    const auto midi = fromMidi ? clockIn_.beat(nowMs) : std::nullopt;
    if (midi && ownClock_.synced())
        playOn(*midi);
    auto clock = midi ? Clock::Midi : Clock::Master;
    if (ownClock_.synced() && masterBeats_.valid)
        ownClock_.follow({masterBeats_.beatMs, masterBeats_.barBeat, masterBeats_.trackBeat, masterBeats_.bpm});
    else
    {
        playOn(ownClock_.run(nowMs));
        clock = Clock::Own;
    }
    if (clock != clock_)
        APP_LOG_INFO("takes", "CLOCK %s at %.2f BPM",
                     clock == Clock::Own    ? "its own"
                     : clock == Clock::Midi ? "the MIDI clock's"
                                            : "the master's",
                     masterBeats_.bpm);
    v.clock = clock_ = clock;
    v.source = ! ownClock_.synced() ? Clock::Own : fromMidi ? Clock::Midi : Clock::Master;
    v.lineIn = picked_ == gui::home::kInputLine;
    if (v.internal == 0 && ! v.lineIn)
        return;
    // Cut on the beats the takes play on, whichever deck gives them
    beats_ = masterBeats_;
    beats_.deck = 0;
    beats_.track = 0;
    v.tempo = beats_.bpm;
}

bool Home::clockUsed() const noexcept
{
    using S = gui::home::TransportView::State;
    return clock_ != gui::home::LinkView::Clock::Own || clockTapped_ || view_.transport.state != S::Stopped ||
           snap_.sounds || static_cast<std::int32_t>(clockAsked_ - snap_.applied) > 0 || recording() ||
           arranger_.playing() || arranger_.recording();
}

void Home::countBars()
{
    using S = gui::home::TransportView::State;
    auto& t = view_.timeline;
    const bool own = clock_ == gui::home::LinkView::Clock::Own;
    const bool used = clockUsed();
    // What waits for a bar of the own clock begins on the next one, and that one is the first
    if (used && ! clockRuns_)
        firstBar_ = own && ! clockTapped_ && t.phase > 0.5f ? t.bar + 1 : t.bar;
    clockRuns_ = used;
    t.counting = t.beats && used && ! (own && view_.transport.state == S::Paused && ! recording());
    t.barShown = t.counting ? std::max<std::int64_t>(t.bar - firstBar_ + 1, 0) : 0;
}

void Home::wakeClock(double leadMs) noexcept
{
    if (clockUsed() || (nextTakes() && view_.link.lineIn)) // they cut the past on the beats it shows
        return;
    const double nowMs = static_cast<double>(base::os::monotonicNs()) / 1e6;
    if (! ownClock_.restart(nowMs, leadMs))
        return;
    playOn(ownClock_.run(nowMs));
    view_.timeline.phase = view_.timeline.lastPhase[0] =
        static_cast<float>(4 - leadMs * masterBeats_.bpm / 60000.0); // the arranger counts from it
    if (view_.link.lineIn)                                           // cut on the same beats
    {
        beats_ = masterBeats_;
        view_.link.tempo = beats_.bpm;
    }
    sendGrid(nowMs);
}

bool Home::sendArm(engine::TakeCommand c)
{
    if (askedMs_ >= 0)
        c.startNs = static_cast<std::int64_t>(askedMs_ * 1e6);
    return sendOnBar(c);
}

bool Home::sendOnBar(const engine::TakeCommand& c)
{
    wakeClock();
    if (! engine_.send(c))
        return false;
    clockAsked_ = engine_.sent();
    return true;
}

// A player's beats count while it plays a track and the last one is recent (two beats and a little).
Home::Beats Home::beatsOf(const prolink::Player& p, int number, double nowMs)
{
    Beats b;
    b.deck = number;
    const double beatMs = p.tempo > 0 ? 60000.0 / p.tempo : 0;
    b.valid = p.present && p.hasTrack && p.playing && p.tempo > 0 && p.beatMs > 0 && p.beatBar >= 1 &&
              nowMs - p.beatMs < 2 * beatMs + 100;
    if (b.valid)
    {
        b.beatMs = p.beatMs;
        b.barBeat = p.beatBar;
        b.trackBeat = p.beatTrack;
        b.bpm = p.tempo;
        b.loopBeats = p.looping ? p.loopBeats : 0;
        b.loopFirst = p.looping ? p.loopFirst : 0;
        b.track = p.track();
    }
    return b;
}

void Home::event(const engine::TakeEvent& e)
{
    using K = engine::TakeEvent::Kind;
    const int pad = e.slot + 1;
    if (const auto why = takeNotice(e); ! why.empty() && e.slot >= 0 && e.slot < engine::kTakes)
    {
        view_.takes.cells[static_cast<std::size_t>(e.slot)].notice = why;
        noticeUntilMs_[static_cast<std::size_t>(e.slot)] = lastFrameMs_ + kNoticeMs;
    }
    switch (e.kind)
    {
    case K::Transport:
    {
        using S = gui::home::TransportView::State;
        static constexpr const char* kNames[] = {"stopped", "waits for the next bar", "plays", "paused"};
        const auto at = static_cast<std::size_t>(std::clamp(static_cast<int>(e.value), 0, 3));
        // The MIDI mapping hears the transport as the engine applies each command. A pause is a stop to it
        const auto running = [](S s) { return s == S::Starting || s == S::Playing; };
        const auto before = view_.transport.state;
        view_.transport.state = static_cast<S>(at);
        if (! running(before) && running(view_.transport.state))
            fire({"play", 1});
        else if (running(before) && ! running(view_.transport.state))
            fire({"stop", 1});
        if (before != S::Stopped && view_.transport.state == S::Stopped)
            clockTapped_ = false;
        APP_LOG_INFO("takes", "TRANSPORT %s", kNames[at]);
        break;
    }
    case K::Refused:
    {
        static constexpr const char* kWhy[] = {"THE DECK GIVES NO BEATS", "NOT ENOUGH AUDIO YET",
                                               "THE DECK HAS NOT PLAYED THAT LONG"};
        if (static_cast<int>(e.value) == engine::kRefusedOnMain)
        {
            notify("TAKE " + std::to_string(pad) + " STAYS: IT IS ON MAIN OR ABOUT TO BE");
            APP_LOG_INFO("takes", "TAKE %d does not give way, MAIN has it", pad);
            break;
        }
        const auto why = static_cast<std::size_t>(std::clamp(static_cast<int>(e.value), 0, 2));
        notify(std::string("NOTHING CAUGHT: ") + kWhy[why]);
        APP_LOG_INFO("takes", "TAKE %d refused: %s", pad, kWhy[why]);
    }
    break;
    case K::Realigned:
        APP_LOG_INFO("takes", "TAKE %d %s by %+.1f ms", pad, eventName(e.kind), e.value * 1000.0 / engine_.rate());
        break;
    case K::Bar:
        APP_LOG_INFO("takes", "BAR take %d off by %+.2f ms, the bar %+.2f ms from four beats", pad,
                     e.value * 1000.0 / engine_.rate(), e.aux * 1000.0 / engine_.rate());
        break;
    case K::Cancelled:
    case K::Lost:
        APP_LOG_INFO("takes", "TAKE %d %s (%.0f)", pad, eventName(e.kind), e.value);
        break;
    case K::Started: // what the input deck plays now, kept for the take's name
    {
        const auto& link = view_.link;
        using gui::home::kInputMain, gui::home::kInputTake;
        if (e.slot >= 0 && e.slot < engine::kTakes)
        {
            auto& source = sources_[static_cast<std::size_t>(e.slot)];
            if (link.internal == kInputMain) // inside Rephrase: no deck, the master's tempo
                source = {"main", link.tempo, 0, 0, 0};
            else if (link.lineIn)
                source = {"line in", link.tempo, 0, 0, 0};
            else if (link.internal >= kInputTake)
                source = {sources_[static_cast<std::size_t>(link.internal - kInputTake)].title, link.tempo, 0, 0, 0};
            else
                source = {link.titleState == gui::home::LinkView::Title::Found ? link.title : std::string{}, link.tempo,
                          link.followed, link.trackSource, link.trackId};
        }
        APP_LOG_INFO("takes", "TAKE %d %s (%.0f)", pad, eventName(e.kind), e.value);
        break;
    }
    case K::Finished:
    {
        const auto& i = snap_.takes[static_cast<std::size_t>(e.slot)];
        APP_LOG_INFO("takes", "TAKE %d finished: %d beats at %.2f BPM", pad, static_cast<int>(e.value),
                     static_cast<double>(i.bpm));
        // Its name, from what the input deck played when its cut began
        names_[static_cast<std::size_t>(e.slot)] =
            takeName(takeName_, takeFields(sources_[static_cast<std::size_t>(e.slot)], static_cast<double>(i.bpm),
                                           static_cast<int>(e.value), ++takesCut_));
        APP_LOG_INFO("takes", "TAKE %d named", pad);
        break;
    }
    default:
        APP_LOG_INFO("takes", "TAKE %d %s (%.0f)", pad, eventName(e.kind), e.value);
        break;
    }
}

// A touch on the screen: the layout selector, the IN meter for the input monitor, or a deck to make the input, as
// knob 1 does.
bool Home::touchKnob(int x, int y)
{
    const int knob = gui::home::encoderAt(x, y);
    if (knob > 0)
        resetKnob(knob);
    return knob > 0;
}

void Home::touch(int x, int y)
{
    APP_LOG_DEBUG("app", "TOUCH %d %d", x, y);
    const auto shown = gui::home::frameOf(view_);
    if (const int at = gui::home::hasTiles(shown) ? gui::home::layoutAt(x, y) : -1; at >= 0)
        pickLayout(at);
    else if (gui::home::hasKnobs(shown) && touchKnob(x, y))
        return;
    else if (gui::home::inMeterAt(shown, x, y))
        setInputMonitor(! view_.inputMonitor);
    else if (const int tile = fxPage() ? gui::home::fxTileAt(x, y) : -1; tile >= 0)
        fxTile_ = tile;
    else if (const int cell = groovePads() ? gui::home::grooveCellAt(x, y) : -1; cell >= 0)
    {
        groovePad(cell, lastFrameMs_); // a tap: only the panel's pads hold a fill
        groovePadUp(cell, lastFrameMs_);
    }
    else if (shown == gui::home::Frame::Capture && gui::home::kCaptureWave.holds(x, y))
        touchWave(x, y);
    else if (const int row = gui::home::startSessionAt(shown, x, y); row >= 0)
        loadShown(row);
    else if (const int range = gui::home::snapshotPageAt(shown, x, y); range >= 0)
        pickSnapshotPage(range);
    else if (const int key = gui::home::snapshotAt(shown, x, y); key >= 0)
    {
        const int index = snapshotPage_ * kSnapshotsPerPage + key;
        stepDown(index, shift_, lastFrameMs_); // a tap: only the panel's keys hold to delete
        stepUp(index, lastFrameMs_);
    }
    else if (const int type = stemsPage() ? gui::home::stemTypeAt(x, y) : -1; type >= 0)
        pickStemType(type);
    else if (const int slot = stemsPage() ? page_.slotOf(gui::home::stemPadAt(view_.stemType, x, y)) : -1; slot >= 0)
    {
        if ((view_.stemType >= 0 && ! track_.on()) || shift_) // as its pad does
            stemPad(slot, lastFrameMs_);
        else
            selectTake(slot); // as on the other pages
    }
    else if (loopPage() && view_.loop.on && gui::home::kLoopExitBox.holds(x, y))
        exitLoop();
    else if (const int loop = loopPage() ? gui::home::loopPadAt(x, y) : -1; loop >= 0)
    {
        loopPress(loop); // a tap: only the panel's pads are held
        loopRelease(loop);
    }
    else if (const int pad = gui::home::takeAt(view_, x, y); page_.slotOf(pad) >= 0)
        selectTake(page_.slotOf(pad)); // nothing is cued or switched
    else if (const int deck = gui::home::deckAt(shown, view_.timeline, view_.link.lineIn, x, y); deck != 0)
        setInput(deck);
    else if (shown == gui::home::Frame::Arranger)
        touchArranger(x, y);
}

// A tap on a knob's label or value puts it back. SAMPLING: MASTER, the deck's loop, and GRID and OFFSET as they
// started. Performing: the selected take's knob as a take starts.
void Home::resetKnob(int knob)
{
    if (fxPage())
        return editFx(knob, ParamEdit::Kind::Reset, 0, false);
    if (loopPage())
        return editLoop(knob, ParamEdit::Kind::Reset, 0);
    const ParamId id = knobParam(knobs(), knob);
    if (id != ParamId::None)
        edit({id, knobTarget(), ParamEdit::Kind::Reset, 0, false});
}

engine::TakeControls Home::shownControls(int slot) const noexcept
{
    const auto i = static_cast<std::size_t>(slot);
    return engine::rescaleControls(controls_[i], controlsBeats_[i], view_.takes.cells[i].beats);
}

void Home::setControls(int slot, const engine::TakeControls& k)
{
    if (k == shownControls(slot) || switchWaits(slot))
        return;
    const auto i = static_cast<std::size_t>(slot);
    const auto kept = engine::keepControls(controls_[i], controlsBeats_[i], k, view_.takes.cells[i].beats);
    engine::TakeCommand c;
    c.kind = engine::TakeCommand::Kind::Controls;
    c.slot = slot;
    c.controls = kept.controls;
    c.countBeats = kept.beats; // the count they were set in
    c.take = seen_[i];         // a take that replaced it since ignores them
    if (engine_.send(c))
    {
        controls_[i] = c.controls;
        controlsBeats_[i] = c.countBeats;
        editMs_ = lastFrameMs_;
    }
}

void Home::setTimelineSpan(int backBars, int aheadBars)
{
    backBars_ = std::clamp(backBars, 1, 16);
    aheadBars_ = std::clamp(aheadBars, 1, 16);
}

// BAR 1 to 4, but on the FX page, and the layouts' boxes: the layout, out of SAMPLING and the pages over it. A take
// being recorded goes on.
void Home::pickLayout(int index)
{
    if (index < 0 || index >= gui::home::kLayouts)
        return;
    setSampling(false);
    setOver(PageKind::Layout);
    setLayout(index);
}

void Home::setLayout(int index)
{
    if (index < 0 || index >= gui::home::kLayouts || index == static_cast<int>(view_.layout))
        return;
    view_.layout = static_cast<gui::home::Layout>(index);
    askTrack();
    keptChanged_ = true;
    APP_LOG_INFO("app", "LAYOUT %s", gui::home::kLayoutNames[index]);
}

// The mode, SAMPLING (recording) or performing, and the input monitor with it (app/Modes.h)
void Home::setMode(ModeState to)
{
    if (to.sampling != view_.sampling)
    {
        view_.sampling = to.sampling;
        engine_.setPhonesTakes(! to.sampling); // while sampling, PHONES is the input's alone
        setOver(PageKind::Layout);             // a page of the other mode does not stay over this one
        track_.off();                          // the pads record there, and launch here
        askTrack();
        keptChanged_ = true;
        APP_LOG_INFO("app", "MODE %s", to.sampling ? "SAMPLING" : "PERFORMING");
    }
    if (to.monitor != view_.inputMonitor)
        setInputMonitor(to.monitor);
}

// Into SAMPLING or out of it, as its key does
void Home::setSampling(bool on)
{
    if (on != view_.sampling)
        setMode(samplingPress({view_.sampling, view_.inputMonitor}, false));
}

// The input monitor: LINE IN, or the track takes are read from, in PHONES with the takes. The engine never puts it on
// MAIN.
void Home::setInputMonitor(bool on)
{
    view_.inputMonitor = on;
    engine_.setInputMonitor(on && ! view_.link.fromTrack); // the track is heard in its place (hearTrack)
    keptChanged_ = true;
    APP_LOG_INFO("app", "MONITOR %s", on ? "on" : "off");
}

void Home::readTakes(double nowMs)
{
    auto& t = view_.takes;
    const auto& s = snap_;
    view_.transport.startBeats = s.startBeats;
    view_.transport.stops = s.stopping;
    view_.page = fxPage()         ? gui::home::HomePage::Fx
                 : onStart()      ? gui::home::HomePage::Start
                 : stemsPage()    ? gui::home::HomePage::Stems
                 : groovePage()   ? gui::home::HomePage::Groove
                 : slicePages()   ? gui::home::HomePage::Slice
                 : arrangerPage() ? gui::home::HomePage::Arranger
                                  : gui::home::HomePage::None;
    view_.track = track_.on();
    t.focus = -1;
    t.deckTempo = static_cast<float>(view_.link.tempo);
    // From MAIN, its own loop comes before the deck's, as in the engine
    const bool mainLoops = picked_ == gui::home::kInputMain && s.loop.spec.on();
    t.loopBeats = engine::takeBeats(mainLoops ? static_cast<std::uint32_t>(engine::Looper::wholeBeats(s.loop.spec))
                                    : fromLibrary() ? 0
                                                    : beats_.loopBeats,
                                    0);
    // Many takes can finish on one bar: their overviews are read a slice a turn and their hits one take a turn, so the
    // screen never waits for a whole set of takes.
    std::uint32_t budget = kOverviewFramesPerTurn;
    bool hitsLogged = false;
    for (int i = 0; i < engine::kTakes; ++i)
    {
        const auto& in = s.takes[static_cast<std::size_t>(i)];
        auto& c = t.cells[static_cast<std::size_t>(i)];
        const bool undoing = applying(i, s); // the take an undo brings back is not there yet: keep what it gave
        if (in.state == engine::TakeState::Playing && in.id != seen_[static_cast<std::size_t>(i)] && ! undoing)
            adopt(i, in);
        c.state = static_cast<gui::home::TakeCell::State>(in.state);
        if (in.state != engine::TakeState::Playing && ! undoing)
            names_[static_cast<std::size_t>(i)].clear();
        c.name = names_[static_cast<std::size_t>(i)];
        c.title = titleOf(c.name, takeName_);
        c.onMain = in.onMain;
        c.muted = in.onMain && view_.transport.state == gui::home::TransportView::State::Paused;
        c.startWait = in.startWait;
        c.stopWait = in.stopWait;
        c.next = static_cast<gui::home::TakeCell::State>(in.next);
        c.nextWaiting = in.nextWaiting;
        c.nextBeats = in.nextBeats;
        c.nextProgress = in.nextProgress;
        c.nextWaitBeats = in.nextWaitBeats;
        c.waiting = in.waiting;
        c.reading = directs_[static_cast<std::size_t>(i)].ticket != 0;
        c.beats = in.beats;
        c.bpm = in.cutFramesPerBeat > 0 ? static_cast<float>(60.0 * sampleRate_ / in.cutFramesPerBeat) : 0.0f;
        c.progress = in.progress;
        c.roundBeats = in.roundBeats;
        c.roundStart = in.roundStart;
        c.tempoScale = in.tempoScale;
        c.positionShare = in.positionShare;
        if (! c.notice.empty() &&
            (nowMs >= noticeUntilMs_[static_cast<std::size_t>(i)] || in.state != engine::TakeState::Empty))
            c.notice.clear();
        c.waitBeats = in.waitBeats;
        c.launchBeats = in.launchBeats;
        // Where it was cut, on this clock, as the engine says: a retro take can be whole before a frame sees it record
        auto& cut = cuts_[static_cast<std::size_t>(i)];
        const double beatMs = in.bpm > 0 ? 60000.0 / static_cast<double>(in.bpm) : 0;
        if (in.state == engine::TakeState::Empty || in.state == engine::TakeState::Armed)
            cut = {};
        else if (cut.startMs < 0 && in.cutAgoMs >= 0)
            cut.startMs = nowMs - static_cast<double>(in.cutAgoMs);
        if (in.state == engine::TakeState::Playing && cut.startMs >= 0)
            cut.endMs = cut.startMs + in.beats * beatMs;
        if (in.state != engine::TakeState::Playing)
        {
            overviewDone_[static_cast<std::size_t>(i)] = false;
            overviewParts_[static_cast<std::size_t>(i)].next = 0;
        }
        else if (! overviewDone_[static_cast<std::size_t>(i)] && in.frames != 0)
            overview(i, in.buffer, in.frames, budget);
        c.sliced = in.warp.mode == engine::Warp::Slice;
        c.markerBeats = static_cast<float>(in.warp.markerQuarters) / 4;
        c.stepBeats = static_cast<float>(in.stepQuarters) / 4;
        c.sliceGap = static_cast<gui::home::TakeCell::SliceGap>(in.warp.gap);
        c.speed = in.rate;
        // Only a take that follows like a record changes pitch
        c.tempoOff = in.state == engine::TakeState::Playing && ! c.sliced &&
                     std::fabs(in.rate - 1.0f) * 100.0f > gui::home::kTempoOffPercent;
        // A playing take's frames stay as they are: nothing is cut into them until it is gone
        if (hitsToLog_[static_cast<std::size_t>(i)] && ! hitsLogged && overviewDone_[static_cast<std::size_t>(i)] &&
            in.state == engine::TakeState::Playing && in.frames != 0)
        {
            logHits(i, in.buffer, in.frames, in.beats, engine_.rate(), overviewPeak_[static_cast<std::size_t>(i)]);
            hitsToLog_[static_cast<std::size_t>(i)] = false;
            hitsLogged = true;
        }
        if (t.focus < 0 && (in.state == engine::TakeState::Armed || in.state == engine::TakeState::Recording ||
                            in.next != engine::TakeState::Empty))
            t.focus = i;
    }
    if (slicePages() || fxPage())
        readSliceWave(budget);
    fillGroove();
    keepAudio(s);
    readSplits();
    fillStems();
    readStemWaves(budget);
    readDetails(budget);
    fillLoop();
    wear(nowMs);
    fillGate();
    fillSnapshots();
}

// A whole take is copied to an asset of its exact size, one take a turn, and the engine reads it from there: its
// recording buffer is free again for the next cut. A take that does not fit plays on from its recording buffer, and
// no step is kept and nothing saved until it is copied.
void Home::keepAudio(const engine::TakesSnapshot& s)
{
    bool copied = false;
    for (std::size_t i = 0; i < s.takes.size(); ++i)
    {
        const auto& in = s.takes[i];
        auto& pad = padAudio_[i];
        if (applying(static_cast<int>(i), s))
            continue;
        if (in.state != engine::TakeState::Playing || in.clearing)
        {
            if (pad.asset.valid())
                audio_.release(pad.asset, engine_.sent());
            pad = {};
            continue;
        }
        const bool kept = in.id == pad.id && pad.asset.valid();
        if (kept && audio_.stems(pad.asset) != in.stems)
        {
            // Split since the engine got it
            if (sendAudio(static_cast<int>(i), in.id, pad.asset))
                applyAt_[i] = engine_.sent();
            continue;
        }
        if (copied || kept || in.buffer == nullptr || in.frames == 0)
            continue;
        const auto start = base::os::monotonicNs();
        const auto asset = audio_.add(in.buffer, in.frames);
        if (! asset.valid())
        {
            // No step to let go now: it plays on from its recording buffer, tried again each turn, and the history
            // waits
            if (! freeHistory() && pad.id != in.id)
            {
                APP_LOG_WARN("takes", "TAKE %d not copied: no memory left", static_cast<int>(i) + 1);
                if (pad.asset.valid())
                    audio_.release(pad.asset, engine_.sent());
                pad = {{}, in.id};
            }
            continue;
        }
        copied = true;
        APP_LOG_INFO("takes", "TAKE %d copied in %.1f ms, %.1f MiB of assets", static_cast<int>(i) + 1,
                     static_cast<double>(base::os::monotonicNs() - start) / 1e6,
                     static_cast<double>(audio_.assetBytes()) / (1024.0 * 1024.0));
        const bool sent = sendAudio(static_cast<int>(i), in.id, asset);
        if (sent && pad.asset.valid())
            audio_.release(pad.asset, engine_.sent());
        if (sent)
        {
            pad = {asset, in.id};
            splitAhead(static_cast<int>(i), asset);
        }
        else
            audio_.release(asset, engine_.sent());
    }
    audio_.collect(s);
}

// Take `id` of `slot` is read from `asset` from now on
bool Home::sendAudio(int slot, std::uint32_t id, AudioPool::Handle asset)
{
    engine::TakeCommand c;
    c.kind = engine::TakeCommand::Kind::Rebind;
    c.slot = slot;
    c.take = id;
    c.buffer = audio_.frames(asset);
    c.stems = audio_.stems(asset);
    return engine_.send(c);
}

bool Home::transport(engine::TakeCommand::Kind kind, bool keepCue)
{
    engine::TakeCommand t;
    t.kind = kind;
    t.keepCue = keepCue;
    const bool sent = kind == engine::TakeCommand::Kind::Play ? sendOnBar(t) : engine_.send(t);
    if (! sent)
        notify("TOO MANY PRESSES AT ONCE");
    return sent;
}

Session Home::session(const engine::TakesSnapshot& s) const
{
    Session out{};
    for (std::size_t i = 0; i < out.size(); ++i)
    {
        const auto& in = s.takes[i];
        const auto& pad = padAudio_[i];
        if (in.state == engine::TakeState::Playing && ! in.clearing && pad.asset.valid() && pad.id == in.id)
            out[i] = {pad.asset,         in.id,     in.cutBeats, in.cutFramesPerBeat, controls_[i],
                      controlsBeats_[i], names_[i], sources_[i]};
    }
    return out;
}

// An edit is a step once it is done: a take once its audio is copied, a knob once it rests.
bool Home::keepSteps(double nowMs, bool fills)
{
    const auto& s = snap_;
    if ((groovePads_.held() && ! fills) || static_cast<std::int32_t>(s.applied - appliedAt_) < 0 ||
        (editMs_ >= 0 && nowMs - editMs_ < kEditRestMs) || ! copied(s) || switching())
        return false;
    const Session now = session(s);
    followSteps(now);
    if (steps_.commit(now, engine_.sent()))
        APP_LOG_INFO("takes", "UNDO step %zu kept", steps_.undoSteps());
    return true;
}

bool Home::keepEdits()
{
    editMs_ = -1;
    return keepSteps(lastFrameMs_);
}

bool Home::switching() const noexcept
{
    return static_cast<std::int32_t>(snap_.applied - armedAt_) < 0 ||
           std::any_of(snap_.takes.begin(), snap_.takes.end(), [](const auto& t) { return t.switching; });
}

// A pad's own command would be undone by its switch on the bar, or the switch by it
bool Home::switchWaits(int slot)
{
    if (! snap_.takes.at(static_cast<std::size_t>(slot)).switching &&
        static_cast<std::int32_t>(snap_.applied - armedAt_) >= 0)
        return false;
    notify(switchText());
    return true;
}

const char* Home::switchText() const noexcept
{
    return switchFor_ == SwitchFor::Stems         ? "WAIT FOR THE STEMS"
           : switchFor_ == SwitchFor::Cue         ? "WAIT FOR MAIN'S TAKES"
           : switchFor_ == SwitchFor::Arrangement ? "WAIT FOR THE ARRANGEMENT"
                                                  : "WAIT FOR THE SNAPSHOT";
}

bool Home::recordingHolds(const char* what)
{
    if (! recording())
        return false;
    notify(std::string("NO ") + what + " WHILE A TAKE RECORDS");
    return true;
}

void Home::cancelLaunches()
{
    if (! switching())
        return;
    switchMain_ = 0;
    if (stemStep_ && std::exchange(stemLaunched_, 0) != 0)
        stemStep_ = steps_.amend(Session(steps_.current()), engine_.sent(), 0);
}

// Before a step of the history: the pads as they are kept first, a knob still turning a step of its own. The
// decks' beats still on their way to the engine do not hold it up.
bool Home::canStep(const char* what)
{
    if (recordingHolds(what))
        return false;
    if (switching())
    {
        notify(switchText());
        return false;
    }
    editMs_ = -1;
    if (! engine_.editsApplied(snap_.applied) || ! keepSteps(lastFrameMs_, true))
    {
        notify("WAIT FOR THE LAST EDIT");
        APP_LOG_INFO("takes", "%s refused: %u of %u commands taken", what, snap_.applied, engine_.sent());
        return false;
    }
    return true;
}

void Home::step(bool redo)
{
    if (! canStep(redo ? "REDO" : "UNDO"))
        return;
    const Session from = steps_.current();
    const std::uint32_t undone = steps_.launched();
    const Session* to = redo ? steps_.redo() : steps_.undo();
    if (to == nullptr)
    {
        notify(redo ? "NOTHING TO REDO" : "NOTHING TO UNDO");
        return;
    }
    groovePads_.cancel(); // the step says what each take plays, not a fill let go later
    // A launch from the stem page goes back with its stems, or comes again with them: on the launch quantize too, so
    // that no stem plays twice until then
    const std::uint32_t main = onMain(), launched = redo ? steps_.launched() : undone;
    if ((launched & (redo ? ~main : main)) != 0)
    {
        std::uint32_t which = launched;
        for (std::size_t i = 0; i < to->size(); ++i)
            if ((*to)[i] != from[i])
                which |= 1u << i;
        if (! switchPads(from, *to, redo ? main | launched : main & ~launched, which))
        {
            (void)(redo ? steps_.undo() : steps_.redo());
            return;
        }
        switchFor_ = SwitchFor::Stems;
        stemStep_ = false; // a step of its own, whatever is added to it
    }
    else
        apply(from, *to);
    stepHolds_.cancel(); // a held step meant a snapshot of the step before
    notify(redo ? "REDONE" : "UNDONE");
    APP_LOG_INFO("takes", "%s, %zu steps back, %zu ahead", redo ? "REDO" : "UNDO", steps_.undoSteps(),
                 steps_.redoSteps());
}

// Each pad that differs: emptied, its knobs set, or its take restored. The app keeps what the session gives at once,
// and the snapshot catches up once the engine takes the commands (applying()).
void Home::apply(const Session& from, const Session& to, bool stopped, bool fromTop)
{
    using K = engine::TakeCommand::Kind;
    for (std::size_t i = 0; i < to.size(); ++i)
    {
        const auto& want = to[i];
        if (want == from[i])
            continue;
        engine::TakeCommand c;
        c.slot = static_cast<int>(i);
        const int countBeats = want.countBeats > 0 ? want.countBeats : want.cutBeats;
        if (want.empty())
            c.kind = K::Clear;
        else if (want.asset == from[i].asset && want.id == from[i].id)
        {
            c.kind = K::Controls;
            c.controls = want.controls;
            c.countBeats = countBeats;
            c.take = want.id;
        }
        else
        {
            c.kind = K::Restore;
            c.restored = {want.id,
                          audio_.frames(want.asset),
                          audio_.length(want.asset),
                          want.cutBeats,
                          want.cutFramesPerBeat,
                          want.controls,
                          countBeats,
                          stopped,
                          audio_.stems(want.asset),
                          fromTop};
            if (c.restored.buffer == nullptr)
                continue;
        }
        if (! engine_.send(c))
        {
            notify("TOO MANY PRESSES AT ONCE");
            continue;
        }
        took(c.slot, want, c.kind == K::Controls ? Took::Knobs : c.kind == K::Restore ? Took::Take : Took::Empty);
    }
}

void Home::took(int slot, const PadTake& want, Took what)
{
    const auto i = static_cast<std::size_t>(slot);
    appliedAt_ = applyAt_[i] = engine_.sent();
    controls_[i] = want.controls;
    controlsBeats_[i] = want.countBeats;
    names_[i] = want.name;
    sources_[i] = want.source;
    if (what == Took::Knobs)
        return;
    auto& pad = padAudio_[i];
    if (pad.asset.valid())
        audio_.release(pad.asset, engine_.sent());
    pad = {};
    if (what == Took::Take)
    {
        audio_.retain(want.asset);
        pad = {want.asset, want.id};
        seen_[i] = 0; // adopted as a take of its own, its knobs kept
        cuts_[i] = {};
    }
}

std::uint32_t Home::onMain() const noexcept
{
    std::uint32_t mask = 0;
    for (std::size_t i = 0; i < snap_.takes.size(); ++i)
        if (const auto& t = snap_.takes[i];
            t.state == engine::TakeState::Playing && ! t.clearing && ((t.onMain && ! t.stopWait) || t.startWait))
            mask |= 1u << i;
    return mask;
}

Snapshot Home::heardNow() const
{
    Snapshot now{steps_.current(), onMain(), loopNow()};
    for (int i = 0; i < engine::kTakes; ++i)
    {
        const auto k = static_cast<std::size_t>(i);
        const auto& t = snap_.takes[k];
        if ((now.main >> i & 1) != 0 && ! t.startWait && ! applying(i, snap_) && now.pads[k].id == t.id)
            now.pads[k].controls.groove = t.groove;
    }
    return now;
}

void Home::store(int index)
{
    if (! canStep("SNAPSHOT"))
        return;
    scene_ = index;
    if (steps_.store(index, heardNow(), engine_.sent()))
    {
        notify("SNAPSHOT " + std::to_string(index + 1) + " STORED");
        APP_LOG_INFO("takes", "SNAPSHOT %d stored, undo step %zu", index + 1, steps_.undoSteps());
    }
    else
        notify("SNAPSHOT " + std::to_string(index + 1) + " IS THE SAME");
}

void Home::stepDown(int index, bool shift, double nowMs)
{
    const bool empty = steps_.snapshots().at(static_cast<std::size_t>(index)) == nullptr;
    if (empty)
        store(index);
    else if (! shift && gate_.on()) // it goes with the drop
        gate_.stackSnapshot(index, steps_.snapshots().at(static_cast<std::size_t>(index)));
    else if (! shift)
    {
        if (! rearm(index))
            arm(index);
    }
    else // a tap stores over it, a hold deletes it (frame)
    {
        stepHolds_.press(index, nowMs);
        notify("HOLD TO DELETE SNAPSHOT " + std::to_string(index + 1));
    }
}

void Home::stepUp(int index, double nowMs)
{
    if (stepHolds_.release(index, nowMs))
        store(index);
}

void Home::removeSnapshot(int index)
{
    if (! canStep("SNAPSHOT"))
        return;
    if (! steps_.remove(index, engine_.sent()))
        return;
    if (scene_ == index)
        scene_ = -1;
    notify("SNAPSHOT " + std::to_string(index + 1) + " DELETED");
    APP_LOG_INFO("takes", "SNAPSHOT %d deleted, undo step %zu", index + 1, steps_.undoSteps());
}

bool Home::snapshotReady(int index)
{
    const auto& snap = steps_.snapshots().at(static_cast<std::size_t>(index));
    if (snap == nullptr)
    {
        notify("SNAPSHOT " + std::to_string(index + 1) + " IS EMPTY");
        return false;
    }
    return canStep("SNAPSHOT") && hasTakes(index);
}

bool Home::hasTakes(int index)
{
    return hasTakes(*steps_.snapshots().at(static_cast<std::size_t>(index)), "SNAPSHOT " + std::to_string(index + 1));
}

bool Home::hasTakes(const Snapshot& snap, const std::string& name)
{
    for (const auto& p : snap.pads)
        if (! p.empty() && audio_.frames(p.asset) == nullptr)
        {
            notify(name + " HAS LOST A TAKE");
            return false;
        }
    return true;
}

namespace
{
constexpr std::uint32_t kAllPads = (1u << engine::kTakes) - 1;

engine::TakeCommand switchCancel() noexcept
{
    engine::TakeCommand c;
    c.kind = engine::TakeCommand::Kind::SwitchCancel;
    return c;
}
} // namespace

// Each pad gets its part of the snapshot on the next bar, as one step: its take kept with the snapshot's knobs, put
// back, or deleted, and on MAIN or not. What plays on MAIN is never a step.
bool Home::arm(int index, bool drop)
{
    if (! snapshotReady(index))
        return false;
    const Snapshot to = *steps_.snapshots().at(static_cast<std::size_t>(index)); // the history may let go of it below
    groovePads_.cancel(); // the snapshot says what each take plays, not a fill let go later
    loopPads_.cancel();
    // All it plays starts from the top on the same bar, so its takes always meet the same way
    if (! switchPads(steps_.current(), to.pads, to.main, kAllPads, kAllPads, 0, drop, &to.loop))
        return false;
    waiting_ = {};
    if (! drop)
    {
        waiting_.index = index;
        waiting_.scene = scene_;
        waiting_.before = steps_.current();
    }
    switchFor_ = SwitchFor::Snapshot;
    stemStep_ = false;
    scene_ = index;
    waiting_.step = drop ? steps_.commit(to.pads, engine_.sent()) : steps_.propose(to.pads, engine_.sent());
    if (waiting_.step)
        APP_LOG_INFO("takes", "SNAPSHOT %d armed, undo step %zu", index + 1, steps_.undoSteps());
    else
        APP_LOG_INFO("takes", "SNAPSHOT %d armed", index + 1);
    notify("SNAPSHOT " + std::to_string(index + 1));
    return true;
}

void Home::holdCued(const Snapshot& snap)
{
    for (const auto& p : snap.pads)
        audio_.retain(p.asset);
    for (const auto& p : cued_.pads)
        audio_.release(p.asset, engine_.sent());
    cued_ = snap;
}

// CUE as the engine has it. What MAIN plays when it turns on is kept, for dropCue().
void Home::followCue()
{
    using C = engine::CueState;
    const auto held = [](C c) { return c == C::On || c == C::Leaves; };
    if (snap_.cue != cue_)
        APP_LOG_INFO("app", "CUE %s", engine::cueName(snap_.cue));
    if (held(snap_.cue) && ! held(cue_))
    {
        Snapshot now{waiting_.index >= 0 ? waiting_.before : steps_.current(), 0, loopNow()};
        for (std::size_t i = 0; i < snap_.takes.size(); ++i)
        {
            const auto& t = snap_.takes[i];
            if (t.state != engine::TakeState::Playing || ! t.onMain || t.clearing)
                continue;
            now.main |= 1u << i;
            if (now.pads[i].id == t.id)
                now.pads[i].controls.groove = t.groove;
        }
        holdCued(now);
        cuedScene_ = waiting_.index >= 0 ? waiting_.scene : scene_;
    }
    else if (held(cue_) && ! held(snap_.cue))
        holdCued({});
    cue_ = snap_.cue;
    view_.cue = static_cast<gui::home::Cue>(cue_);
    view_.cueBeats = snap_.cueBeats;
}

// What changed since CUE turned on is dropped, as one step: the pads go back on the next bar to what MAIN plays. The
// takes that never stopped play on, so they stay in time with MAIN.
void Home::dropCue()
{
    if (cue_ != engine::CueState::On && cue_ != engine::CueState::Leaves)
    {
        notify("CUE IS OFF");
        return;
    }
    if (! canStep("CUE") || ! hasTakes(cued_, "MAIN"))
        return;
    const Snapshot to = cued_;
    groovePads_.cancel();
    loopPads_.cancel();
    if (! switchPads(steps_.current(), to.pads, to.main, kAllPads, to.main & ~onMain(), 0, false, &to.loop, nullptr,
                     true))
        return;
    waiting_ = {};
    switchFor_ = SwitchFor::Cue;
    stemStep_ = false;
    scene_ = cuedScene_;
    (void)steps_.commit(to.pads, engine_.sent());
    notify("BACK TO WHAT MAIN PLAYS");
    APP_LOG_INFO("takes", "CUE dropped, undo step %zu", steps_.undoSteps());
}

bool Home::rearm(int index)
{
    if (waiting_.index < 0 || switchFor_ != SwitchFor::Snapshot || ! switching())
        return false;
    if (waiting_.cancels) // the engine has not answered the last press yet
    {
        waiting_.next = waiting_.next == index ? -1 : index; // a second press takes the first back
        return true;
    }
    const bool other = index != waiting_.index;
    if (other && (recordingHolds("SNAPSHOT") || ! hasTakes(index)))
        return true;
    if (! other || tookSince()) // a take recorded meanwhile is a step of its own before the other snapshot
    {
        if (! engine_.send(switchCancel()))
        {
            notify("TOO MANY PRESSES AT ONCE");
            return true;
        }
        armedAt_ = engine_.sent();
        waiting_.cancels = true;
        waiting_.counted = snap_.switchCancels;
        waiting_.next = other ? index : -1;
        return true;
    }
    // Sent along with the cancel, for the same bar. The one that waited may be in by then, so the engine sees for
    // itself which takes are there.
    groovePads_.cancel();
    loopPads_.cancel();
    const Snapshot& to = *steps_.snapshots().at(static_cast<std::size_t>(index));
    if (! switchPads(steps_.current(), to.pads, to.main, kAllPads, kAllPads, 0, false, &to.loop, &waiting_.before))
        return true;
    waiting_.cancels = true;
    waiting_.counted = snap_.switchCancels;
    waiting_.then = index;
    waiting_.to = to.pads;
    scene_ = index;
    notify("SNAPSHOT " + std::to_string(index + 1));
    return true;
}

// Whether a take was recorded since the snapshot that waits was armed
bool Home::tookSince() const
{
    const Session& armed = steps_.current();
    for (std::size_t i = 0; i < armed.size(); ++i)
        if (snap_.takes[i].state != engine::TakeState::Empty && armed[i].empty() && waiting_.before[i].empty())
            return true;
    return false;
}

// The bar may have come before the cancel: the pads are put back only when the engine says they did not switch
void Home::settleWaiting()
{
    if (waiting_.index < 0)
        return;
    if (! waiting_.cancels)
    {
        if (! switching())
        {
            steps_.landed(engine_.sent());
            waiting_ = {};
        }
        return;
    }
    if (static_cast<std::int32_t>(snap_.applied - armedAt_) < 0)
        return;
    const bool undone = snap_.switchCancels != waiting_.counted;
    const std::string name = "SNAPSHOT " + std::to_string(waiting_.index + 1);
    const int next = waiting_.next;
    APP_LOG_INFO("takes", "%s %s", name.c_str(), undone ? "cancelled" : "switched in before its cancel");
    if (! undone)
        steps_.landed(engine_.sent());
    if (waiting_.then >= 0)
        settleReplaced(undone);
    else
    {
        if (undone)
            unswitch();
        waiting_ = {};
        notify(name + (undone ? " CANCELLED" : " IS IN ALREADY"));
    }
    if (next < 0 || rearm(next))
        return;
    if (next == waiting_.index) // pressed to cancel it, and it is in
        notify("SNAPSHOT " + std::to_string(next + 1) + " IS IN ALREADY");
    else
        arm(next);
}

// The snapshot sent in the place of the one that waited is the one that waits
void Home::settleReplaced(bool undone)
{
    if (! undone) // it switches from the one that came in
    {
        waiting_.scene = waiting_.index;
        waiting_.before = steps_.current();
        waiting_.step = false;
    }
    waiting_.step =
        waiting_.step ? steps_.amend(waiting_.to, engine_.sent(), 0) : steps_.propose(waiting_.to, engine_.sent());
    waiting_.index = std::exchange(waiting_.then, -1);
    waiting_.next = -1;
    waiting_.cancels = false;
    APP_LOG_INFO("takes", "SNAPSHOT %d armed in its place", waiting_.index + 1);
}

void Home::unswitch()
{
    const Session armed = steps_.current();
    for (std::size_t i = 0; i < armed.size(); ++i)
    {
        const auto& was = waiting_.before[i];
        if (was.empty() && armed[i].empty()) // not switched, and a take may have been recorded there since
            continue;
        const bool same = was.asset == armed[i].asset && was.id == armed[i].id;
        took(static_cast<int>(i), was, was.empty() ? Took::Empty : same ? Took::Knobs : Took::Take);
        applyAt_[i] = armedAt_; // the engine has it already
    }
    appliedAt_ = armedAt_;
    if (waiting_.step)
        (void)steps_.amend(waiting_.before, engine_.sent(), 0);
    scene_ = waiting_.scene;
}

bool Home::switchPads(const Session& from, const Session& to, std::uint32_t main, std::uint32_t which,
                      std::uint32_t restart, int beats, bool drop, const engine::LoopSpec* loop,
                      const Session* replaced, bool keepCue)
{
    using K = engine::TakeCommand::Kind;
    using S = engine::TakeBank::Switch::Take;
    std::array<engine::TakeCommand, engine::kTakes + 2> commands; // a cancel, the pads and the go
    std::size_t count = 0;
    if (replaced != nullptr)
        commands[count++] = switchCancel();
    const std::size_t firstPad = count;
    std::array<Took, engine::kTakes> changes{};
    for (std::size_t i = 0; i < to.size(); ++i)
    {
        const auto& want = to[i];
        if ((which & (1u << i)) == 0 ||
            (want.empty() && from[i].empty() && (replaced == nullptr || (*replaced)[i].empty())))
            continue;
        engine::TakeCommand& c = commands[count++];
        c.kind = K::Switch;
        c.slot = static_cast<int>(i);
        c.pad.main = (main & (1u << i)) != 0;
        c.pad.restart = (restart & (1u << i)) != 0;
        const int countBeats = want.countBeats > 0 ? want.countBeats : want.cutBeats;
        Took& what = changes[i];
        what = Took::Knobs;
        if (want.empty())
        {
            c.pad.take = S::Clear;
            what = Took::Empty;
        }
        else if (replaced == nullptr && want.asset == from[i].asset && want.id == from[i].id)
        {
            c.pad.controls = want.controls;
            c.pad.countBeats = countBeats;
        }
        else
        {
            c.pad.take = S::Put;
            c.pad.restored = {want.id,
                              audio_.frames(want.asset),
                              audio_.length(want.asset),
                              want.cutBeats,
                              want.cutFramesPerBeat,
                              want.controls,
                              countBeats,
                              true,
                              audio_.stems(want.asset)};
            if (want.asset != from[i].asset || want.id != from[i].id)
                what = Took::Take;
        }
    }
    const std::size_t lastPad = count;
    engine::TakeCommand& go = commands[count++];
    go = mainFxCommand(K::SwitchGo);
    go.goBeats = beats;
    go.drop = drop;
    go.keepCue = keepCue;
    if (loop != nullptr)
    {
        go.setLoop = true;
        go.loop = *loop;
    }
    wakeClock();
    if (! engine_.sendAll(std::span(commands).first(count)))
    {
        notify("TOO MANY PRESSES AT ONCE");
        if (drop) // MAIN's effect ends all the same
            mainFxSent_ = false;
        return false;
    }
    for (std::size_t n = firstPad; n < lastPad; ++n)
    {
        const auto i = static_cast<std::size_t>(commands[n].slot);
        took(commands[n].slot, to[i], changes[i]);
    }
    armedAt_ = clockAsked_ = engine_.sent();
    switchMain_ = (switchMain_ & ~which) | (main & which);
    return true;
}

bool Home::uncopied() const
{
    for (std::size_t i = 0; i < snap_.takes.size(); ++i)
        if (const auto& in = snap_.takes[i]; in.state == engine::TakeState::Playing && ! in.clearing &&
                                             in.id == padAudio_[i].id && ! padAudio_[i].asset.valid())
            return true;
    return false;
}

bool Home::copied(const engine::TakesSnapshot& s) const
{
    for (std::size_t i = 0; i < s.takes.size(); ++i)
        if (const auto& in = s.takes[i]; in.state == engine::TakeState::Playing && ! in.clearing &&
                                         (in.id != padAudio_[i].id || ! padAudio_[i].asset.valid()))
            return false;
    return true;
}

void Home::saveSession(int over)
{
    const auto& s = snap_;
    if (recording())
        notify("NO SAVE WHILE A TAKE RECORDS");
    else if (arranger_.recording())
        notify("NO SAVE WHILE THE ARRANGEMENT RECORDS");
    else if (! copied(s))
        notify("WAIT FOR THE TAKE TO BE KEPT");
    else if (switching()) // the pads are not yet what they will be
        notify("WAIT FOR THE SNAPSHOT");
    else
    {
        const bool kept = keepEdits();
        if (sessions_.save(session(s), steps_.snapshots(), over, steps_.arrangement()))
            saving_ = kept ? steps_.revision() : 0;
        else
            notify(sessions_.takeNote());
    }
}

bool Home::changed() const
{
    return ! holdsNothing(steps_.current(), steps_.snapshots(), steps_.arrangement()) &&
           (steps_.revision() != saved_.revision || ! sessions_.hasNumber(saved_.number));
}

bool Home::unsaved()
{
    const bool kept = keepEdits();
    return changed() || (! kept && ! holdsNothing(steps_.current(), steps_.snapshots(), steps_.arrangement()));
}

void Home::removeSession(int number)
{
    if (! sessions_.remove(number))
        notify(sessions_.takeNote());
}

void Home::renameSession(int number, std::string name)
{
    if (! sessions_.rename(number, std::move(name)))
        notify(sessions_.takeNote());
}

void Home::loadSession(int number)
{
    if (arranger_.recording())
        notify("NO LOAD WHILE THE ARRANGEMENT RECORDS");
    else if (! sessions_.load(number))
        notify(sessions_.takeNote());
}

void Home::newSession()
{
    if (recording())
        notify("NO NEW SESSION WHILE A TAKE RECORDS");
    else if (arranger_.recording())
        notify("NO NEW SESSION WHILE THE ARRANGEMENT RECORDS");
    else if (sessions_.busy()) // a save would make its session the current one again
        notify("WAIT FOR THE LAST ONE");
    else if (! replaceSession({}))
        notify("WAIT FOR THE TAKE TO BE KEPT");
    else
    {
        sessions_.startNew();
        setSampling(false);
        sessionChanged_ = true;
        notify("NEW SESSION, NUDGE - BRINGS THE LAST ONE BACK");
        APP_LOG_INFO("sessions", "NEW session, undo step %zu", steps_.undoSteps());
    }
}

bool Home::takeLoaded(const LoadedSession& loaded)
{
    if (! replaceSession(loaded))
        return false;
    saved_ = {sessions_.loadedNumber(), steps_.revision()};
    sessionChanged_ = true;
    notify("LOADED SESSION " + sessionFolderName(sessions_.loadedNumber()) +
           (sessions_.loadedAll() ? "" : ", SOME TAKES ARE DAMAGED"));
    APP_LOG_INFO("sessions", "LOADED session %d, undo step %zu", sessions_.loadedNumber(), steps_.undoSteps());
    return true;
}

// The loaded takes on their pads, as an undo restores them, and the loaded snapshots: one step, undone at once. Each
// take gets an id of its own on each pad, the same in the snapshots that have it there, for an arm to keep it playing.
bool Home::replaceSession(const LoadedSession& with)
{
    const auto& s = snap_;
    if (recording() || arranger_.recording() || ! engine_.editsApplied(s.applied))
        return false;
    if (! keepEdits()) // the pads as they are, kept first for the load to be undone
        return false;
    std::uint32_t id = s.lastId;
    struct Given
    {
        std::size_t pad;
        AudioPool::Handle asset;
        std::uint32_t id;
    };
    std::vector<Given> given;
    const auto withIds = [&id, &given](Session pads)
    {
        for (std::size_t i = 0; i < pads.size(); ++i)
        {
            auto& p = pads[i];
            if (p.empty())
                continue;
            const auto it = std::find_if(given.begin(), given.end(),
                                         [&](const Given& g) { return g.pad == i && g.asset == p.asset; });
            p.id = it != given.end() ? it->id : (++id == 0 ? ++id : id);
            if (it == given.end())
                given.push_back({i, p.asset, p.id});
        }
        return pads;
    };
    const Session to = withIds(with.pads);
    Snapshots snapshots{};
    for (std::size_t n = 0; n < snapshots.size(); ++n)
        if (const auto& snap = with.snapshots[n]; snap != nullptr)
            snapshots[n] = std::make_shared<const Snapshot>(Snapshot{withIds(snap->pads), snap->main, snap->loop});
    std::shared_ptr<Arrangement> arrangement;
    if (! with.arrangement.events.empty())
    {
        arrangement = std::make_shared<Arrangement>(with.arrangement);
        for (auto& t :
             arrangement->takes) // a pad's own id for its take, so that it plays on when the arrangement starts
        {
            const auto take = static_cast<int>(&t - arrangement->takes.data());
            const auto on = [&](const Given& g) // a copied take's audio is on several pads
            {
                return g.asset == t.asset &&
                       std::any_of(arrangement->events.begin(), arrangement->events.end(),
                                   [&](const Arrangement::Event& e)
                                   { return e.take == take && e.pad == static_cast<int>(g.pad); });
            };
            const auto it = std::find_if(given.begin(), given.end(), on);
            t.id = it != given.end() ? it->id : (++id == 0 ? ++id : id);
        }
        arrangement->tidy();
    }
    arranger_.drop(engine_.sent());
    apply(steps_.current(), to, true);
    steps_.load(to, snapshots, engine_.sent(), std::move(arrangement));
    stepHolds_.cancel(); // a held step meant a snapshot of the session before
    gate_.leaveTakes();
    scene_ = -1;
    for (const auto& p : to) // with no master yet, at the tempo the session's takes were cut at
        if (! p.empty() && p.cutFramesPerBeat > 0)
        {
            ownClock_.offer(60.0 * sampleRate_ / p.cutFramesPerBeat, lastFrameMs_);
            break;
        }
    return true;
}

bool Home::freeHistory()
{
    // A step's audio goes only once the engine has taken every command: until then, letting go would free nothing
    if (snap_.applied != engine_.sent() || ! steps_.dropOldest(engine_.sent()))
        return false;
    audio_.collect(snap_);
    APP_LOG_INFO("takes", "UNDO oldest step let go for memory");
    return true;
}

void Home::adopt(int slot, const engine::TakeInfo& take)
{
    const auto i = static_cast<std::size_t>(slot);
    if (seen_[i] != 0) // a new take in the place of the one they were for
    {
        controls_[i] = {};
        controlsBeats_[i] = 0;
        cuts_[i] = {};
    }
    controls_[i].warp = take.warp; // as the settings were when its cut began
    overviewDone_[i] = false;
    overviewParts_[i].next = 0;
    overviewPeak_[i] = 0;
    view_.takes.cells[i].overview.fill({}); // nothing of the take before it is drawn, while its own is made
    hitsToLog_[i] = true;
    seen_[i] = take.id;
}

// A take's finer waveform, a few parts a turn
void Home::readDetail(int slot, std::uint32_t& budget)
{
    const auto& in = snap_.takes[static_cast<std::size_t>(slot)];
    auto& detail = details_[static_cast<std::size_t>(slot)];
    const bool there = in.state == engine::TakeState::Playing && in.frames != 0 && in.buffer != nullptr;
    detail.of(there ? in.id : 0, there ? in.stems : nullptr);
    if (detail.id != 0)
        detail.read(in.buffer, in.frames, sampleRate_, budget);
}

// Those of all the takes, slowly and from what the turn has left, so the SLICE page is ready before it opens
void Home::readDetails(std::uint32_t budget)
{
    budget = std::min(budget, kOverviewFramesPerTurn / 4);
    for (int i = 0; i < engine::kTakes; ++i)
        readDetail(i, budget);
}

// The SLICE and FX pages' waveform, of the selected take: finer than its overview, and read before the others'
void Home::readSliceWave(std::uint32_t& budget)
{
    const int slot = view_.takes.selected;
    const Detail* detail = nullptr;
    if (slot >= 0 && slot < engine::kTakes)
    {
        readDetail(slot, budget);
        detail = &details_[static_cast<std::size_t>(slot)];
    }
    const std::uint32_t id = detail != nullptr ? detail->id : 0;
    auto& wave = view_.sliceWave;
    if (id != sliceShown_.id)
    {
        sliceShown_ = {};
        sliceShown_.id = id;
        wave.fill({});
        view_.heardWave.fill({});
    }
    if (id != 0)
        for (auto& i = sliceShown_.whole; i < detail->at.next; ++i)
            wave[i] = detail->whole[i];
    showHeardWave(id != 0 ? &snap_.takes[static_cast<std::size_t>(slot)] : nullptr, detail);
}

// The same with its stems as they are heard. A stem that is switched or turned shows on the next frame.
void Home::showHeardWave(const engine::TakeInfo* in, const Detail* detail)
{
    const float* stems = in != nullptr ? in->stems : nullptr;
    auto& shown = sliceShown_;
    if (stems != shown.stems)
    {
        shown.stems = stems;
        shown.heard = 0;
        view_.heardWave.fill({});
    }
    view_.partHeard = stems != nullptr && std::ranges::any_of(in->stemGains, [](float g) { return g != 1; });
    if (! view_.partHeard)
    {
        shown.gains = {}; // added up afresh when it is needed
        return;
    }
    if (in->stemGains != shown.gains)
    {
        shown.gains = in->stemGains;
        shown.heard = 0;
    }
    view_.heardStems = shown.gains;
    for (auto& i = shown.heard; i < detail->stems.next; ++i)
        view_.heardWave[i] = detail->stems.heard(i, shown.gains, detail->whole[i]);
}

// The FX page's waveform of the selected take after its effects, where each part was heard in the take's round. LEVEL
// is taken out of it, so it compares with the take as it was recorded.
void Home::readWetWave()
{
    constexpr float kLeast = 0.03f; // below it there is too little left to draw
    const int slot = view_.takes.selected;
    const auto* in = fxPage() && slot >= 0 ? &snap_.takes[static_cast<std::size_t>(slot)] : nullptr;
    const bool plays = in != nullptr && in->state == engine::TakeState::Playing && in->roundBeats > 0;
    engine_.watchTake(plays ? slot : -1);
    const std::uint32_t id = plays ? in->id : 0;
    const float round = plays ? in->roundBeats : 0, beat = plays ? in->progress * round : 0;
    base::WaveColumn c;
    if (id != wetTake_ || round != wetRound_)
    {
        wetTake_ = id;
        wetRound_ = round;
        while (engine_.popWetColumn(c))
            continue;
        wetWave_.clear(beat);
    }
    const float gain = plays ? engine::levelGain(shownControls(slot).level10) : 1;
    while (engine_.popWetColumn(c))
        wetWave_.push({.level = base::WaveColumn::scaled(gain < kLeast ? 0 : c.loudness() / gain)});
    if (plays)
        wetWave_.place(beat, round, false);
    view_.fxWet = wetWave_.bins();
}

// A whole take's overview, for its clips on the timeline, a few parts a turn
void Home::overview(int slot, const float* buffer, std::uint32_t frames, std::uint32_t& budget)
{
    const auto i = static_cast<std::size_t>(slot);
    auto& o = view_.takes.cells[i].overview;
    if (buffer == nullptr || budget == 0)
        return;
    auto& at = overviewParts_[i];
    overviewPeak_[i] = std::max(overviewPeak_[i], readParts(buffer, frames, sampleRate_, o, at, budget));
    if (at.next == o.size())
    {
        overviewDone_[i] = true;
        at.next = 0;
    }
}

// The input deck's title and artist, read from the drive its track is on.
void Home::readTitle()
{
    using T = gui::home::LinkView::Title;
    auto& v = view_.link;
    if (link_ == nullptr)
        return;
    if (fromLibrary())
    {
        v.title = listed_.title;
        v.artist = listed_.artist;
        v.titleState = listed_.key.id != 0 ? T::Found : T::None;
        return;
    }
    const auto& s = link_->read();
    const auto& p = s.link.players[static_cast<std::size_t>(v.followed)];
    const bool known = p.present && p.trackId != 0 && p.trackSource >= 1 && p.trackSource <= prolink::kMaxPlayer;
    v.trackId = known ? p.trackId : 0;
    v.trackSource = known ? p.trackSource : 0;
    v.trackSlot = known ? p.trackSlot : 0;
    prolink::TrackKey key;
    if (known)
    {
        const auto& source = s.link.players[static_cast<std::size_t>(p.trackSource)];
        if (source.present)
            key = {source.address, p.trackSlot, p.trackId};
    }
    auto& titles = link_->titles();
    titles.want(base::os::Ipv4{s.state.address}, key);
    const auto a = titles.answer();
    v.title.clear();
    v.artist.clear();
    v.titleState = T::None;
    if (! (a.key == key) || key.id == 0)
        return;
    switch (a.state)
    {
    case prolink::TitleAnswer::State::None:
        break;
    case prolink::TitleAnswer::State::Reading:
        v.titleState = T::Reading;
        break;
    case prolink::TitleAnswer::State::Found:
        v.titleState = T::Found;
        v.title = a.text.title;
        v.artist = a.text.artist;
        break;
    case prolink::TitleAnswer::State::Failed:
        v.titleState = T::Failed;
        break;
    }
}

void Home::lamps(surface::LampFrame& f) const
{
    f = {};
    using M = surface::LampMode;
    namespace lc = surface::lampcolour;
    using L = gui::home::PadLook;
    for (int pad = 0; pad < kPadsPerPage; ++pad)
    {
        if (groovePads())
        {
            const auto row = static_cast<std::size_t>(grooveRow(pad));
            const int pick = groovePick(pad);
            if (view_.groove.pick[row] == pick) // white, to stand out of its row
                f[hal::pad(pad + 1)] = {M::On, lc::white};
            else if (view_.groove.heard[row] == pick) // VARY's, in its row's colour
                f[hal::pad(pad + 1)] = {M::On, gui::home::kGrooveLook[row].rgb};
            else if (view_.groove.ready)
                f[hal::pad(pad + 1)] = {M::Level, gui::home::kGrooveLook[row].rgb, 0,
                                        gui::home::kGrooveLamp[static_cast<std::size_t>(pick - 1)]};
            continue;
        }
        if (const int stemSlot = stemsPage() && ! track_.on() && view_.stemType >= 0 ? page_.slotOf(pad) : -1;
            stemSlot >= 0)
        {
            using State = gui::home::TakeStems::State;
            const auto& take = view_.stems[static_cast<std::size_t>(stemSlot)];
            const auto type = static_cast<std::size_t>(view_.stemType);
            const auto rgb = gui::home::kStemLook[type].rgb;
            auto& lamp = f[hal::pad(pad + 1)];
            if (take.state == State::Split && take.on[type] && take.main)
                lamp = {take.waiting ? M::BlinkFast : M::On, rgb};
            else if (const int other = take.instead(type); other >= 0) // MAIN plays it, without this stem
                lamp = {take.waiting ? M::BlinkFast : M::On, gui::home::kStemLook[static_cast<std::size_t>(other)].rgb};
            else if (take.state == State::Split)
                lamp = {M::Level, rgb, 0, gui::home::kStemOffLamp};
            else if (take.state != State::NoTake)
                lamp = {take.state == State::Whole ? M::Dim : M::BlinkSlow, lc::white};
            continue;
        }
        if (loopPage())
        {
            using Look = gui::home::LoopView::Look;
            auto& lamp = f[hal::pad(pad + 1)];
            switch (view_.loop.look(loopBeatOf(pad)))
            {
            case Look::Off:
                lamp = {M::Level, lc::idle, 0, gui::home::kLoopOffLamp};
                break;
            case Look::Ready:
                lamp = {M::Dim, lc::idle};
                break;
            case Look::Loop:
                lamp = {M::Dim, gui::home::kLoopRgb};
                break;
            case Look::Waits:
                lamp = {M::BlinkFast, gui::home::kLoopRgb};
                break;
            case Look::Heard:
                lamp = {M::On, gui::home::kLoopRgb};
                break;
            case Look::Main:
                lamp = {M::On, lc::white};
                break;
            }
            continue;
        }
        const int slot = page_.slotOf(pad);
        if (slot < 0)
            continue;
        const auto& c = view_.takes.cells[static_cast<std::size_t>(slot)];
        auto& lamp = f[hal::pad(pad + 1)];
        const auto look = gui::home::padLook(c);
        if (track_.on() && look != L::Empty && look != L::Armed && look != L::Recording)
        {
            lamp = slot == view_.takes.selected ? surface::LampState{M::On, lc::white}
                                                : surface::LampState{M::Dim, look == L::Stopped ? lc::idle : lc::green};
            continue;
        }
        switch (look)
        {
        case L::Empty:
            break;
        case L::Armed:
            lamp = {M::BlinkSlow, lc::red};
            break;
        case L::Recording:
            lamp = {M::On, lc::red};
            break;
        case L::Stopped:
            lamp = {M::Dim, lc::idle};
            break;
        case L::Starting:
        case L::Stopping:
            lamp = {M::BlinkFast, lc::green};
            break;
        case L::Playing:
            lamp = {M::On, lc::green};
            break;
        case L::Stacked:
            lamp = {M::BlinkSlow, lc::green};
            break;
        }
    }
    // The step keys: a snapshot stored, the one armed or stored last, one waiting for its bar, and the last one
    // flashing slowly once the pads are no longer as it has them
    const bool waiting = switching();
    const auto stepOf = [this](int i) { return hal::step(i - snapshotPage_ * kSnapshotsPerPage + 1); };
    const auto onPage = [this](int i) { return i >= 0 && i / kSnapshotsPerPage == snapshotPage_; };
    for (int key = 0; key < kSnapshotsPerPage; ++key)
    {
        const int i = snapshotPage_ * kSnapshotsPerPage + key;
        if (const auto& s = steps_.snapshots()[static_cast<std::size_t>(i)]; s != nullptr)
            f[stepOf(i)] = {i != scene_            ? M::Dim
                            : waiting              ? M::BlinkFast
                            : ! (*s == heardNow()) ? M::BlinkSlow
                                                   : M::On,
                            i == scene_ ? lc::green : lc::idle};
    }
    // A snapshot no longer as the pads are blinks between green and the colour of the others
    if (onPage(scene_) && f[stepOf(scene_)].mode == M::BlinkSlow)
        f[stepOf(scene_)].offRgb = lc::idle;
    if (const int stacked = gate_.stack().snapshot; onPage(stacked))
        f[stepOf(stacked)] = {M::BlinkFast, lc::green};
    using T = gui::home::TransportView::State;
    const auto t = view_.transport.state;
    f[hal::Control::Play] = {t == T::Playing    ? M::On
                             : t == T::Starting ? M::BlinkFast
                             : t == T::Paused   ? M::BlinkSlow
                                                : M::Off,
                             lc::white};
    f[hal::Control::Stop] = {view_.transport.stops ? M::BlinkFast : M::Off, lc::white};
    // The BAR keys show the layout, unless SAMPLING or a page is over it, and on the FX page its effect. The lamps over
    // them show the step keys' page, and flash slowly for the page of the snapshot that plays when it is another one.
    static_assert(gui::home::kFxTiles == kSnapshotPages);
    const int picked = fxPage()                                   ? fxTile_
                       : over_ != PageKind::Layout || nextTakes() ? -1
                                                                  : static_cast<int>(view_.layout);
    const hal::Control keys[] = {hal::Control::Bar1, hal::Control::Bar2, hal::Control::Bar3, hal::Control::Bar4};
    const hal::Control over[] = {hal::Control::BarPosition1, hal::Control::BarPosition2, hal::Control::BarPosition3,
                                 hal::Control::BarPosition4};
    static_assert(std::size(over) == kSnapshotPages);
    for (int i = 0; i < kSnapshotPages; ++i)
    {
        // BAR 4 flashes while MAIN loops with its view closed
        const bool loops = i == static_cast<int>(gui::home::Layout::Loop) && view_.loop.on && ! fxPage();
        f[keys[i]] = {picked == i ? M::On : loops ? M::BlinkSlow : M::Off, lc::white};
        f[over[i]] = {i == snapshotPage_                               ? M::On
                      : scene_ >= 0 && scene_ / kSnapshotsPerPage == i ? M::BlinkSlow
                                                                       : M::Off,
                      lc::white};
    }
    f[hal::Control::Pattern] = {arranger_.recording()                   ? M::BlinkSlow
                                : arranger_.playing() || arrangerPage() ? M::On
                                                                        : M::Off,
                                lc::white};
    f[hal::Control::Sync] = {ownClock_.synced() ? M::On : M::Off, lc::white};
    // MASTER beats with the own clock while it runs, whose tempo it taps, and with a MIDI clock
    const bool counts = clock_ != gui::home::LinkView::Clock::Master && view_.timeline.counting;
    const bool beat = counts && lastFrameMs_ - masterBeats_.beatMs < kBeatLitMs;
    f[hal::Control::Master] = {beat ? M::On : M::Off, lc::white};
    f[hal::Control::TempoReset] = {ownClock_.leads() && ownClock_.atReset() ? M::On : M::Off, lc::white};
    f[hal::Control::LiveSampling] = {view_.sampling ? M::On : M::Off, lc::white};
    for (const auto key : {hal::Control::PadModeMute, hal::Control::PadModeTrack})
        f[key] = {track_.on() ? M::On : M::Off, lc::white};
    f[hal::Control::Scene] = {cue_ == engine::CueState::Off  ? M::Off
                              : cue_ == engine::CueState::On ? M::On
                                                             : M::BlinkFast,
                              lc::white};
    f[hal::Control::FxSelect] = {fxPage() ? M::On : M::Off, lc::white};
    f[hal::Control::FxOn] = {mainFxLeaves() ? M::BlinkFast : mainFxPlays() ? M::BlinkSlow : M::Off, lc::white};
    f[hal::Control::PadModeSlice] = {over_ == PageKind::Slice ? M::On : M::Off, lc::white};
    f[hal::Control::PadModeHotSlice] = {groovePage() ? M::On : M::Off, lc::white};
    f[hal::Control::PadModeScale] = {stemsPage() ? M::On : M::Off, lc::white};
    f[hal::Control::StripModeRepeat] = {view_.loop.waits || view_.loop.leaves ? M::BlinkFast
                                        : view_.loop.on                       ? M::BlinkSlow
                                                                              : M::Off,
                                        lc::white};
    f[hal::Control::Rec] = {arrangerPage() && arranger_.recording() ? M::On : M::Off, lc::white};
    f[hal::Control::StripHold] = {gate_.on() ? M::On : M::Off, lc::white};
    // The strip: how much of the effect it plays, FX LEVEL's when no finger set it, dim while the effect is off
    const auto strip =
        stripFx_.playing() ? stripFxLamps(stripFx_.percent()) : fxLevelLamps(mainFx_.chosen().value[engine::kFxAmount]);
    const auto lit = mainFxPlays() ? M::On : M::Dim;
    for (int i = 0; i < 8; ++i)
        f[static_cast<hal::Control>(static_cast<int>(hal::Control::StripLed1) + i)] = {
            strip[static_cast<std::size_t>(i)] ? lit : M::Off, lc::white};
}

void Home::frame(double nowMs)
{
    takeSnapshot();
    followCue();
    settleWaiting();
    followLink(nowMs);
    if (startsOnLine_ && view_.link.playerCount > 0 && ! recording())
        setInput(0);
    for (engine::TakeEvent e; engine_.popTakeEvent(e);)
        event(e);
    readTakes(nowMs);
    keepSteps(nowMs);
    landDirects(nowMs);
    sessions_.frame(engine_.sent(), [this] { return freeHistory(); });
    if (const int number = sessions_.takeSaved(); number != 0)
    {
        saved_ = {number, saving_};
        keptChanged_ = true;
    }
    if (const auto* loaded = sessions_.loaded(); loaded != nullptr)
    {
        if (takeLoaded(*loaded))
        {
            sessions_.tookLoaded();
            keptChanged_ = true;
            sessions_.dropLoaded(engine_.sent());
        }
        // A playing take memory cannot copy, with no step left to let go: the load gives way, its audio freed
        else if (uncopied() && snap_.applied == engine_.sent() && ! freeHistory())
        {
            sessions_.dropLoaded(engine_.sent());
            notify("NO MEMORY LEFT TO LOAD IT");
            APP_LOG_WARN("sessions", "LOAD dropped: no memory left for the playing takes");
        }
    }
    if (auto note = sessions_.takeNote(); ! note.empty())
        notify(std::move(note));
    if (! settingsSent_)
        sendSettings();
    if (! sourceSent_)
        sendSource();
    if (! mainFxSent_)
        sendMainFx();
    if (! snap_.dropping && snap_.applied == engine_.sent()) // the drop landed
        leavingFx_ = {};
    checkHold();
    if (mainFxMs_ >= 0 && nowMs - mainFxMs_ >= kMainFxRestMs)
    {
        mainFxMs_ = -1;
        keptChanged_ = true;
    }
    for (int i; (i = stepHolds_.due(nowMs)) >= 0;)
        removeSnapshot(i);
    if (const int i = holds_.down(); i != overTold_ && holds_.over(i, nowMs))
    {
        overTold_ = i;
        notify("LET GO TO DELETE TAKE " + std::to_string(i + 1) + ", AN EMPTY PAD COPIES");
    }
    readTitle();
    fillEncoders(nowMs);

    namespace tk = gui::tokens;
    const float dtS = lastFrameMs_ < 0 ? 0.0f : static_cast<float>((nowMs - lastFrameMs_) / 1000.0);
    lastFrameMs_ = nowMs;
    view_.lineIn = engine_.hasLineIn();
    for (base::WaveColumn c; engine_.popWaveColumn(c);)
        history_.push(c);
    // What the last take left in the queue is not the new one's
    const bool stale =
        std::exchange(takeColumnsStale_, ! sourceSent_ || static_cast<std::int32_t>(snap_.applied - sourceAt_) < 0);
    for (base::WaveColumn c; engine_.popTakeColumn(c);)
        if (! stale)
            takeHistory_.push(c);
    for (base::WaveColumn c; engine_.popMainColumn(c);)
    {
        mainHistory_.push(c);
        loopWave_.push(c);
        mainWet_.push(c);
    }
    for (base::WaveColumn c; engine_.popMainDryColumn(c);)
        mainDry_.push(c);
    for (auto* w : {&mainDry_, &mainWet_})
        w->place(snap_.loop.beat, engine::kLoopRoundBeats, false);
    view_.fxMain = {mainDry_.bins(), mainWet_.bins(), snap_.loop.beat / engine::kLoopRoundBeats};
    loopWave_.place(snap_.loop.beat, engine::kLoopRoundBeats, view_.loop.loopBeat >= 0);
    view_.loop.wave = loopWave_.bins();
    readWetWave();
    using S = gui::home::TakeCell::State;
    const bool empty = std::ranges::all_of(view_.takes.cells, [](const auto& c) { return c.state == S::Empty; });
    if (onStart() && noTakes_ && ! empty)
        setOver(PageKind::Layout);
    noTakes_ = empty;
    if (onStart() && ! sessions_.listed() && ! listAsked_) // for its list
    {
        listAsked_ = true;
        sessions_.refresh();
    }
    TimelineInput in;
    in.nowMs = nowMs;
    in.master = {masterBeats_.valid, masterBeats_.beatMs, masterBeats_.barBeat, masterBeats_.bpm};
    in.page = page_;
    in.decks = deckClocks_;
    in.frame = gui::home::frameOf(view_);
    const bool starts = in.frame == gui::home::Frame::Start;
    const bool capture = in.frame == gui::home::Frame::Capture || starts; // the input's waveform
    in.widthPx = starts    ? static_cast<int>(gui::home::kStartWave.w)
                 : capture ? static_cast<int>(gui::home::kCaptureWave.w)
                           : gui::home::kTimelineWidth;
    using Capture = gui::home::CaptureView;
    using Start = gui::home::StartView;
    in.backBars = pastWindow() ? Capture::kPastBars
                  : starts     ? Start::kBackBars
                  : capture    ? Capture::kBackBars
                               : zoomedBars(backBars_, zoom_);
    in.aheadBars = pastWindow() ? Capture::kPastAheadBars
                   : starts     ? Start::kAheadBars
                   : capture    ? Capture::kAheadBars
                                : zoomedBars(aheadBars_, zoom_);
    in.history = picked_ >= gui::home::kInputTake ? &takeHistory_ : &history_;
    in.output = &mainHistory_;
    in.takes = &view_.takes;
    in.transport = view_.transport;
    in.cuts = cuts_;
    const auto& snap = snap_;
    if (capture && snap.retroWhy < 0 && ! fromLibrary()) // it has no past
        in.retro = {nowMs - static_cast<double>(snap.retroFromAgoMs), nowMs - static_cast<double>(snap.retroToAgoMs)};
    in.switches = switches_;
    openWindow();
    hearTrack(nowMs);
    if (capture && fromLibrary()) // its track alone, whatever the decks play
    {
        in.decks = {};
        in.decks[0] = libraryClock_;
    }
    if (capture && window_.on())
        centreOnWindow(in.decks[fromLibrary() ? 0 : trackPlace()], nowMs);
    fillTimeline(view_.timeline, in);
    countBars();
    followPast(nowMs);
    if (in.frame == gui::home::Frame::Sequence)
        fillSequence(view_.sequence, view_.takes, page_,
                     {view_.timeline.beats, view_.timeline.bar, view_.timeline.phase,
                      ! view_.timeline.counting || view_.transport.state == gui::home::TransportView::State::Paused});
    if (starts)
        fillStart(nowMs);
    runArranger(nowMs);
    // Instant attack, a fall of 20 dB per meter-release. The peak holds for peak-hold, then follows the level.
    const float fallDb = dtS * 20.0f * 1000.0f / static_cast<float>(tk::motionMeterReleaseMs);
    for (int ch = 0; ch < 4; ++ch) // IN left and right, then OUT
    {
        auto& level = ch < 2 ? view_.lineInLevel[static_cast<std::size_t>(ch)]
                             : view_.mainLevel[static_cast<std::size_t>(ch - 2)];
        const float now = toDb(ch < 2 ? engine_.takeLineInPeak(ch) : engine_.takeMainPeak(ch - 2));
        if (ch < 2 && now > kHeardDb)
            soundMs_ = nowMs;
        level.db = std::max(now, level.db - fallDb);
        if (level.db < -90.0f)
            level.db = gui::home::kSilentDb;
        auto& at = peakAt_[static_cast<std::size_t>(ch)];
        if (now >= level.peakDb)
        {
            level.peakDb = now;
            at = nowMs;
        }
        else if (nowMs - at > tk::motionPeakHoldMs)
            level.peakDb = std::max(level.db, level.peakDb - fallDb);
    }
}
} // namespace app
