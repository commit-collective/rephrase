// What shows while Rephrase starts: the cc. mark is drawn, the name comes out from behind it, and the waves under them
// light one after the other. It only shows that the app is coming, so it ends whenever the app is ready.
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/theme/Theme.h"

namespace gui::start
{
void build(DrawList& dl, const theme::tk::Palette& colours, const TextMeasure& measure, double sinceMs);
} // namespace gui::start
