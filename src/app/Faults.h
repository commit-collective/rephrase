// Faults made on purpose, for the emulator checks: an optional faults.conf in the data folder, read at start. A real
// stick has none, so the binary under test is the one that ships. Every fault is off unless the file sets it.
//
//   write_delay_ms=N     each file write waits N ms first, like a slow stick
//   ui_stall_ms=N        the frame loop stops for N ms...
//   ui_stall_every_ms=M  ...every M ms from one stop's start to the next (default 5000)
#pragma once

#include "app/SettingsList.h"

#include <charconv>
#include <string_view>

namespace app
{
struct Faults
{
    int writeDelayMs = 0;
    int uiStallMs = 0;
    int uiStallEveryMs = 5000;

    bool any() const noexcept { return writeDelayMs > 0 || uiStallMs > 0; }
};

// The faults a file's text sets. A value that is not a whole number from 0 to 60000 leaves the fault as it was.
inline Faults parseFaults(std::string_view text)
{
    Faults f;
    while (! text.empty())
    {
        const auto end = text.find('\n');
        const auto line = parseConfigLine(text.substr(0, end));
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        int value = 0;
        const auto [ptr, ec] = std::from_chars(line.value.data(), line.value.data() + line.value.size(), value);
        if (ec != std::errc{} || ptr != line.value.data() + line.value.size() || value < 0 || value > 60000)
            continue;
        if (line.key == "write_delay_ms")
            f.writeDelayMs = value;
        else if (line.key == "ui_stall_ms")
            f.uiStallMs = value;
        else if (line.key == "ui_stall_every_ms" && value > 0)
            f.uiStallEveryMs = value;
    }
    return f;
}
} // namespace app
