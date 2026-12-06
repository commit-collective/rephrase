#include "app/SettingsPage.h"

#include "base/Log.h"

#include <algorithm>

namespace app
{
namespace
{
constexpr double kHoldMs = 500; // HOME held this long opens the page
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
            rows_.push_back(i);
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
    if (e.control == C::Home)
    {
        if (e.kind == K::Press)
        {
            if (open_)
            {
                close();
                homeDownMs_ = -1;
                return true;
            }
            homeDownMs_ = nowMs;
        }
        else if (e.kind == K::Release)
            homeDownMs_ = -1;
        return open_;
    }
    if (! open_)
        return false;
    if (e.control == C::Back && e.kind == K::Press)
    {
        if (shift_)
            return false; // SHIFT + BACK still quits
        if (view_.editing) // cancelled: the value it had
        {
            view_.editing = false;
            fill();
        }
        else
            close();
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
            keep(nowMs);
        else if (const auto* d = focused())
        {
            view_.editing = true;
            editValue_ = value(d->key);
            fill();
        }
    }
    return true;
}

void SettingsPage::frame(double nowMs)
{
    if (! open_ && homeDownMs_ >= 0 && nowMs - homeDownMs_ >= kHoldMs)
    {
        open_ = true;
        homeDownMs_ = -1;
        APP_LOG_INFO("app", "SETTINGS open");
    }
    if (dirtySinceMs_ >= 0 && nowMs - dirtySinceMs_ >= kSaveMs)
        save();
    (void) noteResults();
}

std::string SettingsPage::flush()
{
    if (dirtySinceMs_ >= 0)
        save();
    const std::string failed = writer_.flush(); // a failure seen earlier counts until a write of it succeeds
    (void) noteResults();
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

void SettingsPage::close()
{
    open_ = false;
    view_.editing = false; // a change not kept is dropped
    fill();
    if (dirtySinceMs_ >= 0)
        save();
    APP_LOG_INFO("app", "SETTINGS closed");
}

void SettingsPage::focus(int row)
{
    const int count = static_cast<int>(view_.rows.size());
    view_.focus = std::clamp(row, 0, std::max(count - 1, 0));
    if (view_.focus < view_.top)
        view_.top = view_.focus;
    else if (view_.focus >= view_.top + gui::settings::kVisibleRows)
        view_.top = view_.focus - gui::settings::kVisibleRows + 1;
}

const SettingDef* SettingsPage::focused() const
{
    const auto defs = settingDefs();
    if (view_.focus < 0 || view_.focus >= static_cast<int>(rows_.size()))
        return nullptr;
    return &defs[rows_[static_cast<std::size_t>(view_.focus)]];
}

// The value set with the browse knob, kept with a push
void SettingsPage::keep(double nowMs)
{
    view_.editing = false;
    const auto* d = focused();
    if (d == nullptr || editValue_ == value(d->key))
    {
        fill();
        return;
    }
    values_[d->key] = editValue_;
    edited_[d->key] = true;
    if (! d->atStart)
        changed_.push_back(d->key);
    APP_LOG_INFO("app", "SETTING %s=%s", d->key, editValue_.c_str());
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
        r.value = settingText(d, editing ? editValue_ : value(d.key));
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
