// An arc's shape (gui/render/ArcShape.h): the right part of the ring, straight ends, soft edges, and a whole ring
// without a seam.
#include "gui/render/ArcShape.h"

#include <cmath>
#include <cstdio>
#include <numbers>

namespace
{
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

constexpr float kMiddle = 50, kRadius = 30, kWidth = 10;

gui::ArcShape arc(float from, float sweep, float width = kWidth, float radius = kRadius)
{
    gui::DrawList list;
    list.arc(kMiddle, kMiddle, radius, width, from, sweep, 0xFFFFFFFFu);
    const auto& c = list.commands()[0];
    return {c, list.curveOf(c), {}};
}
// The cover of the point at an angle, in degrees, 90 up
float at(const gui::ArcShape& a, float degrees, float away = kRadius)
{
    const float r = degrees * std::numbers::pi_v<float> / 180;
    return a.coverage(kMiddle + away * std::cos(r), kMiddle - away * std::sin(r));
}
float area(const gui::ArcShape& a)
{
    float s = 0;
    for (int y = 0; y < 100; ++y)
        for (int x = 0; x < 100; ++x)
            s += a.coverage(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f);
    return s;
}

void parts()
{
    const auto up = arc(90, 180); // from the top over the left
    CHECK(at(up, 100) == 1 && at(up, 180) == 1 && at(up, 260) == 1);
    CHECK(at(up, 80) == 0 && at(up, 0) == 0 && at(up, 280) == 0);
    const auto back = arc(0, -90); // from the right down
    CHECK(at(back, -10) == 1 && at(back, 275) == 1);
    CHECK(at(back, 10) == 0 && at(back, 180) == 0);
}

void edges()
{
    const auto a = arc(0, 90);
    CHECK(std::fabs(at(a, 45, kRadius + kWidth / 2) - 0.5f) < 0.01f);
    CHECK(std::fabs(at(a, 45, kRadius - kWidth / 2) - 0.5f) < 0.01f);
    CHECK(std::fabs(at(a, 90) - 0.5f) < 0.01f);
    CHECK(at(a, 45, kRadius + kWidth / 2 + 1) == 0);
}

void areas()
{
    const float ring = 2 * std::numbers::pi_v<float> * kRadius * kWidth;
    CHECK(std::fabs(area(arc(90, 360)) / ring - 1) < 0.01f);
    CHECK(std::fabs(area(arc(90, -270)) / ring - 0.75f) < 0.01f);
}

void disc()
{
    constexpr float kHalf = 20, kAcross = 2 * kHalf; // as wide as its own radius: a disc of twice that
    const auto a = arc(0, 360, kAcross, kHalf);
    CHECK(a.coverage(kMiddle, kMiddle) == 1);
    CHECK(std::fabs(at(a, 20, kAcross) - 0.5f) < 0.01f);
    CHECK(std::fabs(area(a) / (std::numbers::pi_v<float> * kAcross * kAcross) - 1) < 0.01f);
}

void nothing()
{
    gui::DrawList list;
    list.arc(kMiddle, kMiddle, kRadius, kWidth, 90, 0, 0xFFFFFFFFu);
    list.arc(kMiddle, kMiddle, kRadius, 0, 90, 90, 0xFFFFFFFFu);
    CHECK(list.commands().empty());
}
} // namespace

int main()
{
    parts();
    edges();
    areas();
    disc();
    nothing();
    if (failures == 0)
        std::printf("arc_shape_test: all passed\n");
    return failures == 0 ? 0 : 1;
}
