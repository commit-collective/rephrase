// The home screen's places: one definition each, read by the drawing (HomeScreen) and by the touch (app/Home), so
// what is drawn is where it is touched. In the screen's pixels.
#pragma once

#include "gui/screens/home/HomeView.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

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
// The tiles under the header, in A and SAMPLING: decks 1 to 4, then Rephrase's own (4).
inline constexpr float kTilesLeft = kScreenLeft, kTilesRight = kScreenRight, kTilesTop = 54, kTilesHeight = 40,
                       kTilesGap = 7;
inline constexpr float kTilesWidth = (kTilesRight - kTilesLeft - 4 * kTilesGap) / 5;
inline Box tileBox(int i) noexcept
{
    return {std::round(kTilesLeft + static_cast<float>(i) * (kTilesWidth + kTilesGap)), kTilesTop, kTilesWidth,
            kTilesHeight};
}
// The pages without the decks' tiles have one line under the header, and their content starts under it
inline constexpr float kSlimTitleY = 63, kSlimTop = 76;
// The meters at the left edge, a pair: IN (LINE IN) then OUT (MAIN, what Rephrase plays). Each is a
// label over a column of two thin sides, L and R. They start under the title row and end with the content.
inline constexpr float kMeterX = 4, kMeterW = 12, kMeterPitch = 26, kMeterLabelH = 16, kMeterBottom = kContentBottom;
inline constexpr float kMetersRight = kMeterX + kMeterPitch + kMeterW; // the content starts a little right of it
inline constexpr Box meterBox(int which) noexcept                      // 0 IN, 1 OUT, label included
{
    return {kMeterX + static_cast<float>(which) * kMeterPitch, kSlimTop, kMeterW, kMeterBottom - kSlimTop};
}
// The frame with the meters, and those with the decks' tiles and the layouts' boxes under the header
inline constexpr bool hasMeters(Frame frame) noexcept
{
    return frame == Frame::Grid;
}
inline constexpr bool hasTiles(Frame frame) noexcept
{
    return frame == Frame::Sequence || frame == Frame::Capture || frame == Frame::Start;
}
// The knobs' strip: under every page but the start page
inline constexpr bool hasKnobs(Frame frame) noexcept
{
    return frame != Frame::Start;
}
// A touch on the IN meter, with a finger's width round it, but not into OUT.
inline bool inMeterAt(Frame frame, int x, int y) noexcept
{
    const Box m = meterBox(0);
    return hasMeters(frame) && Box{m.x - 8, m.y - 4, m.w + 13, m.h + 8}.holds(x, y);
}

// SAMPLING: the input's waveform, over all 16 pads
inline constexpr Box kCaptureWave{kScreenLeft, 118, kScreenRight - kScreenLeft, 140};
// With a window on the deck's track, that fills the top of it and the whole track lies under
inline constexpr float kWholeTrackH = 24, kWholeTrackGap = 4;
inline constexpr Box kWindowWave{kCaptureWave.x, kCaptureWave.y, kCaptureWave.w,
                                 kCaptureWave.h - kWholeTrackH - kWholeTrackGap};
inline constexpr Box kWholeTrack{kCaptureWave.x, kCaptureWave.y + kCaptureWave.h - kWholeTrackH, kCaptureWave.w,
                                 kWholeTrackH};
inline bool wholeTrackAt(int y) noexcept
{
    return static_cast<float>(y) >= kWholeTrack.y - 8;
} // easier to hit
inline float captureShareAt(int x) noexcept
{
    return std::clamp((static_cast<float>(x) - kCaptureWave.x) / kCaptureWave.w, 0.0f, 1.0f);
}
inline constexpr Box kPastPads{kScreenLeft, 267, kScreenRight - kScreenLeft, kContentBottom - 267};
static_assert(static_cast<int>(kCaptureWave.w) <= kTimelinePx);
// The start page: SAMPLING at the left, the sessions used last at the right over the way to the others, and a row to
// the other pages in the knobs' place
inline constexpr int kStartSessions = 4;
inline constexpr float kStartTop = 110, kStartBottom = 400, kStartRight = 406;
inline constexpr Box startCardBox(StartCard card) noexcept
{
    switch (card)
    {
    case StartCard::Sampling:
        return {kScreenLeft, kStartTop, 384, kStartBottom - kStartTop};
    case StartCard::Sessions:
        return {kStartRight, 350, kScreenRight - kStartRight, kStartBottom - 350};
    default:
        break;
    }
    const auto place = static_cast<float>(static_cast<int>(card) - static_cast<int>(StartCard::View));
    return {kScreenLeft + place * 264, 414, 252, 50};
}
// The input's waveform on SAMPLING's card, a timeline of its own: one of its columns for each pixel
inline constexpr float kStartInset = 14;
inline constexpr Box kStartWave{kScreenLeft + kStartInset, kStartTop + 76,
                                startCardBox(StartCard::Sampling).w - 2 * kStartInset, 150};
