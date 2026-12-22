#include "app/ProjectPage.h"

#include "app/Home.h"
#include "app/SessionFile.h"
#include "base/Log.h"
#include "gui/screens/list/ListLayout.h"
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
    asked_ = 0;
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
        if (asked_ != 0)
            saveOver_ = e.value > 0;
        else
            focus(view_.focus + e.value);
    }
    else if (e.control == C::SelectorPush && e.kind == K::Press)
        push(shift, nowMs);
    else if (e.control == C::SelectorPush && e.kind == K::Release)
        holds_.release(0, nowMs);
    else
        return false;
    frame(nowMs);
    return true;
}

void ProjectPage::push(bool shift, double nowMs)
{
    if (asked_ != 0)
        answer(saveOver_);
    else if (focused_ == kSaveNew)
        home_.saveSession();
    else if (focused_ == kSaveOver)
    {
        asked_ = home_.sessions().current();
        saveOver_ = false;
    }
    else if (shift)
        holds_.press(0, nowMs);
    else
        home_.loadSession(focused_);
}

void ProjectPage::answer(bool saveOver)
{
    if (saveOver)
        home_.saveSession(asked_);
    asked_ = 0;
}

void ProjectPage::touch(int x, int y, double nowMs)
{
    if (! open_ || asked_ == 0 || ! view_.dialog)
        return;
    const int choice = gui::list::dialogChoiceAt(static_cast<int>(view_.dialog->choices.size()), x, y);
    if (choice < 0)
        return;
    answer(choice == 1);
    frame(nowMs);
}

bool ProjectPage::dismiss(double nowMs)
{
    if (! open_ || asked_ == 0)
        return false;
    asked_ = 0;
    frame(nowMs);
    return true;
}

int ProjectPage::rowOf(int item) const
{
    const auto it = std::find(items_.begin(), items_.end(), item);
    return it == items_.end() ? -1 : static_cast<int>(it - items_.begin());
}

void ProjectPage::focus(int row)
{
    focused_ = items_[static_cast<std::size_t>(std::clamp(row, 0, static_cast<int>(items_.size()) - 1))];
}

void ProjectPage::frame(double nowMs)
{
    if (holds_.due(nowMs) == 0 && focused_ > 0)
        home_.removeSession(focused_);
    holding_ = holds_.held(0);
    const auto& s = home_.sessions();
    const auto& numbers = s.numbers();
    const int current = s.current();
    if (asked_ != current)
        asked_ = 0; // that session is gone
    items_.assign(1, kSaveNew);
    if (current != 0)
        items_.push_back(kSaveOver);
    items_.insert(items_.end(), numbers.begin(), numbers.end());
    view_.title = "PROJECT";
    view_.columns.clear();
    view_.rows.clear();
    for (const int item : items_)
        view_.rows.push_back({item == kSaveNew    ? "SAVE NEW"
                              : item == kSaveOver ? "SAVE OVER " + sessionFolderName(current)
                                                  : "SESSION " + sessionFolderName(item)});
    view_.accent = 0;
    if (rowOf(focused_) < 0)
        focused_ = kSaveNew; // gone from the list
    view_.focus = rowOf(focused_);
    view_.dialog.reset();
    if (asked_ != 0)
        view_.dialog = {"SAVE OVER SESSION " + sessionFolderName(asked_) + "?",
                        "THE PADS AND SNAPSHOTS REPLACE IT. THIS CANNOT BE UNDONE.",
                        {"CANCEL", "SAVE OVER"},
                        saveOver_ ? 1 : 0};
    view_.hint = asked_ != 0             ? "TURN: CHOOSE    PUSH: CONFIRM    BACK: CANCEL"
                 : focused_ == kSaveNew  ? "PUSH: SAVE THE PADS AS A NEW SESSION    BACK: LEAVE"
                 : focused_ == kSaveOver ? "PUSH: SAVE THE PADS OVER THIS SESSION    BACK: LEAVE"
                                         : "PUSH: LOAD IT, NUDGE - UNDOES    SHIFT + HOLD: DELETE    BACK: LEAVE";
    // The focus stays on screen
    constexpr int shown = gui::settings::kVisibleRows;
    view_.top = std::clamp(view_.top, std::max(0, view_.focus - shown + 1), view_.focus);
    view_.status = holding_          ? "HOLD TO DELETE SESSION " + sessionFolderName(focused_)
                   : ! s.available() ? "NO STICK TO SAVE TO"
                   : s.busy()        ? s.progress()
                   : s.listFailed()  ? "THE SESSIONS COULD NOT BE READ"
                   : ! s.listed()    ? "READING THE SESSIONS"
                   : numbers.empty() ? "NO SESSIONS SAVED YET"
                                     : "";
}
} // namespace app
