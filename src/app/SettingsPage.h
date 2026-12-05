// The settings page (app/SettingsList.h has the list). HOME held for a second opens it, HOME or BACK closes it. The
// browse knob picks a setting, knob 1 changes it, and a touch picks a row or, on its value, changes it. Changes are
// written to the settings file (rephrase.conf) a moment after the last one, and when the page closes, through a
// temporary file and a rename. A setting taken at once is handed to the app with takeChanged(). UI thread.
#pragma once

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
    SettingsPage(const hal::PlatformSettings& settings, std::string file);

    bool isOpen() const noexcept { return open_; }
    // A panel event. True when the page took it (it takes all but SHIFT while open).
    bool control(const hal::ControlEvent& e, double nowMs);
    void touch(int x, int y, double nowMs);
    // Opens on a held HOME, and saves a while after the last change.
    void frame(double nowMs);

    const std::string& value(const std::string& key) const;
    // A value the app changed itself, shown as it is now but not written: the input monitor follows the modes.
    void set(const std::string& key, const std::string& value);
    // Writes a change still waiting: before quitting or a standby.
    void flush();
    // The keys changed since the last call that are taken at once.
    std::vector<std::string> takeChanged() { return std::exchange(changed_, {}); }
    const gui::settings::SettingsView& view() const noexcept { return view_; }

private:
    void close();
    void step(int row, int steps, double nowMs);
    void focus(int row);
    void fill();
    void save();

    std::map<std::string, std::string> values_;
    std::map<std::string, bool> edited_;
    std::string file_;
    std::vector<std::string> changed_;
    gui::settings::SettingsView view_;
    bool open_ = false;
    double homeDownMs_ = -1; // HOME held since, -1 when up or already used
    double dirtySinceMs_ = -1;
    bool shift_ = false;
};
} // namespace app
