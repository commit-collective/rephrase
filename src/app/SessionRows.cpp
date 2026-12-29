#include "app/SessionRows.h"

#include "app/SessionFile.h"
#include "app/Sessions.h"

#include <algorithm>

namespace app
{
namespace
{
constexpr std::size_t kTitlesShown = 2;
}

std::string shownTitles(const std::vector<std::string>& titles)
{
    std::string out;
    for (std::size_t i = 0; i < std::min(titles.size(), kTitlesShown); ++i)
        out += (i == 0 ? "" : ", ") + titles[i];
    return out;
}

std::string moreTitles(const std::vector<std::string>& titles)
{
    return titles.size() > kTitlesShown ? " +" + std::to_string(titles.size() - kTitlesShown) : std::string();
}

gui::project::SessionRow sessionRow(const Sessions& sessions, int number)
{
    gui::project::SessionRow row;
    row.number = sessionFolderName(number);
    row.current = number == sessions.current();
    const auto* info = sessions.info(number);
    if (info == nullptr)
        return row;
    row.named = ! info->name.empty();
    row.name = row.named ? info->name : shownTitles(info->titles);
    if (! row.named)
        row.end = moreTitles(info->titles);
    row.takes = std::to_string(info->takes) + (info->takes == 1 ? " TAKE" : " TAKES");
    return row;
}
} // namespace app
