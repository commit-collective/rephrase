// Thread roles (freesp16 v2 base/threads/Role.h, the template's subset). Every long-lived thread of the program has
// one; the platform's ThreadMap says what scheduling each role gets on that platform, and base::threads::spawn applies
// it before the thread does any work.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace base::threads
{
enum class Role : std::uint8_t
{
    Ui,      // the frame loop: input, the screens, drawing (GLES2 submit or the soft raster), lamps
    Audio,   // the codecs' period loop. Runs the engine
    MidiIn,  // one per MIDI input: read, parse, play
    MidiOut, // the MIDI clock and the beats sent in time with MAIN (app/MidiSync)
    Panel,   // the unit's panel link (the pads' fast path)
    Strip,   // touch strip reader
    Link,    // Pro DJ Link: the sockets and the decks' state. Never real-time
    Files,   // files written off the frame loop (app/FileWriter) and the log (LogWriter). Never real-time
    Tracks,  // stretches of the players' tracks read for takes (app/TrackReader). Never real-time
    Stems,   // takes split by a computer on the network (app/StemSplitter). Never real-time
    Count
};

inline constexpr std::size_t kRoleCount = static_cast<std::size_t>(Role::Count);

inline constexpr std::array<std::string_view, kRoleCount> kRoleNames{"ui",    "audio", "midi_in", "midi_out", "panel",
                                                                     "strip", "link",  "files",   "tracks",   "stems"};

constexpr std::string_view roleName(Role r) noexcept
{
    return kRoleNames[static_cast<std::size_t>(r)];
}

constexpr std::optional<Role> roleFromName(std::string_view name) noexcept
{
    for (std::size_t i = 0; i < kRoleCount; ++i)
        if (kRoleNames[i] == name)
            return static_cast<Role>(i);
    return std::nullopt;
}

// Roles whose threads run DSP: denormals are flushed to zero on them.
constexpr bool runsDsp(Role r) noexcept
{
    return r == Role::Audio;
}
} // namespace base::threads
