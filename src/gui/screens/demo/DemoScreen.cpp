#include "gui/screens/demo/DemoScreen.h"

#include "gui/theme/Draw.h"
#include "gui/theme/Glyphs.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string_view>
#include <utility>

namespace gui::demo
{
namespace
{
namespace tk = ::gui::tokens;
using S = TextStyleId;

// ---- the layout: freesp16's grid on the 1280 × 768 lpx canvas (03-layout-grid.md) ----------------------------------
constexpr float kCanvasW = tk::canvasWidth, kCanvasH = tk::canvasHeight;
constexpr float kPad = 16, kGap = 8;
constexpr float kStatusH = tk::sizeStatusRow, kContextY = kStatusH, kContextH = tk::sizeContextBar;
constexpr float kStripH = tk::sizeKnobStrip, kStripY = kCanvasH - kStripH;
constexpr float kContentTop = kContextY + kContextH + kPad, kContentBottom = kStripY - kPad; // 152–608
constexpr float kCtlY = kContextY + 12, kCtlH = 72, kCaptionY = 72, kValueY = 104;
constexpr RectF kSlotA {16, kCtlY, 96, kCtlH}, kSlotB {120, kCtlY, 256, kCtlH}, kSlotC {384, kCtlY, 256, kCtlH},
    kSlotD {648, kCtlY, 160, kCtlH}, kSlotE {824, kCtlY, 440, kCtlH};
constexpr float kReadoutX = 664, kMenuButtonW = 104;
constexpr RectF menuButton(int i) noexcept
{
    return {kSlotE.x + (kMenuButtonW + kGap) * static_cast<float>(i), kCtlY, kMenuButtonW, kCtlH};
}
constexpr float kTabW = 248, kTabTopW = 224, kTabH = 24, kColumnX0 = 16, kColumnW = 208;
constexpr float kColumnCaptionY = kStripY + 36, kColumnValueY = kStripY + 80, kColumnUnderlineY = kStripY + 96,
                kColumnTrackY = kStripY + 115; // 660, 704, 720, 739
constexpr float kMeterColumnX = 1176;

// The body: the pad tiles, the scope and outputs cards, the MASTER meter column (freesp16's ContentMeter template).
// Tiles are freesp16's 102 lpx high, narrower (4 columns beside the cards).
constexpr float kTileW = 172, kTileH = 102;
constexpr RectF kTiles {16, kContentTop, 4 * kTileW + 3 * kPad, kContentBottom - kContentTop};
constexpr RectF kScopeCard {768, kContentTop, 392, 220}, kOutputsCard {768, 388, 392, 220};
constexpr RectF kScopePlot {784, 192, 360, 160}; // multiples of 8 lpx: whole LCD pixels at × 0.625
constexpr RectF kMaster {kMeterColumnX, kContentTop, 88, kContentBottom - kContentTop};

// ---- motion (tokens.json motion.*) ----
constexpr double kPadFlashMs = 1000, kRecentlyTouchedMs = 600, kMidiActivityMs = 100, kBlinkSlowMs = 1000;

constexpr std::string_view kChevron = "\xE2\x80\xBA"; // ›
constexpr const char* kScaleShort[4] = {"PENT", "MAJ", "MIN", "CHR"};
constexpr const char* kScaleNames[4] = {"PENTATONIC", "MAJOR", "MINOR", "CHROMATIC"};
constexpr const char* kJacks[kPorts] = {"MAIN", "3-4", "5-6", "7-8", "PHONES", "SEND"};

bool contains(const RectF& r, float x, float y) noexcept { return x >= r.x && x < r.right() && y >= r.y && y < r.bottom(); }
RectF reduced(RectF r, float d) noexcept { return {r.x + d, r.y + d, r.w - 2 * d, r.h - 2 * d}; }

std::string noteName(int note)
{
    static const char* const names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    return std::string(names[note % 12]) + std::to_string(note / 12 - 1); // 60 = C4
}
double noteHz(int note) { return 440.0 * std::exp2((note - 69) / 12.0); }

float textWidth(const UiContext& ctx, S style, std::string_view s) { return ctx.measure ? ctx.measure(style, s) : 0.0f; }

// A caption badge 22 lpx tall (track tiles); w = 0 sizes it to the text + 16. Returns its right edge.
float badge(DrawList& dl, const UiContext& ctx, float x, float y, std::string_view s, std::uint32_t fill,
            std::uint32_t ink, float w = 0)
{
    if (w <= 0)
        w = textWidth(ctx, S::Caption, s) + 16;
    dl.fill({x, y, w, 22}, fill, tk::radiusXs);
    dl.text(x + w / 2, y + 12, Align::Centre, S::Caption, ink, s);
    return x + w;
}

// freesp16's meter dB scale (ui/widgets/Meter.cpp): +3 … −50 dB from `top` to 12 lpx above `bottom`.
float meterY(float db, float top, float bottom)
{
    const float span = bottom - top - 12.0f;
    if (db <= -50.0f)
        return bottom - 12.0f + std::min(12.0f, (-50.0f - db) * 0.4f);
    return top + (3.0f - std::min(db, 3.0f)) * span / 53.0f;
}

// A stereo meter column: two 8 lpx bars `pitch` apart, green / amber (from −6 dB) / red (from −1 dB), the held peak.
void meterBars(DrawList& dl, const tk::Palette& p, float x, float top, float bottom, float pitch, const MeterView& m,
               bool dim)
{
    const float op = dim ? 0.4f : 1.0f;
    for (int ch = 0; ch < 2; ++ch)
    {
        const float bx = x + pitch * static_cast<float>(ch);
        dl.fill({bx, top, 8, bottom - top}, p.surface3, 2);
        const float d = std::clamp(m.db[ch], -120.0f, 3.0f);
        if (d > -119.0f)
        {
            const float yv = meterY(d, top, bottom), yMid = meterY(-6.0f, top, bottom), yHigh = meterY(-1.0f, top, bottom);
            const float lowTop = std::max(yv, yMid);
            dl.fill({bx, lowTop, 8, bottom - lowTop}, theme::withOpacity(p.meterLow, op), 2);
            if (yv < yMid)
                dl.fill({bx, std::max(yv, yHigh), 8, yMid - std::max(yv, yHigh)}, theme::withOpacity(p.meterMid, op));
            if (yv < yHigh)
                dl.fill({bx, yv, 8, yHigh - yv}, theme::withOpacity(p.meterHigh, op));
        }
        if (m.peak[ch] > -50.0f)
            dl.fill({bx, meterY(m.peak[ch], top, bottom) - 1, 8, 2}, theme::withOpacity(p.text1, op));
    }
}

void card(DrawList& dl, const tk::Palette& p, RectF r, std::string_view title, std::string_view right, std::uint32_t rightInk)
{
    dl.fill(r, p.surface2, tk::radiusM);
    dl.text(r.x + 16, r.y + 20, Align::Left, S::Caption, p.text2, title);
    if (! right.empty())
        dl.text(r.right() - 16, r.y + 20, Align::Right, S::Caption, rightInk, right);
}

// A context-bar item: surface-2, or accent-weak with the 3 lpx accent top bar when selected.
void item(DrawList& dl, const tk::Palette& p, RectF r, bool selected)
{
    dl.fill(r, selected ? p.accentWeak : p.surface2, tk::radiusM);
    if (selected)
        dl.fill({r.x + 16, r.y, r.w - 32, 3}, p.accent, 1);
}

void split(DrawList& dl, const tk::Palette& p, RectF r, std::string_view capA, std::string_view valA,
           std::string_view capB, std::string_view valB, bool selected)
{
    item(dl, p, r, selected);
    draw::vline(dl, r.x + r.w / 2, r.y + 12, r.y + 60, p.borderStrong);
    for (int i = 0; i < 2; ++i)
    {
        const float cx = r.x + r.w / 4 + r.w / 2 * static_cast<float>(i);
        dl.text(cx, kCaptionY, Align::Centre, S::Caption, p.text2, i == 0 ? capA : capB);
        dl.text(cx, kValueY, Align::Centre, S::Value, p.text1, i == 0 ? valA : valB);
    }
}

// The widgets: each draws one region from the frame's DemoView.
class Part : public Widget
{
public:
    Part(const DemoView* const& view, RectF bounds) : view_(view), bounds_(bounds) {}
    RectF bounds() const noexcept override { return bounds_; }

protected:
    const DemoView& v() const noexcept { return *view_; }
    const DemoView* const& view_;
    RectF bounds_;
};

// ---- status row (freesp16 StatusRow: breadcrumb, notification slot, indicators) --------------------------------------
class StatusRow final : public Part
{
public:
    StatusRow(const DemoView* const& view, std::string app) : Part(view, {0, 0, kCanvasW, kStatusH}), app_(std::move(app)) {}
    void build(DrawList& dl, const UiContext& ctx) const override
    {
        const auto& p = ctx.palette;
        const float cy = kStatusH / 2;
        dl.text(16, cy, Align::Left, S::Label, p.text2, app_);
        float x = 16 + textWidth(ctx, S::Label, app_) + 8;
        dl.text(x, cy, Align::Left, S::Label, p.text3, kChevron);
        x += textWidth(ctx, S::Label, kChevron) + 8;
        dl.text(x, cy, Align::Left, S::Label, p.text1, "DEMO");
        dl.text(320, cy, Align::Left, S::Caption, p.text2, v().event);
        // Indicators right to left: PLAY (the sequencer), REC (here: the test tone), OUT, IN; diagnostics before them.
        const bool in = ctx.nowMs - v().midiInAt < kMidiActivityMs, out = ctx.nowMs - v().midiOutAt < kMidiActivityMs;
        const bool rec = v().toneOn && std::fmod(ctx.nowMs, kBlinkSlowMs) < kBlinkSlowMs / 2;
        float ix = kCanvasW - 16;
        dl.text(ix, cy, Align::Right, S::Label, v().playing ? p.play : p.text3, "\xE2\x96\xB6"); // ▶
        ix -= 40;
        dl.text(ix, cy, Align::Right, S::Label, rec ? p.rec : p.text3, "\xE2\x97\x8F"); // ●
        ix -= 40;
        dl.text(ix, cy, Align::Right, S::Caption, out ? p.accent : p.text3, "OUT");
        ix -= 40;
        dl.text(ix, cy, Align::Right, S::Caption, in ? p.accent : p.text3, "IN");
        dl.text(ix - 56, cy, Align::Right, S::Caption, p.text3, v().diag);
    }

private:
    std::string app_;
};

// ---- context bar (freesp16 ContextBar: slot A, two split items, the readout, four menu buttons) ---------------------
class ContextBar final : public Part
{
public:
    explicit ContextBar(const DemoView* const& view) : Part(view, {0, kContextY, kCanvasW, kContextH + 1}) {}
    void build(DrawList& dl, const UiContext& ctx) const override
    {
        const auto& p = ctx.palette;
        dl.fill({0, kContextY, kCanvasW, kContextH}, p.surface1);
        draw::hline(dl, 0, kCanvasW, kContextY + kContextH + 0.5f, p.border);
        dl.fill(kSlotA, p.surface2, tk::radiusM);
        glyph::draw(dl, glyph::Kind::Back, kSlotA.x + 34, kSlotA.y + 22, 24, p.text1);
        split(dl, p, kSlotB, "BPM", v().bpm, "OCTAVE", v().octave, false);
        split(dl, p, kSlotC, "TONE", v().tone, "JACK", v().jack, v().toneOn);
        dl.text(kReadoutX, kCaptionY, Align::Left, S::Caption, p.text2, "SEQUENCER");
        dl.text(kReadoutX, kValueY, Align::Left, S::Value, v().seqRunning ? p.play : p.text1, v().seq);
        for (int i = 0; i < 4; ++i)
        {
            const auto r = menuButton(i);
            const bool sel = i == v().scale;
            item(dl, p, r, sel);
            dl.text(r.x + r.w / 2, r.y + 26, Align::Centre, S::ValueS, sel ? p.accent : p.text1, kScaleShort[i]);
            dl.text(r.x + r.w / 2, r.y + 56, Align::Centre, S::Caption, sel ? p.accent : p.text2, kScaleNames[i]);
        }
    }
};

// ---- pad tiles (freesp16 TrackTile) ------------------------------------------------------------------------------------
class Tiles final : public Part
{
public:
    explicit Tiles(const DemoView* const& view) : Part(view, kTiles) {}
    // Pads 1–4 at the bottom, 13–16 at the top, as on the unit.
    static RectF cell(int pad0) noexcept
    {
        const int row = 3 - pad0 / 4, col = pad0 % 4;
        return {kTiles.x + (kTileW + kPad) * static_cast<float>(col), kTiles.y + (kTileH + kPad) * static_cast<float>(row),
                kTileW, kTileH};
    }
    static int hit(float x, float y) noexcept
    {
        for (int i = 0; i < 16; ++i)
            if (contains(cell(i), x, y))
                return i;
        return -1;
    }
    void build(DrawList& dl, const UiContext& ctx) const override
    {
        const auto& p = ctx.palette;
        char text[32];
        for (int i = 0; i < 16; ++i)
        {
            const auto b = cell(i);
            const auto& pad = v().pads[static_cast<std::size_t>(i)];
            const auto colour = theme::trackColour(i + 1);
            dl.fill(b, p.surface2, tk::radiusM);
            const float f = static_cast<float>(std::clamp(1.0 - (ctx.nowMs - pad.hitMs) / kPadFlashMs, 0.0, 1.0));
            if (f > 0) // a hit: the fill flashes to the track colour at 30 % and decays
                dl.fill(b, theme::withOpacity(colour, 0.3f * f), tk::radiusM);
            dl.fill({b.x + 12, b.y + 12, 32, 24}, colour, tk::radiusXs);
            std::snprintf(text, sizeof text, "%d", i + 1);
            dl.text(b.x + 28, b.y + 25, Align::Centre, S::Label, p.onAccent, text);
            badge(dl, ctx, b.x + 52, b.y + 13, noteName(pad.note), p.surface3, p.text1);
            // Five level segments: the velocity while held, raised by the pressure.
            const int segs = pad.held ? std::min(5, 1 + std::max(pad.velocity, pad.pressure) / 26) : 0;
            for (int k = 0; k < 5; ++k)
                dl.fill({b.right() - 52 + 8.0f * static_cast<float>(k), b.y + 19, 5, 10}, k < segs ? colour : p.surface3, 1);
            std::snprintf(text, sizeof text, "%.1f Hz", noteHz(pad.note));
            dl.text(b.x + 16, b.y + 70, Align::Left, S::BodyStrong, pad.held ? p.text1 : p.text2, text);
            if (pad.held)
            {
                if (pad.pressure > 0)
                    std::snprintf(text, sizeof text, "VEL %d / %d", pad.velocity, pad.pressure);
                else
                    std::snprintf(text, sizeof text, "VEL %d", pad.velocity);
                dl.text(b.right() - 16, b.y + 70, Align::Right, S::Caption, p.text2, text);
                dl.stroke(reduced(b, 0.8f), colour, 1.6f, tk::radiusM); // one thin outline while the pad is down
            }
        }
    }
};

// ---- the OUTPUT scope card ---------------------------------------------------------------------------------------------
class ScopeCard final : public Part
{
public:
    explicit ScopeCard(const DemoView* const& view) : Part(view, kScopeCard) {}
    void build(DrawList& dl, const UiContext& ctx) const override
    {
        const auto& p = ctx.palette;
        char voices[24];
        std::snprintf(voices, sizeof voices, "%d %s", v().voices, v().voices == 1 ? "VOICE" : "VOICES");
        card(dl, p, kScopeCard, "OUTPUT", voices, p.text3);
        const auto pl = kScopePlot;
        dl.fill(pl, p.bg);
        // The grid: the centre line and the quarters.
        draw::hline(dl, pl.x, pl.right(), pl.y + pl.h / 2, p.border);
        for (int i = 1; i < 4; ++i)
            draw::vline(dl, pl.x + pl.w * static_cast<float>(i) / 4, pl.y, pl.bottom(), theme::withOpacity(p.border, 0.6f));
        trace(dl, p.accent);
    }

private:
    // The trace: one segment per LCD pixel column, each a bar from the previous sample's height to this one's (so
    // steep edges stay joined): first a soft glow 3 px above and below the line (one column wide, so the translucent
    // columns never overlap and add up), then the core line, 0.9 px either side. Quiet signals are magnified up to 4×
    // so a single soft note stays visible. The GLES2 renderer draws all of it in the frame's one draw call.
    void trace(DrawList& dl, std::uint32_t colour) const
    {
        const auto s = v().scope;
        const int n = static_cast<int>(s.size());
        if (n < 2)
            return;
        const RectF box {kScopePlot.x, kScopePlot.y + 6.4f, kScopePlot.w, kScopePlot.h - 12.8f}; // 4 LCD px in
        float peak = 0.0f;
        for (const float x : s)
            peak = std::max(peak, std::fabs(x));
        const float mid = box.y + box.h / 2, amp = box.h * 0.5f / std::max(0.25f, std::min(1.0f, peak));
        constexpr int kColumns = 225; // 360 lpx × 0.625
        const auto y = [&](int column)
        {
            const int k = std::clamp(column * (n - 1) / (kColumns - 1), 0, n - 1);
            return std::clamp(mid - amp * s[static_cast<std::size_t>(k)], box.y, box.bottom());
        };
        const float dx = box.w / static_cast<float>(kColumns - 1);
        for (const bool glow : {true, false})
        {
            const float half = glow ? 4.8f : 1.44f; // lpx: 3 and 0.9 LCD px
            const auto c = theme::withOpacity(colour, glow ? 0.16f : 1.0f);
            float prev = y(0);
            for (int i = 0; i < kColumns; ++i)
            {
                const float yi = y(i), top = std::min(prev, yi) - half, h = std::fabs(yi - prev) + 2 * half;
                const float x = box.x + dx * static_cast<float>(i);
                if (glow)
                    dl.fill({x - dx / 2, top, dx, h}, c);
                else
                    dl.fill({x - half, top, 2 * half, h}, c, half);
                prev = yi;
            }
        }
    }
};

// ---- the OUTPUTS card: every jack but MAIN (that is the MASTER column) ------------------------------------------------
class OutputsCard final : public Part
{
public:
    explicit OutputsCard(const DemoView* const& view) : Part(view, kOutputsCard) {}
    void build(DrawList& dl, const UiContext& ctx) const override
    {
        const auto& p = ctx.palette;
        const int tone = v().tonePort;
        const std::string right = tone >= 0 ? "TONE " + std::string(kChevron) + " " + kJacks[tone] : "TONE OFF";
        card(dl, p, kOutputsCard, "OUTPUTS", right, tone >= 0 ? p.accent : p.text3);
        for (int port = 1; port < kPorts; ++port)
        {
            const RectF col {kOutputsCard.x + 16.0f + 72.0f * static_cast<float>(port - 1), kOutputsCard.y + 36, 72,
                             kOutputsCard.h - 36};
            const bool here = v().present[static_cast<std::size_t>(port)];
            const float cx = col.x + col.w / 2;
            meterBars(dl, p, cx - 10, col.y + 4, col.bottom() - 30, 12, v().meters[static_cast<std::size_t>(port)], ! here);
            dl.text(cx, col.bottom() - 14, Align::Centre, S::Caption, port == tone ? p.accent : here ? p.text2 : p.text3,
                    here ? kJacks[port] : "--");
        }
    }
};

// ---- the MASTER meter column (freesp16 Meter::drawColumn) -------------------------------------------------------------
class MasterMeter final : public Part
{
public:
    explicit MasterMeter(const DemoView* const& view) : Part(view, kMaster) {}
    void build(DrawList& dl, const UiContext& ctx) const override
    {
        const auto& p = ctx.palette;
        const float x = kMaster.x, top = 184, bottom = 600;
        dl.text(x + 44, 160, Align::Centre, S::Caption, p.text2, "MASTER");
        static constexpr std::pair<float, const char*> labels[] = {{3, "3"},     {0, "0"},     {-10, "-10"}, {-20, "-20"},
                                                                   {-30, "-30"}, {-40, "-40"}, {-50, "-50"}};
        for (const auto& [db, label] : labels)
            dl.text(x + 84, meterY(db, top, bottom), Align::Right, S::Caption, p.text3, label);
        meterBars(dl, p, x + 12, top, bottom, 12, v().meters[0], false);
    }
};

// ---- the knob strip (freesp16 KnobStrip + ParamColumn) ---------------------------------------------------------------
class KnobStrip final : public Part
{
public:
    explicit KnobStrip(const DemoView* const& view) : Part(view, {0, kStripY, kCanvasW, kStripH}) {}
    void build(DrawList& dl, const UiContext& ctx) const override
    {
        static constexpr const char* captions[6] = {"VOLUME", "WAVE", "ATTACK", "RELEASE", "CUTOFF", "TONE"};
        const auto& p = ctx.palette;
        dl.fill({0, kStripY, kCanvasW, kStripH}, p.surface1);
        draw::hline(dl, 0, kCanvasW, kStripY + 0.5f, p.border);
        // The strip tab: a trapezoid, top edge 0–224, bottom 0–248 (its slanted side in 2 lpx steps).
        dl.fill({0, kStripY, kTabTopW, kTabH}, p.surface2);
        for (int k = 0; k < static_cast<int>(kTabH) / 2; ++k)
            dl.fill({kTabTopW, kStripY + 2.0f * static_cast<float>(k), 2.0f * static_cast<float>(k) + 1.0f, 2}, p.surface2);
        dl.text(16, kStripY + 13, Align::Left, S::Caption, p.text2, "SOUND");
        for (int n = 0; n < 6; ++n)
        {
            const auto& k = v().knobs[static_cast<std::size_t>(n)];
            const float x = kColumnX0 + kColumnW * static_cast<float>(n), cx = x + kColumnW / 2;
            dl.text(cx, kColumnCaptionY, Align::Centre, S::Caption, p.text2, captions[n]);
            dl.text(cx, kColumnValueY, Align::Centre, S::Value, p.text1, k.text);
            if (ctx.nowMs - k.touchedAt < kRecentlyTouchedMs) // the accent underline after a change
                dl.fill({x + 64, kColumnUnderlineY, 80, 2}, p.accent, 1);
            dl.fill({x + 40, kColumnTrackY, 128, 2}, p.borderStrong, 1); // the value track, 128 × 2
            dl.fill({x + 40, kColumnTrackY, std::max(2.0f, 128.0f * std::clamp(k.value, 0.0f, 1.0f)), 2}, p.text2, 1);
        }
    }
};
static_assert(kColumnTrackY == 739 && kStripY == 624, "the template's knob strip: 144 lpx (tokens.json size.knob-strip)");
} // namespace

DemoScreen::DemoScreen(std::string appName) : appName_(std::move(appName))
{
    widgets_.push_back(std::make_unique<StatusRow>(view_, appName_));
    widgets_.push_back(std::make_unique<ContextBar>(view_));
    widgets_.push_back(std::make_unique<Tiles>(view_));
    widgets_.push_back(std::make_unique<ScopeCard>(view_));
    widgets_.push_back(std::make_unique<OutputsCard>(view_));
    widgets_.push_back(std::make_unique<MasterMeter>(view_));
    widgets_.push_back(std::make_unique<KnobStrip>(view_));
}

DemoScreen::~DemoScreen() = default;

void DemoScreen::build(DrawList& dl, const DemoView& view, const UiContext& ctx) const
{
    view_ = &view;
    dl.fill({0, 0, kCanvasW, kCanvasH}, ctx.palette.bg); // the canvas (and the letterbox)
    for (const auto& w : widgets_)
        w->build(dl, ctx);
    view_ = nullptr;
}

// A tap (canvas lpx): ↩ quits, the context bar's items act like the keys they stand for, the tiles play.
Target DemoScreen::hit(float x, float y) const
{
    using K = Target::Kind;
    if (const int pad = Tiles::hit(x, y); pad >= 0)
        return {K::Pad, pad};
    if (contains(kSlotA, x, y))
        return {K::Quit, 0};
    if (contains(kSlotB, x, y))
        return {x < kSlotB.x + kSlotB.w / 2 ? K::Bpm : K::Octave, 0};
    if (contains(kSlotC, x, y))
        return {x < kSlotC.x + kSlotC.w / 2 ? K::Tone : K::Jack, 0};
    if (contains(kSlotD, x, y))
        return {K::Sequencer, 0};
    for (int i = 0; i < 4; ++i)
        if (contains(menuButton(i), x, y))
            return {K::Scale, i};
    return {};
}
} // namespace gui::demo
