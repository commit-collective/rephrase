#include "app/Navigator.h"

#include "app/Home.h"
#include "app/ProjectPage.h"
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
    return p;
}

bool Navigator::control(const hal::ControlEvent& e)
{
    using K = hal::ControlEvent::Kind;
    using C = hal::Control;
    const bool press = e.kind == K::Press;
    if (e.control == C::Shift)
    {
        shift_ = press || (shift_ && e.kind != K::Release);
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
        back();
        return true;
    }
    if (e.control == C::ExtProject && press)
    {
        if (project_.isOpen())
            back();
        else
            project_.open();
        return true;
    }
    return project_.control(e);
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
    Page under = p;
    if (p.kind == PageKind::Settings || p.kind == PageKind::Project)
        under.kind = home_.page().kind; // PHONES stays as it was under the page
    home_.show(under);
}
} // namespace app
