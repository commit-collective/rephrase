#include "gui/screens/home/StemsView.h"

#include "gui/theme/Theme.h"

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

std::string stateText(const StemColumn& c)
{
    switch (c.state)
    {
    case StemColumn::State::NoTake:
        return "";
    case StemColumn::State::Whole:
        return "NOT SPLIT";
    case StemColumn::State::Queued:
        return "NEXT TO SPLIT";
    case StemColumn::State::Splitting:
        return c.percent < 0 ? "SPLITTING" : "SPLITTING " + std::to_string(c.percent) + "%";
    case StemColumn::State::Split:
        return c.waiting ? (c.main ? "STARTING" : "STOPPING") : c.main ? "ON MAIN" : "SPLIT";
    }
    return "";
}
} // namespace

void stemGrid(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    for (int column = 0; column < kStemColumns; ++column)
    {
        const auto& c = view.stems[static_cast<std::size_t>(column)];
        const Box b = stemHeadBox(column);
        const bool there = c.state != StemColumn::State::NoTake;
        const bool selected = c.slot >= 0 && c.slot == view.takes.selected;
        dl.text(b.x + 2, b.y + 10, Align::Left, TextStyleId::Label, there ? p.text : p.muted,
                "PAD " + std::to_string(c.slot + 1));
        dl.text(b.x + 2, b.y + 28, Align::Left, TextStyleId::Caption, p.muted, stateText(c));
        const float line = selected ? 3.0f : static_cast<float>(tk::borderHairline);
        dl.fill({b.x, b.y + b.h - line, b.w, line}, selected ? p.text : p.line);
        if (c.state == StemColumn::State::Splitting && c.percent > 0)
            dl.fill({b.x, b.y + b.h - 3, b.w * static_cast<float>(c.percent) / 100, 3}, p.cue);
    }
    for (int pad = 0; pad < kStemRows * kStemColumns; ++pad)
    {
        const auto& c = view.stems[static_cast<std::size_t>(pad % kStemColumns)];
        const auto row = static_cast<std::size_t>(stemRow(pad));
        const auto& look = kStemLook[row];
        const Box b = stemBox(pad);
        const bool split = c.state == StemColumn::State::Split, ready = split && c.on[row], on = ready && c.main;
        dl.fill({b.x, b.y, b.w, b.h}, opaque(look.rgb, on ? 1.0f : ready ? 0.45f : split ? 0.2f : 0.06f));
        dl.text(b.x + b.w * 0.5f, b.y + b.h * 0.5f, Align::Centre, TextStyleId::Label,
                on      ? p.bg
                : split ? p.text
                        : p.muted,
                look.name);
    }
}
} // namespace gui::home
