#include "app/TakeName.h"

#include <algorithm>
#include <cmath>

namespace app
{
std::string takeName(std::string_view pattern, const TakeFields& f)
{
    std::string out;
    for (std::size_t i = 0; i < pattern.size();)
    {
        const auto field = [&](std::string_view name)
        {
            if (pattern.compare(i, name.size(), name) != 0)
                return false;
            i += name.size();
            return true;
        };
        const auto put = [&]
        {
            if (field("{title}"))
                out += f.title.empty() ? std::string_view{"take"} : f.title;
            else if (field("{bpm}"))
                out += std::to_string(std::lround(f.bpm));
            else if (field("{len}"))
                out += std::to_string(f.beats) + "beat";
            else if (field("{n}"))
                out += std::to_string(f.n);
            else if (field("{deck}"))
                out += std::to_string(f.deck);
            else if (field("{id}"))
                out += std::to_string(f.id);
            else if (field("{drive}"))
                out += std::to_string(f.drive);
            else
                return false;
            return true;
        };
        if (pattern[i] != '{' || ! put())
            out += pattern[i++];
    }
    for (char& c : out)
        if (std::string_view{"/\\:*?\"<>|"}.find(c) != std::string_view::npos || static_cast<unsigned char>(c) < 0x20)
            c = '-';
    if (out.size() > kLongestTakeName)
    {
        std::size_t end = kLongestTakeName;
        while (end > 0 && (static_cast<unsigned char>(out[end]) & 0xC0) == 0x80) // not inside a character
            --end;
        out.resize(end);
    }
    return out;
}

std::string titleOf(std::string_view name, std::string_view pattern)
{
    constexpr std::string_view kTitle = "{title}";
    const auto title = pattern.find(kTitle);
    if (title == std::string_view::npos)
        return std::string(name);
    const auto after = pattern.substr(title + kTitle.size());
    const auto isDigit = [](char c) { return c >= '0' && c <= '9'; };
    for (auto fields = std::count(after.begin(), after.end(), '{'); fields > 0; --fields)
    {
        const auto space = name.rfind(' ');
        if (space == std::string_view::npos || space == 0)
            break;
        const auto word = name.substr(space);
        if (std::none_of(word.begin(), word.end(), isDigit)) // renamed, or cut to its longest
            break;
        name = name.substr(0, space);
    }
    return std::string(name);
}
} // namespace app
