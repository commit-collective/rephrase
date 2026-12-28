// SHIFT and a pad held to delete a take (app/DeleteHolds.h): a hold the app cannot see the end of deletes nothing.
#include "app/DeleteHolds.h"
#include "app/HomeCommands.h"
#include "app/PanelInput.h"
#include "base/rt/SpscQueue.h"

#include <cstdio>

namespace
{
int failures = 0;
#define CHECK(x)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (! (x))                                                                                                     \
        {                                                                                                              \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x);                                                   \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (false)

void holds()
{
    app::DeleteHolds h;
    h.press(3, 100);
    CHECK(h.due(1099) == -1);
    CHECK(h.due(1100) == 3);
    CHECK(h.due(5000) == -1); // once

    h.press(3, 100); // released early: a tap
    CHECK(h.held(3));
    CHECK(h.release(3, 600));
    CHECK(! h.held(3) && ! h.release(3, 600));
    CHECK(h.due(5000) == -1);

    h.press(3, 100); // released after a second, before a frame saw it: still a hold
    CHECK(! h.release(3, 1110));
    CHECK(h.due(1110) == 3);

    h.press(3, 100); // what a copy is made from: the one still down, its hold over or not
    CHECK(h.down() == 3);
    CHECK(h.due(1200) == 3 && h.down() == 3);
    CHECK(! h.release(3, 1300) && h.down() == -1);
    h.press(3, 100); // spent on a copy: neither deleted nor a tap
    h.press(5, 150);
    h.release(5, 200);
    CHECK(h.down() == -1);
    h.press(3, 300);
    h.spend(h.down());
    CHECK(h.down() == 3 && h.due(5000) == -1 && ! h.release(3, 5000) && h.down() == -1);
    h.spend(-1);

    h.press(3, 100); // deleted on the release: only after a whole second, and only once
    CHECK(! h.over(3, 1099) && ! h.letGo(3, 1099) && h.down() == -1);
    CHECK(! h.letGo(3, 5000));
    h.press(3, 100);
    CHECK(h.over(3, 9000) && h.down() == 3); // still held: it can be copied
    CHECK(h.letGo(3, 9000) && ! h.letGo(3, 9000) && ! h.held(3));
    h.press(3, 100); // copied late: the release deletes nothing
    h.spend(3);
    CHECK(! h.over(3, 9000) && ! h.letGo(3, 9000));
    h.press(3, 100); // its release may be lost: nothing goes
    h.cancel();
    CHECK(! h.letGo(3, 9000));

    h.press(-1, 0); // not a pad
    h.press(16, 0);
    CHECK(h.due(5000) == -1);
}

// The settings page opened, or panel events were lost while a pad was held: its release may never come
void cancelled()
{
    app::DeleteHolds h;
    h.press(0, 100);
    h.press(7, 200);
    CHECK(h.share(7, 700) == 0.5 && h.share(7, 9000) == 1 && h.share(3, 700) == 0);
    h.cancel();
    CHECK(h.due(5000) == -1);
    h.press(7, 6000); // a new hold after it works again
    CHECK(h.due(7000) == 7);
}
// A panel whose queue holds few events, dropping the newest when full, as the panel's reader thread does
class SmallPanel : public hal::Panel
{
public:
    hal::PanelCaps caps() const noexcept override { return {}; }
    base::Result<void> start(hal::TriggerSink*) override { return {}; }
    void stop() override {}
    bool pop(hal::ControlEvent& out) noexcept override { return queue_.pop(out); }
    long dropped() const noexcept override { return dropped_; }

    void send(hal::Control c, hal::ControlEvent::Kind kind)
    {
        hal::ControlEvent e;
        e.control = c;
        e.kind = kind;
        if (! queue_.push(e))
            ++dropped_;
    }

private:
    base::rt::SpscQueue<hal::ControlEvent, 4> queue_;
    long dropped_ = 0;
};

// SHIFT and a pad pressed, then the queue fills and both releases are lost. Neither press is read in that batch:
// SHIFT + pad would start a hold whose release never comes, and the pad alone would select its take.
void releasesLost()
{
    using K = hal::ControlEvent::Kind;
    using C = hal::Control;
    SmallPanel panel;
    app::DeleteHolds holds;
    bool shift = false;
    long seen = 0;
    int lost = 0;
    engine::TakeInfo playing;
    playing.state = engine::TakeState::Playing;
    app::PadAct act = app::PadAct::Nothing;
    panel.send(C::Shift, K::Press);
    panel.send(C::Pad3, K::Press);
    for (int i = 0; i < 4; ++i)
        panel.send(C::Knob1, K::Turn);
    panel.send(C::Pad3, K::Release);  // lost
    panel.send(C::Shift, K::Release); // lost
    CHECK(panel.dropped() >= 2);

    const auto dispatch = [&](const hal::ControlEvent& e)
    {
        if (e.control == C::Shift)
            shift = e.kind == K::Press;
        else if (e.control == C::Pad3 && e.kind == K::Press)
        {
            act = app::padAct(playing, true, shift);
            if (act == app::PadAct::HoldToDelete)
                holds.press(2, 0);
        }
        else if (e.control == C::Pad3 && e.kind == K::Release)
            holds.release(2, 0);
    };
    app::drainPanel(panel, seen, dispatch,
                    [&](long n)
                    {
                        lost += static_cast<int>(n);
                        holds.cancel();
                        shift = false;
                    });
    CHECK(lost == panel.dropped() && seen == panel.dropped());
    CHECK(! shift);
    CHECK(holds.due(5000) == -1);
    CHECK(act == app::PadAct::Nothing);

    app::drainPanel(panel, seen, dispatch, [&](long) { ++lost; }); // nothing new is lost
    CHECK(lost == panel.dropped());
    panel.send(C::Pad3, K::Press); // the next batch reads presses again
    app::drainPanel(panel, seen, dispatch, [&](long) { ++lost; });
    CHECK(act == app::PadAct::Taken);
}

// SHIFT pressed, its release lost to a full queue, then BACK queued while the app drains it: BACK comes alone, not as
// SHIFT + BACK, which would quit.
void shiftLostBeforeBack()
{
    using K = hal::ControlEvent::Kind;
    using C = hal::Control;
    SmallPanel panel;
    bool shift = false, quit = false, sentBack = false;
    long seen = 0;
    panel.send(C::Shift, K::Press);
    for (int i = 0; i < 4; ++i)
        panel.send(C::Knob1, K::Turn);
    panel.send(C::Shift, K::Release); // lost
    CHECK(panel.dropped() >= 1);
    app::drainPanel(
        panel, seen,
        [&](const hal::ControlEvent& e)
        {
            if (! sentBack) // the panel's thread goes on while the app drains
            {
                panel.send(C::Back, K::Press);
                sentBack = true;
            }
            if (e.control == C::Shift)
                shift = e.kind == K::Press;
            else if (e.control == C::Back && e.kind == K::Press && shift)
                quit = true;
        },
        [&](long) { shift = false; });
    CHECK(sentBack && ! quit);
}
} // namespace

int main()
{
    holds();
    cancelled();
    releasesLost();
    shiftLostBeforeBack();
    if (failures == 0)
        std::printf("delete holds: all passed\n");
    return failures == 0 ? 0 : 1;
}
