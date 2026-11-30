#include "app/Demo.h"

#include "engine/Synth.h"
#include "gui/ThemeTokens.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace app
{
namespace
{
using C = hal::Control;
using K = hal::ControlEvent::Kind;
using surface::LampMode;
using surface::LampState;
namespace lampcolour = surface::lampcolour;

constexpr int kScales[4][7] = {{0, 3, 5, 7, 10, -1, -1}, {0, 2, 4, 5, 7, 9, 11}, {0, 2, 3, 5, 7, 8, 10},
                               {0, -1, -1, -1, -1, -1, -1}};
constexpr float kBpmPresets[4] = {90.0f, 120.0f, 140.0f, 174.0f};
constexpr const char* kJacks[] = {"MAIN", "3-4", "5-6", "7-8", "PHONES", "SEND"};
constexpr float kLcdScale = 0.625f; // the 800 × 480 LCD on the 1280 × 768 lpx canvas
constexpr int kScopePoints = 512;

float toDb(float linear) noexcept { return linear > 1e-6f ? 20.0f * std::log10(linear) : -120.0f; }

std::string upper(std::string s)
{
    for (char& c : s)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

std::string noteName(int note)
{
    static const char* const names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    return std::string(names[note % 12]) + std::to_string(note / 12 - 1);
}

// "ENC.3 TURN -2", "SCREEN TOUCH 1 @412,300".
std::string describe(const hal::ControlEvent& e)
{
    char text[64];
    const auto name = hal::nameOf(e.control);
    const auto kind = hal::kindName(e.kind);
    std::snprintf(text, sizeof text, "%.*s %.*s %d", static_cast<int>(name.size()), name.data(),
                  static_cast<int>(kind.size()), kind.data(), e.value);
    return upper(text);
}

LampState on(std::uint32_t rgb) noexcept { return {LampMode::On, rgb, 0}; }
LampState lit(bool b, std::uint32_t rgb = lampcolour::white) noexcept { return b ? on(rgb) : LampState {}; }
} // namespace

void Demo::Meter::update(const float linear[2], double nowMs, float dtS) noexcept
{
    constexpr float kReleaseS = gui::tokens::motionMeterReleaseMs / 1000.0f; // ~60 dB per 300 ms
    for (int ch = 0; ch < 2; ++ch)
    {
        const float now = toDb(linear[ch]);
        const float next = std::max(now, db[ch] - dtS * 60.0f / kReleaseS);
        db[ch] = next < -60.0f ? -120.0f : next;
        if (now >= peak[ch] || nowMs - peakAt[ch] > gui::tokens::motionPeakHoldMs)
        {
            peak[ch] = now;
            peakAt[ch] = nowMs;
        }
    }
}

Demo::Demo(engine::Synth& synth, midi::Ports* midi, const gui::demo::DemoScreen& screen, std::string status)
    : synth_(synth), midi_(midi), screen_(screen), status_(std::move(status)), scope_(kScopePoints, 0.0f)
{
    for (std::size_t i = 0; i < 4; ++i)
        if (synth_.bpm.load() == kBpmPresets[i])
            bpmPreset_ = static_cast<int>(i);
    setScale(0);
}

void Demo::setScale(int scale)
{
    scale_ = std::clamp(scale, 0, 3);
    const int* degrees = kScales[scale_];
    int count = 0;
    while (count < 7 && degrees[count] >= 0)
        ++count;
    for (int i = 0; i < 16; ++i)
    {
        const int note = std::clamp(scale_ == 3 ? 48 + 12 * octave_ + i
                                                : 48 + 12 * octave_ + 12 * (i / count) + degrees[i % count],
                                    0, 127);
        synth_.padNote[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(note);
        view_.pads[static_cast<std::size_t>(i)].note = note;
    }
    synth_.seqNote = synth_.padNote[0].load();
}

void Demo::sendMidi(std::uint8_t status, std::uint8_t a, std::uint8_t b, double nowMs)
{
    if (midi_ == nullptr)
        return;
    const std::uint8_t message[3] = {status, a, b};
    midi_->send(message);
    if (midi_->outputCount() > 0)
        view_.midiOutAt = nowMs;
}

void Demo::padDown(int pad0, int velocity, double nowMs, bool trigger)
{
    if (trigger) // the screen: no reader thread sent it to the synth
        (void) synth_.padOn(pad0, velocity);
    auto& p = view_.pads[static_cast<std::size_t>(pad0)];
    p.held = true;
    p.velocity = velocity;
    p.pressure = 0;
    p.hitMs = nowMs;
    synth_.seqNote = p.note; // the sequencer plays the last pad
    sendMidi(0x90, static_cast<std::uint8_t>(p.note), static_cast<std::uint8_t>(velocity), nowMs);
}

void Demo::padUp(int pad0, double nowMs, bool trigger)
{
    if (trigger)
        (void) synth_.padOff(pad0);
    auto& p = view_.pads[static_cast<std::size_t>(pad0)];
    if (! p.held)
        return;
    p.held = false;
    sendMidi(0x80, static_cast<std::uint8_t>(p.note), 0, nowMs);
}

// A tap on the context bar: ↩ quits, the items act like the keys they stand for.
void Demo::tap(const gui::demo::Target& t)
{
    using T = gui::demo::Target::Kind;
    switch (t.kind)
    {
    case T::Quit: quit_ = true; break;
    case T::Bpm: synth_.bpm = kBpmPresets[bpmPreset_ = (bpmPreset_ + 1) % 4]; break;
    case T::Octave:
        octave_ = octave_ >= 2 ? -2 : octave_ + 1;
        setScale(scale_);
        break;
    case T::Tone: synth_.toneOn = ! synth_.toneOn.load(); break;
    case T::Jack:
        synth_.stepTonePort(1, true);
        break;
    case T::Sequencer: synth_.seqRunning = ! synth_.seqRunning.load(); break;
    case T::Scale: setScale(t.index); break;
    case T::Pad:
    case T::None: break;
    }
}

void Demo::touch(const hal::TouchEvent& t, double nowMs)
{
    using TK = hal::TouchEvent::Kind;
    if (t.kind == TK::Move)
        return;
    const bool down = t.kind == TK::Down;
    if (down)
    {
        const auto target = screen_.hit(static_cast<float>(t.x) / kLcdScale, static_cast<float>(t.y) / kLcdScale);
        if (target.kind == gui::demo::Target::Kind::Pad)
        {
            touchPad_ = target.index;
            padDown(touchPad_, 100, nowMs, true);
        }
        else
            tap(target);
    }
    else if (touchPad_ >= 0)
    {
        padUp(touchPad_, nowMs, true);
        touchPad_ = -1;
    }
    char text[48];
    std::snprintf(text, sizeof text, "SCREEN TOUCH %d @%d,%d", down ? 1 : 0, t.x, t.y);
    view_.event = text;
}

void Demo::control(const hal::ControlEvent& e, double nowMs)
{
    view_.event = describe(e); // the status row shows the last control event
    // Pads: the panel's reader thread already sent hits and releases to the synth (hal::TriggerSink).
    if (hal::isPad(e.control))
    {
        const int pad0 = hal::indexOf(e.control) - 1;
        const bool triggered = e.source == hal::kSourcePanel;
        if (e.kind == K::Press)
            padDown(pad0, std::clamp<int>(e.value, 1, 127), nowMs, ! triggered);
        else if (e.kind == K::Release)
            padUp(pad0, nowMs, ! triggered);
        else if (e.kind == K::Pressure)
        {
            view_.pads[static_cast<std::size_t>(pad0)].pressure = e.value;
            (void) synth_.padPressure(pad0, e.value);
        }
        return;
    }
    if (e.control == C::Shift)
        shift_ = e.kind == K::Press;
    if (e.kind == K::Turn && hal::isKnob(e.control))
    {
        const int d = e.value, n = hal::indexOf(e.control);
        const float df = static_cast<float>(d);
        view_.knobs[static_cast<std::size_t>(n - 1)].touchedAt = nowMs;
        switch (n)
        {
        case 1: synth_.volume = std::clamp(synth_.volume.load() + 0.02f * df, 0.0f, 1.0f); break;
        case 2: synth_.wave = std::clamp(synth_.wave.load() + 0.05f * df, 0.0f, 3.0f); break;
        case 3: synth_.attackMs = std::clamp(synth_.attackMs.load() * std::pow(1.12f, df), 1.0f, 2000.0f); break;
        case 4: synth_.releaseMs = std::clamp(synth_.releaseMs.load() * std::pow(1.12f, df), 5.0f, 4000.0f); break;
        case 5: synth_.cutoff = std::clamp(synth_.cutoff.load() + 0.01f * df, 0.0f, 1.0f); break;
        case 6:
            synth_.toneHz = std::clamp(synth_.toneHz.load() * std::exp2(df / (shift_ ? 120.0f : 12.0f)), 20.0f, 20000.0f);
            break;
        default: break;
        }
    }
    else if (e.control == C::Selector && e.kind == K::Turn)
    {
        if (shift_)
            synth_.toneSide = (synth_.toneSide.load() + (e.value > 0 ? 1 : 2)) % 3;
        else
            synth_.stepTonePort(e.value > 0 ? 1 : -1, false);
    }
    else if (e.kind == K::Press)
    {
        switch (e.control)
        {
        case C::SelectorPush: synth_.toneOn = ! synth_.toneOn.load(); break;
        case C::Play: synth_.seqRunning = ! synth_.seqRunning.load(); break;
        case C::Stop:
            synth_.seqRunning = false;
            synth_.toneOn = false;
            (void) synth_.allNotesOff();
            break;
        case C::Back:
            if (shift_)
                quit_ = true;
            break;
        case C::PadModeTrack:
        case C::PadModeHotSlice:
            setScale(0);
            break;
        case C::PadModeMute: setScale(1); break;
        case C::PadModeSlice: setScale(2); break;
        case C::PadModeScale: setScale(3); break;
        case C::Scene:
            octave_ = std::max(-2, octave_ - 1);
            setScale(scale_);
            break;
        case C::Pattern:
            octave_ = std::min(2, octave_ + 1);
            setScale(scale_);
            break;
        default:
            if (hal::isStep(e.control))
                synth_.seqSteps = synth_.seqSteps.load() ^ (1u << (hal::indexOf(e.control) - 1));
            else if (e.control >= C::Bar1 && e.control <= C::Bar4)
            {
                bpmPreset_ = static_cast<int>(e.control) - static_cast<int>(C::Bar1);
                synth_.bpm = kBpmPresets[bpmPreset_];
            }
            break;
        }
    }
    if (e.control == C::Strip)
    {
        strip_ = e.kind == K::Release ? -1 : e.value;
        (void) synth_.strip(e.value, e.kind != K::Release);
    }
}

void Demo::midiIn(const midi::InMessage& m, double nowMs)
{
    char text[96];
    const int type = m.bytes[0] & 0xF0, ch = (m.bytes[0] & 15) + 1;
    const std::string port = midi_ != nullptr && m.port < midi_->names().size() ? midi_->names()[m.port] : "?";
    if (type == 0x90 && m.bytes[2] > 0)
        std::snprintf(text, sizeof text, "MIDI %s CH%d NOTE ON %s %d", port.c_str(), ch, noteName(m.bytes[1]).c_str(),
                      m.bytes[2]);
    else if (type == 0x80 || type == 0x90)
        std::snprintf(text, sizeof text, "MIDI %s CH%d NOTE OFF %s", port.c_str(), ch, noteName(m.bytes[1]).c_str());
    else if (type == 0xB0)
        std::snprintf(text, sizeof text, "MIDI %s CH%d CC %d = %d", port.c_str(), ch, m.bytes[1], m.bytes[2]);
    else if (type == 0xE0)
        std::snprintf(text, sizeof text, "MIDI %s CH%d BEND %d", port.c_str(), ch, (m.bytes[2] << 7 | m.bytes[1]) - 8192);
    else
        std::snprintf(text, sizeof text, "MIDI %s %02X %02X %02X", port.c_str(), m.bytes[0], m.bytes[1],
                      m.size > 2 ? m.bytes[2] : 0);
    view_.event = upper(text);
    view_.midiInAt = nowMs;
}

void Demo::frame(double nowMs, float fps)
{
    const float dtS = lastFrameMs_ > 0 ? static_cast<float>((nowMs - lastFrameMs_) / 1000.0) : 0.016f;
    const bool halfSecond = static_cast<long>(nowMs / 500.0) != static_cast<long>(lastFrameMs_ / 500.0);
    lastFrameMs_ = nowMs;
    char t[64];

    // Status row.
    view_.playing = synth_.seqRunning.load();
    view_.toneOn = synth_.toneOn.load();
    if (halfSecond || view_.diag.empty())
    {
        std::snprintf(t, sizeof t, " \xC2\xB7 %.0f FPS \xC2\xB7 DSP %.1f%%", static_cast<double>(fps),
                      static_cast<double>(synth_.loadAverage() * 100.0f));
        view_.diag = status_ + t;
    }

    // Context bar.
    std::snprintf(t, sizeof t, "%.1f", static_cast<double>(synth_.bpm.load()));
    view_.bpm = t;
    view_.octave = (octave_ > 0 ? "+" : "") + std::to_string(octave_);
    view_.tone = view_.toneOn ? "ON" : "OFF";
    static const char* const sides[] = {"", " L", " R"};
    const int port = std::clamp(synth_.tonePort.load(), 0, engine::kOutPorts - 1);
    view_.jack = std::string(port == 4 ? "PH" : kJacks[port]) + sides[std::clamp(synth_.toneSide.load(), 0, 2)];
    const int step = synth_.step();
    view_.seqRunning = view_.playing;
    std::snprintf(t, sizeof t, "STEP %02d", step + 1);
    view_.seq = view_.seqRunning && step >= 0 ? std::string(t) : std::string("STOPPED");
    view_.scale = scale_;

    // Knob strip.
    auto& k = view_.knobs;
    std::snprintf(t, sizeof t, "%.0f", static_cast<double>(synth_.volume.load() * 100.0f));
    k[0].value = synth_.volume.load();
    k[0].text = t;
    static const char* const waves[] = {"SINE", "TRI", "SAW", "SQUARE"};
    const float w = synth_.wave.load();
    const int wi = static_cast<int>(std::lround(w));
    k[1].value = w / 3.0f;
    k[1].text = std::string(waves[std::clamp(wi, 0, 3)]) + (std::fabs(w - static_cast<float>(wi)) > 0.02f ? "~" : "");
    std::snprintf(t, sizeof t, "%.0f ms", static_cast<double>(synth_.attackMs.load()));
    k[2].value = std::log(synth_.attackMs.load()) / std::log(2000.0f);
    k[2].text = t;
    std::snprintf(t, sizeof t, "%.0f ms", static_cast<double>(synth_.releaseMs.load()));
    k[3].value = std::log(synth_.releaseMs.load() / 5.0f) / std::log(800.0f);
    k[3].text = t;
    const float hz = 40.0f * std::exp2(9.0f * synth_.cutoff.load());
    std::snprintf(t, sizeof t, hz >= 1000.0f ? "%.1f kHz" : "%.0f Hz",
                  static_cast<double>(hz >= 1000.0f ? hz / 1000.0f : hz));
    k[4].value = synth_.cutoff.load();
    k[4].text = t;
    std::snprintf(t, sizeof t, "%.0f Hz", static_cast<double>(synth_.toneHz.load()));
    k[5].value = std::log(synth_.toneHz.load() / 20.0f) / std::log(1000.0f);
    k[5].text = t;

    // Meters: MAIN in the MASTER column, the other jacks in OUTPUTS.
    for (int p = 0; p < gui::demo::kPorts; ++p)
    {
        const float peaks[2] = {synth_.takePeak(p, 0), synth_.takePeak(p, 1)};
        auto& m = meters_[static_cast<std::size_t>(p)];
        m.update(peaks, nowMs, dtS);
        auto& mv = view_.meters[static_cast<std::size_t>(p)];
        std::copy_n(m.db, 2, mv.db);
        std::copy_n(m.peak, 2, mv.peak);
        view_.present[static_cast<std::size_t>(p)] = synth_.portPresent(p);
    }
    view_.tonePort = view_.toneOn ? port : -1;

    // The scope card.
    view_.voices = synth_.activeVoices();
    synth_.scope(scope_.data(), static_cast<int>(scope_.size()));
    view_.scope = scope_;
}

void Demo::lamps(surface::LampFrame& f) const
{
    for (int i = 0; i < 16; ++i) // the pads in their track colours, as freesp16 shows them on the unit
    {
        const auto& p = view_.pads[static_cast<std::size_t>(i)];
        const auto led = surface::ledColour(i);
        f[hal::pad(i + 1)] = p.held ? LampState {LampMode::Flash, led, p.hitMs} : LampState {LampMode::Dim, led, 0};
    }
    const std::uint32_t steps = synth_.seqSteps.load();
    const int step = synth_.step();
    for (int i = 0; i < 16; ++i)
    {
        if (i == step)
            f[hal::step(i + 1)] = on(lampcolour::white);
        else
            f[hal::step(i + 1)] = lit(((steps >> i) & 1u) != 0, surface::ledColour(0));
    }
    f[C::Play] = lit(synth_.seqRunning.load(), lampcolour::green);
    f[C::Stop] = {};
    // REC blinks while the test tone sounds. (Never drive AFS ACTIVE from a demo: on the unit that lamp also switches
    // the analog filter's select line.)
    f[C::Rec] = synth_.toneOn.load() ? LampState {LampMode::BlinkSlow, lampcolour::red, 0} : LampState {};
    const C modes[] = {C::PadModeTrack, C::PadModeMute, C::PadModeSlice, C::PadModeScale};
    for (int i = 0; i < 4; ++i)
        f[modes[i]] = lit(i == scale_);
    f[C::PadModeHotSlice] = lit(scale_ == 0);
    for (int i = 0; i < 4; ++i)
        f[static_cast<C>(static_cast<int>(C::Bar1) + i)] = lit(i == bpmPreset_);
    f[C::Scene] = lit(octave_ < 0);
    f[C::Pattern] = lit(octave_ > 0);
    // The strip LEDs: every LED up to the touched position.
    std::uint8_t mask = 0;
    if (strip_ >= 0)
        mask = static_cast<std::uint8_t>((2u << (std::clamp(strip_, 0, 127) * 8 / 128)) - 1u);
    surface::stripLamps(mask, f);
    f[C::StripModePitch] = on(lampcolour::white);
}
} // namespace app
