#include "app/Navigator.h"

#include "app/Home.h"
#include "app/ProjectPage.h"
#include "app/ScenePage.h"
#include "app/SettingsPage.h"

namespace app
{
Page Navigator::current() const
{
    Page p = home_.page();
    if (settings_.isOpen())
        p.kind = PageKind::Settings;
    else if (project_.isOpen())
        p.kind = PageKind::Project;
    else if (scene_.isOpen())
        p.kind = PageKind::Scene;
    return p;
}

void Navigator::inputLost() noexcept
{
    shift_ = false;
    project_.cancelHold();
}

bool Navigator::control(const hal::ControlEvent& e, double nowMs)
{
    using K = hal::ControlEvent::Kind;
    using C = hal::Control;
    const bool press = e.kind == K::Press;
    if (e.control == C::Shift)
    {
        shift_ = press || (shift_ && e.kind != K::Release);
        if (! shift_)
            project_.endHold(nowMs);
        return false;
    }
    if (e.control == C::Home && press)
    {
        show({PageKind::Layout, home_.page().layout, home_.page().sampling});
        history_.home(current());
        return true;
    }
    if (e.control == C::Back && press && ! shift_)
    {
        if (! project_.dismiss(nowMs)) // its question or its keyboard first
            back();
        return true;
    }
    if (e.control == C::ExtProject && press)
    {
        toggle(PageKind::Project);
        return true;
    }
    if (e.control == C::Scene && press)
    {
        toggle(PageKind::Scene);
        return true;
    }
    if (e.control == C::PadModeSlice && press)
    {
        toggle(PageKind::Slice);
        return true;
    }
    if (e.control == C::PadModeHotSlice && press && ! shift_)
    {
        toggle(PageKind::Groove);
        return true;
    }
    if (e.control == C::PadModeScale && press)
    {
        toggle(PageKind::Stems);
        return true;
    }
    if (e.control == C::StripMode && press && ! shift_)
    {
        toggle(PageKind::Loop);
        return true;
    }
    if (e.control == C::FxSelect && press && ! shift_)
    {
        toggle(PageKind::Fx);
        return true;
    }
    return project_.control(e, shift_, nowMs) || scene_.control(e, shift_, nowMs);
}

// A page's key: it opens the page, over the layout, or goes back from it
void Navigator::toggle(PageKind kind)
{
    if (current().kind == kind)
        back();
    else
        show({kind, home_.page().layout, home_.page().sampling});
}

void Navigator::back()
{
    frame(); // a page opened since the last frame counts
    if (const auto p = history_.back())
        show(*p);
}

void Navigator::show(const Page& p)
{
    if (p.kind == PageKind::Settings)
        settings_.open();
    else
        settings_.close();
    if (p.kind == PageKind::Project)
        project_.open();
    else
        project_.close();
    if (p.kind == PageKind::Scene)
        scene_.open();
    else
        scene_.close();
    Page under = p;
    if (overHome(p.kind))
        under.kind = home_.page().kind; // Home's page stays as it was under this one
    home_.show(under);
}
} // namespace app
