#include "gui/screens/home/ArrangerLanes.h"

#include "gui/core/Control.h"
#include "gui/core/FitText.h"
#include "gui/screens/home/HomeLayout.h"
#include "gui/screens/home/PadDraw.h"
#include "gui/theme/Theme.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>

namespace gui::home
{
namespace
{
namespace tk = ::gui::tokens;

float xOf(const ArrangerView& v, double beat)
{
    const Box b = kArrangerLanes;
    return b.x + kArrangerPadW +
           static_cast<float>(std::clamp(beat / std::max(v.beats, 4.0), 0.0, 1.0)) * (b.w - kArrangerPadW);
}

void button(DrawList& dl, const tk::Palette& p, ArrangerPart part, const char* name, std::uint32_t fill, bool there)
{
    const Box b = arrangerPartBox(part);
    const RectF r{b.x, b.y, b.w, b.h};
    if (fill != 0)
        controlFill(dl, r, fill);
    else
        controlFrame(dl, r, there ? p.lineStrong : p.line, static_cast<float>(tk::borderHairline));
    dl.text(b.x + b.w * 0.5f, b.y + b.h * 0.5f, Align::Centre, TextStyleId::Heading,
            fill != 0 ? p.bg
            : there   ? p.text
                      : p.muted,
            name);
}

std::string placeText(const ArrangerView& v)
{
    const auto bars = std::lround(v.beats / 4);
    if (bars == 0)
        return v.recording ? "WAITING FOR A TAKE ON MAIN" : "";
    std::string of = std::to_string(bars) + (bars == 1 ? " BAR" : " BARS");
    if (! v.playing && ! v.recording)
        return of;
    if (v.at < 0)
        return "FROM THE NEXT BAR";
    return "BAR " + std::to_string(static_cast<long>(v.at / 4) + 1) + " OF " + std::to_string(bars);
}

// A line at each bar, further apart in a long one, a brighter one each four of them, with its number over it
void barLines(DrawList& dl, const ArrangerView& v, const tk::Palette& p)
{
    const Box b = kArrangerLanes;
    int step = 1;
    while (xOf(v, 4.0 * step) - xOf(v, 0) < 8)
        step *= 2;
    for (int bar = 0; 4.0 * bar < v.beats; bar += step)
    {
        const float x = xOf(v, 4.0 * bar);
        dl.fill({x, b.y, 1, b.h}, ::gui::theme::withOpacity(p.muted, bar % (4 * step) == 0 ? 0.6f : 0.25f));
        if (bar % (4 * step) == 0 || xOf(v, 4.0 * step) - xOf(v, 0) >= 30)
            dl.text(x + 3, kArrangerBarsTop + 9, Align::Left, TextStyleId::Caption, p.muted, std::to_string(bar + 1));
    }
}
} // namespace

void arrangerLanes(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const auto& v = view.arranger;
    const bool there = ! v.lanes.empty();
    button(dl, p, ArrangerPart::Record, v.recording ? "STOP REC" : "RECORD", v.recording ? p.danger : 0, true);
    button(dl, p, ArrangerPart::Play, v.playing ? "STOP" : "PLAY", v.playing ? p.on : 0, there);
    button(dl, p, ArrangerPart::Loop, "LOOP", v.loop ? p.accent : 0, there);
    button(dl, p, ArrangerPart::Clear, "CLEAR", 0, there);
    const bool wav = v.wav >= 0;
    button(dl, p, ArrangerPart::Wav,
           wav ? ("WAV " + std::to_string(std::lround(v.wav * 100)) + "%").c_str() : "SAVE WAV", wav ? p.accent : 0,
           there);
    const Box lanes = kArrangerLanes;
    constexpr float kTitleY = 66;
    const std::string_view title = "ARRANGEMENT";
    dl.text(lanes.x, kTitleY, Align::Left, TextStyleId::Heading, p.text, title);
    dl.text(lanes.x + ctx.measure(TextStyleId::Heading, title) + tk::space[5], kTitleY, Align::Left, TextStyleId::Label,
            v.recording ? p.danger : p.muted, placeText(v));
    dl.text(lanes.x + lanes.w, kTitleY, Align::Right, TextStyleId::Caption, p.warn, view.note);
    if (! there)
    {
        const float x = lanes.x + lanes.w * 0.5f, y = lanes.y + lanes.h * 0.5f;
        dl.text(x, y - 12, Align::Centre, TextStyleId::Heading, p.muted,
                v.recording ? "PLAY YOUR SET, IT IS BEING RECORDED" : "NOTHING ARRANGED YET");
        dl.text(x, y + 14, Align::Centre, TextStyleId::Label, p.muted,
                v.recording ? "SHIFT + PATTERN ENDS IT" : "RECORD KEEPS WHAT THE PADS DO");
        return;
    }
    barLines(dl, v, p);
    const auto count = static_cast<int>(v.lanes.size());
    for (int i = 0; i < count; ++i)
    {
        const auto& lane = v.lanes[static_cast<std::size_t>(i)];
        const Box b = arrangerLaneBox(count, i);
        const float mid = b.y + b.h * 0.5f;
        const bool selected = view.takes.selected == lane.pad;
        dl.text(b.x + kArrangerPadW - 6, mid, Align::Right, TextStyleId::Label, selected ? p.text : p.muted,
                std::to_string(lane.pad + 1));
        if (selected)
            dl.fill({b.x + kArrangerPadW, b.y, b.w - kArrangerPadW, b.h}, p.surface);
        dl.fill({b.x, b.y + b.h, b.w, 1}, p.line);
        for (const auto& c : lane.blocks)
        {
            const float x0 = xOf(v, c.from), x1 = xOf(v, c.to);
            const RectF r{x0 + 1, b.y + 1, std::max(x1 - x0 - 2, 2.0f), b.h - 2};
            const bool now = (v.playing || v.recording) && v.at >= c.from && v.at < c.to;
            dl.fill(r, ::gui::theme::withOpacity(p.on, now ? 0.5f : 0.28f));
            if (now)
                insideStroke(dl, r, p.on, static_cast<float>(tk::borderFocus));
            else
                dl.fill({r.x, r.y, 3, r.h}, p.on);
            if (r.w > 60 && c.take < static_cast<int>(v.names.size()))
                dl.text(
                    r.x + 8, mid, Align::Left, TextStyleId::Caption, p.text,
                    fittedName(ctx.measure, TextStyleId::Caption, v.names[static_cast<std::size_t>(c.take)], r.w - 12));
        }
        for (const double beat : lane.turns)
            dl.fill({xOf(v, beat), b.y + b.h - 4, 2, 3}, p.warn);
    }
    if ((v.playing || v.recording) && v.at >= 0)
        dl.fill({xOf(v, v.at) - 1, lanes.y, 2, lanes.h}, v.recording ? p.danger : p.text);
}
} // namespace gui::home
