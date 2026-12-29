// The settings page (app/SettingsList.h has the list). HOME held for half a second opens it. HOME and BACK go
// through the navigator (app/Navigator.h), which closes it. The browse knob does it all: turn to pick a setting, push
// to change it, turn to set it and push to keep it. BACK while changing goes back to the value it had. A touch opens a
// group, picks a setting, or sets one of its choices at once. CONTROLS, the last group, lists the pages and the
// shortcuts (app/ControlsList.h): the knob goes through the pages, then scrolls the shortcuts. A push or a touch opens
// a page, handed to the navigator with takePage(). Changes are written to the settings file (rephrase.conf) a moment
// after the last one, and when the page closes, by the file writer off the frame loop. A setting taken at once is
// handed to the app with takeChanged(). UI thread.
#pragma once

#include "app/FileWriter.h"
#include "app/Pages.h"
#include "app/SettingsList.h"
#include "gui/screens/settings/SettingsView.h"
#include "hal/Controls.h"
#include "hal/Platform.h"

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace app
{
class SettingsPage
{
public:
    // `settings` holds what the command line, the environment and the file set. `file` is where changes go.
    SettingsPage(const hal::PlatformSettings& settings, std::string file, FileWriter& writer);

    bool isOpen() const noexcept { return open_; }
    void open();
    void showControls(); // its list of the pages and the shortcuts
    void close();
    // A panel event. True when the page took it: while open, all but SHIFT, HOME and a BACK that cancels nothing.
    bool control(const hal::ControlEvent& e, double nowMs);
    void touch(int x, int y, double nowMs);
    void drag(int y); // the finger that touched moved: the shortcuts follow it
    // Panel events were lost: SHIFT and HOME count as released.
    void inputLost() noexcept
    {
        shift_ = false;
        homeDownMs_ = -1;
    }
    // Opens on a held HOME, and saves a while after the last change.
    void frame(double nowMs);

    const std::string& value(const std::string& key) const;
    // A value the app changed itself, shown as it is now but not written: the input monitor follows the modes.
    void set(const std::string& key, const std::string& value);
    // Writes a change still waiting and waits for every file write: before quitting or a standby. The first that
    // failed, empty when all were written.
    std::string flush();
    // The keys changed since the last call that are taken at once.
    std::vector<std::string> takeChanged() { return std::exchange(changed_, {}); }
    // The page picked in CONTROLS since the last call
    std::optional<Page> takePage() { return std::exchange(picked_, std::nullopt); }
    const gui::settings::SettingsView& view() const noexcept { return view_; }

private:
    void keep(const std::string& value, double nowMs);
    void stopEditing();
    void focus(int row);
    int pageFocused() const noexcept; // of CONTROLS' pages, -1 on none
    void pickPage();
    const SettingDef* focused() const;
    void fill();
    void save();
    std::string noteResults(); // the first failure, empty when none

    std::map<std::string, std::string> values_;
    std::map<std::string, bool> edited_;
    std::string file_;
    FileWriter& writer_;
    std::vector<std::string> changed_;
    gui::settings::SettingsView view_;
    bool open_ = false;
    double homeDownMs_ = -1; // HOME held since, -1 when up or already used
    double dirtySinceMs_ = -1;
    bool shift_ = false;
    std::vector<std::size_t> rows_; // the settings on the page, by their place in the list
    std::string editValue_;         // while changing: the value a push keeps
    std::optional<Page> picked_;
    int dragY_ = -1, dragFocus_ = 0; // the finger on the shortcuts: where it touched, and the focus then
};
} // namespace app
