#include "app/SnapshotsPage.h"

#include "app/Home.h"
#include "base/Log.h"
#include "gui/screens/list/ListLayout.h"

#include <algorithm>
#include <string>
#include <vector>

namespace app
{
void SnapshotsPage::open()
{
    if (open_)
        return;
    open_ = true;
    page_ = home_.snapshotPage();
    view_.focus = page_ * kSnapshotsPerPage;
    if (home_.scene() / kSnapshotsPerPage == page_)
        view_.focus = std::max(home_.scene(), view_.focus);
    frame();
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

bool SnapshotsPage::control(const hal::ControlEvent& e, bool shift, double nowMs)
{
    using K = hal::ControlEvent::Kind;
    using C = hal::Control;
    if (! open_)
        return false;
    if (e.control == C::Selector && e.kind == K::Turn)
    {
        view_.focus = std::clamp(view_.focus + e.value, 0, kSnapshots - 1);
        page_ = view_.focus / kSnapshotsPerPage; // the step keys follow
        home_.setSnapshotPage(page_);
    }
    else if (e.control == C::SelectorPush && e.kind == K::Press)
    {
        pushed_ = view_.focus;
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
    frame();
    return true;
}

void SnapshotsPage::frame()
{
    if (page_ != home_.snapshotPage()) // SHIFT + BAR
    {
        page_ = home_.snapshotPage();
        view_.focus = page_ * kSnapshotsPerPage;
    }
    const auto& snapshots = home_.snapshots();
    using gui::Align;
    view_.title = "SNAPSHOTS";
    view_.columns = {{"SNAPSHOT", 130, Align::Centre}, {"TAKES", 400, Align::Centre}, {"ON MAIN", 640, Align::Centre}};
    view_.rows.clear();
    for (int i = 0; i < kSnapshots; ++i)
    {
        std::vector<gui::list::ListCell> row{std::to_string(i + 1), "-", "-"};
        if (const auto& s = snapshots[static_cast<std::size_t>(i)]; s != nullptr)
        {
            int takes = 0, main = 0;
            for (std::size_t pad = 0; pad < s->pads.size(); ++pad)
                if (! s->pads[pad].empty())
                {
                    ++takes;
                    main += (s->main & (1u << pad)) != 0 ? 1 : 0;
                }
            row[1] = std::to_string(takes);
            row[2] = std::to_string(main);
        }
        view_.rows.push_back(std::move(row));
    }
    const int scene = home_.scene(); // gone after an undo
    view_.accent = scene >= 0 && snapshots[static_cast<std::size_t>(scene)] != nullptr ? scene : -1;
    gui::list::keepFocusShown(view_);
    view_.hint = snapshots[static_cast<std::size_t>(view_.focus)] == nullptr
                     ? "PUSH: STORE THE PADS    BACK: LEAVE"
                     : "PUSH: ARM IT    SHIFT + PUSH: STORE OVER IT    SHIFT + HOLD: DELETE    BACK: LEAVE";
    view_.status = home_.sceneWaits() ? "SNAPSHOT " + std::to_string(home_.scene() + 1) + " ARMED" : std::string();
}
} // namespace app
