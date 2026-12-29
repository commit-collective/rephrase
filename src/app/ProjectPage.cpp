#include "app/ProjectPage.h"

#include "app/Home.h"
#include "app/SessionFile.h"
#include "base/Log.h"
#include "gui/screens/project/ProjectLayout.h"

#include <algorithm>

namespace app
{
namespace
{
constexpr std::size_t kTitlesShown = 2; // in a row, how many more after them

std::string joined(const std::vector<std::string>& titles, std::size_t most)
{
    std::string out;
    for (std::size_t i = 0; i < std::min(titles.size(), most); ++i)
        out += (i == 0 ? "" : ", ") + titles[i];
    return out;
}
// "+3" for the titles not shown
std::string moreOf(const std::vector<std::string>& titles)
{
    return titles.size() > kTitlesShown ? " +" + std::to_string(titles.size() - kTitlesShown) : std::string();
}
} // namespace

void ProjectPage::open()
{
    if (open_)
        return;
    open_ = true;
    home_.refreshSessions();
    holds_.cancel();
    question_.reset();
    typing_.reset();
    frame(0, false);
    APP_LOG_INFO("app", "PROJECT open");
}

void ProjectPage::close()
{
    if (! open_)
        return;
    open_ = false;
    holds_.cancel();
    typing_.reset();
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
        if (typing_)
            typing_->entry.turn(e.value);
        else if (question_)
            question_->yes = e.value > 0;
        else
            focus(placeOf(focused_) + e.value);
    }
    else if (e.control == C::SelectorPush && e.kind == K::Press)
    {
        if (typing_)
            typed(typing_->entry.push(shift));
        else if (question_)
            answer(*question_);
        else if (shift && focusedSession() != 0)
            holds_.press(0, nowMs);
        else
            push();
    }
    else if (e.control == C::SelectorPush && e.kind == K::Release)
        endHold(nowMs);
    else
        return false;
    frame(nowMs, shift);
    return true;
}

void ProjectPage::endHold(double nowMs)
{
    if (holds_.release(0, nowMs))
        rename();
}

int ProjectPage::focusedSession() const
{
    return focused_ == kSaveOver ? home_.sessions().current() : std::max(focused_, 0);
}

void ProjectPage::push()
{
    if (focused_ == kSaveNew)
        home_.saveSession();
    else if (focused_ == kSaveOver)
        ask(Ask::SaveOver, focusedSession());
    else if (focused_ != kNew)
        home_.loadSession(focused_);
    else if (home_.unsaved())
        ask(Ask::New, 0);
    else
        home_.newSession();
}

void ProjectPage::answer(const Question& q)
{
    if (q.yes && q.what == Ask::New)
        home_.newSession();
    else if (q.yes && q.what == Ask::Delete)
        home_.removeSession(q.session);
    else if (q.yes)
        home_.saveSession(q.session);
    question_.reset();
}

void ProjectPage::rename()
{
    const int session = focusedSession();
    const auto& s = home_.sessions();
    const auto* info = s.info(session);
    if (s.infoFailed(session))
        home_.notify("SESSION " + sessionFolderName(session) + " COULD NOT BE READ");
    else if (s.busy() || info == nullptr)
        home_.notify("WAIT FOR THE LAST ONE");
    else
        typing_ = Typing{session, TextEntry(info->name)};
}

void ProjectPage::typed(TextEntry::Outcome outcome)
{
    if (outcome == TextEntry::Outcome::Typing)
        return;
    if (outcome == TextEntry::Outcome::Done)
        home_.renameSession(typing_->session, typing_->entry.text());
    typing_.reset();
}

void ProjectPage::press(gui::project::Key key)
{
    using Key = gui::project::Key;
    if (! view_.there[static_cast<std::size_t>(key)])
        return;
    switch (key)
    {
    case Key::New:
        focused_ = kNew;
        push();
        break;
    case Key::SaveNew:
        focused_ = kSaveNew;
        push();
        break;
    case Key::SaveOver:
        focused_ = kSaveOver;
        push();
        break;
    case Key::Load:
        push();
        break;
    case Key::Rename:
        rename();
        break;
    case Key::Delete:
        ask(Ask::Delete, focused_);
        break;
    case Key::None:
        break;
    }
}

bool ProjectPage::touch(int x, int y, bool shift, double nowMs)
{
    if (! open_)
        return false;
    bool taken = true;
    holds_.cancel(); // whatever is touched, the session is not deleted under it
    if (typing_)
    {
        if (const int key = gui::keyboard::keyAt(x, y); key >= 0)
            typed(typing_->entry.press(key, shift));
    }
    else if (question_ && view_.dialog)
    {
        if (const int choice = gui::dialog::choiceAt(static_cast<int>(view_.dialog->choices.size()), x, y); choice >= 0)
            answer({question_->what, question_->session, choice == 1});
    }
    else if (const int row = gui::project::rowAt(view_, x, y); row >= 0)
        focused_ = home_.sessions().numbers()[static_cast<std::size_t>(row)];
    else if (const auto key = gui::project::keyAt(x, y); key != gui::project::Key::None)
        press(key);
    else
        taken = false;
    frame(nowMs, shift);
    return taken;
}

