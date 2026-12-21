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
        toggle(PageKind::Project);
        return true;
    }
    if (e.control == C::Scene && press)
    {
        toggle(PageKind::Scene);
        return true;
    }
    return project_.control(e) || scene_.control(e, shift_);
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
    if (p.kind == PageKind::Settings || p.kind == PageKind::Project || p.kind == PageKind::Scene)
        under.kind = home_.page().kind; // PHONES stays as it was under the page
    home_.show(under);
}
} // namespace app
