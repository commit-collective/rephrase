#include "gui/screens/home/StemsView.h"

#include "gui/core/FitText.h"
#include "gui/screens/home/PadDraw.h"
#include "gui/theme/Theme.h"

#include <algorithm>
#include <cstddef>
#include <string>

namespace gui::home
{
namespace
{
namespace tk = ::gui::tokens;

std::uint32_t opaque(std::uint32_t rgb, float opacity = 1) noexcept
{
    return ::gui::theme::withOpacity(0xFF000000u | rgb, opacity);
}

std::string stateText(const TakeStems& s, const TakeCell& c)
{
    switch (s.state)
    {
    case TakeStems::State::NoTake:
        return "";
    case TakeStems::State::Whole:
        return "NOT SPLIT";
    case TakeStems::State::Queued:
        return "NEXT TO SPLIT";
    case TakeStems::State::Splitting:
        return s.percent < 0 ? "SPLITTING" : "SPLITTING " + std::to_string(s.percent) + "%";
    case TakeStems::State::Split:
        return s.waiting ? (s.main ? "STARTING" : "STOPPING") : s.main ? "MAIN" : c.inPhones ? "PHONES" : "";
    }
    return "";
}

// The name on two lines when it needs them, broken between words
void nameLines(DrawList& dl, const UiContext& ctx, const std::string& name, const Box& b, std::uint32_t ink)
{
    constexpr TextStyleId kStyle = TextStyleId::BodyStrong;
    const float x = b.x + tk::space[2], width = b.w - 2 * tk::space[2];
    if (ctx.measure(kStyle, name) <= width)
    {
        dl.text(x, b.y + 35, Align::Left, kStyle, ink, name);
        return;
    }
    std::size_t at = 0;
    for (std::size_t i = name.find(' '); i != std::string::npos; i = name.find(' ', i + 1))
        if (ctx.measure(kStyle, name.substr(0, i)) <= width)
            at = i;
    if (at != 0)
        dl.text(x, b.y + 27, Align::Left, kStyle, ink, name.substr(0, at));
    dl.text(x, at != 0 ? b.y + 44 : b.y + 35, Align::Left, kStyle, ink,
            fittedName(ctx.measure, kStyle, at != 0 ? name.substr(at + 1) : name, width));
}

// A block for each stem, in its colour while the take plays it
void chips(DrawList& dl, const TakeStems& s, const Box& b, const ::gui::tokens::Palette& p)
{
    constexpr float kChipH = 8, kGap = 3;
    const float left = b.x + tk::space[2], w = (b.w - 2 * tk::space[2] - (kStemTypes - 1) * kGap) / kStemTypes;
    for (std::size_t type = 0; type < s.on.size(); ++type)
    {
        const RectF chip{left + static_cast<float>(type) * (w + kGap), b.y + b.h - kChipH - 6, w, kChipH};
        dl.fill(chip, p.bg); // stands out of a pad in its own colour
        if (s.on[type])
            dl.fill(chip, opaque(kStemLook[type].rgb));
        dl.stroke(chip, opaque(kStemLook[type].rgb, 0.45f), static_cast<float>(tk::borderHairline));
    }
}

void stemPad(DrawList& dl, const HomeView& view, int pad, const UiContext& ctx)
{
    using State = TakeStems::State;
    const auto& p = ctx.palette;
    const auto i = static_cast<std::size_t>(pad);
    const auto& s = view.stems[i];
    const auto& c = view.takes.cells[i];
    const Box b = bigPadBox(kStemPadsBox, pad);
    const RectF r{b.x, b.y, b.w, b.h};
    const bool split = s.state == State::Split;
    PadColours k = padColours(padLook(c), ctx, 0.35f);
    if (view.stemType >= 0 && s.state != State::NoTake)
    {
        // Only the stem chosen counts: in its colour where MAIN plays it
        const auto type = static_cast<std::size_t>(view.stemType);
        const auto rgb = kStemLook[type].rgb;
        const bool heard =
            split && s.on[type] && s.main && (! s.waiting || ::gui::theme::blinkOn(ctx.nowMs, tk::motionBlinkFastMs));
        const bool cued = split && s.on[type] && ! s.main && c.inPhones;
        k.fill = ! split ? p.surface : opaque(rgb, heard ? 0.75f : cued ? 0.3f : 0.08f);
        k.frame = split ? opaque(rgb, heard ? 1.0f : 0.4f) : p.line;
        k.text = heard ? p.bg : split ? p.text : p.muted;
    }
    if (k.fill != 0)
        dl.fill(r, k.fill);
    dl.stroke(r, k.frame, k.frameWidth);
    phonesMark(dl, c, r, 10, p);
    if (s.state == State::Splitting && s.percent > 0)
        dl.fill({r.x, r.y + r.h - 3, r.w * static_cast<float>(s.percent) / 100, 3}, p.cue);
    if (pad == view.takes.selected && c.state != TakeCell::State::Empty)
        insideStroke(dl, r, p.text, 3);
    const float top = b.y + 11;
    dl.text(b.x + tk::space[2], top, Align::Left, TextStyleId::Label, k.text, std::to_string(pad + 1));
    if (s.state == State::NoTake)
        return;
    dl.text(b.x + b.w - tk::space[2] - 10, top, Align::Right, TextStyleId::Caption, k.text, stateText(s, c));
    nameLines(dl, ctx, c.name, b, k.text);
    if (split)
        chips(dl, s, b, p);
}
} // namespace

void stemPage(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    for (int type = 0; type < kStemTypes; ++type)
    {
        const auto& look = kStemLook[static_cast<std::size_t>(type)];
        const Box b = stemTypeBox(type);
        const bool on = type == view.stemType;
        dl.fill({b.x, b.y, b.w, b.h}, opaque(look.rgb, on ? 1.0f : 0.15f));
        dl.stroke({b.x, b.y, b.w, b.h}, opaque(look.rgb), static_cast<float>(tk::borderHairline));
        dl.text(b.x + b.w * 0.5f, b.y + b.h * 0.5f, Align::Centre, TextStyleId::BodyStrong, on ? p.bg : p.text,
                look.name);
    }
    for (int pad = 0; pad < 16; ++pad)
        stemPad(dl, view, pad, ctx);
}
} // namespace gui::home
