#include "gui/screens/home/StartPage.h"

#include "gui/core/Control.h"
#include "gui/core/FitText.h"
#include "gui/screens/home/HomeLayout.h"
#include "gui/screens/home/InputWave.h"
#include "gui/screens/home/LaneDraw.h"
#include "gui/screens/home/PadDraw.h"
#include "gui/screens/project/SessionRowDraw.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace gui::home
{
namespace
{
namespace tk = ::gui::tokens;
using Input = StartView::Input;
static_assert(static_cast<int>(kStartWave.w) <= kTimelinePx);
constexpr float kInset = kStartInset, kKeyHigh = 20;

// What is missing before a take can be recorded, none when nothing is
struct Message
{
    const char *title, *first, *second;
};
Message messageOf(Input input)
{
    switch (input)
    {
    case Input::Connecting:
        return {"Connecting to the players", "This can take about 15 seconds.", ""};
    case Input::NoCable:
        return {"No sound yet", "Play into LINE IN, or connect", "the players with a LINK cable."};
    case Input::NoPlayers:
        return {"No sound yet", "Connect the players with a LINK cable,", "or play into LINE IN."};
    case Input::Silent:
        return {"No sound yet", "Play into LINE IN,", "or turn INPUT to a deck."};
    case Input::NoTrack:
        return {"No track yet", "Load a track from a rekordbox stick", "on the deck that INPUT names."};
    case Input::NoBeats:
        return {"No beats yet", "Choose a deck that plays with INPUT,", "on the sampling page."};
    case Input::Ready:
        break;
    }
    return {};
}

float keyWide(const UiContext& ctx, const char* name)
{
    return ctx.measure(TextStyleId::Label, name) + 2 * tk::space[2];
}
// A key of the panel in a frame from `x`
void panelKey(DrawList& dl, const UiContext& ctx, float x, float y, const char* name, std::uint32_t ink)
{
    const float w = keyWide(ctx, name);
    insideStroke(dl, {x, y - kKeyHigh / 2, w, kKeyHigh}, ink, static_cast<float>(tk::borderHairline));
    dl.text(x + w * 0.5f, y, Align::Centre, TextStyleId::Label, ink, name);
}

RectF frame(DrawList& dl, const UiContext& ctx, StartCard card)
{
    const RectF r = rectOf(startCardBox(card));
    controlFill(dl, r, ctx.palette.surface);
    controlFrame(dl, r, ctx.palette.lineStrong, static_cast<float>(tk::borderHairline));
    return r;
}

// A card of one line: its name, and at the right the key that does the same
void rowCard(DrawList& dl, const UiContext& ctx, StartCard card, const char* name, const char* key)
{
    const RectF r = frame(dl, ctx, card);
    const float y = r.y + r.h / 2;
    dl.text(r.x + kInset, y, Align::Left, TextStyleId::Heading, ctx.palette.text, name);
    if (key != nullptr)
        panelKey(dl, ctx, r.x + r.w - kInset - keyWide(ctx, key), y, key, ctx.palette.text);
}

void samplingCard(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const RectF r = frame(dl, ctx, StartCard::Sampling);
    const float x = r.x + kInset;
    dl.text(x, r.y + 24, Align::Left, TextStyleId::Heading, p.text, "Sampling");
    dl.text(x, r.y + 50, Align::Left, TextStyleId::Body, p.muted, "Record new takes");
    const RectF picture = rectOf(kStartWave);
    dl.fill(picture, p.bg);
    if (view.start.input == Input::Ready)
        inputWave(dl, view, ctx, picture, {}, {view.capture.loopFrom, view.capture.loopTo});
    else
    {
        const auto [title, first, second] = messageOf(view.start.input);
        dl.text(x + kInset, picture.y + 40, Align::Left, TextStyleId::Heading, p.warn, title);
        dl.text(x + kInset, picture.y + 72, Align::Left, TextStyleId::Body, p.warn, first);
        dl.text(x + kInset, picture.y + 96, Align::Left, TextStyleId::Body, p.warn, second);
    }
    const float y = r.y + r.h - 30;
    panelKey(dl, ctx, x, y, "SAMPLING", p.text);
    if (view.start.input != Input::Ready || view.link.followed == 0)
        return;
    char text[32];
    std::snprintf(text, sizeof text, "DECK %d  %.1f BPM", view.link.followed, view.link.tempo);
    dl.text(r.x + r.w - kInset, y, Align::Right, TextStyleId::Label, p.muted, text);
}

// The sessions used last. What Rephrase has to say takes the place of their title.
void recentSessions(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const auto& s = view.start;
    const bool busy = ! s.progress.empty(), noted = ! view.note.empty();
    const float w = kScreenRight - kStartRight;
    dl.text(kStartRight, kStartTop + 12, Align::Left, TextStyleId::Label,
            busy    ? p.accent
            : noted ? p.warn
                    : p.muted,
            fitted(ctx.measure, TextStyleId::Label,
                   busy    ? s.progress
                   : noted ? view.note
                           : "RECENT SESSIONS",
                   w));
    for (std::size_t i = 0; i < s.sessions.size(); ++i)
    {
        const int row = static_cast<int>(i);
        project::sessionRow(dl, s.sessions[i], rectOf(startSessionBox(row)), row == s.focus, ctx);
    }
    if (s.sessions.empty())
        dl.text(kStartRight + w / 2, (startSessionBox(0).y + startCardBox(StartCard::Sessions).y) / 2, Align::Centre,
                TextStyleId::Body, p.muted, s.message);
}
} // namespace

void startPage(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    samplingCard(dl, view, ctx);
    recentSessions(dl, view, ctx);
    rowCard(dl, ctx, StartCard::Sessions, "All sessions", "PROJECT");
    const std::string shown = std::string("View ") + kLayoutNames[static_cast<std::size_t>(view.layout)];
    rowCard(dl, ctx, StartCard::View, shown.c_str(), "HOME");
    rowCard(dl, ctx, StartCard::Settings, "Settings", "HOLD HOME");
    rowCard(dl, ctx, StartCard::Controls, "Controls", nullptr);
}
} // namespace gui::home
