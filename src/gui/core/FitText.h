// Text measured, and set to fit a width.
#pragma once

#include "gui/render/DrawList.h"

#include <functional>
#include <initializer_list>
#include <string>
#include <string_view>

namespace gui
{
// Measures text in canvas lpx (backed by the glyph atlas).
using TextMeasure = std::function<float(TextStyleId, std::string_view)>;

// The first of `styles` (largest first) in which `text` fits `maxW` lpx, the last one when none does (or without a
// measure). Large text where there is room, the smaller style before it would leave its box.
inline TextStyleId fitStyle(const TextMeasure& m, std::initializer_list<TextStyleId> styles, std::string_view text,
                            float maxW)
{
    if (m)
        for (const auto s : styles)
            if (m(s, text) <= maxW)
                return s;
    return *(styles.end() - 1);
}

// `text` cut to fit `width`, with `more` after it, on a code point's boundary: the longest start that fits
std::string fitted(const TextMeasure& measure, TextStyleId style, const std::string& text, float width,
                   std::string_view more = "...");
// The end of `text` that fits `width`, on a code point's boundary: what is being typed
std::string fittedEnd(const TextMeasure& measure, TextStyleId style, const std::string& text, float width);
// A take's name cut to fit `width`. The numbers it ends with, its tempo and its count, stay after the cut title while
// they take less than half of the width: two takes of one track are told apart by them.
std::string fittedName(const TextMeasure& measure, TextStyleId style, const std::string& name, float width);
// What shows of `text` in `width` when it scrolls, `ms` after it began: a letter at a time from its start to its end,
// with a pause at each, over and over. All of it when it fits.
std::string scrolled(const TextMeasure& measure, TextStyleId style, const std::string& text, float width, double ms);
} // namespace gui
