#include "app/Home.h"

#include "base/Log.h"
#include "engine/Engine.h"
#include "gui/theme/Theme.h"
#include "link/Link.h"

#include <algorithm>
#include <cmath>
#include <new>

namespace app
{
namespace
{
float toDb(float linear) noexcept
{
    return linear > 1e-6f ? 20.0f * std::log10(linear) : gui::home::kSilentDb;
}

constexpr int kLengths[] = {1, 2, 4, 8, 16, 32};
constexpr int kGrids[] = {1, 2, 4, 8, 16};
constexpr int kMaxOffsetMs = 500;
constexpr double kDeleteHoldMs = 1000;
constexpr std::uint32_t kCue = 0x00C8E0; // the pads' cyan: in the headphones

template <std::size_t N>
int step(const int (&values)[N], int now, int steps)
{
    int at = 0;
    while (at + 1 < static_cast<int>(N) && values[at] < now)
        ++at;
    return values[std::clamp(at + steps, 0, static_cast<int>(N) - 1)];
}

const char* eventName(engine::TakeEvent::Kind k) noexcept
{
    using K = engine::TakeEvent::Kind;
    switch (k)
    {
    case K::Started: return "started";
    case K::Finished: return "finished";
    case K::Cancelled: return "cancelled";
    case K::Lost: return "lost";
    case K::Realigned: return "moved back in line";
    case K::OnAir: return "on air";
    case K::Refused: return "refused";
    case K::Transport: return "transport";
    }
    return "?";
}

// Where a whole take's hits fall against its beats, to check the cut: for each beat, the first sample within an
// eighth of a beat round it (round the end too, the take loops) that reaches a quarter of the take's peak. The
// downbeat's, and the median of all, later when positive. A take cut on time has them near 0.
void logHits(int slot, const float* frames, std::uint32_t n, int beats, double rate)
{
    if (frames == nullptr || n == 0 || beats <= 0)
        return;
    const auto level = [&](std::int64_t i)
    {
        const auto at = static_cast<std::size_t>(((i % n) + n) % n);
        return std::max(std::fabs(frames[2 * at]), std::fabs(frames[2 * at + 1]));
    };
    float peak = 0;
    for (std::uint32_t i = 0; i < n; ++i)
        peak = std::max(peak, level(i));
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

Home::Home(engine::Engine& engine, prolink::Link* link, HomeSettings defaults) : engine_(engine), link_(link)
{
    deleteHeld_.fill(-1);
    takeName_ = defaults.takeName;
    view_.name = APP_DISPLAY_NAME;
    view_.version = APP_VERSION;
    auto& t = view_.takes;
    t.lengthBeats = step(kLengths, defaults.lengthBeats, 0);
    t.gridBeats = step(kGrids, defaults.gridBeats, 0);
    t.offsetMs = std::clamp(defaults.offsetMs, -kMaxOffsetMs, kMaxOffsetMs);
    sampleRate_ = defaults.sampleRate > 0 ? defaults.sampleRate : 44100;
    halfDouble_ = defaults.halfDouble;
    startGrid_ = t.gridBeats;
    startOffsetMs_ = t.offsetMs;
    backBars_ = std::clamp(defaults.timelineBackBars, 1, 16);
    layouts_.sampling = std::clamp(defaults.layouts.sampling, 0, gui::home::kLayouts - 1);
    layouts_.performing = std::clamp(defaults.layouts.performing, 0, gui::home::kLayouts - 1);
    view_.layout = static_cast<gui::home::Layout>(layouts_.of(defaults.sampling));
    aheadBars_ = std::clamp(defaults.timelineAheadBars, 1, 16);
    view_.sampling = defaults.sampling;
    setPitchRange(defaults.pitchRange);
    view_.inputMonitor = defaults.inputMonitor;
    engine_.setInputMonitor(view_.inputMonitor);
    phonesMix_ = std::clamp(defaults.phonesMix, 0, 127);
    view_.phonesMix = static_cast<float>(phonesMix_) / 127.0f;
    engine_.setPhonesMix(view_.phonesMix);
    sendSettings();
}

void Home::control(const hal::ControlEvent& e, double nowMs)
{
    using K = hal::ControlEvent::Kind;
    if (e.control == hal::Control::Shift && (e.kind == K::Press || e.kind == K::Release))
    {
        shift_ = e.kind == K::Press;
        if (! shift_)
            deleteHeld_.fill(-1);
    }
    else if (e.control == hal::Control::Back && e.kind == K::Press && shift_)
        quit_ = true;
    else if (e.control == hal::Control::Selector && e.kind == K::Turn && shift_) // zoom: right in, left out
        zoom_ = std::clamp(zoom_ - e.value, kZoomMin, kZoomMax);
    else if (e.control == hal::Control::Selector && e.kind == K::Turn)
        browse_.turn(e.value, takesHeld(), nowMs);
    else if (e.control == hal::Control::SelectorPush && e.kind == K::Press)
    {
        if (browse_.shown(nowMs)) // acts on what the cursor is on
        {
            const BrowseAction a = browseAction(browse_.item());
            if (a.input >= 0)
                setInput(a.input);
            if (a.select >= 0)
                view_.takes.selected = a.select;
        }
        browse_.wake(takesHeld(), nowMs);
    }
    else if ((e.control == hal::Control::Bar1 || e.control == hal::Control::Bar2 || e.control == hal::Control::Bar3) &&
             e.kind == K::Press)
        setLayout(static_cast<int>(e.control) - static_cast<int>(hal::Control::Bar1));
    else if (e.control == hal::Control::LiveSampling && e.kind == K::Press)
    {
        const ModeState s = samplingPress({view_.sampling, view_.inputMonitor}, shift_);
        setSampling(s.sampling);
        if (s.monitor != view_.inputMonitor)
            setInputMonitor(s.monitor);
    }
    else if ((e.control == hal::Control::Play || e.control == hal::Control::Stop) && e.kind == K::Press)
    {
        engine::TakeCommand c;
        c.kind = e.control == hal::Control::Play ? engine::TakeCommand::Kind::Play : engine::TakeCommand::Kind::Stop;
        (void) engine_.send(c);
    }
    else if (e.control == hal::Control::Strip && (e.kind == K::Touch || e.kind == K::Value) && (phonesPage_ || shift_))
    {
        // PHONES between the cue (up) and MAIN (down), on the PHONES page or with SHIFT. It stays where it is left
        phonesMix_ = std::clamp(static_cast<int>(e.value), 0, 127);
        view_.phonesMix = static_cast<float>(phonesMix_) / 127.0f;
        engine_.setPhonesMix(view_.phonesMix);
        phonesMixMoved_ = true;
    }
    else if (e.control == hal::Control::Strip && e.kind == K::Release && phonesMixMoved_)
    {
        phonesMixMoved_ = false;
        keptChanged_ = true; // remembered across runs
    }
    else if (e.control == hal::Control::PadModeMute && e.kind == K::Press)
        phonesPage_ = ! phonesPage_;
    else if (hal::isPad(e.control) && e.kind == K::Press)
        pad(hal::indexOf(e.control) - 1, nowMs);
    else if (hal::isPad(e.control) && e.kind == K::Release)
        deleteHeld_[static_cast<std::size_t>((hal::indexOf(e.control) - 1) % engine::kTakes)] = -1;
    else if (hal::isKnob(e.control) && e.kind == K::Turn)
        turn(hal::indexOf(e.control), e.value);
}

float* Home::spare(int slot)
{
    std::swap(buffers_[static_cast<std::size_t>(slot)], spares_[static_cast<std::size_t>(slot)]);
    float* b = buffer(slot);
    std::swap(buffers_[static_cast<std::size_t>(slot)], spares_[static_cast<std::size_t>(slot)]);
    return b;
}

float* Home::buffer(int slot)
{
    auto& b = buffers_[static_cast<std::size_t>(slot)];
    if (b.empty())
    {
        try
        {
            b.assign(2 * static_cast<std::size_t>(engine_.takeCapacity()), 0.0f); // zeroed: every page is mapped
        }
        catch (const std::bad_alloc&)
        {
            return nullptr;
        }
    }
    return b.data();
}

void Home::pad(int slot, double nowMs)
{
    if (slot < 0 || slot >= engine::kTakes)
        return;
    view_.takes.selected = slot;
    using S = engine::TakeState;
    using C = engine::TakeCommand::Kind;
    const auto& take = engine_.takes().takes[static_cast<std::size_t>(slot)];
    const auto state = take.state;
    engine::TakeCommand c;
    c.slot = slot;
    if (state != S::Empty && shift_) // SHIFT and the pad held for a second: deleted (frame)
    {
        deleteHeld_[static_cast<std::size_t>(slot)] = nowMs;
        char text[40];
        std::snprintf(text, sizeof text, "HOLD TO DELETE TAKE %d", slot + 1);
        notify(text);
        return;
    }
    if (phonesPage_) // in or out of the headphones, nothing else
    {
        if (state != S::Playing)
            return;
        c.kind = C::Phones;
    }
    else if (state == S::Playing && view_.sampling) // recorded again: the take plays on until the new one is whole
    {
        if (take.next != S::Empty)
            c.kind = C::Cancel;
        else
        {
            c.buffer = spare(slot);
            if (c.buffer == nullptr)
            {
                notify("NO MEMORY LEFT FOR A TAKE");
                return;
            }
            c.kind = C::Arm;
            c.capacity = engine_.takeCapacity();
        }
    }
    else if (state == S::Empty)
    {
        if (emptyPad(view_.sampling, shift_) == EmptyPad::Nothing)
            return;
        controls_[static_cast<std::size_t>(slot)] = {}; // a new take starts with its knobs at rest
        c.buffer = buffer(slot);
        if (c.buffer == nullptr)
        {
            notify("NO MEMORY LEFT FOR A TAKE");
            return;
        }
        c.kind = emptyPad(view_.sampling, shift_) == EmptyPad::Retro ? C::Retro : C::Arm;
        c.capacity = engine_.takeCapacity();
    }
    else
        c.kind = state == S::Playing ? C::Main : C::Cancel;
    if (! engine_.send(c))
        notify("TOO MANY PRESSES AT ONCE");
    else if (c.kind == C::Arm && state == S::Playing)
        again_[static_cast<std::size_t>(slot)] = true;
}

void Home::turn(int knob, int steps)
{
    auto& t = view_.takes;
    if (! view_.sampling) // performing: the selected take's own controls (engine/TakeVoice.h)
    {
        const int slot = t.selected;
        if (slot < 0 || slot >= engine::kTakes || t.cells[static_cast<std::size_t>(slot)].state != gui::home::TakeCell::State::Playing)
            return;
        const auto& cell = t.cells[static_cast<std::size_t>(slot)];
        if (knob == 6 && ! shift_) // POSITION: a frame a click turned slowly, more the faster it turns. SHIFT: a frame
        {
            const double since = positionTurnMs_ < 0 ? 1e9 : lastFrameMs_ - positionTurnMs_;
            positionTurnMs_ = lastFrameMs_;
            const int speed = since < 25 ? 32 : since < 50 ? 8 : since < 100 ? 2 : 1;
            steps *= std::abs(steps) > 1 ? std::max(speed, 8) : speed;
        }
        setControls(slot, engine::stepControl(shownControls(slot), knob, steps, shift_, cell.beats, pitchRange_));
        return;
    }
    if (knob == 1)
    {
        selectInput(steps);
        return;
    }
    if (knob == 2) // LENGTH wins over the deck's loop. Turned down past 1 beat, it learns from the loop again
    {
        if (t.learnLength)
        {
            t.learnLength = false;
            t.lengthBeats = step(kLengths, t.loopBeats != 0 ? t.loopBeats : t.lengthBeats, steps);
        }
        else if (steps < 0 && t.lengthBeats == kLengths[0])
            t.learnLength = true;
        else
            t.lengthBeats = step(kLengths, t.lengthBeats, steps);
    }
    else if (knob == 3)
        t.gridBeats = step(kGrids, t.gridBeats, steps);
    else if (knob == 4)
        t.offsetMs = stepOffset(t.offsetMs, steps, shift_, kMaxOffsetMs);
    else
        return;
    sendSettings();
}

// The encoder strip: what each knob does on the page and its value. SAMPLING sets the takes to come, performing
// shows the selected take.
void Home::fillEncoders()
{
    const auto& t = view_.takes;
    auto& e = view_.encoders;
    char text[24];
    e = {};
    if (! view_.sampling)
    {
        if (t.selected < 0 || t.cells[static_cast<std::size_t>(t.selected)].state == gui::home::TakeCell::State::Empty)
            return;
        const auto& cell = t.cells[static_cast<std::size_t>(t.selected)];
        const auto k = shownControls(t.selected);
        if (k.level10 <= engine::TakeControls::kLevelOff)
            std::snprintf(text, sizeof text, "OFF");
        else if (k.level10 == 0)
            std::snprintf(text, sizeof text, "0 DB");
        else if (k.level10 % 10 == 0)
            std::snprintf(text, sizeof text, "%+d DB", k.level10 / 10);
        else
            std::snprintf(text, sizeof text, "%+.1f DB", k.level10 / 10.0);
        e[0] = {"LEVEL", text, k.level10 == 0};
        if (k.cents == 0)
            std::snprintf(text, sizeof text, "0 ST");
        else if (k.cents % 100 == 0)
            std::snprintf(text, sizeof text, "%+d ST", k.cents / 100);
        else
            std::snprintf(text, sizeof text, "%+.2f ST", k.cents / 100.0);
        e[1] = {"PITCH", text, k.cents == 0};
        if (k.filter == 0)
            std::snprintf(text, sizeof text, "FLAT");
        else
            std::snprintf(text, sizeof text, "%s %d", k.filter < 0 ? "LP" : "HP", std::abs(k.filter));
        e[2] = {"FILTER", text, k.filter == 0};
        e[3] = {"START", gui::home::beatsText(1 + static_cast<float>(k.start16) / 16), k.start16 == 0}; // the loop's first beat
        e[4] = {"LENGTH", gui::home::beatsText(k.lengthQuarters == 0 ? static_cast<float>(cell.beats) : static_cast<float>(k.lengthQuarters) / 4),
                k.lengthQuarters == 0};
        if (k.position == 0)
            std::snprintf(text, sizeof text, "0 MS");
        else
            std::snprintf(text, sizeof text, "%+.1f MS", k.position * 1000.0 / sampleRate_);
        e[5] = {"POSITION", text, k.position == 0};
        return;
    }
    if (picked_ == 0)
        std::snprintf(text, sizeof text, "MASTER"); // the header marks which deck
    else
        std::snprintf(text, sizeof text, "DECK %d", picked_);
    e[0] = {"INPUT", text, picked_ == 0};
    // The length the next take gets, in beats: LOOP when the deck's loop sets it
    if (t.learnLength && t.loopBeats != 0)
        std::snprintf(text, sizeof text, "LOOP %s", gui::home::beatsText(static_cast<float>(t.loopBeats)).c_str());
    else
        std::snprintf(text, sizeof text, "%s", gui::home::beatsText(static_cast<float>(t.lengthBeats)).c_str());
    e[1] = {"LENGTH", text, t.learnLength};
    e[2] = {"GRID", gui::home::beatsText(static_cast<float>(t.gridBeats)), false};
    std::snprintf(text, sizeof text, "%+d MS", t.offsetMs);
    e[3] = {"OFFSET", text, t.offsetMs == 0};
    // The last pad pressed, when it holds a named take
    if (t.selected >= 0 && ! t.cells[static_cast<std::size_t>(t.selected)].name.empty())
    {
        std::snprintf(text, sizeof text, "TAKE %d", t.selected + 1);
        e[4] = {text, t.cells[static_cast<std::size_t>(t.selected)].name, false};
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
    (void) engine_.send(c); // the queue holds 64: full only if the audio stopped
}

// The followed deck's last beat to the engine, when it changed.
// The input deck's beats, where takes are cut, and the master's, where they play.
void Home::sendGrid()
{
    const auto send = [this](engine::TakeCommand::Kind kind, const Beats& b, Sent& sent) {
        if (sent.once && b == sent.beats)
            return;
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
        if (engine_.send(c))
            sent = {b, true};
    };
    send(engine::TakeCommand::Kind::Grid, beats_, sentInput_);
    send(engine::TakeCommand::Kind::MasterGrid, masterBeats_, sentMaster_);
}

// MASTER, then the players on the link by number. A picked player that left stays in the list until another is picked.
BrowseCursor::Takes Home::takesHeld() const noexcept
{
    BrowseCursor::Takes held {};
    for (std::size_t i = 0; i < held.size(); ++i)
        held[i] = view_.takes.cells[i].state != gui::home::TakeCell::State::Empty;
    return held;
}

// KNOB 1: the deck the input follows, 1 to 4, and MASTER below deck 1 (app/InputPick.h).
void Home::selectInput(int steps)
{
    setInput(knobInput(picked_, view_.link.followed, steps));
}

// The deck the input follows (0: MASTER). A deck of 1 to 4 fires input.select for the MIDI mapping. In MASTER,
// readLink fires it with each new master.
void Home::setInput(int number)
{
    if (number == picked_)
        return;
    picked_ = number;
    if (number == 0)
    {
        autoSelect_.enter();
        APP_LOG_INFO("takes", "INPUT MASTER: follows the tempo master");
    }
    else
        APP_LOG_INFO("takes", "INPUT deck %d", number);
    if (number >= 1 && number <= 4)
        fire({"input.select", number});
    readLink(lastFrameMs_);
    sendGrid(); // before any take on the new deck
}

void Home::readLink(double nowMs)
{
    using Phase = gui::home::LinkView::Phase;
    auto& v = view_.link;
    if (link_ == nullptr)
    {
        v = {};
        beats_ = {};
        return;
    }
    const auto& s = link_->read();
    using LP = prolink::LinkState::Phase;
    switch (s.state.phase)
    {
    case LP::Off: v.phase = Phase::Off; break;
    case LP::NoNetwork: v.phase = Phase::NoNetwork; break;
    case LP::NoCable: v.phase = Phase::NoCable; break;
    case LP::Addressing: v.phase = Phase::Addressing; break;
    case LP::Listening: v.phase = Phase::Listening; break;
    case LP::On: v.phase = Phase::On; break;
    case LP::NoNumber: v.phase = Phase::NoNumber; break;
    }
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
        d.model = p.name;
    }
    v.autoPick = picked_ == 0;
    v.followed = v.autoPick ? master : picked_;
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
    if (v.followed != inputDeck_) // the input went to another deck: marked on its lane
    {
        if (inputDeck_ != 0 && v.followed != 0)
        {
            switches_[static_cast<std::size_t>(nextSwitch_)] = {nowMs, v.followed};
            nextSwitch_ = (nextSwitch_ + 1) % static_cast<int>(switches_.size());
        }
        inputDeck_ = v.followed;
    }
    // The decks' tracks' waveforms, read from the drives they are on
    std::array<prolink::TrackKey, prolink::Titles::kWaves> keys {};
    for (int n = 1; n <= 4; ++n)
    {
        const auto& d = s.link.players[static_cast<std::size_t>(n)];
        if (! d.present || d.trackId == 0 || d.trackSource < 1 || d.trackSource > prolink::kMaxPlayer)
            continue;
        const auto& source = s.link.players[static_cast<std::size_t>(d.trackSource)];
        if (source.present)
            keys[static_cast<std::size_t>(n - 1)] = {source.address, d.trackSlot, d.trackId};
    }
    auto& titles = link_->titles();
    titles.wantWaves(base::os::Ipv4 {s.state.address}, keys);
    for (int n = 1; n <= 4; ++n) // the lanes of layout B
    {
        const auto& d = s.link.players[static_cast<std::size_t>(n)];
        auto& c = deckClocks_[static_cast<std::size_t>(n - 1)];
        auto& wave = waves_[static_cast<std::size_t>(n - 1)];
        c = {};
        const auto a = titles.wave(n - 1);
        wave = a.key == keys[static_cast<std::size_t>(n - 1)] && a.key.id != 0 ? a.wave : nullptr;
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
        c.master = d.master;
        c.input = n == v.followed;
        c.playing = d.playing;
        c.onAir = d.onAir;
        c.model = d.name;
    }
    masterBeats_ = beatsOf(s.link.players[static_cast<std::size_t>(master)], master, nowMs);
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
        APP_LOG_INFO("takes", "TRANSPORT %s", kNames[at]);
        break;
    }
    case K::Refused:
    {
        static constexpr const char* kWhy[] = {"THE DECK GIVES NO BEATS", "NOT ENOUGH AUDIO YET",
                                               "THE DECK HAS NOT PLAYED THAT LONG"};
        const auto why = static_cast<std::size_t>(std::clamp(static_cast<int>(e.value), 0, 2));
        notify(std::string("NO RETRO TAKE: ") + kWhy[why]);
        APP_LOG_INFO("takes", "TAKE %d refused: %s", pad, kWhy[why]);
    }
        break;
    case K::Realigned:
        APP_LOG_INFO("takes", "TAKE %d %s by %+.1f ms", pad, eventName(e.kind), e.value * 1000.0 / engine_.rate());
        break;
    case K::Cancelled:
    case K::Lost:
        if (e.slot >= 0 && e.slot < engine::kTakes)
            again_[static_cast<std::size_t>(e.slot)] = false;
        APP_LOG_INFO("takes", "TAKE %d %s (%.0f)", pad, eventName(e.kind), e.value);
        break;
    case K::Finished:
    {
        if (auto& again = again_[static_cast<std::size_t>(e.slot)]; again) // the new take took the old one's place
        {
            again = false;
            std::swap(buffers_[static_cast<std::size_t>(e.slot)], spares_[static_cast<std::size_t>(e.slot)]);
            controls_[static_cast<std::size_t>(e.slot)] = {};
            controlsBeats_[static_cast<std::size_t>(e.slot)] = 0;
            overviewDone_[static_cast<std::size_t>(e.slot)] = false;
            cuts_[static_cast<std::size_t>(e.slot)] = {};
        }
        const auto& i = engine_.takes().takes[static_cast<std::size_t>(e.slot)];
        APP_LOG_INFO("takes", "TAKE %d finished: %d beats at %.2f BPM", pad, static_cast<int>(e.value),
                     static_cast<double>(i.bpm));
        hitsToLog_[static_cast<std::size_t>(e.slot)] = true; // once the snapshot shows it whole
        // Its name, from what the input deck plays now
        const auto& link = view_.link;
        app::TakeFields f;
        f.title = link.titleState == gui::home::LinkView::Title::Found ? std::string_view {link.title} : std::string_view {};
        f.bpm = i.bpm > 0 ? static_cast<double>(i.bpm) : link.tempo;
        f.beats = static_cast<int>(e.value);
        f.n = ++takesCut_;
        f.deck = link.followed;
        f.id = link.trackId;
        f.drive = link.trackSource;
        names_[static_cast<std::size_t>(e.slot)] = app::takeName(takeName_, f);
        APP_LOG_INFO("takes", "TAKE %d named %s", pad, names_[static_cast<std::size_t>(e.slot)].c_str());
        break;
    }
    default:
        APP_LOG_INFO("takes", "TAKE %d %s (%.0f)", pad, eventName(e.kind), e.value);
        break;
    }
}

// A touch on the screen: the layout selector, the IN meter for the input monitor, or a deck to make the input, as
// knob 1 does.
void Home::touch(int x, int y)
{
    APP_LOG_DEBUG("app", "TOUCH %d %d", x, y);
    if (const int at = gui::home::layoutAt(x, y); at >= 0)
        setLayout(at);
    else if (const int knob = gui::home::encoderAt(x, y); knob > 0)
        resetKnob(knob);
    else if (gui::home::inMeterAt(view_.layout, x, y))
        setInputMonitor(! view_.inputMonitor);
    else if (const int take = gui::home::takeAt(view_.layout, view_.timeline, view_.sampling, x, y); take >= 0)
        view_.takes.selected = take; // selected only: nothing is cued or switched
    else if (const int deck = gui::home::deckAt(view_.layout, view_.timeline, x, y); deck != 0)
        setInput(deck);
}

// A tap on a knob's label or value puts it back. SAMPLING: MASTER, the deck's loop, and GRID and OFFSET as they started.
// Performing: the selected take's knob as a take starts.
void Home::resetKnob(int knob)
{
    auto& t = view_.takes;
    if (! view_.sampling)
    {
        const int slot = t.selected;
        if (slot >= 0 && slot < engine::kTakes &&
            t.cells[static_cast<std::size_t>(slot)].state == gui::home::TakeCell::State::Playing)
            setControls(slot, engine::resetControl(shownControls(slot), knob, t.cells[static_cast<std::size_t>(slot)].beats));
        return;
    }
    if (knob == 1)
        setInput(0);
    else if (knob == 2)
        t.learnLength = true;
    else if (knob == 3)
        t.gridBeats = startGrid_;
    else if (knob == 4)
        t.offsetMs = startOffsetMs_;
    if (knob >= 2 && knob <= 4)
        sendSettings();
}

engine::TakeControls Home::shownControls(int slot) const noexcept
{
    const auto i = static_cast<std::size_t>(slot);
    return engine::rescaleControls(controls_[i], controlsBeats_[i], view_.takes.cells[i].beats);
}

void Home::setControls(int slot, const engine::TakeControls& k)
{
    if (k == shownControls(slot))
        return;
    const auto i = static_cast<std::size_t>(slot);
    const auto kept = engine::keepControls(controls_[i], controlsBeats_[i], k, view_.takes.cells[i].beats);
    engine::TakeCommand c;
    c.kind = engine::TakeCommand::Kind::Controls;
    c.slot = slot;
    c.controls = kept.controls;
    c.countBeats = kept.beats; // the count they were set in
    if (engine_.send(c))
    {
        controls_[i] = c.controls;
        controlsBeats_[i] = c.countBeats;
    }
}

void Home::setTimelineSpan(int backBars, int aheadBars)
{
    backBars_ = std::clamp(backBars, 1, 16);
    aheadBars_ = std::clamp(aheadBars, 1, 16);
}

void Home::setLayout(int index)
{
    if (index < 0 || index >= gui::home::kLayouts || index == static_cast<int>(view_.layout))
        return;
    view_.layout = static_cast<gui::home::Layout>(index);
    layouts_.set(view_.sampling, index);
    keptChanged_ = true;
    APP_LOG_INFO("app", "LAYOUT %s", gui::home::kLayoutNames[index]);
}

// The mode: SAMPLING (recording) or performing (app/Modes.h).
void Home::setSampling(bool on)
{
    if (on == view_.sampling)
        return;
    view_.sampling = on;
    keptChanged_ = true;
    APP_LOG_INFO("app", "MODE %s", on ? "SAMPLING" : "PERFORMING");
    setLayout(layouts_.of(on)); // each mode has its own
}

// The input monitor: LINE IN in PHONES with the cued takes. The engine never puts it on MAIN.
void Home::setInputMonitor(bool on)
{
    view_.inputMonitor = on;
    engine_.setInputMonitor(on);
    keptChanged_ = true;
    APP_LOG_INFO("app", "MONITOR %s", on ? "on" : "off");
}

void Home::readTakes(double nowMs)
{
    auto& t = view_.takes;
    const auto& s = engine_.takes();
    view_.transport.startBeats = s.startBeats;
    t.phonesPage = phonesPage_;
    t.hint = phonesPage_      ? "PHONES \xC2\xB7 PAD: IN OR OUT"
             : view_.sampling ? "PAD RECORDS \xC2\xB7 SHIFT: RETRO"
                              : "PAD STARTS OR STOPS ON THE BAR";
    t.focus = -1;
    t.deckTempo = static_cast<float>(view_.link.tempo);
    t.loopBeats = engine::takeBeats(beats_.loopBeats, 0);
    for (int i = 0; i < engine::kTakes; ++i)
    {
        const auto& in = s.takes[static_cast<std::size_t>(i)];
        auto& c = t.cells[static_cast<std::size_t>(i)];
        c.state = static_cast<gui::home::TakeCell::State>(in.state);
        if (in.state != engine::TakeState::Playing)
            names_[static_cast<std::size_t>(i)].clear();
        c.name = names_[static_cast<std::size_t>(i)];
        c.onMain = in.onMain;
        c.startWait = in.startWait;
        c.stopWait = in.stopWait;
        c.inPhones = in.inPhones;
        c.next = static_cast<gui::home::TakeCell::State>(in.next);
        c.nextWaiting = in.nextWaiting;
        c.nextBeats = in.nextBeats;
        c.nextProgress = in.nextProgress;
        c.nextWaitBeats = in.nextWaitBeats;
        c.waiting = in.waiting;
        c.beats = in.beats;
        c.bpm = in.bpm;
        c.progress = in.progress;
        c.roundBeats = in.roundBeats;
        c.roundStart = in.roundStart;
        c.tempoScale = in.tempoScale;
        c.positionShare = in.positionShare;
        if (! c.notice.empty() && (nowMs >= noticeUntilMs_[static_cast<std::size_t>(i)] || in.state != engine::TakeState::Empty))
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
            overviewDone_[static_cast<std::size_t>(i)] = false;
        else if (! overviewDone_[static_cast<std::size_t>(i)] && in.frames != 0)
            overview(i, in.frames);
        c.tempoOff =
            in.state == engine::TakeState::Playing && std::fabs(in.rate - 1.0f) * 100.0f > gui::home::kTempoOffPercent;
        // The take's frames stay as they are until it is armed again.
        if (hitsToLog_[static_cast<std::size_t>(i)] && in.state == engine::TakeState::Playing && in.frames != 0)
        {
            logHits(i, buffers_[static_cast<std::size_t>(i)].data(), in.frames, in.beats, engine_.rate());
            hitsToLog_[static_cast<std::size_t>(i)] = false;
        }
        if (t.focus < 0 && (in.state == engine::TakeState::Armed || in.state == engine::TakeState::Recording ||
                            in.next != engine::TakeState::Empty))
            t.focus = i;
    }
}

// The loudest sample of each part of a whole take, for its clips on the timeline.
void Home::overview(int slot, std::uint32_t frames)
{
    const auto& buffer = buffers_[static_cast<std::size_t>(slot)];
    auto& o = view_.takes.cells[static_cast<std::size_t>(slot)].overview;
    if (buffer.size() < 2 * static_cast<std::size_t>(frames))
        return;
    for (std::size_t k = 0; k < o.size(); ++k)
    {
        const std::size_t from = frames * k / o.size(), to = frames * (k + 1) / o.size();
        float m = 0;
        for (std::size_t f = from; f < to; ++f)
            m = std::max({m, std::fabs(buffer[2 * f]), std::fabs(buffer[2 * f + 1])});
        o[k] = std::min(m, 1.0f);
    }
    overviewDone_[static_cast<std::size_t>(slot)] = true;
}

// The input deck's title and artist, read from the drive its track is on.
void Home::readTitle()
{
    using T = gui::home::LinkView::Title;
    auto& v = view_.link;
    if (link_ == nullptr)
        return;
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
    titles.want(base::os::Ipv4 {s.state.address}, key);
    const auto a = titles.answer();
    v.title.clear();
    v.artist.clear();
    v.titleState = T::None;
    if (! (a.key == key) || key.id == 0)
        return;
    switch (a.state)
    {
    case prolink::TitleAnswer::State::None: break;
    case prolink::TitleAnswer::State::Reading: v.titleState = T::Reading; break;
    case prolink::TitleAnswer::State::Found:
        v.titleState = T::Found;
        v.title = a.text.title;
        v.artist = a.text.artist;
        break;
    case prolink::TitleAnswer::State::Failed: v.titleState = T::Failed; break;
    }
}

void Home::lamps(surface::LampFrame& f) const
{
    f = {};
    using S = gui::home::TakeCell::State;
    using M = surface::LampMode;
    namespace lc = surface::lampcolour;
    using L = gui::home::PadLook;
    for (int i = 0; i < engine::kTakes; ++i)
    {
        const auto& c = view_.takes.cells[static_cast<std::size_t>(i)];
        auto& lamp = f[hal::pad(i + 1)];
        if (phonesPage_) // in the headphones or not
        {
            if (c.state == S::Playing)
                lamp = {c.inPhones ? M::On : M::Dim, c.inPhones ? kCue : lc::white};
            continue;
        }
        switch (gui::home::padLook(c))
        {
        case L::Empty: break;
        case L::Armed: lamp = {M::BlinkSlow, lc::red}; break;
        case L::Recording: lamp = {M::On, lc::red}; break;
        case L::Stopped: lamp = {M::Dim, c.inPhones ? kCue : lc::white}; break;
        case L::Starting:
        case L::Stopping: lamp = {M::BlinkFast, lc::green}; break;
        case L::Playing: lamp = {M::On, lc::green}; break;
        }
    }
    using T = gui::home::TransportView::State;
    const auto t = view_.transport.state;
    f[hal::Control::Play] = {t == T::Playing   ? M::On
                             : t == T::Starting ? M::BlinkFast
                             : t == T::Paused   ? M::BlinkSlow
                                                : M::Off,
                             lc::white};
    const int layout = static_cast<int>(view_.layout);
    f[hal::Control::Bar1] = {layout == 0 ? M::On : M::Off, lc::white};
    f[hal::Control::Bar2] = {layout == 1 ? M::On : M::Off, lc::white};
    f[hal::Control::Bar3] = {layout == 2 ? M::On : M::Off, lc::white};
    f[hal::Control::LiveSampling] = {view_.sampling ? M::On : M::Off, lc::white};
    f[hal::Control::PadModeMute] = {phonesPage_ ? M::On : M::Off, lc::white};
}

void Home::frame(double nowMs)
{
    readLink(nowMs);
    sendGrid();
    for (engine::TakeEvent e; engine_.popTakeEvent(e);)
        event(e);
    readTakes(nowMs);
    for (int i = 0; i < engine::kTakes; ++i) // SHIFT and a pad held for kDeleteHoldMs
    {
        auto& held = deleteHeld_[static_cast<std::size_t>(i)];
        if (held < 0 || nowMs - held < kDeleteHoldMs)
            continue;
        held = -1;
        engine::TakeCommand c;
        c.kind = engine::TakeCommand::Kind::Clear;
        c.slot = i;
        char text[32];
        std::snprintf(text, sizeof text, engine_.send(c) ? "TAKE %d DELETED" : "TAKE %d NOT DELETED", i + 1);
        notify(text);
    }
    readTitle();
    fillEncoders();

    namespace tk = gui::tokens;
    const float dtS = lastFrameMs_ < 0 ? 0.0f : static_cast<float>((nowMs - lastFrameMs_) / 1000.0);
    lastFrameMs_ = nowMs;
    view_.lineIn = engine_.hasLineIn();
    auto& wave = view_.wave;
    for (engine::WaveColumn c; engine_.popWaveColumn(c);)
    {
        for (std::size_t ch = 0; ch < 2; ++ch)
            wave.columns[ch][static_cast<std::size_t>(wave.next)] = {c.lo[ch], c.hi[ch]};
        wave.next = (wave.next + 1) % gui::home::kWaveColumns;
        float peak = 0;
        for (std::size_t ch = 0; ch < 2; ++ch)
            peak = std::max({peak, std::fabs(c.lo[ch]), std::fabs(c.hi[ch])});
        history_.push(std::min(peak, 1.0f));
    }
    for (float peak; engine_.popMainColumn(peak);)
        mainHistory_.push(std::min(peak, 1.0f));
    TimelineInput in;
    in.nowMs = nowMs;
    in.master = {masterBeats_.valid, masterBeats_.beatMs, masterBeats_.barBeat, masterBeats_.bpm};
    in.decks = deckClocks_;
    in.widthPx = gui::home::kLayoutWidth[static_cast<std::size_t>(view_.layout)];
    in.backBars = zoomedBars(backBars_, zoom_);
    in.aheadBars = zoomedBars(aheadBars_, zoom_);
    // The browse knob's cursor, while it shows
    const bool browsing = browse_.shown(nowMs);
    const BrowseItem cursor = browse_.item();
    view_.browseDeck = browsing && cursor.kind == BrowseItem::Kind::Deck ? cursor.index : 0;
    view_.takes.browseTake = browsing && cursor.kind == BrowseItem::Kind::Take ? cursor.index : -1;
    in.history = &history_;
    in.output = &mainHistory_;
    in.takes = &view_.takes;
    in.transport = view_.transport;
    in.cuts = cuts_;
    const auto& snap = engine_.takes();
    if (view_.sampling && snap.retroWhy < 0)
        in.retro = {nowMs - static_cast<double>(snap.retroFromAgoMs), nowMs - static_cast<double>(snap.retroToAgoMs)};
    in.switches = switches_;
    fillTimeline(view_.timeline, in);
    // Instant attack, a fall of 20 dB per meter-release. The peak holds for peak-hold, then follows the level.
    const float fallDb = dtS * 20.0f * 1000.0f / static_cast<float>(tk::motionMeterReleaseMs);
    for (int ch = 0; ch < 4; ++ch) // IN left and right, then OUT
    {
        auto& level = ch < 2 ? view_.lineInLevel[static_cast<std::size_t>(ch)] : view_.mainLevel[static_cast<std::size_t>(ch - 2)];
        const float now = toDb(ch < 2 ? engine_.takeLineInPeak(ch) : engine_.takeMainPeak(ch - 2));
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
