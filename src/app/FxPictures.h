// The FX page's pictures: what each effect does to a sound, from its knobs, in one box for all of them. The curves are
// the engine's own (engine/FxShapes.h). A picture is drawn again only when a knob or the tempo changes. Its marker
// moves every frame. Plain code, tested on the host (tests/fx_pictures_test.cpp).
#pragma once

#include "engine/Effects.h"
#include "gui/screens/home/HomeView.h"

#include <array>
#include <cstddef>

namespace app
{
// What one effect does, at a tempo in beats a second
gui::home::FxPicture fxPicture(const engine::FxSlot& s, double beatsPerSecond);

// The master's beats as the pictures need them
struct FxNow
{
    double beat = 0;           // the place in its bar, 0 to 4
    double beatsPerSecond = 2; // 120 BPM until there is a tempo
    double seconds = 0;        // since the last frame
};

class FxPictures
{
public:
    // The tile's effect, its picture and its marker. The marker of a ducker is on the beat. A sweep's shows its speed:
    // the engine's sweep starts with the effect, so its exact place is not known here.
    void show(gui::home::FxTile& tile, std::size_t at, const engine::FxSlot& s, const FxNow& now);

private:
    struct Drawn
    {
        engine::FxSlot slot;
        double beatsPerSecond = 0;
        double phase = 0; // the sweep's place, 0 to 1
        gui::home::FxPicture picture;
    };
    std::array<Drawn, gui::home::kFxTiles> drawn_{};
};
} // namespace app
