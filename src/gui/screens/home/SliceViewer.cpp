#include "gui/screens/home/SliceViewer.h"

#include "gui/screens/home/GrooveView.h"
#include "gui/screens/home/TakeShares.h"
#include "gui/theme/Theme.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace gui::home
{
namespace
{
constexpr float kCaptionH = 22;              // the line over the waveforms
constexpr float kWholeH = 30, kWholeGap = 8; // the whole take, over its loop
constexpr float kGridMin = 7;                // the least room between two lines of the whole take's grid

// The loudest part of the take from `from` to `to`, shares of it
float loudest(const std::array<float, kSliceWave>& wave, float from, float to)
{
    const auto part = [](float at) { return std::min(static_cast<std::size_t>(at * kSliceWave), kSliceWave - 1); };
    const std::size_t a = part(from), b = std::max(part(to), a); // over the take's end: its first part alone
    float m = 0;
    for (std::size_t k = a; k <= b; ++k)
        m = std::max(m, wave[k]);
    return m;
}

// A marker's line in either waveform: the ones on a beat stand out
void markerLine(DrawList& dl, const UiContext& ctx, float x, float y, float h, float beats, float opacity)
{
    const bool onBeat = std::fabs(beats - std::round(beats)) < 0.01f;
    dl.fill({std::round(x), y, 1, h}, ::gui::theme::withOpacity(ctx.palette.text, (onBeat ? 0.6f : 0.3f) * opacity));
}

// The whole take, with the part START and LENGTH loop lit in it, and where it plays. The loop is drawn as POSITION
// moves it, so it lines up with the waveform below.
void wholeTake(DrawList& dl, const HomeView& view, const UiContext& ctx, const TakeCell& c, const RectF& r)
{
    const auto& p = ctx.palette;
    const std::uint32_t colour = c.onMain ? p.on : p.cue;
    const float share = roundShare(c), start = wrapShare(c.roundStart), middle = r.y + r.h * 0.5f;
    for (int i = 0; static_cast<float>(i) < r.w; ++i)
    {
        const float at = (static_cast<float>(i) + 0.5f) / r.w, x = r.x + static_cast<float>(i);
        const float into = wrapShare(at - start);
        const bool in = share >= 1 || into < share;
        if (in)
            dl.fill({x, r.y, 1, r.h}, ::gui::theme::withOpacity(colour, 0.16f));
        const float from = in ? playedShare(c, into / share) : at;
        const float level = loudest(view.sliceWave, from, std::min(from + 1 / r.w, 1.0f));
        const float h = std::max(level * (r.h * 0.5f - 2), 0.5f);
        dl.fill({x, middle - h, 1, 2 * h}, in ? colour : p.muted);
    }
    // The slices' markers, from the loop's start. A long take shows every second one, or fewer.
    const float beats = static_cast<float>(c.beats);
    float step = c.markerBeats;
    while (step < beats && step * r.w / beats < kGridMin)
        step *= 2;
    for (int i = 0; static_cast<float>(i) * step < beats - 0.001f; ++i)
    {
        const float beat = static_cast<float>(i) * step;
        markerLine(dl, ctx, r.x + wrapShare(start + beat / beats) * r.w, r.y, r.h, beat, 0.6f);
    }
    dl.stroke(r, p.line, static_cast<float>(::gui::tokens::borderHairline));
    const auto mark = [&](float at)
    { dl.fill({std::min(std::round(r.x + at * r.w), r.x + r.w - 2), r.y, 2, r.h}, p.text); };
    if (share < 1)
    {
        const float end = start + share;
        mark(start);
        mark(end > 1.001f ? end - 1 : end);
    }
    if (c.launchBeats < 0)
        mark(wrapShare(start + std::clamp(c.progress, 0.0f, 1.0f) * share));
}
} // namespace

void sliceViewer(DrawList& dl, const HomeView& view, const UiContext& ctx, const RectF& r)
{
    const auto& p = ctx.palette;
    const auto faded = [](std::uint32_t c, float a) { return ::gui::theme::withOpacity(c, a); };
    const float captionY = r.y + 6;
    const float over = kCaptionH + kWholeH + kWholeGap;
    const RectF box{r.x, r.y + over, r.w, r.h - over};
    dl.stroke(box, p.line, static_cast<float>(::gui::tokens::borderHairline));

    const int sel = view.takes.selected;
    const TakeCell* c = sel >= 0 && sel < static_cast<int>(view.takes.cells.size())
                            ? &view.takes.cells[static_cast<std::size_t>(sel)]
                            : nullptr;
    if (c == nullptr || c->state != TakeCell::State::Playing || c->roundBeats <= 0 || c->markerBeats <= 0)
    {
        dl.text(box.x + box.w * 0.5f, box.y + box.h * 0.5f, Align::Centre, TextStyleId::Label, p.muted,
                view.takePage == TakePage::Groove ? "SHIFT + PAD SELECTS A TAKE" : "A PAD SELECTS A TAKE");
        return;
    }

    wholeTake(dl, view, ctx, *c, {r.x, r.y + kCaptionH, r.w, kWholeH});

    // On REPITCH the markers do nothing until a variation is on: they show, dim, where SLICE would cut
    const auto& g = view.groove;
    const bool grooves = g.on(), cut = c->sliced || grooves;
    const int slices = std::max(static_cast<int>(std::ceil(c->roundBeats / c->markerBeats - 0.001f)), 1);
    char text[32];
    std::snprintf(text, sizeof text, slices == 1 ? "%d SLICE" : "%d SLICES", slices);
    dl.text(r.x, captionY, Align::Left, TextStyleId::Label, cut ? p.text : p.muted, text);
    if (! cut)
        dl.text(r.x + r.w, captionY, Align::Right, TextStyleId::Label, p.muted, "OFF ON REPITCH");

    const float perBeat = box.w / c->roundBeats, progress = std::clamp(c->progress, 0.0f, 1.0f);
    const auto edge = [&](int slice)
    { return box.x + std::min(static_cast<float>(slice) * c->markerBeats * perBeat, box.w); };
    const int now = std::min(static_cast<int>(progress * c->roundBeats / c->markerBeats), slices - 1);
    const float nowFrom = edge(now), nowTo = edge(now + 1);
    const std::uint32_t colour = c->onMain ? p.on : p.cue;
    if (cut)
        dl.fill({nowFrom, box.y, nowTo - nowFrom, box.h}, faded(colour, 0.22f));
    const auto tint = [](int row) { return 0xFF000000u | kGrooveLook[static_cast<std::size_t>(row)].rgb; };
    // What the groove changes is marked in its row's colour, a silent slice too
    if (grooves)
        for (int i = 0; i < std::min(slices, GrooveView::kMaxSlices); ++i)
            if (const auto& s = g.slices[static_cast<std::size_t>(i)]; s.row >= 0)
                dl.fill({edge(i), box.y, edge(i + 1) - edge(i), s.silent ? box.h : 4.0f},
                        faded(tint(s.row), s.silent ? 0.16f : 1.0f));

    // A gap that LOOP or PING-PONG fills is shaded, as what fills it can be too quiet to see
    if (c->sliced && c->speed < 1 && c->sliceGap != TakeCell::SliceGap::Silence)
        for (int i = 0; i < slices; ++i)
        {
            const auto step = grooves ? g.slices[static_cast<std::size_t>(std::min(i, GrooveView::kMaxSlices - 1))]
                                      : GrooveView::Slice{};
            const float part = (edge(i + 1) - edge(i)) / step.parts, gap = part * (1 - c->speed);
            for (int k = 1; k <= step.parts && ! step.silent; ++k)
                dl.fill({edge(i) + static_cast<float>(k) * part - gap, box.y, gap, box.h}, p.unlit);
        }

    const float middle = box.y + box.h * 0.5f, reach = box.h * 0.5f - 4;
    // On SLICE, the round as it sounds: each slice at the take's own speed, its gap filled and fainter
    const float column = roundShare(*c) / box.w / (c->sliced && c->speed > 0 ? c->speed : 1.0f);
    for (int i = 0; static_cast<float>(i) < box.w; ++i)
    {
        const float x = box.x + static_cast<float>(i);
        float beat = static_cast<float>(i) / perBeat;
        SliceSound sound;
        std::uint32_t ink = colour;
        if (cut)
        {
            const int slice = std::min(static_cast<int>(beat / c->markerBeats), slices - 1);
            const float top = static_cast<float>(slice) * c->markerBeats;
            GrooveView::Slice step;
            step.from = static_cast<std::uint8_t>(slice);
            if (grooves && slice < GrooveView::kMaxSlices)
                step = g.slices[static_cast<std::size_t>(slice)];
            const float speed = c->sliced ? c->speed : 1;
            const float part = std::min(c->markerBeats, c->roundBeats - top) / step.parts;
            sound = sliceSound(std::fmod(beat - top, part), part, speed, c->sliceGap);
            if (step.back && speed > 0)
                sound.at = std::max(std::min(part, part / speed) - sound.at, 0.0f);
            sound.silent = sound.silent || step.silent;
            beat = std::min(step.from * c->markerBeats + sound.at, c->roundBeats);
            if (step.row >= 0)
                ink = tint(step.row);
        }
        const float from = playedShare(*c, beat / c->roundBeats);
        const float level = sound.silent ? 0 : loudest(view.sliceWave, from, std::min(from + column, 1.0f));
        const float h = std::max(level * reach, 0.5f);
        const bool lit = cut && x >= nowFrom && x < nowTo;
        dl.fill({x, middle - h, 1, 2 * h}, faded(ink, (lit ? 1.0f : 0.6f) * (sound.filled ? 0.5f : 1.0f)));
    }

    for (int i = 0; i < slices; ++i)
        markerLine(dl, ctx, edge(i), box.y, box.h, static_cast<float>(i) * c->markerBeats, cut ? 1 : 0.4f);
    if (c->launchBeats < 0)
        dl.fill({box.x + progress * box.w - 1, box.y, 2, box.h}, p.text);
}
} // namespace gui::home
