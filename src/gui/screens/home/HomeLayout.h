// The home screen's places: one definition each, read by the drawing (HomeScreen) and by the touch (app/Home), so
// what is drawn is where it is touched. In the screen's pixels.
#pragma once

#include "gui/screens/home/HomeView.h"

#include <algorithm>
#include <cmath>

namespace gui::home
{
// Places on the screen that a touch finds, shared by the drawing (HomeScreen) and the touch (app/Home).
struct Box
{
    float x = 0, y = 0, w = 0, h = 0;
    bool holds(int px, int py) const noexcept
    {
        const auto fx = static_cast<float>(px), fy = static_cast<float>(py);
        return fx >= x && fx < x + w && fy >= y && fy < y + h;
    }
};
// The screen's edges, the header's rule and the line the content ends on, above the encoder strip.
inline constexpr float kScreenLeft = 10, kScreenRight = 790, kHeaderBottom = 50, kContentBottom = 414;
// The tiles under the header, in A and C: decks 1 to 4, then Rephrase's own (4).
inline constexpr float kTilesLeft = kScreenLeft, kTilesRight = kScreenRight, kTilesTop = 54, kTilesHeight = 40,
                       kTilesGap = 7;
inline constexpr float kTilesWidth = (kTilesRight - kTilesLeft - 4 * kTilesGap) / 5;
inline Box tileBox(int i) noexcept
{
    return {std::round(kTilesLeft + static_cast<float>(i) * (kTilesWidth + kTilesGap)), kTilesTop, kTilesWidth,
            kTilesHeight};
}
// The meters at the left edge, a pair in every layout: IN (LINE IN) then OUT (MAIN, what Rephrase plays). Each is a
// label over a column of two thin sides, L and R. They start under the title row and end with the content.
inline constexpr float kMeterX = 4, kMeterW = 12, kMeterPitch = 26, kMeterLabelH = 16, kMeterBottom = kContentBottom;
inline constexpr float kMetersRight = kMeterX + kMeterPitch + kMeterW; // the content starts a little right of it
inline constexpr float meterTop(Layout layout) noexcept
{
    return layout == Layout::Lanes ? 86 : 118;
}
inline constexpr Box meterBox(Layout layout, int which) noexcept // 0 IN, 1 OUT, label included
{
    return {kMeterX + static_cast<float>(which) * kMeterPitch, meterTop(layout), kMeterW,
            kMeterBottom - meterTop(layout)};
}
// A touch on the IN meter, with a finger's width round it, but not into OUT.
inline bool inMeterAt(Layout layout, int x, int y) noexcept
{
    const Box m = meterBox(layout, 0);
    return Box{m.x - 8, m.y - 4, m.w + 13, m.h + 8}.holds(x, y);
}

// The share of layout A's timeline that the waveforms' lane takes: more while SAMPLING, the takes' rows have the rest.
inline constexpr float inputLaneShare(bool sampling) noexcept
{
    return sampling ? 0.45f : 0.3f;
}

// Layout B's lanes: a lane for each deck on the link, then Rephrase's output at the bottom.
inline constexpr Box kLanesBox{78, 86, 450, kContentBottom - 86};
inline constexpr float kLanesGap = 4;
inline float outputLaneHeight() noexcept
{
    return std::clamp(kLanesBox.h * 0.26f, 52.0f, 90.0f);
}
inline Box laneBox(int i, int count) noexcept
{
    const float decks = kLanesBox.h - outputLaneHeight() - kLanesGap;
    const float h =
        count <= 0 ? 0
                   : std::min(90.0f, (decks - static_cast<float>(count - 1) * kLanesGap) / static_cast<float>(count));
    return {kLanesBox.x, kLanesBox.y + static_cast<float>(i) * (h + kLanesGap), kLanesBox.w, h};
}
inline Box outputLaneBox() noexcept
{
    return {kLanesBox.x, kLanesBox.y + kLanesBox.h - outputLaneHeight(), kLanesBox.w, outputLaneHeight()};
}

// Layout A's timeline: the waveforms' lane at the top (a share of the height, kLaneGap under it), then a row per take.
inline constexpr Box kTimelineBox{78, 118, 450, kContentBottom - 118};
inline constexpr float kLaneGap = 6;
inline Box timelineRowsBox(bool sampling) noexcept
{
    const float lane = std::round(kTimelineBox.h * inputLaneShare(sampling));
    return {kTimelineBox.x, kTimelineBox.y + lane + kLaneGap, kTimelineBox.w, kTimelineBox.h - lane - kLaneGap};
}
// What a lane of A or C shows: while SAMPLING the input alone, else MAIN large under a thin strip of the input's track.
struct SignalBoxes
{
    Box input, main;
};
inline SignalBoxes signalBoxes(const Box& lane, bool sampling) noexcept
{
    if (sampling)
        return {lane, {}};
    constexpr float kGap = 2;
    const float strip = std::round(lane.h * 0.3f);
    return {{lane.x, lane.y, lane.w, strip}, {lane.x, lane.y + strip + kGap, lane.w, lane.h - strip - kGap}};
}
// SLICE and HOT SLICE, there too: the waveform, and under it the variations that are on and REGROOVE, flush right, to
// go between the two pages
inline constexpr float kGrooveStripH = 40, kGrooveStripGap = 8, kGrooveModeW = 96;
inline constexpr Box kSliceBox{kTimelineBox.x, kTimelineBox.y, kTimelineBox.w,
                               kTimelineBox.h - kGrooveStripH - kGrooveStripGap};
inline constexpr Box kGrooveModeBox{kTimelineBox.x + kTimelineBox.w - kGrooveModeW, kContentBottom - kGrooveStripH,
                                    kGrooveModeW, kGrooveStripH};
// The FX page's tiles, in the timeline's place: a caption, a take's three effects, a caption, and MAIN's
inline constexpr float kFxCaptionH = 22, kFxTileH = 58, kFxTileGap = 4;
inline Box fxTileBox(int tile) noexcept
{
    const float y = kTimelineBox.y + kFxCaptionH + static_cast<float>(tile) * (kFxTileH + kFxTileGap);
    return {kTimelineBox.x, tile == kFxMainTile ? y + kFxCaptionH : y, kTimelineBox.w, kFxTileH};
}
// Every effect's picture and amount stand at the same place in its tile, at the right
inline constexpr float kFxPad = 10, kFxAmountW = 6;
inline Box fxAmountBox(int tile) noexcept
{
    const Box b = fxTileBox(tile);
    return {b.x + b.w - kFxPad - kFxAmountW, b.y + 6, kFxAmountW, b.h - 12};
}
inline Box fxPictureBox(int tile) noexcept
{
    const Box a = fxAmountBox(tile);
    return {a.x - 6 - kFxPicturePx, a.y, kFxPicturePx, a.h};
}
inline int fxTileAt(int x, int y) noexcept
{
    for (int i = 0; i < kFxTiles; ++i)
        if (fxTileBox(i).holds(x, y))
            return i;
    return -1;
}
// The rows share the box, a pixel apart when there is room.
inline float rowGap(const Box& rows, int count) noexcept
{
    return rows.h / static_cast<float>(std::max(count, 1)) >= 6 ? 1.0f : 0.0f;
}
inline Box rowBox(const Box& rows, int count, int row) noexcept
{
    const int n = std::max(count, 1);
    const float gap = rowGap(rows, n);
    const float h = (rows.h - static_cast<float>(n - 1) * gap) / static_cast<float>(n);
    return {rows.x, rows.y + static_cast<float>(row) * (h + gap), rows.w, h};
}
// Layout C's pads, four by four as on the panel (pad 1 bottom left), and the miniature pads of A and B.
// C's strip of the master's bars, and the pads under it.
inline constexpr Box kBarStripBox{50, 118, kScreenRight - 50, 30};

// The timeline's width in each layout, a column of its waveforms for each pixel (app/Home fills it at that width)
inline constexpr int timelineWidth(Layout layout) noexcept
{
    const Box& box = layout == Layout::Timeline ? kTimelineBox : layout == Layout::Lanes ? kLanesBox : kBarStripBox;
    return static_cast<int>(box.w);
}
static_assert(timelineWidth(Layout::Pads) <= kTimelinePx);
inline constexpr Box kBigPadsBox{50, 154, kScreenRight - 50, kContentBottom - 154};
inline constexpr float kBigPadGap = 5;
inline Box bigPadBox(const Box& r, int i) noexcept
{
    const float w = (r.w - 3 * kBigPadGap) / 4, h = (r.h - 3 * kBigPadGap) / 4;
    const int column = i % 4, row = 3 - i / 4;
    return {std::round(r.x + static_cast<float>(column) * (w + kBigPadGap)),
            std::round(r.y + static_cast<float>(row) * (h + kBigPadGap)), std::round(w), std::round(h)};
}
// A and B's panel at the right of the content: the selected take, then the pads in miniature under it.
inline constexpr float kPanelLeft = 540, kPanelTop = 118;
inline constexpr float kMiniLeft = kPanelLeft, kMiniTop = 184, kMiniGap = 5;
inline constexpr float kMiniW = (kScreenRight - kMiniLeft - 3 * kMiniGap) / 4;
inline constexpr float kMiniH = (kContentBottom - kMiniTop - 3 * kMiniGap) / 4;
inline Box miniPadBox(int i) noexcept
{
    const int column = i % 4, row = 3 - i / 4;
    return {std::round(kMiniLeft + static_cast<float>(column) * (kMiniW + kMiniGap)),
            std::round(kMiniTop + static_cast<float>(row) * (kMiniH + kMiniGap)), std::round(kMiniW),
            std::round(kMiniH)};
}

// The miniature pad under a touch, 0 to 15, or -1
inline int miniPadAt(int x, int y) noexcept
{
    for (int i = 0; i < 16; ++i)
        if (miniPadBox(i).holds(x, y))
            return i;
    return -1;
}

// The take under a touch, 0 to 15, or -1: its row on A's timeline, or its pad in C, or its miniature pad in A and B.
inline int takeAt(Layout layout, const TimelineView& t, bool sampling, int x, int y) noexcept
{
    if (layout == Layout::Arranger) // arrangerLaneAt
        return -1;
    if (layout == Layout::Pads)
    {
        for (int i = 0; i < 16; ++i)
            if (bigPadBox(kBigPadsBox, i).holds(x, y))
                return i;
        return -1;
    }
    if (const int pad = miniPadAt(x, y); pad >= 0 || layout != Layout::Timeline)
        return pad;
    const Box rows = timelineRowsBox(sampling);
    for (int i = 0; i < t.clipCount; ++i)
    {
        const auto& c = t.clips[static_cast<std::size_t>(i)];
        if (rowBox(rows, t.rowCount, c.row).holds(x, y))
            return c.pad >= 1 && c.pad <= 16 ? c.pad - 1 : -1; // pads count from 1
    }
    return -1;
}

// Layout D: its buttons along the top, the arrangement's lanes under them, each pad's number at its left
enum class ArrangerPart : std::uint8_t
{
    Record,
    Play,
    Loop,
    Clear,
    Wav,
    None,
};
inline constexpr Box kArrangerLanes{50, 160, kScreenRight - 50, kContentBottom - 160};
inline constexpr float kArrangerPadW = 28;
inline constexpr Box arrangerPartBox(ArrangerPart part) noexcept
{
    return {kArrangerLanes.x + static_cast<float>(part) * 106, 118, 98, 34};
}
inline ArrangerPart arrangerPartAt(int x, int y) noexcept
{
    for (const auto part :
         {ArrangerPart::Record, ArrangerPart::Play, ArrangerPart::Loop, ArrangerPart::Clear, ArrangerPart::Wav})
        if (arrangerPartBox(part).holds(x, y))
            return part;
    return ArrangerPart::None;
}
inline Box arrangerLaneBox(int count, int lane) noexcept
{
    const float h = std::min(40.0f, kArrangerLanes.h / static_cast<float>(std::max(count, 1)));
    return {kArrangerLanes.x, kArrangerLanes.y + static_cast<float>(lane) * h, kArrangerLanes.w, h - 1};
}
// The pad whose lane is under a touch, 0 to 15, or -1
inline int arrangerLaneAt(const ArrangerView& v, int x, int y) noexcept
{
    const auto count = static_cast<int>(v.lanes.size());
    for (int i = 0; i < count; ++i)
        if (arrangerLaneBox(count, i).holds(x, y))
            return v.lanes[static_cast<std::size_t>(i)].pad;
    return -1;
}

// The encoder strip at the bottom, under its rule: each knob's name and value centred over the knob. The centre of
// each knob under the screen, 1 to 6, in the screen's pixels: the DJS-1000's face to scale, as the emulator's virtual
// deck draws it. The knobs sit 139 pixels apart, the first 54 from the screen's left edge.
inline constexpr float kEncoderTop = 420;
inline constexpr float kKnobX[6] = {54, 193, 333, 472, 611, 751};
inline constexpr float kKnobPitch = 139;
inline float knobX(int knob) noexcept
{
    return kKnobX[static_cast<std::size_t>(std::clamp(knob, 1, 6) - 1)];
}
// The knob whose label or value is under a touch, 1 to 6, or 0: the nearest knob's column
inline int encoderAt(int x, int y) noexcept
{
    if (static_cast<float>(y) < kEncoderTop)
        return 0;
    const auto k = static_cast<int>(std::lround((static_cast<float>(x) - kKnobX[0]) / kKnobPitch)) + 1;
    return std::clamp(k, 1, 6);
}

// The layout selector, at the right of Rephrase's own tile: four boxes side by side.
inline constexpr float kLayoutBoxSize = 20, kLayoutBoxGap = 4;
inline Box layoutBox(int i) noexcept
{
    const Box own = tileBox(4);
    const float left = own.x + own.w - 6 - kLayouts * kLayoutBoxSize - (kLayouts - 1) * kLayoutBoxGap;
    return {left + static_cast<float>(i) * (kLayoutBoxSize + kLayoutBoxGap), own.y + (own.h - kLayoutBoxSize) / 2,
            kLayoutBoxSize, kLayoutBoxSize};
}
// The layout under a touch, or -1. A finger gets a few pixels round each box.
inline int layoutAt(int x, int y) noexcept
{
    constexpr float kSlack = 4;
    for (int i = 0; i < kLayouts; ++i)
    {
        const Box b = layoutBox(i);
        if (Box{b.x - kLayoutBoxGap / 2, b.y - kSlack, b.w + kLayoutBoxGap, b.h + 2 * kSlack}.holds(x, y))
            return i;
    }
    return -1;
}

// The deck under a touch, 1 to 4, or 0: its tile in A and C, its lane in B.
inline int deckAt(Layout layout, const TimelineView& t, int x, int y) noexcept
{
    if (layout == Layout::Lanes)
    {
        for (int i = 0; i < t.laneCount; ++i)
            if (laneBox(i, t.laneCount).holds(x, y))
                return t.lanes[static_cast<std::size_t>(i)].number;
        return 0;
    }
    for (int i = 0; i < 4; ++i)
        if (tileBox(i).holds(x, y))
            return i + 1;
    return 0;
}

} // namespace gui::home
