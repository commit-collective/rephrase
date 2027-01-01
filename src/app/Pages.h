// The pages the screen shows and the way back through them. BACK goes to the page shown before, HOME to the layout
// with nothing over it. A page is a layout (A to D), SAMPLING in its place, or a page over them: the start page, SLICE,
// HOT SLICE, SCALE, FX, PATTERN, the settings, PROJECT, the snapshots or LIBRARY. SLICE and HOT SLICE are two sides of
// one page: going between them is no step.
//
// Plain code for the UI thread, tested on the host (tests/pages_test.cpp).
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace app
{
enum class PageKind : std::uint8_t
{
    Layout,
    Start, // shown when Rephrase starts, and SHIFT + HOME
    Slice,
    Groove, // HOT SLICE
    Stems,  // SCALE
    Fx,
    Arranger, // PATTERN
    Settings,
    Project,
    SnapshotTable,
    Library, // INPUT's LIBRARY
};

// For the log
inline constexpr const char* nameOf(PageKind k) noexcept
{
    switch (k)
    {
    case PageKind::Layout:
        return "layout";
    case PageKind::Start:
        return "start";
    case PageKind::Slice:
        return "slice";
    case PageKind::Groove:
        return "regroove";
    case PageKind::Stems:
        return "stems";
    case PageKind::Fx:
        return "fx";
    case PageKind::Arranger:
        return "arranger";
    case PageKind::Settings:
        return "settings";
    case PageKind::Project:
        return "project";
    case PageKind::SnapshotTable:
        return "snapshots";
    case PageKind::Library:
        return "library";
    }
    return "";
}

struct Page
{
    PageKind kind = PageKind::Layout;
    int layout = 0;        // the layout under it
    bool sampling = false; // SAMPLING in the layout's place, never under another page
    bool operator==(const Page&) const noexcept = default;
};

// The pages with a screen of their own, over Home's. The others are Home's.
inline constexpr bool overHome(PageKind k) noexcept
{
    return k == PageKind::Settings || k == PageKind::Project || k == PageKind::SnapshotTable || k == PageKind::Library;
}
// The pages that edit the selected take's slices
inline constexpr bool slices(PageKind k) noexcept
{
    return k == PageKind::Slice || k == PageKind::Groove;
}

class PageHistory
{
public:
    // The pages kept to go back to. The oldest go first.
    static constexpr std::size_t kKept = 32;

    // The page shown now, once a frame. A new one puts the last on the way back.
    void seen(const Page& now)
    {
        if (known_ && now == current_)
            return;
        if (known_ && (! slices(now.kind) || ! slices(current_.kind)))
        {
            if (back_.size() == kKept)
                back_.erase(back_.begin());
            back_.push_back(current_);
        }
        current_ = now;
        known_ = true;
    }

    // The page to show for BACK, already taken as the one shown, or none when there is nothing to go back to
    std::optional<Page> back()
    {
        if (back_.empty())
            return std::nullopt;
        current_ = back_.back();
        back_.pop_back();
        return current_;
    }

    // HOME: nothing to go back to. `now` is the page it shows.
    void home(const Page& now)
    {
        back_.clear();
        current_ = now;
        known_ = true;
    }

    std::size_t depth() const noexcept { return back_.size(); }

private:
    Page current_;
    bool known_ = false;
    std::vector<Page> back_;
};
} // namespace app
