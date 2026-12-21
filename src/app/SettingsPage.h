// The settings page (app/SettingsList.h has the list). HOME held for half a second opens it, and HOME or BACK
// closes it. SHIFT + BACK on it quits to the boot menu. The browse knob does it all: turn to pick a setting, push to
// change it, turn to set it and push to keep it. BACK while changing goes back to the value it had. Changes are written
// to the settings file (rephrase.conf) a moment after the last one, and when the page closes, by the file writer off
// the frame loop. A setting taken at once is handed to the app with takeChanged(). UI thread.
#pragma once

#include "app/FileWriter.h"
#include "app/SettingsList.h"
#include "gui/screens/settings/SettingsView.h"
#include "hal/Controls.h"
#include "hal/Platform.h"

#include <map>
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
    bool quitRequested() const noexcept { return quit_; }
    // A panel event. True when the page took it (it takes all but SHIFT while open).
    bool control(const hal::ControlEvent& e, double nowMs);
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
    const gui::settings::SettingsView& view() const noexcept { return view_; }

private:
    void close();
    void keep(double nowMs);
    void focus(int row);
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
    bool quit_ = false;
    double homeDownMs_ = -1; // HOME held since, -1 when up or already used
    double dirtySinceMs_ = -1;
    bool shift_ = false;
    std::vector<std::size_t> rows_; // the settings on the page, by their place in the list
    std::string editValue_;         // while changing: the value a push keeps
};
} // namespace app
