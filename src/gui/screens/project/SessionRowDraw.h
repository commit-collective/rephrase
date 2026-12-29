// A saved session's row, drawn the same on PROJECT and on the start page.
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/project/SessionRow.h"

namespace gui::project
{
void sessionRow(DrawList& dl, const SessionRow& s, const RectF& r, bool focus, const UiContext& ctx);
} // namespace gui::project
