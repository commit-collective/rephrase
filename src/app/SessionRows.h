// What a list shows of a saved session: PROJECT's and the start page's. UI thread.
#pragma once

#include "gui/screens/project/SessionRow.h"

#include <string>
#include <vector>

namespace app
{
class Sessions;

// Session `number`: its number alone until it is read
gui::project::SessionRow sessionRow(const Sessions& sessions, int number);
// The tracks of a session without a name, as a row has them: the first ones, and how many more
std::string shownTitles(const std::vector<std::string>& titles);
std::string moreTitles(const std::vector<std::string>& titles);
} // namespace app
