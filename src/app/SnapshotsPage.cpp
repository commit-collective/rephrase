#include "app/SnapshotsPage.h"

#include "app/Home.h"
#include "base/Log.h"
#include "gui/screens/snapshots/SnapshotsLayout.h"

#include <algorithm>

namespace app
{
void SnapshotsPage::open()
{
    if (open_)
        return;
    open_ = true;
    page_ = home_.snapshotPage();
    focus_ = page_ * kSnapshotsPerPage;
    if (home_.scene() / kSnapshotsPerPage == page_)
        focus_ = std::max(home_.scene(), focus_);
    APP_LOG_INFO("app", "SNAPSHOTS open");
}

void SnapshotsPage::close()
{
    if (! open_)
        return;
    open_ = false;
    if (pushed_ >= 0) // its release goes elsewhere now
        home_.cancelStepHolds();
    pushed_ = -1;
    APP_LOG_INFO("app", "SNAPSHOTS closed");
}

int SnapshotsPage::focus() const noexcept
{
    return focus_ % kSnapshotsPerPage;
}

bool SnapshotsPage::control(const hal::ControlEvent& e, bool shift, double nowMs)
{
    using K = hal::ControlEvent::Kind;
    using C = hal::Control;
    if (! open_)
        return false;
    if (e.control == C::Selector && e.kind == K::Turn)
    {
        focus_ = std::clamp(focus_ + e.value, 0, kSnapshots - 1);
        page_ = focus_ / kSnapshotsPerPage; // the step keys follow
        home_.setSnapshotPage(page_);
    }
    else if (e.control == C::SelectorPush && e.kind == K::Press)
    {
        pushed_ = focus_;
        home_.stepDown(pushed_, shift, nowMs);
    }
    else if (e.control == C::SelectorPush && e.kind == K::Release)
    {
        if (pushed_ >= 0)
            home_.stepUp(pushed_, nowMs);
        pushed_ = -1;
    }
    else
        return false;
    return true;
}

bool SnapshotsPage::touch(int x, int y, double nowMs)
{
    using gui::snapshots::Key;
    const bool stored = home_.snapshots()[static_cast<std::size_t>(focus_)] != nullptr;
    if (const int range = gui::snapshots::rangeAt(x, y); range >= 0)
        home_.pickSnapshotPage(range);
    else if (const int card = gui::snapshots::cardAt(x, y); card >= 0)
        focus_ = page_ * kSnapshotsPerPage + card;
    else if (const Key key = gui::snapshots::keyAt(x, y); key == Key::Arm)
        home_.stepDown(focus_, false, nowMs);
    else if (key == Key::StoreOver && stored)
        home_.store(focus_);
    else if (key == Key::Delete && stored)
        home_.removeSnapshot(focus_);
    else
        return key != Key::None;
    return true;
}

void SnapshotsPage::frame()
{
    if (page_ == home_.snapshotPage())
        return;
    page_ = home_.snapshotPage(); // SHIFT + BAR, or a range touched
    focus_ = page_ * kSnapshotsPerPage;
}
} // namespace app
