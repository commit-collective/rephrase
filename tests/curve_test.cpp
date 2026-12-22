// A curve's pieces (gui/render/CurvePiece.h): the same thickness at any slope, soft edges, and peaks that keep their
// height.
#include "gui/render/CurvePiece.h"

#include <cmath>
#include <cstdio>
#include <vector>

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

constexpr int kTall = 100;
constexpr float kWidth = 2;

// The line's cover of each pixel of the column at a piece
std::vector<float> column(const std::vector<float>& ys, std::size_t piece)
{
    gui::DrawList list;
    list.curve(0, 1, ys, kWidth, 0xFFFFFFFFu);
    const auto& c = list.commands()[0];
    const gui::CurvePiece p(c, list.curveOf(c), piece, {});
    std::vector<float> out;
    for (int y = 0; y < kTall; ++y)
        out.push_back(p.coverage(static_cast<float>(piece) + 0.5f, static_cast<float>(y) + 0.5f));
    return out;
}
float sum(const std::vector<float>& v)
{
    float s = 0;
    for (const float x : v)
        s += x;
    return s;
}

void slopes()
{
    for (const float slope : {0.0f, 0.3f, 1.0f, 3.0f, 8.0f})
    {
        std::vector<float> ys;
        for (int i = 0; i < 9; ++i)
            ys.push_back(20.3f + slope * static_cast<float>(i));
        // Upright, a line of slope s is sqrt(1 + s * s) times as tall as it is thick
        CHECK(std::fabs(sum(column(ys, 4)) - kWidth * std::hypot(1.0f, slope)) < 0.15f * kWidth * (1 + slope));
    }
}

// Between two pixels, the line is shared between them instead of jumping to one
void softEdges()
{
    const auto on = column({50, 50, 50}, 0), half = column({50.5f, 50.5f, 50.5f}, 0);
    CHECK(on[49] == 1 && on[50] == 1 && on[48] == 0 && on[51] == 0);
    CHECK(half[50] == 1 && std::fabs(half[49] - 0.5f) < 1e-3f && std::fabs(half[51] - 0.5f) < 1e-3f);
}

void peaks()
{
    const auto up = column({80, 80, 20, 80, 80}, 1);
    CHECK(up[17] == 0 && up[82] == 0);
    CHECK(up[50] == 1);
}
} // namespace

int main()
{
    slopes();
    softEdges();
    peaks();
    if (failures == 0)
        std::printf("curve: all passed\n");
    return failures == 0 ? 0 : 1;
}
