#include "app/SettingsPage.h"

#include "app/ControlsList.h"
#include "base/Log.h"

#include <algorithm>
#include <cmath>

namespace app
{
namespace
{
constexpr double kHoldMs = 500;  // HOME held this long opens the page
constexpr double kSaveMs = 1500; // a change is written this long after the last one

} // namespace

SettingsPage::SettingsPage(const hal::PlatformSettings& settings, std::string file, FileWriter& writer)
    : file_(std::move(file)), writer_(writer)
{
    for (const auto& d : settingDefs())
        values_[d.key] = settingOf(settings, d.key);
    const auto defs = settingDefs();
    for (std::size_t i = 0; i < defs.size(); ++i)
        if (defs[i].onPage)
        {
            if (rows_.empty() || defs[rows_.back()].group != defs[i].group)
                view_.groups.push_back({settingGroupName(defs[i].group), static_cast<int>(rows_.size()), 0,
                                        defs[i].group == SettingGroup::System});
            ++view_.groups.back().count;
            rows_.push_back(i);
        }
    view_.controls = {kPageLinks, kShortcuts};
    view_.groups.push_back({"CONTROLS", static_cast<int>(rows_.size()),
                            static_cast<int>(kPageLinks.size()) + gui::settings::lastTop(kShortcuts) + 1, false, true});
    const auto slash = file_.rfind('/');
    view_.file = slash == std::string::npos ? file_ : file_.substr(slash + 1);
    fill();
}

const std::string& SettingsPage::value(const std::string& key) const
{
    static const std::string none;
    const auto it = values_.find(key);
    return it != values_.end() ? it->second : none;
}

bool SettingsPage::control(const hal::ControlEvent& e, double nowMs)
{
    using K = hal::ControlEvent::Kind;
    using C = hal::Control;
    if (e.control == C::Shift)
    {
        shift_ = e.kind == K::Press || (shift_ && e.kind != K::Release);
        return false;
    }
    if (e.control == C::Home) // held, it opens the page. The navigator closes it (app/Navigator.h).
    {
        if (e.kind == K::Press)
            homeDownMs_ = open_ || shift_ ? -1 : nowMs; // with SHIFT it opens the start page
        else if (e.kind == K::Release)
            homeDownMs_ = -1;
        return false;
    }
    if (! open_)
        return false;
    if (e.control == C::Back && e.kind == K::Press)
    {
        if (shift_ || ! view_.editing) // the navigator's, or SHIFT + BACK quits
            return false;
        stopEditing(); // the value it had
    }
    else if (e.control == C::Selector && e.kind == K::Turn)
    {
        if (! view_.editing)
            focus(view_.focus + e.value);
        else if (const auto* d = focused())
        {
            editValue_ = stepSetting(*d, editValue_, shift_ ? e.value * 4 : e.value);
            fill();
        }
    }
    else if (e.control == C::SelectorPush && e.kind == K::Press)
    {
        if (view_.editing)
            keep(editValue_, nowMs);
        else if (pageFocused() >= 0)
            pickPage();
        else if (const auto* d = focused())
        {
            view_.editing = true;
            editValue_ = value(d->key);
            fill();
        }
    }
    else // the rest plays on under the page
        return e.control == C::Selector || e.control == C::SelectorPush;
    return true;
}

void SettingsPage::touch(int x, int y, double nowMs)
{
    const auto hit = gui::settings::settingsAt(view_, x, y);
    dragY_ = hit.list ? y : -1;
    dragFocus_ = view_.focus;
    if (hit.place >= 0)
    {
        focus(hit.place);
        if (hit.page)
            pickPage();
        return;
    }
    if (hit.group < 0 && hit.row < 0)
        return;
    stopEditing(); // what the knob was setting is dropped, as with BACK
    focus(hit.row >= 0 ? hit.row : view_.groups[static_cast<std::size_t>(hit.group)].first);
    const auto* d = focused();
    if (d == nullptr)
        return;
    if (hit.choice >= 0)
        keep(d->choices[static_cast<std::size_t>(hit.choice)], nowMs);
    else if (hit.step != 0)
        keep(stepSetting(*d, value(d->key), hit.step), nowMs);
}

void SettingsPage::drag(int y)
{
    if (dragY_ < 0)
        return;
    const float rows = static_cast<float>(dragY_ - y) / gui::settings::kShortcutH;
    const int first = static_cast<int>(rows_.size() + kPageLinks.size()); // the shortcuts from their top
    focus(std::max(dragFocus_ + static_cast<int>(std::lround(rows)), first));
}

int SettingsPage::pageFocused() const noexcept
{
    const int at = view_.focus - static_cast<int>(rows_.size());
    return at >= 0 && at < static_cast<int>(kPageLinks.size()) ? at : -1;
}

void SettingsPage::pickPage()
{
    const Page& p = kPageTargets[static_cast<std::size_t>(pageFocused())];
    if (p.kind == PageKind::Settings) // this page: its settings
        focus(0);
    else
        picked_ = p;
}

void SettingsPage::stopEditing()
{
    if (! view_.editing)
        return;
    view_.editing = false;
    fill();
}

void SettingsPage::frame(double nowMs)
{
    if (! open_ && homeDownMs_ >= 0 && nowMs - homeDownMs_ >= kHoldMs)
        open();
    if (dirtySinceMs_ >= 0 && nowMs - dirtySinceMs_ >= kSaveMs)
        save();
    (void)noteResults();
}

std::string SettingsPage::flush()
{
    if (dirtySinceMs_ >= 0)
        save();
    const std::string failed = writer_.flush(); // a failure seen earlier counts until a write of it succeeds
    (void)noteResults();
    return failed;
}

// What became of the writes: the page says when one failed
std::string SettingsPage::noteResults()
{
    std::string failed;
    for (FileWriter::Result r; writer_.popResult(r);)
    {
        if (! r.ok && failed.empty())
            failed = r.path + ": " + r.error;
        if (r.path != file_) // another file: only a failure is said, in the log
        {
            if (! r.ok)
                APP_LOG_WARN("app", "FILE %s not written: %s", r.path.c_str(), r.error.c_str());
            continue;
        }
        if (r.ok)
        {
            view_.note.clear();
            APP_LOG_INFO("app", "SETTINGS saved to %s", file_.c_str());
        }
        else
        {
            view_.note = "NOT SAVED: " + r.error;
            APP_LOG_WARN("app", "SETTINGS not saved to %s: %s", file_.c_str(), r.error.c_str());
        }
    }
    return failed;
}

void SettingsPage::set(const std::string& key, const std::string& value)
{
    if (const auto it = values_.find(key); it != values_.end() && it->second != value)
    {
        it->second = value;
        fill();
    }
}

void SettingsPage::open()
{
    if (open_)
        return;
    open_ = true;
    homeDownMs_ = -1;
    APP_LOG_INFO("app", "SETTINGS open");
}

void SettingsPage::showControls()
{
    stopEditing();
    focus(static_cast<int>(rows_.size())); // after the settings
}

void SettingsPage::close()
{
    if (! open_)
        return;
    open_ = false;
    dragY_ = -1;
    stopEditing(); // a change not kept is dropped
    if (dirtySinceMs_ >= 0)
        save();
    APP_LOG_INFO("app", "SETTINGS closed");
}

void SettingsPage::focus(int row)
{
    const int count = view_.groups.back().first + view_.groups.back().count;
    view_.focus = std::clamp(row, 0, std::max(count - 1, 0));
}

const SettingDef* SettingsPage::focused() const
{
    const auto defs = settingDefs();
    if (view_.focus < 0 || view_.focus >= static_cast<int>(rows_.size()))
        return nullptr;
    return &defs[rows_[static_cast<std::size_t>(view_.focus)]];
}

// A value for the setting in focus: set with the browse knob and kept with a push, or touched
void SettingsPage::keep(const std::string& value, double nowMs)
{
    view_.editing = false;
    const auto* d = focused();
    if (d == nullptr || value == this->value(d->key))
    {
        fill();
        return;
    }
    values_[d->key] = value;
    edited_[d->key] = true;
    if (! d->atStart)
        changed_.push_back(d->key);
    APP_LOG_INFO("app", "SETTING %s=%s", d->key, value.c_str());
    dirtySinceMs_ = nowMs;
    fill();
}

void SettingsPage::fill()
{
    const auto defs = settingDefs();
    view_.rows.resize(rows_.size());
    for (std::size_t i = 0; i < rows_.size(); ++i)
    {
        auto& r = view_.rows[i];
        const auto& d = defs[rows_[i]];
        const bool editing = view_.editing && static_cast<int>(i) == view_.focus;
        r.label = d.label;
        r.description = d.description;
        const std::string& now = editing ? editValue_ : value(d.key);
        r.value = settingText(d, now);
        r.choices.clear();
        r.chosen = -1;
        if (d.kind == SettingDef::Kind::Choice)
            for (std::size_t c = 0; c < d.choices.size(); ++c)
            {
                r.choices.push_back(settingText(d, d.choices[c]));
                if (d.choices[c] == now)
                    r.chosen = static_cast<int>(c);
            }
        r.atStart = d.atStart;
        r.changed = edited_.count(d.key) != 0;
    }
}

// The file with every edited setting set, written by the file writer
void SettingsPage::save()
{
    dirtySinceMs_ = -1;
    if (file_.empty())
        return;
    std::vector<std::pair<std::string, std::string>> keys;
    for (const auto& [key, edited] : edited_)
        if (edited)
            keys.emplace_back(key, value(key));
    writer_.edit(file_, std::move(keys));
}
} // namespace app
