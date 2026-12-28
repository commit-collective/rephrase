// The way back through the pages (app/Pages.h)
#include "app/Pages.h"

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

using app::Page;
using app::PageKind;

// Layout A, then B, then PROJECT over B: BACK goes to B, then A, then nowhere
void backThroughPages()
{
    app::PageHistory h;
    const Page a{PageKind::Layout, 0, false}, b{PageKind::Layout, 1, false}, project{PageKind::Project, 1, false};
    h.seen(a);
    h.seen(a);
    h.seen(b);
    h.seen(project);
    CHECK(h.depth() == 2);
    auto p = h.back();
    CHECK(p && *p == b);
    h.seen(b); // shown as BACK asked: not a new step
    CHECK(h.depth() == 1);
    p = h.back();
    CHECK(p && *p == a);
    h.seen(a);
    CHECK(! h.back());
}

// HOME leaves nothing to go back to. SAMPLING is a page to come back from, to the page it was opened on.
void homeAndSampling()
{
    app::PageHistory h;
    h.seen({PageKind::Layout, 0, false});
    h.seen({PageKind::Settings, 0, false});
    h.home({PageKind::Layout, 0, false});
    CHECK(! h.back());
    const Page slice{PageKind::Slice, 0, false}, sampling{PageKind::Layout, 0, true};
    h.seen(slice);
    h.seen(sampling);
    const auto p = h.back();
    CHECK(p && *p == slice);
}

// Going between SLICE and HOT SLICE, however often: BACK leaves both
void slicePages()
{
    app::PageHistory h;
    const Page pads{PageKind::Layout, 2, false}, slice{PageKind::Slice, 2, false}, groove{PageKind::Groove, 2, false};
    h.seen(pads);
    for (const Page& p : {slice, groove, slice, groove})
        h.seen(p);
    CHECK(h.depth() == 1);
    h.seen({PageKind::Project, 2, false});
    auto p = h.back();
    CHECK(p && *p == groove);
    p = h.back();
    CHECK(p && *p == pads);
}

// The oldest pages go first
void kept()
{
    app::PageHistory h;
    for (int i = 0; i < 100; ++i)
        h.seen({PageKind::Layout, i % 3, false});
    CHECK(h.depth() == app::PageHistory::kKept);
}
} // namespace

int main()
{
    backThroughPages();
    homeAndSampling();
    slicePages();
    kept();
    if (failures == 0)
        std::printf("pages_test: ok\n");
    return failures == 0 ? 0 : 1;
}
