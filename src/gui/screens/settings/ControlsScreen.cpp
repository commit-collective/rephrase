#include "gui/screens/settings/ControlsScreen.h"

#include "gui/core/Control.h"
#include "gui/theme/Theme.h"

#include <algorithm>
#include <cstring>
#include <string_view>

namespace gui::settings
{
namespace
{
namespace tk = ::gui::tokens;
using home::Box;
constexpr float kHairline = static_cast<float>(tk::borderHairline), kPad = 10;

RectF rectOf(const Box& b)
{
    return {b.x, b.y, b.w, b.h};
}

// A key as it is on the panel, from its left edge. Returns its width.
constexpr float kKeyH = 20, kKeyPad = 6;
float keyWidth(const UiContext& ctx, std::string_view name)
{
    return ctx.measure(TextStyleId::Label, name) + 2 * kKeyPad;
}
float keyLabel(DrawList& dl, const UiContext& ctx, float x, float y, std::string_view name)
{
    const float w = keyWidth(ctx, name);
    controlFrame(dl, {x, y - kKeyH * 0.5f, w, kKeyH}, ctx.palette.lineStrong, kHairline);
    dl.text(x + kKeyPad, y, Align::Left, TextStyleId::Label, ctx.palette.text, name);
    return w;
}

// The views in small: enough of each to know it by
constexpr float kPictureInset = 8, kPictureTop = 40;
void sequencePicture(DrawList& dl, const RectF& r, const tk::Palette& p)
{
    constexpr int kRows = 4, kSteps = 8;
    const float h = r.h / kRows, w = r.w / kSteps;
    for (int row = 0; row < kRows; ++row)
        for (int step = 0; step < kSteps; step += row + 1)
            dl.fill({r.x + static_cast<float>(step) * w, r.y + static_cast<float>(row) * h,
                     w * static_cast<float>(std::min(row + 1, kSteps - step)) - 2, h - 3},
                    row == 1 ? p.on : p.muted);
}
void padsPicture(DrawList& dl, const RectF& r, const tk::Palette& p)
{
    constexpr int kColumns = 4, kRows = 4;
    const float w = r.w / kColumns, h = r.h / kRows;
    const auto ink = [&](int pad) { return pad == 8 || pad == 13 ? p.on : pad < 6 ? p.unlit : p.muted; };
    for (int row = 0; row < kRows; ++row)
        for (int column = 0; column < kColumns; ++column)
            dl.fill({r.x + static_cast<float>(column) * w, r.y + static_cast<float>(row) * h, w - 3, h - 3},
                    ink(row * kColumns + column), 2);
}
void gridPicture(DrawList& dl, const RectF& r, const tk::Palette& p)
{
    constexpr int kLanes = 4;
    const float h = r.h / kLanes;
    for (int lane = 0; lane < kLanes; ++lane)
    {
        const float from = lane == 2 ? 0.4f : 0;
        dl.fill({r.x + r.w * from, r.y + static_cast<float>(lane) * h, r.w * (1 - from), h - 3},
                lane == 2 ? p.on : p.muted);
    }
    dl.fill({r.x + r.w * 0.5f, r.y, 2, r.h}, p.text);
}
void loopPicture(DrawList& dl, const RectF& r, const tk::Palette& p)
{
    constexpr int kKeys = 8;
    const float wave = r.h * 0.55f, w = r.w / kKeys, h = r.h - wave - 4;
    dl.fill({r.x, r.y, r.w, wave}, p.unlit);
    dl.fill({r.x + r.w * 0.25f, r.y, r.w * 0.5f, wave}, p.muted);
    for (int i = 0; i < kKeys; ++i)
        dl.fill({r.x + static_cast<float>(i) * w, r.y + wave + 4, w - 3, h}, i >= 2 && i < 6 ? p.muted : p.unlit, 2);
}
void picture(DrawList& dl, home::Layout layout, const RectF& r, const tk::Palette& p)
{
    switch (layout)
    {
    case home::Layout::Sequence:
        return sequencePicture(dl, r, p);
    case home::Layout::Pads:
        return padsPicture(dl, r, p);
    case home::Layout::Grid:
        return gridPicture(dl, r, p);
    case home::Layout::Loop:
        return loopPicture(dl, r, p);
    }
}

void pageButton(DrawList& dl, const UiContext& ctx, int at, const PageLink& page, bool focus)
{
    const auto& p = ctx.palette;
    const Box b = pageBox(at);
    const bool view = at < home::kLayouts;
    controlFill(dl, rectOf(b), focus ? theme::withOpacity(p.accent, 0.14f) : p.surface);
    controlFrame(dl, rectOf(b), focus ? p.accent : p.lineStrong, focus ? 2 : kHairline);
    const float y = view ? b.y + 20 : b.y + b.h * 0.5f;
    dl.text(b.x + kPad, y, Align::Left, TextStyleId::BodyStrong, p.text, page.name);
    keyLabel(dl, ctx, b.x + b.w - kPad - keyWidth(ctx, page.key), y, page.key);
    if (view)
        picture(dl, static_cast<home::Layout>(at),
                {b.x + kPictureInset, b.y + kPictureTop, b.w - 2 * kPictureInset, b.h - kPictureTop - kPictureInset},
                p);
}

void tab(DrawList& dl, const UiContext& ctx, bool shortcuts, bool chosen)
{
    const auto& p = ctx.palette;
    const Box b = tabBox(shortcuts);
    if (chosen)
        controlFill(dl, rectOf(b), p.text);
    controlFrame(dl, rectOf(b), chosen ? p.text : p.line, kHairline);
    dl.text(b.x + b.w * 0.5f, b.y + b.h * 0.5f, Align::Centre, TextStyleId::HeadingS, chosen ? p.bg : p.text,
            shortcuts ? "SHORTCUTS" : "PAGES");
}

void shortcutRow(DrawList& dl, const UiContext& ctx, const Shortcut& s, bool head, float top)
{
    constexpr float kGap = 6, kRight = home::kScreenRight - 14;
    const auto& p = ctx.palette;
    if (head)
        dl.text(kControlsLeft, top - kHeadH * 0.5f, Align::Left, TextStyleId::Label, p.muted, s.group);
    dl.fill({kControlsLeft, top, kRight - kControlsLeft, kHairline}, p.line);
    const float y = top + kShortcutH * 0.5f;
    float x = kControlsLeft;
    for (const char* key : s.keys)
    {
        if (key == nullptr)
            break;
        if (std::strcmp(key, "+") == 0 || std::strcmp(key, "then") == 0)
        {
            dl.text(x, y, Align::Left, TextStyleId::Label, p.muted, key);
            x += ctx.measure(TextStyleId::Label, key) + kGap;
        }
        else
            x += keyLabel(dl, ctx, x, y, key) + kGap;
    }
    dl.text(kActionLeft, y, Align::Left, TextStyleId::BodyStrong, p.text, s.action);
}

void shortcutList(DrawList& dl, const UiContext& ctx, std::span<const Shortcut> list, int top)
{
    const auto& p = ctx.palette;
    const int end =
        eachShortcut(list, top, [&](const Shortcut& s, bool head, float y) { shortcutRow(dl, ctx, s, head, y); });
    if (list.empty())
        return;
    constexpr float kBarW = 4;
    const Box& b = kShortcutsBox;
    const float each = b.h / static_cast<float>(list.size());
    dl.fill({b.x + b.w - kBarW, b.y, kBarW, b.h}, p.unlit);
    dl.fill({b.x + b.w - kBarW, b.y + static_cast<float>(top) * each, kBarW, static_cast<float>(end - top) * each},
            p.text);
}
} // namespace

void controlsScreen(DrawList& dl, const ControlsView& view, int focus, const UiContext& ctx)
{
    const int pages = static_cast<int>(view.pages.size());
    const bool shortcuts = focus >= pages;
    tab(dl, ctx, false, ! shortcuts);
    tab(dl, ctx, true, shortcuts);
    if (shortcuts)
        return shortcutList(dl, ctx, view.shortcuts, focus - pages);
    for (int i = 0; i < pages; ++i)
        pageButton(dl, ctx, i, view.pages[static_cast<std::size_t>(i)], i == focus);
}
} // namespace gui::settings
