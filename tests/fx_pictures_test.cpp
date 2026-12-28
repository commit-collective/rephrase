// The FX page's pictures (app/FxPictures.h): that they show what the knobs set, inside the box whatever they are at.
#include "app/FxPictures.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>

namespace
{
using engine::FxType;
using gui::home::FxPicture;
using gui::home::FxSpan;
using gui::home::kFxPicturePx;
int failures = 0;

#define CHECK(cond)                                                                                                    \
    do                                                                                                                 \
    {                                                                                                                  \
        if (! (cond))                                                                                                  \
        {                                                                                                              \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                                \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (false)

constexpr double kBeats = 2; // a second

bool there(const FxSpan& s)
{
    return s.hi > s.lo;
}
float middle(const FxSpan& s)
{
    return 0.5f * (s.lo + s.hi);
}
engine::FxSlot with(FxType type, int knob, int value)
{
    auto s = engine::freshFx(type);
    s.value[static_cast<std::size_t>(knob)] = static_cast<std::int16_t>(value);
    return s;
}

// A picture's column at a share of its width
FxSpan column(const gui::home::FxLayer& layer, float at)
{
    return layer[static_cast<std::size_t>(std::lround(at * kFxPicturePx))];
}

// An echo every half beat of the four shown, each lower than the last, and from side to side with PING-PONG
void echoes()
{
    auto s = with(FxType::Echo, 0, 3);
    const auto p = app::fxPicture(s, kBeats);
    CHECK(p.parts == 4 && there(p.back[0]) && ! there(p.front[0]));
    CHECK(there(column(p.front, 0.125f)) && there(column(p.front, 0.25f)) && there(column(p.front, 0.375f)) &&
          ! there(column(p.front, 0.1875f)));
    CHECK(column(p.front, 0.25f).hi < column(p.front, 0.125f).hi &&
          column(p.front, 0.375f).hi < column(p.front, 0.25f).hi);
    s.value[3] = 100;
    const auto side = app::fxPicture(s, kBeats);
    CHECK(column(side.front, 0.125f).hi > 0.7f && column(side.front, 0.125f).lo == 0.5f);
    CHECK(column(side.front, 0.25f).hi == 0.5f && column(side.front, 0.25f).lo < 0.4f);
    s.value[engine::kFxAmount] = 0;
    CHECK(! there(column(app::fxPicture(s, kBeats).front, 0.125f)));
}

void tails()
{
    const auto longest = [](int decay)
    {
        const auto p = app::fxPicture(with(FxType::Reverb, 0, decay), kBeats);
        return std::count_if(p.front.begin(), p.front.end(), there);
    };
    CHECK(longest(10) > 5 && longest(50) > longest(10) && longest(100) > longest(50));
    const auto late = app::fxPicture(with(FxType::Reverb, 2, 100), kBeats);
    CHECK(! there(late.front[3]) && there(late.front[6]));
}

// Down on the beat and back up. The marker is where the beat is.
void ducks()
{
    const auto s = engine::freshFx(FxType::Ducker); // one beat, all the way
    const auto p = app::fxPicture(s, kBeats);
    const auto least = std::min_element(p.front.begin(), p.front.end(),
                                        [](const auto& a, const auto& b) { return middle(a) < middle(b); });
    CHECK(least - p.front.begin() < 4 && middle(*least) < 0.35f);
    CHECK(middle(p.front[kFxPicturePx - 1]) > 0.9f);
    app::FxPictures pictures;
    gui::home::FxTile tile;
    pictures.show(tile, 0, s, {2.25, kBeats, 0.016});
    CHECK(std::fabs(tile.marker - 0.25f) < 1e-4f && ! tile.empty);
    pictures.show(tile, 0, engine::freshFx(FxType::Drive), {2.25, kBeats, 0.016});
    CHECK(tile.marker < 0 && tile.name == "DRIVE");
    pictures.show(tile, 0, {}, {2.25, kBeats, 0.016});
    CHECK(tile.empty && ! there(tile.picture.front[0]));
}

// A flanger over 8 beats at 2 a second goes round in 4 seconds
void sweeps()
{
    app::FxPictures pictures;
    gui::home::FxTile tile;
    for (int i = 0; i < 100; ++i)
        pictures.show(tile, 1, engine::freshFx(FxType::Flanger), {0, kBeats, 0.01});
    CHECK(std::fabs(tile.marker - 0.25f) < 1e-3f);
}

void curves()
{
    const auto flat = app::fxPicture(engine::freshFx(FxType::Eq), kBeats);
    for (const auto& c : flat.front)
        CHECK(std::fabs(middle(c) - flat.base) < 0.01f);
    const auto cut = app::fxPicture(with(FxType::Eq, 0, -30), kBeats);
    CHECK(middle(column(cut.front, 0.02f)) < 0.1f && std::fabs(middle(column(cut.front, 0.98f)) - cut.base) < 0.02f);
    // Quiet comes out louder and loud quieter
    const auto comp = app::fxPicture(engine::freshFx(FxType::Compressor), kBeats);
    CHECK(middle(column(comp.front, 0.3f)) > middle(column(comp.back, 0.3f)) &&
          middle(column(comp.front, 0.98f)) < middle(column(comp.back, 0.98f)));
}

void inside()
{
    std::mt19937 random(7);
    for (int t = 0; t < static_cast<int>(FxType::Count); ++t)
        for (int n = 0; n < 300; ++n)
        {
            auto s = engine::freshFx(static_cast<FxType>(t));
            for (std::size_t k = 0; k < s.value.size(); ++k)
            {
                const auto& p = engine::fxDef(s.type).params[k];
                const int at = std::uniform_int_distribution<int>(0, 3)(random);
                s.value[k] =
                    static_cast<std::int16_t>(at == 0   ? p.min
                                              : at == 1 ? p.max
                                                        : std::uniform_int_distribution<int>(p.min, p.max)(random));
            }
            const auto p = app::fxPicture(s, n % 2 == 0 ? 0.5 : 4);
            bool good = true, any = false;
            for (const auto* layer : {&p.back, &p.front})
                for (const auto& c : *layer)
                {
                    good = good && c.lo >= 0 && c.hi <= 1 && c.lo <= c.hi; // not a number fails too
                    any = any || there(c);
                }
            CHECK(good);
            CHECK(any == (s.type != FxType::None));
        }
}
} // namespace

int main()
{
    echoes();
    tails();
    ducks();
    sweeps();
    curves();
    inside();
    if (failures == 0)
        std::printf("fx_pictures: all passed\n");
    return failures == 0 ? 0 : 1;
}