bool ProjectPage::dismiss(double nowMs)
{
    if (! open_ || (! question_ && ! typing_))
        return false;
    question_.reset();
    typing_.reset();
    frame(nowMs, false);
    return true;
}

int ProjectPage::placeOf(int item) const
{
    const auto it = std::find(items_.begin(), items_.end(), item);
    return it == items_.end() ? -1 : static_cast<int>(it - items_.begin());
}

void ProjectPage::focus(int place)
{
    focused_ = items_[static_cast<std::size_t>(std::clamp(place, 0, static_cast<int>(items_.size()) - 1))];
}

std::string ProjectPage::labelOf(int session) const
{
    const auto* info = home_.sessions().info(session);
    return sessionFolderName(session) + (info != nullptr && ! info->name.empty() ? "  " + info->name : std::string());
}

gui::project::SessionRow ProjectPage::rowFor(int session) const
{
    gui::project::SessionRow row;
    row.number = sessionFolderName(session);
    row.current = session == home_.sessions().current();
    const auto* info = home_.sessions().info(session);
    if (info == nullptr) // not read yet
        return row;
    row.named = ! info->name.empty();
    row.name = row.named ? info->name : joined(info->titles, kTitlesShown);
    if (! row.named)
        row.end = moreOf(info->titles);
    row.takes = std::to_string(info->takes) + (info->takes == 1 ? " TAKE" : " TAKES");
    return row;
}

void ProjectPage::buildQuestion()
{
    view_.dialog.reset();
    if (! question_)
        return;
    const auto session = labelOf(question_->session);
    if (question_->what == Ask::New)
        view_.dialog = {"START A NEW SESSION?",
                        "THIS ONE HAS CHANGES THAT ARE NOT SAVED.",
                        {"CANCEL", "START"},
                        question_->yes ? 1 : 0};
    else if (question_->what == Ask::Delete)
        view_.dialog = {"DELETE SESSION " + session + "?",
                        "IT GOES FROM THE STICK. THIS CANNOT BE UNDONE.",
                        {"CANCEL", "DELETE"},
                        question_->yes ? 1 : 0};
    else
        view_.dialog = {"SAVE OVER SESSION " + session + "?",
                        "THE PADS AND SNAPSHOTS REPLACE IT. THIS CANNOT BE UNDONE.",
                        {"CANCEL", "SAVE OVER"},
                        question_->yes ? 1 : 0};
}

void ProjectPage::buildKeyboard(bool shift)
{
    if (! typing_)
        return;
    const auto& entry = typing_->entry;
    const auto* info = home_.sessions().info(typing_->session);
    keyboard_.title = "NAME OF SESSION " + sessionFolderName(typing_->session);
    keyboard_.text = entry.text();
    keyboard_.placeholder = info == nullptr ? std::string() : joined(info->titles, kTitlesShown) + moreOf(info->titles);
    keyboard_.focus = entry.focus();
    keyboard_.capitals = entry.capitals(shift);
}

void ProjectPage::frame(double nowMs, bool shift)
{
    if (holds_.due(nowMs) == 0 && focused_ > 0)
        home_.removeSession(focused_);
    holding_ = holds_.held(0) && focused_ > 0;
    const auto& s = home_.sessions();
    const auto& numbers = s.numbers();
    const int current = s.current();
    const auto gone = [&numbers](int n) { return std::find(numbers.begin(), numbers.end(), n) == numbers.end(); };
    if (question_ && question_->what != Ask::New && gone(question_->session))
        question_.reset();
    items_ = {kNew, kSaveNew};
    if (current != 0)
        items_.push_back(kSaveOver);
    const int before = static_cast<int>(items_.size());
    items_.insert(items_.end(), numbers.begin(), numbers.end());
    view_.sessions.clear();
    for (const int n : numbers)
        view_.sessions.push_back(rowFor(n));
    if (placeOf(focused_) < 0)
        focused_ = kSaveNew; // gone from the list
    const bool session = focused_ > 0;
    using Key = gui::project::Key;
    view_.focus = session ? placeOf(focused_) - before : -1;
    view_.key = focused_ == kNew        ? Key::New
                : focused_ == kSaveNew  ? Key::SaveNew
                : focused_ == kSaveOver ? Key::SaveOver
                                        : Key::None;
    home_.sessionInfoFirst(focusedSession());
    view_.there = {true, true, current != 0, session, focusedSession() != 0, session};
    view_.under = {"EMPTY PADS", "AS SESSION " + sessionFolderName(s.nextNumber()),
                   current != 0 ? "SESSION " + sessionFolderName(current) : "NONE LOADED YET"};
    view_.count = std::to_string(numbers.size()) + (numbers.size() == 1 ? " SESSION" : " SESSIONS") + " ON THE STICK";
    view_.unsaved = home_.changed();
    buildQuestion();
    buildKeyboard(shift);
    gui::project::keepFocusShown(view_);
    view_.status = holding_          ? "HOLD TO DELETE SESSION " + sessionFolderName(focused_)
                   : ! s.available() ? "NO STICK TO SAVE TO"
                   : s.busy()        ? s.progress()
                   : s.listFailed()  ? "THE SESSIONS COULD NOT BE READ"
                   : ! s.listed()    ? "READING THE SESSIONS"
                   : numbers.empty() ? "NO SESSIONS SAVED YET"
                                     : "";
}
} // namespace app