inline constexpr Box startSessionBox(int row) noexcept
{
    return {kStartRight, 138 + static_cast<float>(row) * 53, kScreenRight - kStartRight, 47};
}
inline std::optional<StartCard> startCardAt(Frame frame, int x, int y) noexcept
{
    for (int i = 0; frame == Frame::Start && i < kStartCards; ++i)
        if (const auto card = static_cast<StartCard>(i); startCardBox(card).holds(x, y))
            return card;
    return std::nullopt;
}
inline int startSessionAt(Frame frame, int x, int y) noexcept
{
    for (int i = 0; frame == Frame::Start && i < kStartSessions; ++i)
        if (startSessionBox(i).holds(x, y))
            return i;
    return -1;
}
// The place under a touch on the waveform, in beats of the input from now
inline float captureBeatAt(const HomeView& view, int x) noexcept
{
    const auto& t = view.timeline;
    return (captureShareAt(x) * (t.backBeats + t.aheadBeats) - t.backBeats) / std::max(view.capture.beatScale, 0.01f);
}

// Layout A: the bars' numbers over a row for each take. The loops stand across the box, the rows' labels at its sides.
inline constexpr float kSequenceBarH = 18, kSequenceMostRowH = 51;
inline constexpr Box kSequenceBox{170, 118, 520, kContentBottom - 118};
inline constexpr Box kSequenceRows{kScreenLeft, 142, kScreenRight - kScreenLeft, kContentBottom - 142};
inline Box sequenceRowBox(int count, int row) noexcept
{
    const auto n = static_cast<float>(std::max(count, 1));
    const float gap = count > 5 ? 3 : 5;
    const float h = std::min(std::floor((kSequenceRows.h - (n - 1) * gap) / n), kSequenceMostRowH);
    return {kSequenceRows.x, kSequenceRows.y + static_cast<float>(row) * (h + gap), kSequenceRows.w, h};
}
// The pad whose row is under a touch in A, 0 to 15, or -1
inline int sequencePadAt(const SequenceView& s, int x, int y) noexcept
{
    for (int i = 0; i < s.rowCount; ++i)
        if (sequenceRowBox(s.rowCount, i).holds(x, y))
            return s.rows[static_cast<std::size_t>(i)].pad;
    return -1;
}
// The pages of the selected take, under its line. SLICE: its waveforms. HOT SLICE: the same beside the grid of the
// variations, with the names of those that are on under them.
inline constexpr float kTakeTop = kSlimTop + 6;
inline constexpr Box kSliceBox{kScreenLeft, kTakeTop, kScreenRight - kScreenLeft, kContentBottom - kTakeTop};
inline constexpr float kGrooveNamesY = kContentBottom - 9;
inline constexpr Box kGrooveWaveBox{kScreenLeft, kTakeTop, 450, kGrooveNamesY - 14 - kTakeTop};
inline constexpr Box kGrooveGridBox{472, kTakeTop, kScreenRight - 472, kContentBottom - kTakeTop};
// The FX page. The take's part: its waveform before and after its effects, and a column for each of the three. Then,
// behind a line, MAIN's column, over the whole height. Every picture and amount stand at the same height.
inline constexpr float kFxColumnW = 181, kFxColumnGap = 8, kFxColumnTop = 140, kFxMainW = 189, kFxHeadH = 46;
inline constexpr Box kFxWaveBox{kScreenLeft, kTakeTop, 3 * kFxColumnW + 2 * kFxColumnGap, 50};
inline constexpr float kFxMainX = kScreenRight - kFxMainW;
inline constexpr float kFxSplitX = (kFxWaveBox.x + kFxWaveBox.w + kFxMainX) / 2;
inline Box fxTileBox(int tile) noexcept
{
    if (tile == kFxMainTile)
        return {kFxMainX, kSlimTop - 20, kFxMainW, kContentBottom - kSlimTop + 20};
    return {kScreenLeft + static_cast<float>(tile) * (kFxColumnW + kFxColumnGap), kFxColumnTop, kFxColumnW,
            kContentBottom - kFxColumnTop};
}
inline Box fxPictureBox(int tile) noexcept
{
    const Box b = fxTileBox(tile);
    return {b.x + (b.w - kFxPicturePx) / 2, kFxColumnTop + kFxHeadH, kFxPicturePx, 162};
}
// MAIN's own waveform, over its effect
inline Box fxMainWaveBox() noexcept
{
    const Box a = fxPictureBox(kFxMainTile);
    return {a.x, 98, a.w, 46};
}
inline Box fxAmountBox(int tile) noexcept
{
    const Box a = fxPictureBox(tile);
    return {a.x, kContentBottom - 20, a.w, 6};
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
// Layout C: one grid across its box, from the top: a lane for each deck that is heard, a thin one for each that is only
// cueing, a line for each take that matters now, and MAIN at the bottom.
inline constexpr Box kGridBox{78, 76, kScreenRight - 78, kContentBottom - 76};
inline constexpr float kGridMainH = 48, kGridThinH = 26, kGridGap = 3;
struct GridBoxes
{
    std::array<Box, 4> lanes{}; // as TimelineView::lanes, without a height for a deck that is not shown
    Box lineIn;                 // while it is the input, else without a height
    Box takes, main;
};
inline GridBoxes gridBoxes(const TimelineView& t, bool lineIn) noexcept
{
    GridBoxes g;
    const Box all = kGridBox;
    g.main = {all.x, all.y + all.h - kGridMainH, all.w, kGridMainH};
    int live = 0, thin = 0;
    for (int i = 0; i < t.laneCount; ++i)
    {
        const auto& l = t.lanes[static_cast<std::size_t>(i)];
        live += l.live ? 1 : 0;
        thin += l.playing && ! l.live ? 1 : 0;
    }
    const float rowH = t.rowCount <= 4 ? 22 : 17;
    const float takesH = static_cast<float>(t.rowCount) * rowH;
    const float room = g.main.y - all.y - 2 * kGridGap - takesH - static_cast<float>(thin) * (kGridThinH + kGridGap);
    const float laneH =
        std::floor(std::min(90.0f, room / static_cast<float>(std::max(live + (lineIn ? 1 : 0), 1)) - kGridGap));
    float y = all.y;
    const auto next = [&](float h)
    {
        const Box b{all.x, y, all.w, h};
        y += h + kGridGap;
        return b;
    };
    if (lineIn)
        g.lineIn = next(laneH);
    for (const bool shown : {true, false}) // those heard first
        for (int i = 0; i < t.laneCount; ++i)
            if (const auto& l = t.lanes[static_cast<std::size_t>(i)]; l.live == shown && (l.live || l.playing))
                g.lanes[static_cast<std::size_t>(i)] = next(shown ? laneH : kGridThinH);
    g.takes = {all.x, y + kGridGap, all.w, takesH};
    return g;
}

// The timeline's width in C, a column of its waveforms for each pixel (app/Home fills it at that width)
inline constexpr int kTimelineWidth = static_cast<int>(kGridBox.w);
static_assert(kTimelineWidth <= kTimelinePx);
// Layout B's pads, four by four as on the panel (pad 1 bottom left), and the snapshots on the step keys under them
inline constexpr Box kBigPadsBox{kScreenLeft, 58, kScreenRight - kScreenLeft, 274};
inline constexpr float kSnapshotLineY = 346, kSnapshotTop = 360, kSnapshotW = 46, kSnapshotPitch = 48.9f;
inline Box snapshotBox(int key) noexcept
{
    return {std::round(kScreenLeft + static_cast<float>(key) * kSnapshotPitch), kSnapshotTop, kSnapshotW,
            kContentBottom - kSnapshotTop};
}
// The line over them: SNAPSHOTS, which opens the table of them all, then a button for each page of the step keys
inline constexpr Box kSnapshotsName{0, 333, 100, kSnapshotTop - 333};
inline constexpr Box snapshotPageBox(int page) noexcept
{
    constexpr float kW = 74;
    return {kSnapshotsName.w + static_cast<float>(page) * kW, kSnapshotsName.y, kW, kSnapshotsName.h};
}
// The page whose button is under a touch in B, or -1
inline int snapshotPageAt(Frame frame, int x, int y) noexcept
{
    for (int i = 0; frame == Frame::Pads && i < SnapshotsView::kPages; ++i)
        if (snapshotPageBox(i).holds(x, y))
            return i;
    return -1;
}
// The snapshot's step key under a touch in B, 0 to 15, or -1
inline int snapshotAt(Frame frame, int x, int y) noexcept
{
    for (int i = 0; frame == Frame::Pads && i < SnapshotsView::kKeys; ++i)
        if (snapshotBox(i).holds(x, y))
            return i;
    return -1;
}
inline constexpr float kBigPadGap = 5;
inline Box bigPadBox(const Box& r, int i) noexcept
{
    const float w = (r.w - 3 * kBigPadGap) / 4, h = (r.h - 3 * kBigPadGap) / 4;
    const int column = i % 4, row = 3 - i / 4;
    return {std::round(r.x + static_cast<float>(column) * (w + kBigPadGap)),
            std::round(r.y + static_cast<float>(row) * (h + kBigPadGap)), std::round(w), std::round(h)};
}
// HOT SLICE's cells, as the pads lie, and the one under a touch, 0 to 15, or -1
inline Box grooveCellBox(int i) noexcept
{
    return bigPadBox(kGrooveGridBox, i);
}
// SAMPLING's pads, all 16
inline Box pastPadBox(int i) noexcept
{
    return bigPadBox(kPastPads, i);
}
inline int grooveCellAt(int x, int y) noexcept
{
    for (int i = 0; i < 16; ++i)
        if (grooveCellBox(i).holds(x, y))
            return i;
    return -1;
}

// The take under a touch, 0 to 15, or -1: its row in A and C or its pad in B and SAMPLING.
inline int takeAt(const HomeView& view, int x, int y) noexcept
{
    const Frame frame = frameOf(view);
    const TimelineView& t = view.timeline;
    if (frame == Frame::Sequence)
        return sequencePadAt(view.sequence, x, y);
    if (frame == Frame::Pads)
    {
        for (int i = 0; i < 16; ++i)
            if (bigPadBox(kBigPadsBox, i).holds(x, y))
                return i;
        return -1;
    }
    if (frame == Frame::Capture)
    {
        for (int i = 0; i < 16; ++i)
            if (pastPadBox(i).holds(x, y))
                return i;
        return -1;
    }
    if (frame != Frame::Grid) // the arranger's and the stems' are arrangerLaneAt and stemPadAt
        return -1;
    const Box rows = gridBoxes(t, view.link.lineIn).takes;
    for (int i = 0; i < t.clipCount; ++i)
    {
        const auto& c = t.clips[static_cast<std::size_t>(i)];
        if (rowBox(rows, t.rowCount, c.row).holds(x, y))
            return c.pad >= 1 && c.pad <= 16 ? c.pad - 1 : -1; // pads count from 1
    }
    return -1;
}

// The arranger's page: the bars' numbers, the arrangement's lanes under them with each pad's number at its left, and
// its buttons along the bottom
enum class ArrangerPart : std::uint8_t
{
    Play,
    Record,
    Loop,
    Wav,
    Clear,
    None,
};
inline constexpr Box kArrangerLanes{kScreenLeft, 106, kScreenRight - kScreenLeft, 252};
inline constexpr float kArrangerPadW = 40, kArrangerBarsTop = 84;
inline constexpr Box arrangerPartBox(ArrangerPart part) noexcept
{
    return {kScreenLeft + static_cast<float>(part) * 157, 366, 152, 48};
}
inline ArrangerPart arrangerPartAt(int x, int y) noexcept
{
    for (const auto part :
         {ArrangerPart::Play, ArrangerPart::Record, ArrangerPart::Loop, ArrangerPart::Wav, ArrangerPart::Clear})
        if (arrangerPartBox(part).holds(x, y))
            return part;
    return ArrangerPart::None;
}
inline Box arrangerLaneBox(int count, int lane) noexcept
{
    const float h = std::min(33.0f, kArrangerLanes.h / static_cast<float>(std::max(count, 1)));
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

// The layout selector, at the right of Rephrase's own tile: a box for each side by side.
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

// The deck under a touch, 1 to 4, or 0: its tile, or its lane in C.
inline int deckAt(Frame frame, const TimelineView& t, bool lineIn, int x, int y) noexcept
{
    if (frame == Frame::Grid)
    {
        const GridBoxes g = gridBoxes(t, lineIn);
        for (int i = 0; i < t.laneCount; ++i)
            if (g.lanes[static_cast<std::size_t>(i)].holds(x, y))
                return t.lanes[static_cast<std::size_t>(i)].number;
        return 0;
    }
    if (! hasTiles(frame))
        return 0;
    for (int i = 0; i < 4; ++i)
        if (tileBox(i).holds(x, y))
            return i + 1;
    return 0;
}

} // namespace gui::home
