// SHIFT and a pad held to delete a take (app/DeleteHolds.h): a hold the app cannot see the end of deletes nothing.
#include "app/DeleteHolds.h"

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

    h.press(3, 100); // released early
    h.release(3);
    CHECK(h.due(5000) == -1);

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
    h.cancel();
    CHECK(h.due(5000) == -1);
    h.press(7, 6000); // a new hold after it works again
    CHECK(h.due(7000) == 7);
}
} // namespace

int main()
{
    holds();
    cancelled();
    if (failures == 0)
        std::printf("delete holds: all passed\n");
    return failures == 0 ? 0 : 1;
}
