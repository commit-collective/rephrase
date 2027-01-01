#include "gui/screens/home/StemsView.h"

#include "gui/core/Control.h"
#include "gui/core/FitText.h"
#include "gui/screens/home/LaneDraw.h"
#include "gui/screens/home/LoopView.h"
#include "gui/screens/home/PadDraw.h"
#include "gui/screens/home/WaveDraw.h"
#include "gui/theme/Theme.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <span>
#include <string>

namespace gui::home
{
namespace
{
namespace tk = ::gui::tokens;

// How the take's split goes, in a word or two when `small`. Empty once it is split.
std::string splitText(const TakeStems& s, bool small)
{
    using State = TakeStems::State;
    const std::string percent = s.percent < 0 ? "" : std::to_string(s.percent) + "%";
    if (s.state == State::Whole)
        return small ? "WHOLE" : "PRESS TO SPLIT";
    if (s.state == State::Queued)
        return small ? "NEXT" : "NEXT TO SPLIT";
    if (s.state == State::Splitting)
        return small ? (percent.empty() ? "SPLITS" : percent) : "SPLITTING " + percent;
    return "";
}

// The takes MAIN hears a stem from, or is about to: a split one that plays it, and a whole one, which can't drop it
struct Players
{
    std::array<int, 16> pads{};
    int count = 0;
};
Players playersOf(const HomeView& view, int type)
{
    Players found;
    for (int pad = 0; pad < 16; ++pad)
    {
        const auto& s = view.stems[static_cast<std::size_t>(pad)];
        const bool plays = s.state != TakeStems::State::Split || s.on[static_cast<std::size_t>(type)];
        if ((s.main || s.waiting) && plays)
            found.pads[static_cast<std::size_t>(found.count++)] = pad;
    }
    return found;
}
std::string fromText(const Players& from, const UiContext& ctx, float width)
{
    if (from.count == 0)
        return "SILENT";
    std::string text;
    for (int i = 0; i < from.count; ++i)
        text += (i == 0 ? "" : " ") + std::to_string(from.pads[static_cast<std::size_t>(i)] + 1);
    return ctx.measure(TextStyleId::Label, text) <= width ? text : std::to_string(from.count) + " TAKES";
}

// A stem type's button: its name, and the takes it is heard from
void typeButton(DrawList& dl, const HomeView& view, const UiContext& ctx, int type, const Players& from)
{
    const auto& p = ctx.palette;
    const auto& look = kStemLook[static_cast<std::size_t>(type)];
    const Box b = stemTypeBox(type);
    const RectF r{b.x, b.y, b.w, b.h};
    const bool chosen = type == view.stemType, lit = chosen || (view.stemType < 0 && from.count > 0);
    controlFill(dl, r, opaque(look.rgb, lit ? 1.0f : 0.15f));
    controlFrame(dl, r, opaque(look.rgb), static_cast<float>(tk::borderHairline));
    if (chosen)
        selectedMark(dl, r, p);
    const std::uint32_t ink = lit ? p.bg : p.text;
    constexpr float kPad = 10;
    dl.text(b.x + kPad, b.y + 27, Align::Left, TextStyleId::BodyStrong, ink, look.name);
    dl.text(b.x + kPad, b.y + 53, Align::Left, TextStyleId::Label, ink, fromText(from, ctx, b.w - 2 * kPad));
}

// A stem's waveform at its level, as high as it is loud
RectF atLevel(const RectF& r, float gain)
{
    const float h = std::max(r.h * std::min(gain, 1.0f), 4.0f);
    return {r.x, r.y + (r.h - h) * 0.5f, r.w, h};
}

// Where a stem is heard from: a waveform for each of its takes, under each other, as their loops go round
void stemRow(DrawList& dl, const HomeView& view, const UiContext& ctx, int type, const Players& from)
{
    const auto& p = ctx.palette;
    const std::uint32_t rgb = kStemLook[static_cast<std::size_t>(type)].rgb;
    const Box b = stemRowBox(type);
    if (from.count == 0)
    {
        dl.stroke({b.x, b.y, b.w, b.h}, opaque(rgb, 0.25f), static_cast<float>(tk::borderHairline));
        return;
    }
    constexpr int kMostLanes = 3; // more would be too thin: the button counts them all
    constexpr float kGap = 2;
    const int lanes = std::min(from.count, kMostLanes);
    const float h = (b.h - static_cast<float>(lanes - 1) * kGap) / static_cast<float>(lanes);
    for (int i = 0; i < lanes; ++i)
    {
        const auto pad = static_cast<std::size_t>(from.pads[static_cast<std::size_t>(i)]);
        const auto& c = view.takes.cells[pad];
        const auto& s = view.stems[pad];
        const bool split = s.state == TakeStems::State::Split, heard = s.main != s.waiting;
        const std::uint32_t ink = split ? opaque(rgb) : p.muted;
        const float top = std::round(b.y + static_cast<float>(i) * (h + kGap));
        const RectF r{b.x, top, b.w, std::round(h)};
        dl.stroke(r, withAlpha(ink, 0.5f), static_cast<float>(tk::borderHairline));
        const RectF wave{r.x + 2, r.y + 2, r.w - 4, r.h - 4};
        takeWave(dl, c,
                 split ? std::span<const base::WaveColumn>(view.stemWaves[pad][static_cast<std::size_t>(type)])
                       : std::span<const base::WaveColumn>(c.overview),
                 split ? atLevel(wave, s.gain[static_cast<std::size_t>(type)]) : wave, wave.x, wave.w,
                 {WaveStyle::Solid, ink}, heard ? 0.85f : 0.35f);
        std::string tag = std::to_string(pad + 1) + "  " + (c.name.empty() ? std::string("UNNAMED") : c.name);
        tag = fittedName(ctx.measure, TextStyleId::Label, tag, wave.w * 0.6f);
        waveTag(dl, ctx, {wave.x, wave.y, wave.w, kWaveTagH}, Align::Left, tag, heard ? p.text : p.muted);
        if (! split)
            waveTag(dl, ctx, {wave.x, wave.y, wave.w, kWaveTagH}, Align::Right, "NOT SPLIT", p.muted);
        if (heard && showsPlace(c))
            playheadIn(dl, wave, c.progress, takeHeadInk(view, p));
    }
}

// A bar for each stem under each other, as the rows are, in its colour while the take plays it, as long as its level.
// Dimmer off MAIN.
void stemBars(DrawList& dl, const TakeStems& s, const RectF& r, const ::gui::tokens::Palette& p)
{
    constexpr float kGap = 3;
    const float h = std::floor((r.h - (kStemTypes - 1) * kGap) / kStemTypes);
    for (std::size_t type = 0; type < s.on.size(); ++type)
    {
        const RectF bar{r.x, r.y + static_cast<float>(type) * (h + kGap), r.w, h};
        dl.fill(bar, p.bg); // stands out of a pad in its own colour
        if (s.on[type])
            dl.fill({bar.x, bar.y, std::round(bar.w * s.level[type]), bar.h},
                    opaque(kStemLook[type].rgb, s.main ? 1.0f : 0.45f));
        dl.stroke(bar, opaque(kStemLook[type].rgb, 0.45f), static_cast<float>(tk::borderHairline));
    }
}

// The stems a take on MAIN plays, side by side along the foot of its pad
void stemChips(DrawList& dl, const TakeStems& s, const RectF& r)
{
    constexpr float kGap = 3;
    const float w = std::floor((r.w - (kStemTypes - 1) * kGap) / kStemTypes);
    for (std::size_t type = 0; type < s.on.size(); ++type)
        dl.fill({r.x + static_cast<float>(type) * (w + kGap), r.y, w, r.h},
                opaque(kStemLook[type].rgb, s.on[type] ? 1.0f : 0.2f));
}

void splitProgress(DrawList& dl, const TakeStems& s, const RectF& r, const ::gui::tokens::Palette& p)
{
    if (s.state == TakeStems::State::Splitting && s.percent > 0)
        dl.fill(
            {r.x + kControlRadius, r.y + r.h - 3, (r.w - 2 * kControlRadius) * static_cast<float>(s.percent) / 100, 3},
            p.cue);
}

// A pad beside the rows: its number, and which stems its take plays
void smallPad(DrawList& dl, const HomeView& view, int pad, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const auto i = static_cast<std::size_t>(pad);
    const auto& s = view.stems[i];
    const auto& c = view.takes.cells[i];
    const Box b = stemPadBox(-1, pad);
    const RectF r{b.x, b.y, b.w, b.h};
    const PadColours k = padColours(padLook(c), ctx, 0.35f);
    if (k.fill != 0)
        controlFill(dl, r, k.fill);
    controlFrame(dl, r, k.frame, k.frameWidth);
    splitProgress(dl, s, r, p);
    if (pad == view.takes.selected && c.state != TakeCell::State::Empty)
        selectedMark(dl, r, p);
    constexpr float kPad = 7, kNumberY = 13, kBarsY = 25;
    dl.text(r.x + kPad, r.y + kNumberY, Align::Left, TextStyleId::Label, k.text, std::to_string(pad + 1));
    if (s.state == TakeStems::State::Split)
        stemBars(dl, s, {r.x + kPad, r.y + kBarsY, r.w - 2 * kPad, r.h - kBarsY - kPad}, p);
    else if (s.state != TakeStems::State::NoTake)
        dl.text(r.x + r.w * 0.5f, r.y + r.h * 0.6f, Align::Centre, TextStyleId::Label, k.text, splitText(s, true));
}

// A pad once a type is chosen: that stem of its take, in its colour where MAIN plays it. A take on MAIN without it has
// a pale frame. Every take on MAIN shows the stems it plays and its playhead.
void typePad(DrawList& dl, const HomeView& view, int pad, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const auto i = static_cast<std::size_t>(pad), type = static_cast<std::size_t>(view.stemType);
    const auto& s = view.stems[i];
    const auto& c = view.takes.cells[i];
    const Box b = stemPadBox(view.stemType, pad);
    const RectF r{b.x, b.y, b.w, b.h};
    const std::uint32_t rgb = kStemLook[type].rgb;
    const bool take = s.state != TakeStems::State::NoTake, split = s.state == TakeStems::State::Split;
    const bool plays = split && s.on[type] && s.main;
    const bool heard = plays && (! s.waiting || ::gui::theme::blinkOn(ctx.nowMs, tk::motionBlinkFastMs));
    const bool onMain = split && s.main, without = onMain && ! s.on[type];
    const std::uint32_t ink = split ? p.text : p.muted;
    if (take)
        controlFill(dl, r, split ? opaque(rgb, heard ? 0.3f : 0.05f) : p.surface);
    controlFrame(dl, r,
                 without ? withAlpha(p.text, 0.6f)
                 : split ? opaque(rgb, heard ? 1.0f : 0.4f)
                         : p.line,
                 static_cast<float>(heard || without ? tk::borderFocus : tk::borderHairline));
    splitProgress(dl, s, r, p);
    if (pad == view.takes.selected && c.state != TakeCell::State::Empty)
        selectedMark(dl, r, p);
    constexpr float kPad = 8, kTopY = 13, kNameX = 32, kWaveY = 25;
    dl.text(r.x + kPad, r.y + kTopY, Align::Left, TextStyleId::Label, ink, std::to_string(pad + 1));
    if (! take)
        return;
    padName(dl, ctx, c.name, r.x + kNameX, r.y + kTopY, r.w - kNameX - kPad, pad == view.takes.selected, ink, false);
    if (! split)
    {
        dl.text(r.x + r.w * 0.5f, r.y + r.h * 0.6f, Align::Centre, TextStyleId::Label, p.muted, splitText(s, false));
        return;
    }
    constexpr float kChipH = 6, kChipRow = kChipH + 5;
    const RectF wave{r.x + kPad, r.y + kWaveY, r.w - 2 * kPad, r.h - kWaveY - kPad - (onMain ? kChipRow : 0)};
    if (onMain)
        stemChips(dl, s, {wave.x, r.y + r.h - kPad - kChipH, wave.w, kChipH});
    takeWave(dl, c, view.stemWaves[i][type], s.on[type] ? atLevel(wave, s.gain[type]) : wave, wave.x, wave.w,
             {WaveStyle::Solid, opaque(rgb)}, plays ? 1.0f : 0.45f);
    if (onMain && ! s.waiting && showsPlace(c))
        playheadIn(dl, wave, c.progress, takeHeadInk(view, p));
}
} // namespace

void stemPage(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const bool chosen = view.stemType >= 0;
    for (int type = 0; type < kStemTypes; ++type)
    {
        const Players from = playersOf(view, type);
        typeButton(dl, view, ctx, type, from);
        if (! chosen)
            stemRow(dl, view, ctx, type, from);
    }
    for (int pad = 0; pad < 16; ++pad)
        chosen ? typePad(dl, view, pad, ctx) : smallPad(dl, view, pad, ctx);
}

void heardStemLabels(DrawList& dl, const HomeView& view, const UiContext& ctx, float right, float top)
{
    if (! view.partHeard)
        return;
    for (std::size_t type = kStemLook.size(); type-- > 0;)
        if (view.heardStems[type] > 0)
            right = cornerLabel(dl, ctx, right, top, kStemLook[type].name, opaque(kStemLook[type].rgb));
}
} // namespace gui::home
