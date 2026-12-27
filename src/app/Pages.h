// The pages the screen shows and the way back through them. BACK goes to the page shown before, HOME to the mode's
// layout with nothing over it. A page is a layout (A, B, C or D), or a page over it: SLICE, HOT SLICE, SCALE,
// LOOP, FX, PATTERN, the settings, PROJECT or SCENE. SLICE and HOT SLICE are two sides of one page: going between them
// is no step. Changing the mode starts the way back anew, as each mode has its own layout.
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
    Slice,
    Groove, // HOT SLICE
    Stems,  // SCALE
    Loop,   // MODE
    Fx,
    Arranger, // PATTERN
    Settings,
    Project,
    Scene,
};

struct Page
{
    PageKind kind = PageKind::Layout;
    int layout = 0; // the layout under it
    bool sampling = false;
    bool operator==(const Page&) const noexcept = default;
};

// The pages with a screen of their own, over Home's. The others are Home's.
inline constexpr bool overHome(PageKind k) noexcept
{
    return k == PageKind::Settings || k == PageKind::Project || k == PageKind::Scene;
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
        if (! known_ || now.sampling != current_.sampling)
            back_.clear();
        else if (! slices(now.kind) || ! slices(current_.kind))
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
