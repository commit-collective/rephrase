// The PROJECT page: NEW for empty pads, SAVE NEW, SAVE OVER for the session last loaded or saved, then the saved
// sessions, newest first, each with its name or its tracks. The browse knob goes through them all and a push does what
// it is on. A touch does what a button says, or picks a session for the buttons under them. Saving over, deleting by
// touch and a new session in place of one with unsaved changes ask first.
// RENAME opens the on-screen keyboard. The pads and the other controls still play while it is open. UI thread.
#pragma once

#include "app/DeleteHolds.h"
#include "app/TextEntry.h"
#include "gui/screens/keyboard/KeyboardView.h"
#include "gui/screens/project/ProjectView.h"
#include "hal/Controls.h"

#include <optional>
#include <string>
#include <vector>

namespace app
{
class Home;

class ProjectPage
{
public:
    explicit ProjectPage(Home& home) : home_(home) {}

    bool isOpen() const noexcept { return open_; }
    void open();
    void close();
    // A panel event, `shift` whether SHIFT is held. True when the page took it: the browse knob, while open.
    bool control(const hal::ControlEvent& e, bool shift, double nowMs);
    // A tap on a key, a choice of the question, a session or a button. False when there is nothing of the page's there
    bool touch(int x, int y, bool shift, double nowMs);
    // BACK: closes the question or the keyboard and stays. False when there is none
    bool dismiss(double nowMs);
    void endHold(double nowMs);                     // SHIFT or the push let go: a tap renames
    void cancelHold() noexcept { holds_.cancel(); } // panel events lost
    // Once per frame while open: the list and what is going on. The keyboard's letters are capitals while `shift`.
    void frame(double nowMs, bool shift);
    const gui::project::ProjectView& view() const noexcept { return view_; }
    // The keyboard, in place of the list while a name is typed, else null
    const gui::keyboard::KeyboardView* keyboard() const noexcept { return typing_ ? &keyboard_ : nullptr; }

private:
    static constexpr int kSaveNew = 0, kSaveOver = -1, kNew = -2; // the items that are not a session
    enum class Ask
    {
        New,
        SaveOver,
        Delete,
    };
    struct Question
    {
        Ask what;
        int session;      // 0 for New
        bool yes = false; // the choice in focus: CANCEL first
    };
    struct Typing
    {
        int session;
        TextEntry entry;
    };
    int placeOf(int item) const; // -1 when it is not there
    void focus(int place);
    void push();
    void ask(Ask what, int session) { question_ = Question{what, session}; }
    void answer(const Question& q);
    void rename();
    void typed(TextEntry::Outcome outcome);
    void press(gui::project::Key key);
    int focusedSession() const; // SAVE OVER's too, 0 for SAVE NEW and NEW
    gui::project::SessionRow rowFor(int session) const;
    std::string labelOf(int session) const; // "0004 Friday warmup", or its number alone
    void buildQuestion();
    void buildKeyboard(bool shift);

    Home& home_;
    gui::project::ProjectView view_;
    gui::keyboard::KeyboardView keyboard_;
    bool open_ = false;
    std::vector<int> items_; // what the browse knob goes through: kNew, kSaveNew, kSaveOver, the sessions' numbers
    int focused_ = kSaveNew; // the one in focus: it stays so when the list changes
    std::optional<Question> question_;
    std::optional<Typing> typing_; // a session's name on the keyboard
    // SHIFT + the push on a session: a tap renames it, held for a second it deletes it
    DeleteHolds<1> holds_;
    bool holding_ = false; // whether the hold note shows
};
} // namespace app
