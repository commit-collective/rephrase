#include "gui/core/FitText.h"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace gui
{
namespace
{
constexpr int kEndWords = 2; // the most words kept at the end of a name: 128 3

bool hasDigit(std::string_view word)
{
    return std::any_of(word.begin(), word.end(), [](char c) { return c >= '0' && c <= '9'; });
}
} // namespace

// Found by halving
std::string fitted(const TextMeasure& measure, TextStyleId style, const std::string& text, float width,
                   std::string_view more)
{
    if (measure(style, text) <= width)
        return text;
    std::vector<std::size_t> cuts; // where each code point starts
    for (std::size_t i = 0; i < text.size(); ++i)
        if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80)
            cuts.push_back(i);
    std::size_t fits = 0, over = cuts.size(); // the first `fits` code points fit, the first `over` do not
    while (over - fits > 1)
    {
        const std::size_t mid = (fits + over) / 2;
        if (measure(style, text.substr(0, cuts[mid]).append(more)) <= width)
            fits = mid;
        else
            over = mid;
    }
    return fits == 0 ? std::string(more) : text.substr(0, cuts[fits]).append(more);
}

std::string fittedEnd(const TextMeasure& measure, TextStyleId style, const std::string& text, float width)
{
    std::size_t start = 0;
    while (start < text.size() && measure(style, std::string_view(text).substr(start)) > width)
        do
            ++start;
        while (start < text.size() && (static_cast<unsigned char>(text[start]) & 0xC0) == 0x80);
    return text.substr(start);
}

std::string fittedName(const TextMeasure& measure, TextStyleId style, const std::string& name, float width)
{
    if (measure(style, name) <= width)
        return name;
    std::size_t end = name.size(); // where the words kept begin, the space before them with them
    for (int i = 0; i < kEndWords; ++i)
    {
        const auto space = end == 0 ? std::string::npos : name.rfind(' ', end - 1);
        if (space == std::string::npos || space == 0 || ! hasDigit(std::string_view(name).substr(space, end - space)) ||
            measure(style, name.substr(space)) > width * 0.5f)
            break;
        end = space;
    }
    const std::string kept = name.substr(end);
    return fitted(measure, style, name.substr(0, end), width - measure(style, kept)) + kept;
}
} // namespace gui
