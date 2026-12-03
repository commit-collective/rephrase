// The MIDI mapping (see MidiMap.h).
#include "midi/MidiMap.h"

#include <algorithm>
#include <charconv>

namespace midi
{
namespace
{
bool number(std::string_view s, int& out)
{
    if (! s.empty() && s.front() == '+')
        s.remove_prefix(1);
    const auto r = std::from_chars(s.data(), s.data() + s.size(), out);
    return r.ec == std::errc {} && r.ptr == s.data() + s.size();
}

std::vector<std::string_view> words(std::string_view line)
{
    std::vector<std::string_view> out;
    std::size_t i = 0;
    while (i < line.size())
    {
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t' || line[i] == '\r'))
            ++i;
        const std::size_t start = i;
        while (i < line.size() && line[i] != ' ' && line[i] != '\t' && line[i] != '\r')
            ++i;
        if (i > start)
            out.push_back(line.substr(start, i - start));
    }
    return out;
}
} // namespace

int MidiMap::Value::of(int arg) const noexcept
{
    return std::clamp(fromArg ? arg + offset : offset, 0, 127);
}

void MidiMap::parse(std::string_view text, std::vector<std::string>& errors)
{
    int lineNumber = 0;
    while (! text.empty())
    {
        const auto nl = text.find('\n');
        std::string_view line = text.substr(0, nl);
        text = nl == std::string_view::npos ? std::string_view {} : text.substr(nl + 1);
        ++lineNumber;
        if (const auto hash = line.find('#'); hash != std::string_view::npos)
            line = line.substr(0, hash);
        const auto w = words(line);
        if (w.empty())
            continue;
        const auto fail = [&](const std::string& why)
        { errors.push_back("line " + std::to_string(lineNumber) + ": " + why); };
        if (w.size() < 3)
        {
            fail("needs an action, a message type and its fields");
            continue;
        }
        Rule r;
        r.action = std::string(w[0]);
        const std::string_view type = w[1];
        int channel = 0, data1 = -1;
        bool hasValue = false, ok = true;
        for (std::size_t i = 2; i < w.size() && ok; ++i)
        {
            const auto eq = w[i].find('=');
            if (eq == std::string_view::npos)
            {
                fail("\"" + std::string(w[i]) + "\" is not key=value");
                ok = false;
                break;
            }
            const auto key = w[i].substr(0, eq), val = w[i].substr(eq + 1);
            if (key == "out")
                r.port = val == "all" ? std::string {} : std::string(val);
            else if (key == "channel")
                ok = number(val, channel) && channel >= 1 && channel <= 16;
            else if (key == "controller" || key == "note")
                ok = number(val, data1) && data1 >= 0 && data1 <= 127;
            else if (key == "value" || key == "velocity" || key == "program")
            {
                hasValue = true;
                if (val.substr(0, 3) == "arg")
                {
                    r.value.fromArg = true;
                    ok = val.size() == 3 || number(val.substr(3), r.value.offset);
                }
                else
                    ok = number(val, r.value.offset);
            }
            else
                ok = false;
            if (! ok)
                fail("cannot read \"" + std::string(w[i]) + "\"");
        }
        if (! ok)
            continue;
        const auto ch = static_cast<std::uint8_t>(channel - 1);
        if (channel == 0 || ! hasValue)
            fail("needs a channel and a value");
        else if (type == "cc" && data1 >= 0)
        {
            r.status = static_cast<std::uint8_t>(0xB0 | ch);
            r.data1 = data1;
            rules_.push_back(r);
        }
        else if (type == "note" && data1 >= 0)
        {
            r.status = static_cast<std::uint8_t>(0x90 | ch);
            r.data1 = data1;
            rules_.push_back(r);
        }
        else if (type == "pc")
        {
            r.status = static_cast<std::uint8_t>(0xC0 | ch);
            rules_.push_back(r);
        }
        else
            fail("\"" + std::string(type) + "\" is not cc, note or pc, or misses its controller or note");
    }
}

void MidiMap::fire(std::string_view action, int arg, std::vector<MappedMessage>& out) const
{
    for (const auto& r : rules_)
    {
        if (r.action != action)
            continue;
        MappedMessage m;
        m.port = r.port;
        m.bytes[0] = r.status;
        if ((r.status & 0xF0) == 0xC0)
        {
            m.bytes[1] = static_cast<std::uint8_t>(r.value.of(arg));
            m.size = 2;
        }
        else
        {
            m.bytes[1] = static_cast<std::uint8_t>(r.data1);
            m.bytes[2] = static_cast<std::uint8_t>(r.value.of(arg));
            m.size = 3;
        }
        out.push_back(std::move(m));
    }
}
} // namespace midi
