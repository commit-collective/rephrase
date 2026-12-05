#include "app/SettingsPage.h"

#include "base/Log.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <unistd.h>

namespace app
{
namespace
{
constexpr double kHoldMs = 1000; // HOME held this long opens the page
constexpr double kSaveMs = 1500; // a change is written this long after the last one

// The whole file, an empty text when there is none yet, or false when it could not be read to its end: a file read
// in part is never the base of a rewrite, which would lose its other lines.
bool readAll(const std::string& path, std::string& out)
{
    out.clear();
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (f == nullptr)
        return errno == ENOENT;
    char chunk[4096];
    for (std::size_t n; (n = std::fread(chunk, 1, sizeof chunk, f)) > 0;)
        out.append(chunk, n);
    const bool ok = std::ferror(f) == 0;
    std::fclose(f);
    return ok;
}
} // namespace

SettingsPage::SettingsPage(const hal::PlatformSettings& settings, std::string file) : file_(std::move(file))
{
    for (const auto& d : settingDefs())
    {
        const auto it = settings.find(d.key);
        values_[d.key] = it != settings.end() ? it->second : d.fallback;
    }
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
        close();
    }
    else if (e.control == C::Selector && e.kind == K::Turn)
        focus(view_.focus + e.value);
    else if (e.control == C::Knob1 && e.kind == K::Turn)
        step(view_.focus, e.value, nowMs);
    return true;
}

void SettingsPage::touch(int x, int y, double nowMs)
{
    const int row = gui::settings::rowAt(view_, x, y);
    if (row < 0)
        return;
    if (row == view_.focus && gui::settings::onValue(x))
        step(row, 1, nowMs);
    focus(row);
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
}

void SettingsPage::flush()
{
    if (dirtySinceMs_ >= 0)
        save();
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

void SettingsPage::step(int row, int steps, double nowMs)
{
    const auto defs = settingDefs();
    if (row < 0 || row >= static_cast<int>(defs.size()))
        return;
    const auto& d = defs[static_cast<std::size_t>(row)];
    auto& v = values_[d.key];
    const std::string next = stepSetting(d, v, shift_ ? steps * 4 : steps);
    if (next == v)
        return;
    v = next;
    edited_[d.key] = true;
    if (! d.atStart)
        changed_.push_back(d.key);
    APP_LOG_INFO("app", "SETTING %s=%s", d.key, v.c_str());
    dirtySinceMs_ = nowMs;
    fill();
}

void SettingsPage::fill()
{
    const auto defs = settingDefs();
    view_.rows.resize(defs.size());
    for (std::size_t i = 0; i < defs.size(); ++i)
    {
        auto& r = view_.rows[i];
        const auto& d = defs[i];
        r.label = d.label;
        r.description = d.description;
        r.value = settingText(d, value(d.key));
        r.atStart = d.atStart;
        r.changed = edited_.count(d.key) != 0;
    }
}

// The file with every edited setting set: temporary file, flushed to the stick, then renamed over the old one.
void SettingsPage::save()
{
    dirtySinceMs_ = -1;
    if (file_.empty())
        return;
    std::string text;
    if (! readAll(file_, text))
    {
        view_.note = "NOT SAVED: THE FILE COULD NOT BE READ";
        APP_LOG_WARN("app", "SETTINGS not saved: %s could not be read", file_.c_str());
        return;
    }
    for (const auto& [key, edited] : edited_)
        if (edited)
            text = setConfigLine(text, key, value(key));
    const std::string temp = file_ + ".new";
    std::FILE* f = std::fopen(temp.c_str(), "wb");
    bool ok = f != nullptr && std::fwrite(text.data(), 1, text.size(), f) == text.size();
    if (f != nullptr)
    {
        ok = std::fflush(f) == 0 && ok;
        ok = ::fsync(fileno(f)) == 0 && ok;
        ok = std::fclose(f) == 0 && ok;
    }
    if (ok && std::rename(temp.c_str(), file_.c_str()) == 0)
    {
        ::sync();
        view_.note.clear();
        APP_LOG_INFO("app", "SETTINGS saved to %s", file_.c_str());
        return;
    }
    view_.note = "NOT SAVED: ";
    view_.note += std::strerror(errno);
    APP_LOG_WARN("app", "SETTINGS not saved to %s: %s", file_.c_str(), std::strerror(errno));
}
} // namespace app
