#include "app/Navigator.h"

#include "app/Home.h"
#include "app/LibraryPage.h"
#include "app/ProjectPage.h"
#include "app/SettingsPage.h"
#include "app/SnapshotsPage.h"
#include "gui/screens/home/HomeLayout.h"

namespace app
{
Page Navigator::current() const
{
    Page p = home_.page();
    if (settings_.isOpen())
        p.kind = PageKind::Settings;
    else if (project_.isOpen())
        p.kind = PageKind::Project;
    else if (snapshots_.isOpen())
        p.kind = PageKind::SnapshotTable;
    else if (library_.isOpen())
        p.kind = PageKind::Library;
    return p;
}

void Navigator::inputLost() noexcept
{
    shift_ = false;
    project_.cancelHold();
}

void Navigator::lamps(surface::LampFrame& f) const
{
    using C = hal::Control;
    using M = surface::LampMode;
    const PageKind shown = current().kind;
    if (overHome(shown)) // Home's page is still open under this one, out of sight
    {
        for (const C key : {C::PadModeSlice, C::PadModeHotSlice, C::PadModeScale, C::FxSelect})
            f[key] = {};
        if (! home_.arranging())
            f[C::Pattern] = {};
        if (! shift_) // with SHIFT they are the step keys' page
            for (const C key : {C::Bar1, C::Bar2, C::Bar3, C::Bar4})
                f[key] = {};
    }
    f[C::ExtProject] = {shown == PageKind::Project ? M::On : M::Off, surface::lampcolour::white};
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
        if (shift_)
            open({PageKind::Start});
        else
            home();
        return true;
    }
    if (e.control == C::Back && press && ! shift_)
    {
        if (! project_.dismiss(nowMs) && ! library_.back()) // a question, the keyboard or a folder first
            back();
        return true;
    }
    if (e.control == C::ExtProject && press)
    {
        toggle(PageKind::Project);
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
    if (e.control == C::FxSelect && press && ! shift_)
    {
        toggle(PageKind::Fx);
        return true;
    }
    if (e.control == C::Pattern && press && ! shift_)
    {
        toggle(PageKind::Arranger);
        return true;
    }
    // A layout or the mode picked under PROJECT, the snapshots or LIBRARY is shown, not left out of sight
    if (press && ! shift_ && overHome(current().kind))
    {
        if (e.control >= C::Bar1 && e.control <= C::Bar4)
        {
            open({PageKind::Layout, static_cast<int>(e.control) - static_cast<int>(C::Bar1), false});
            return true;
        }
        if (e.control == C::LiveSampling) // Home does the rest
            show({PageKind::Layout, home_.page().layout});
    }
    if (e.control == C::SelectorPush && press && ! shift_ && picksTrack())
    {
        open({PageKind::Library});
        return true;
    }
    return project_.control(e, shift_, nowMs) || snapshots_.control(e, shift_, nowMs) || library_.control(e, shift_);
}

// SAMPLING with INPUT on LIBRARY, where the push of the browse knob picks the track
bool Navigator::picksTrack() const
{
    const Page p = current();
    return p.kind == PageKind::Layout && p.sampling && home_.fromLibrary();
}

// The start page's cards, SAMPLING's waveform with no track from LIBRARY yet, and SNAPSHOTS over view B's step keys,
// which opens the table of them all
bool Navigator::touch(int x, int y)
{
    if (const auto card = gui::home::startCardAt(gui::home::frameOf(home_.view()), x, y))
    {
        using Card = gui::home::StartCard;
        if (*card == Card::Sampling)
            open({PageKind::Layout, 0, true});
        else if (*card == Card::Sessions)
            open({PageKind::Project});
        else if (*card == Card::View)
            home();
        else
            open({PageKind::Settings});
        if (*card == Card::Controls)
            settings_.showControls();
        return true;
    }
    if (picksTrack() && home_.listedKey().id == 0 && gui::home::kCaptureWave.holds(x, y))
    {
        open({PageKind::Library});
        return true;
    }
    if (gui::home::frameOf(home_.view()) != gui::home::Frame::Pads || ! gui::home::kSnapshotsName.holds(x, y))
        return false;
    toggle(PageKind::SnapshotTable);
    return true;
}

// A page's key: it opens the page over the layout, or shows the layout again, whatever was shown before the page.
// SAMPLING is left like any other page, and BACK returns to it.
void Navigator::toggle(PageKind kind)
{
    show({current().kind == kind ? PageKind::Layout : kind, home_.page().layout});
}

void Navigator::open(const Page& p)
{
    const Page under = home_.page();
    if (p.kind != PageKind::Layout)
        return show({p.kind, under.layout});
    show({p.kind, p.sampling ? under.layout : p.layout, p.sampling});
    if (! p.sampling)
        home_.pickLayout(p.layout); // as its key
}

// The layout picked last with nothing over it, and no way back
void Navigator::home()
{
    open({PageKind::Layout, home_.page().layout, false});
    history_.home(current());
}

void Navigator::frame()
{
    const PageKind shown = current().kind;
    if (home_.takeSessionChange() && (shown == PageKind::Project || shown == PageKind::Start)) // their job is done
        home();
    if (library_.takeLoaded()) // on to take from it
        open({PageKind::Layout, 0, true});
    history_.seen(current());
}

void Navigator::back()
{
    history_.seen(current()); // a page opened since the last frame counts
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
    if (p.kind == PageKind::SnapshotTable)
        snapshots_.open();
    else
        snapshots_.close();
    if (p.kind == PageKind::Library)
        library_.open();
    else
        library_.close();
    Page under = p;
    if (overHome(p.kind))
        under.kind = home_.page().kind; // Home's page stays as it was under this one
    home_.show(under);
}
} // namespace app
