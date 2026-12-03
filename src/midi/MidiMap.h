// The MIDI mapping: what the app's actions send, read from a text file so that nothing about one person's gear sits
// in the code. The app fires actions (a button "play", a knob "enc.1", a named one such as "input.select") with a
// number, and each line of the file that names the action turns it into a message for one output or all of them.
//
//   # a comment
//   <action>  cc     channel=<1-16> controller=<0-127> value=<v>  [out=<port>]
//   <action>  note   channel=<1-16> note=<0-127>       velocity=<v> [out=<port>]
//   <action>  pc     channel=<1-16> program=<v>                     [out=<port>]
//
// A value <v> is a number, or `arg` (the action's number) with an optional +N or -N: `arg-1`, `arg+64`. It is clamped
// to 0-127. <port> is a port's id ("din", "usb-b") or `all`, the default. An action can have several lines.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace midi
{
struct MappedMessage
{
    std::string port; // "" for every output
    std::array<std::uint8_t, 3> bytes {};
    std::uint8_t size = 0;
};

class MidiMap
{
public:
    // Reads a mapping file's text. A line that cannot be read is skipped and described in `errors`.
    void parse(std::string_view text, std::vector<std::string>& errors);
    // The messages `action` with number `arg` sends, appended to `out`.
    void fire(std::string_view action, int arg, std::vector<MappedMessage>& out) const;
    std::size_t size() const noexcept { return rules_.size(); }

private:
    struct Value
    {
        bool fromArg = false;
        int offset = 0; // the number itself when not from the argument
        int of(int arg) const noexcept;
    };
    struct Rule
    {
        std::string action, port;
        std::uint8_t status = 0; // the message type, channel included
        int data1 = 0;           // controller or note (unused for pc)
        Value value;             // the value, velocity or program
    };
    std::vector<Rule> rules_;
};
} // namespace midi
