#include "gui/screens/home/StartPage.h"

#include "gui/core/Control.h"
#include "gui/core/FitText.h"
#include "gui/screens/home/HomeLayout.h"
#include "gui/screens/home/InputWave.h"
#include "gui/screens/home/LaneDraw.h"
#include "gui/screens/home/PadDraw.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

namespace gui::home
{
namespace
{
namespace tk = ::gui::tokens;
using Input = StartView::Input;
constexpr float kInset = 14, kKeyHigh = 20;

struct Message
{
    const char *title, *hint;
};
Message messageOf(Input input)
{
    switch (input)
    {
    case Input::NoPlayers:
        return {"No sound yet", "Connect the players with a LINK cable, or play into LINE IN."};
    case Input::Silent:
        return {"No sound yet", "Play a track into LINE IN."};
    case Input::NoBeats:
        return {"No beats yet", "Turn INPUT to a deck that plays."};
    case Input::Ready:
        break;
    }
    return {"Your track is ready", "Catch a few bars to start."};
}

// What the input gives, over its waveform. The note for the DJ takes the second line.
void message(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const auto [title, hint] = messageOf(view.start.input);
    const bool noted = ! view.note.empty();
    const std::string& note = view.note;
    const float wide = std::max(ctx.measure(TextStyleId::Heading, title),
                                noted ? ctx.measure(TextStyleId::Label, note) : ctx.measure(TextStyleId::Body, hint));
    const RectF wave = rectOf(kStartWave);
    const float w = std::min(std::round(std::max(wide + 4 * tk::space[4], 360.0f)), wave.w),
                middle = wave.x + wave.w / 2;
    const RectF box{std::round(middle - w / 2), wave.y + 22, w, 60};
    dl.fill(box, p.bg);
    insideStroke(dl, box, p.lineStrong, static_cast<float>(tk::borderHairline));
    dl.text(middle, box.y + 20, Align::Centre, TextStyleId::Heading, p.text, title);
    if (noted)
        dl.text(middle, box.y + 43, Align::Centre, TextStyleId::Label, p.warn,
                fitted(ctx.measure, TextStyleId::Label, note, w - 2 * tk::space[2]));
    else
        dl.text(middle, box.y + 43, Align::Centre, TextStyleId::Body,
                view.start.input == Input::Ready ? p.muted : p.warn, hint);
}

// A key of the panel in a frame from `x`. Gives where it ends.
float panelKey(DrawList& dl, const UiContext& ctx, float x, float y, const char* name, std::uint32_t ink)
{
    const float w = ctx.measure(TextStyleId::Label, name) + 2 * tk::space[2];
    insideStroke(dl, {x, y - kKeyHigh / 2, w, kKeyHigh}, ink, static_cast<float>(tk::borderHairline));
    dl.text(x + w * 0.5f, y, Align::Centre, TextStyleId::Label, ink, name);
    return x + w;
}

// The card's frame, its name and what it does. Gives the place of its picture.
RectF card(DrawList& dl, const UiContext& ctx, StartCard which, const char* name, const char* does, bool on)
{
    const auto& p = ctx.palette;
    const RectF r = rectOf(startCardBox(which));
    controlFill(dl, r, p.surface);
    controlFrame(dl, r, on ? p.lineStrong : p.line, static_cast<float>(tk::borderHairline));
    dl.text(r.x + kInset, r.y + 22, Align::Left, TextStyleId::Heading, on ? p.text : p.muted, name);
    dl.text(r.x + kInset, r.y + 46, Align::Left, TextStyleId::Body, p.muted, does);
    return {r.x + kInset, r.y + 64, r.w - 2 * kInset, 84};
}

float keyRow(StartCard which)
{
    const Box b = startCardBox(which);
    return b.y + b.h - 22;
}

void inputCard(DrawList& dl, const HomeView& view, const UiContext& ctx, StartCard which)
{
    const auto& p = ctx.palette;
    const bool on = view.start.input == Input::Ready, past = which == StartCard::Catch;
    const RectF picture = card(dl, ctx, which, past ? "Catch" : "Record",
                               past ? "Keep the bars that just played" : "Keep the bars that come next", on);
    dl.fill(picture, p.bg);
    if (on)
        inputWave(dl, view, ctx, picture,
                  past ? InputSpan{view.start.lastFrom, view.start.lastTo}
                       : InputSpan{view.capture.kept.from, view.capture.kept.to});
    else
        insideStroke(dl, picture, p.line, static_cast<float>(tk::borderHairline));
    const std::uint32_t ink = on ? p.text : p.muted;
    const float y = keyRow(which);
    float x = picture.x;
    if (past)
    {
        x = panelKey(dl, ctx, x, y, "SHIFT", ink);
        dl.text(x + 11, y, Align::Centre, TextStyleId::Label, ink, "+");
        x += 22;
    }
    (void)panelKey(dl, ctx, x, y, "REC", ink);
}

void sessionCard(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const auto& s = view.start;
    const bool on = ! s.session.empty();
    const RectF picture =
        card(dl, ctx, StartCard::Continue, "Continue", on ? "Open the last session" : "No session yet", on);
    constexpr float kGap = 4;
    const float w = (picture.w - 3 * kGap) / 4, h = (picture.h - 3 * kGap) / 4;
    for (int i = 0; i < 16; ++i) // as many as it has takes, from pad 1 at the bottom left
    {
        const int row = 3 - i / 4;
        const RectF pad{std::round(picture.x + static_cast<float>(i % 4) * (w + kGap)),
                        std::round(picture.y + static_cast<float>(row) * (h + kGap)), std::round(w), std::round(h)};
        const bool take = i < s.takes;
        if (take)
            controlFill(dl, pad, withAlpha(p.sync, 0.35f));
        controlFrame(dl, pad, take ? p.sync : p.line, static_cast<float>(tk::borderHairline));
    }
    const float y = keyRow(StartCard::Continue), right = picture.x + picture.w;
    const float x = panelKey(dl, ctx, picture.x, y, "PROJECT", p.text) + tk::space[3];
    const bool busy = ! s.progress.empty();
    dl.text(right, y, Align::Right, TextStyleId::Label, busy ? p.accent : p.muted,
            fitted(ctx.measure, TextStyleId::Label, busy ? s.progress : s.session, right - x));
}
} // namespace

void startPage(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const RectF wave = rectOf(kStartWave);
    inputWave(dl, view, ctx, wave, {});
    message(dl, view, ctx);
    inputCard(dl, view, ctx, StartCard::Catch);
    inputCard(dl, view, ctx, StartCard::Record);
    sessionCard(dl, view, ctx);
}
} // namespace gui::home
