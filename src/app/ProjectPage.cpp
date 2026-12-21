#include "app/ProjectPage.h"

#include "app/Home.h"
#include "app/SessionFile.h"
#include "base/Log.h"
#include "gui/screens/settings/SettingsView.h"

#include <algorithm>

namespace app
{
void ProjectPage::open()
{
    if (open_)
        return;
    open_ = true;
    home_.refreshSessions();
    holds_.cancel();
    frame(0);
    APP_LOG_INFO("app", "PROJECT open");
}

void ProjectPage::close()
{
    if (! open_)
        return;
    open_ = false;
    APP_LOG_INFO("app", "PROJECT closed");
}

bool ProjectPage::control(const hal::ControlEvent& e, bool shift, double nowMs)
{
    using K = hal::ControlEvent::Kind;
    using C = hal::Control;
    if (! open_)
        return false;
    if (e.control == C::Selector && e.kind == K::Turn)
    {
        holds_.cancel();
        focus(view_.focus + e.value);
    }
    else if (e.control == C::SelectorPush && e.kind == K::Press)
    {
        if (focusNumber_ == 0)
            home_.saveSession();
        else if (shift)
            holds_.press(0, nowMs);
        else
            home_.loadSession(focusNumber_);
    }
    else if (e.control == C::SelectorPush && e.kind == K::Release)
        holds_.release(0, nowMs);
    else
        return false;
    frame(nowMs);
    return true;
}

void ProjectPage::focus(int row)
{
    const auto& numbers = home_.sessions().numbers();
    row = std::clamp(row, 0, static_cast<int>(numbers.size()));
    focusNumber_ = row == 0 ? 0 : numbers[static_cast<std::size_t>(row - 1)];
}

void ProjectPage::frame(double nowMs)
{
    if (holds_.due(nowMs) == 0 && focusNumber_ != 0)
        home_.removeSession(focusNumber_);
    holding_ = holds_.held(0);
    const auto& s = home_.sessions();
    const auto& numbers = s.numbers();
    view_.title = "PROJECT";
    view_.columns.clear();
    view_.rows.assign(1, {"SAVE NEW"});
    view_.accent = 0;
    view_.focus = 0;
    for (std::size_t i = 0; i < numbers.size(); ++i)
    {
        view_.rows.push_back({"SESSION " + sessionFolderName(numbers[i])});
        if (numbers[i] == focusNumber_)
            view_.focus = static_cast<int>(i) + 1;
    }
    if (view_.focus == 0)
        focusNumber_ = 0; // gone from the list
    view_.hint = view_.focus == 0 ? "PUSH: SAVE THE PADS AS A NEW SESSION    BACK: LEAVE"
                                  : "PUSH: LOAD IT, NUDGE - UNDOES    SHIFT + HOLD: DELETE    BACK: LEAVE";
    // The focus stays on screen
    constexpr int shown = gui::settings::kVisibleRows;
    view_.top = std::clamp(view_.top, std::max(0, view_.focus - shown + 1), view_.focus);
    view_.status = holding_          ? "HOLD TO DELETE SESSION " + sessionFolderName(focusNumber_)
                   : ! s.available() ? "NO STICK TO SAVE TO"
                   : s.busy()        ? s.progress()
                   : s.listFailed()  ? "THE SESSIONS COULD NOT BE READ"
                   : ! s.listed()    ? "READING THE SESSIONS"
                   : numbers.empty() ? "NO SESSIONS SAVED YET"
                                     : "";
}
} // namespace app
