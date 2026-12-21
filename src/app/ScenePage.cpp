#include "app/ScenePage.h"

#include "app/Home.h"
#include "base/Log.h"
#include "gui/screens/settings/SettingsView.h"

#include <algorithm>
#include <string>

namespace app
{
void ScenePage::open()
{
    if (open_)
        return;
    open_ = true;
    view_.focus = std::max(home_.scene(), 0);
    frame();
    APP_LOG_INFO("app", "SCENE open");
}

void ScenePage::close()
{
    if (! open_)
        return;
    open_ = false;
    APP_LOG_INFO("app", "SCENE closed");
}

bool ScenePage::control(const hal::ControlEvent& e, bool shift)
{
    using K = hal::ControlEvent::Kind;
    using C = hal::Control;
    if (! open_)
        return false;
    if (e.control == C::Selector && e.kind == K::Turn)
        view_.focus = std::clamp(view_.focus + e.value, 0, kSnapshots - 1);
    else if (e.control == C::SelectorPush && e.kind == K::Press)
    {
        if (shift)
            home_.store(view_.focus);
        else
            home_.arm(view_.focus);
    }
    else
        return false;
    frame();
    return true;
}

void ScenePage::frame()
{
    const auto& snapshots = home_.snapshots();
    view_.title = "SCENE";
    view_.rows.clear();
    for (int i = 0; i < kSnapshots; ++i)
    {
        std::string row = "SNAPSHOT " + std::to_string(i + 1);
        if (const auto& s = snapshots[static_cast<std::size_t>(i)]; s == nullptr)
            row += "    EMPTY";
        else
        {
            const auto takes = std::count_if(s->pads.begin(), s->pads.end(), [](const auto& p) { return ! p.empty(); });
            int main = 0;
            for (std::size_t pad = 0; pad < s->pads.size(); ++pad)
                main += ! s->pads[pad].empty() && (s->main & (1u << pad)) != 0 ? 1 : 0;
            row += "    " + std::to_string(takes) + (takes == 1 ? " TAKE, " : " TAKES, ") + std::to_string(main) +
                   " ON MAIN";
        }
        view_.rows.push_back(std::move(row));
    }
    const int scene = home_.scene(); // gone after an undo
    view_.accent = scene >= 0 && snapshots[static_cast<std::size_t>(scene)] != nullptr ? scene : -1;
    constexpr int shown = gui::settings::kVisibleRows;
    view_.top = std::clamp(view_.top, std::max(0, view_.focus - shown + 1), view_.focus);
    view_.hint = "PUSH: ARM IT    SHIFT + PUSH: STORE THE PADS    BACK: LEAVE";
    view_.status =
        home_.sceneWaits() ? "SNAPSHOT " + std::to_string(home_.scene() + 1) + " ON THE NEXT BAR" : std::string();
}
} // namespace app
