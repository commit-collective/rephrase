#include "gui/screens/settings/SettingsScreen.h"

#include "gui/core/Control.h"
#include "gui/core/FitText.h"
#include "gui/screens/settings/ControlsScreen.h"
#include "gui/screens/status/StatusHeader.h"
#include "gui/theme/Theme.h"

#include <algorithm>
#include <cstdio>
#include <string>

namespace gui::settings
{
namespace
{
namespace tk = ::gui::tokens;
using home::Box;
constexpr float kPad = 14, kButtonPad = 8, kHairline = static_cast<float>(tk::borderHairline);

RectF rectOf(const Box& b)
{
    return {b.x, b.y, b.w, b.h};
}

// A button with its text in the middle: filled while it is the one set
void button(DrawList& dl, const UiContext& ctx, const Box& b, const std::string& text, bool set, std::uint32_t fill,
            TextStyleId style = TextStyleId::Heading)
{
    const auto& p = ctx.palette;
    const RectF r = rectOf(b);
    if (set)
        controlFill(dl, r, fill);
    controlFrame(dl, r, set ? fill : p.line, kHairline);
    dl.text(b.x + b.w * 0.5f, b.y + b.h * 0.5f, Align::Centre, style, set ? p.bg : p.text,
            fitted(ctx.measure, style, text, b.w - kButtonPad));
}

// The largest style all the choices of a row fit in, so they look alike
TextStyleId choiceStyle(const UiContext& ctx, const SettingRow& row)
{
    const auto count = static_cast<int>(row.choices.size());
    const float room = count > 0 ? choiceBox(0, 0, count).w - kButtonPad : 0;
    for (const auto style : {TextStyleId::Heading, TextStyleId::HeadingS})
        if (std::all_of(row.choices.begin(), row.choices.end(),
                        [&](const std::string& c) { return ctx.measure(style, c) <= room; }))
            return style;
    return TextStyleId::BodyStrong;
}

void groupButton(DrawList& dl, const UiContext& ctx, int at, const SettingGroupView& group, bool chosen)
{
    const auto& p = ctx.palette;
    const Box b = groupBox(at);
    if (chosen)
        controlFill(dl, rectOf(b), p.text);
    controlFrame(dl, rectOf(b), chosen ? p.text : p.line, kHairline);
    dl.text(b.x + kPad, b.y + b.h * 0.5f, Align::Left, TextStyleId::Heading, chosen ? p.bg : p.text, group.name);
}

// A setting: its name, and its choices as buttons, or its value between two
void settingRow(DrawList& dl, const UiContext& ctx, int at, const SettingRow& row, bool focus, bool editing)
{
    const auto& p = ctx.palette;
    const Box b = rowBox(at);
    if (focus) // the browse knob's place
    {
        dl.fill(rectOf(b), theme::withOpacity(p.accent, 0.14f));
        dl.fill({b.x, b.y, 4, b.h}, p.accent);
    }
    dl.fill({b.x, b.y + kRowPitch - 2, b.w, kHairline}, p.line);
    dl.text(b.x + kPad + 4, b.y + b.h * 0.5f, Align::Left, TextStyleId::HeadingS, p.text, row.label);
    const auto style = choiceStyle(ctx, row);
    const std::uint32_t set = editing ? p.accent : p.text;
    const int count = static_cast<int>(row.choices.size());
    for (int i = 0; i < count; ++i)
        button(dl, ctx, choiceBox(at, i, count), row.choices[static_cast<std::size_t>(i)], i == row.chosen, set, style);
    if (count > 0)
        return;
    const Box down = stepBox(at, false), up = stepBox(at, true);
    button(dl, ctx, down, "-", false, set);
    button(dl, ctx, up, "+", false, set);
    const float from = down.x + down.w, to = up.x;
    dl.text((from + to) * 0.5f, b.y + b.h * 0.5f, Align::Centre, TextStyleId::Heading, editing ? p.accent : p.text,
            fitted(ctx.measure, TextStyleId::Heading, row.value, to - from - 16));
}

// One of the system's readings: a bar with a line at its worst, amber then red when high, and the figures
struct Reading
{
    const char* label;
    float bar, worst, amber, red;
};
constexpr float kReadingH = 36, kReadingX = 330, kReadingW = 200;
void readingText(DrawList& dl, const UiContext& ctx, float y, const char* label, const char* text, bool warn)
{
    const auto& p = ctx.palette;
    dl.text(kRowsLeft + kPad + 4, y, Align::Left, TextStyleId::Label, p.muted, label);
    dl.text(home::kScreenRight - kPad, y, Align::Right, TextStyleId::Label, warn ? p.warn : p.text, text);
}
void readingBar(DrawList& dl, const UiContext& ctx, float y, const Reading& r, const char* text)
{
    const auto& p = ctx.palette;
    const auto level = [&](float v, std::uint32_t fine)
    {
        return v >= r.red ? p.danger : v >= r.amber ? p.warn : fine;
    };
    constexpr float kH = 10;
    dl.fill({kReadingX, y - kH * 0.5f, kReadingW, kH}, p.unlit);
    dl.fill({kReadingX, y - kH * 0.5f, kReadingW * std::clamp(r.bar, 0.0f, 1.0f), kH}, level(r.bar, p.muted));
    dl.fill({kReadingX + (kReadingW - 2) * std::clamp(r.worst, 0.0f, 1.0f), y - kH * 0.5f - 3, 2, kH + 6},
            level(r.worst, p.text));
    readingText(dl, ctx, y, r.label, text, r.worst >= r.amber);
}

// CPU: all cores, the line the busiest. DSP: the average share of each audio period, the line the worst period of the
// last second. RAM: in use, the line the most since start. FRAME: a frame's drawing time against 16.7 ms, the line the
// slowest of the last second.
void readings(DrawList& dl, const home::SystemView& s, const UiContext& ctx, float top)
{
    constexpr float kFrameMs = 1000.0f / 60.0f, kHotC = 80;
    const auto percent = [](float v) { return static_cast<double>(v * 100); };
    const float total = s.ramTotalMb > 0 ? s.ramTotalMb : 1;
    char text[64];
    float y = top + kReadingH * 0.5f;
    std::snprintf(text, sizeof text, "%.0f%%   BUSIEST CORE %.0f%%", percent(s.cpu), percent(s.busiestCore));
    readingBar(dl, ctx, y, {"CPU", s.cpu, s.busiestCore, 0.75f, 0.9f}, text);
    y += kReadingH;
    std::snprintf(text, sizeof text, "%.0f%%   PEAK %.0f%%", percent(s.dsp), percent(s.dspPeak));
    readingBar(dl, ctx, y, {"AUDIO", s.dsp, s.dspPeak, 0.6f, 0.85f}, text);
    y += kReadingH;
    std::snprintf(text, sizeof text, "%.0f OF %.0f MB   PEAK %.0f", static_cast<double>(s.ramUsedMb),
                  static_cast<double>(s.ramTotalMb), static_cast<double>(s.ramPeakMb));
    readingBar(dl, ctx, y, {"MEMORY", s.ramUsedMb / total, s.ramPeakMb / total, 0.8f, 0.9f}, text);
    y += kReadingH;
    std::snprintf(text, sizeof text, "%.0f FPS   SLOWEST %.0f MS", static_cast<double>(s.fps),
                  static_cast<double>(s.frameMaxMs));
    readingBar(dl, ctx, y, {"SCREEN", s.frameMs / kFrameMs, s.frameMaxMs / kFrameMs, 0.75f, 1.0f}, text);
    y += kReadingH;
    std::snprintf(text, sizeof text, "%llu SINCE START", static_cast<unsigned long long>(s.xruns));
    readingText(dl, ctx, y, "AUDIO DROPOUTS", text, s.xrunLately);
    y += kReadingH;
    if (s.celsius <= 0)
        return;
    std::snprintf(text, sizeof text,
                  "%.0f\xC2\xB0"
                  "C",
                  static_cast<double>(s.celsius));
    readingText(dl, ctx, y, "TEMPERATURE", text, s.celsius >= kHotC);
}
} // namespace

void SettingsScreen::build(DrawList& dl, const SettingsView& view, const home::HomeView& home,
                           const UiContext& ctx) const
{
    const auto& p = ctx.palette;
    constexpr float kLeft = home::kScreenLeft, kRight = home::kScreenRight;
    dl.fill({0, 0, static_cast<float>(tk::canvasWidth), static_cast<float>(tk::canvasHeight)}, p.bg);
    status::statusHeader(dl, home, "SETTINGS", kLeft, kRight, ctx);
    dl.fill({kLeft, 50, kRight - kLeft, kHairline}, p.line);
    if (view.groups.empty())
        return;
    const int shown = groupInFocus(view);
    for (int i = 0; i < static_cast<int>(view.groups.size()); ++i)
        groupButton(dl, ctx, i, view.groups[static_cast<std::size_t>(i)], i == shown);
    const auto& group = view.groups[static_cast<std::size_t>(shown)];
    dl.fill({kLeft, kDetailTop, kRight - kLeft, kHairline}, p.line);
    if (group.controls)
    {
        const int at = view.focus - group.first;
        controlsScreen(dl, view.controls, at, ctx);
        dl.text(kLeft, kDetailTop + 22, Align::Left, TextStyleId::Body, p.text,
                at < static_cast<int>(view.controls.pages.size()) ? "Every view and page, and the key that opens it"
                                                                  : "Keys pressed together, and keys you hold");
        return;
    }
    for (int i = 0; i < group.count; ++i)
    {
        const bool focus = group.first + i == view.focus;
        settingRow(dl, ctx, i, view.rows[static_cast<std::size_t>(group.first + i)], focus, focus && view.editing);
    }
    if (group.readings)
        readings(dl, home.system, ctx, rowBox(group.count).y + 4);
    // What the row in focus does, when a change to it is taken, and where it is kept
    const auto& row = view.rows[static_cast<std::size_t>(view.focus)];
    dl.text(kLeft, kDetailTop + 22, Align::Left, TextStyleId::Body, p.text, row.description);
    constexpr float kLastY = kDetailTop + 50;
    if (view.editing)
        dl.text(kLeft, kLastY, Align::Left, TextStyleId::Label, p.accent, "PUSH TO KEEP, BACK TO CANCEL");
    else if (row.atStart)
        dl.text(kLeft, kLastY, Align::Left, TextStyleId::Label, row.changed ? p.warn : p.muted,
                row.changed ? "CHANGED, TAKEN AT THE NEXT START" : "TAKEN AT START");
    dl.text(kRight, kLastY, Align::Right, TextStyleId::Label, view.note.empty() ? p.muted : p.warn,
            view.note.empty() ? "KEPT IN " + view.file : view.note);
}
} // namespace gui::settings
