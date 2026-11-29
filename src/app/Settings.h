// Program settings: key=value pairs from the command line, the environment and the settings file, in that order of
// precedence. The same map is handed to the platform (hal::PlatformSettings).
//
//   app-template [--<key>=<value> | <key>=<value>] …
//
// Environment: <PREFIX>_<KEY>=value is the setting <key>. Started by the boot menu (github.com/freesp16/bootmenu,
// docs/apps.md) the prefix is the one the menu makes of the app's id (BOOTMENU_APP_ID: "app-template" →
// APP_TEMPLATE_), and the menu exports the key=value lines of <stick>/<id>.conf with it. Without the menu the prefix
// comes from the program's name.
// Settings file: <data>/<name>.conf (the unit: /root/data/<id>/app-template.conf), one key=value per line, '#' starts
// a comment.
#pragma once

#include "base/Result.h"
#include "hal/Platform.h"

#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace app
{
// Parses argv (without argv[0]). "--help" sets the key "help".
base::Result<hal::PlatformSettings> parseCommandLine(std::span<const char* const> args);
// Merges a key=value file under `settings` (existing keys are kept). A missing file is not an error.
base::Result<void> mergeConfigFile(const std::string& path, hal::PlatformSettings& settings);
// Parses one key=value text (a config file's contents) into `out`, keeping keys already present.
void mergeConfigText(std::string_view text, hal::PlatformSettings& out);
// The environment prefix of an app id, as the boot menu makes it: upper case, every other character '_', then '_'.
std::string environmentPrefix(std::string_view appId);
// Merges the `prefix`ed (name, value) pairs under `out` as lower-case keys (existing keys are kept).
void mergeEnvironment(std::span<const std::pair<std::string, std::string>> vars, std::string_view prefix,
                      hal::PlatformSettings& out);

// Lookups with a default.
std::string get(const hal::PlatformSettings& s, const std::string& key, std::string fallback = {});
double getNumber(const hal::PlatformSettings& s, const std::string& key, double fallback);

const char* usage() noexcept;
} // namespace app
