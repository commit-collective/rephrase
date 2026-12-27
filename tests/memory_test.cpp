// Host tests of the memory the takes need (scripts/host-tests.sh): what the engine and a recording buffer for each take
// and each new take of it need at the rates the unit runs at, a new take refused when memory runs out while the
// playing one stays whole, and a pad cut and cancelled again and again on the frames it already has.
#include "app/AudioPool.h"
#include "engine/Engine.h"

#include <cstdio>
#include <cstdlib>
#include <new>
#include <vector>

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
    } while (0)

// What the program asks for, counted, and a ceiling past which an allocation fails as it would with no memory left.
// One thread, so plain counters do.
std::size_t requested = 0;
std::size_t allocations = 0;
std::size_t ceiling = 0; // 0: none

constexpr double kMiB = 1024.0 * 1024.0;
// The most the takes may need at 48 kHz: the engine's two rings, its loop's and CUE's two recordings each, its
// effects and two recording buffers a pad. A guard against growth, not the unit's limit.
constexpr double kBudgetMiB = 425.0;
} // namespace

// Kept out of line, as in a library, so the compiler does not pair malloc with delete
[[gnu::noinline]] void* operator new(std::size_t size)
{
    if (ceiling != 0 && requested + size > ceiling)
        throw std::bad_alloc();
    requested += size;
    ++allocations;
    if (void* p = std::malloc(size ? size : 1))
        return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size)
{
    return ::operator new(size);
}
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
    try
    {
        return ::operator new(size);
    }
    catch (const std::bad_alloc&)
    {
        return nullptr;
    }
}
[[gnu::noinline]] void operator delete(void* p) noexcept
{
    std::free(p);
}
void operator delete[](void* p) noexcept
{
    std::free(p);
}
[[gnu::noinline]] void operator delete(void* p, std::size_t) noexcept
{
    std::free(p);
}
void operator delete[](void* p, std::size_t) noexcept
{
    std::free(p);
}

namespace
{
std::uint32_t capacityAt(double rate, engine::Engine& e)
{
    hal::AudioFormat f;
    f.rate = rate;
    f.periodFrames = 64;
    f.periods = 2;
    f.inputChannels = 2;
    f.outputChannels = 4;
    e.prepare(f);
    return e.takeCapacity();
}

// Every pad with a take playing and a new one cut: the engine and all 32 buffers
void everyPadFull(double rate)
{
    const std::size_t before = requested;
    auto* e = new engine::Engine;
    const std::uint32_t capacity = capacityAt(rate, *e);
    const auto floats = 2 * static_cast<std::size_t>(capacity);
    auto* pool = new app::AudioPool;
    engine::TakesSnapshot s;
    for (auto& take : s.takes)
    {
        float* first = pool->recording(s, floats, s.applied++);
        take.buffer = first;
        float* second = pool->recording(s, floats, s.applied++);
        take.nextBuffer = second;
        CHECK(first != nullptr && second != nullptr && first != second);
    }
    const double used = static_cast<double>(requested - before) / kMiB;
    const double take = static_cast<double>(floats * sizeof(float)) / kMiB;
    std::printf("memory at %.0f Hz: %.1f MiB, %.2f MiB a take\n", rate, used, take);
    CHECK(used >= 2 * engine::kTakes * take);
    CHECK(used <= kBudgetMiB);
    delete pool;
    delete e;
}

// Memory runs out with two pads' takes made: a third pad is refused, a playing pad's new take too, and their frames
// are as they were. Once memory is back, the same pads get theirs.
void runsOut()
{
    constexpr std::size_t floats = 44100;
    app::AudioPool pool;
    engine::TakesSnapshot s;
    float* a = pool.recording(s, floats, s.applied++);
    s.takes[0].buffer = a;
    float* b = pool.recording(s, floats, s.applied++);
    s.takes[1].buffer = b;
    CHECK(a != nullptr && b != nullptr);
    for (std::size_t i = 0; i < floats; ++i)
        a[i] = b[i] = static_cast<float>(i);

    ceiling = requested + floats; // less than one take's frames
    CHECK(pool.recording(s, floats, s.applied++) == nullptr);
    ceiling = 0;
    // Beyond the budget with an asset made: refused before any memory is asked for
    std::vector<float> frames(floats);
    CHECK(pool.add(frames.data(), floats / 2).valid());
    CHECK(pool.recording(s, app::kAudioBudgetBytes / sizeof(float), s.applied++) == nullptr);
    bool whole = true;
    for (std::size_t i = 0; i < floats; ++i)
        whole = whole && a[i] == static_cast<float>(i) && b[i] == static_cast<float>(i);
    CHECK(whole);

    float* c = pool.recording(s, floats, s.applied++);
    CHECK(c != nullptr && c != a && c != b);
}

// A playing pad cut and cancelled a thousand times: always the same second buffer, made once
void cancelledAgain()
{
    constexpr std::size_t floats = 44100;
    app::AudioPool pool;
    engine::TakesSnapshot s;
    s.takes[0].buffer = pool.recording(s, floats, s.applied++);
    float* second = pool.recording(s, floats, s.applied++);
    const std::size_t before = allocations;
    for (int i = 0; i < 1000; ++i)
    {
        s.takes[0].nextBuffer = pool.recording(s, floats, s.applied++); // cut
        CHECK(s.takes[0].nextBuffer == second);
        pool.collect(s);
        s.takes[0].nextBuffer = nullptr; // cancelled
        pool.collect(s);
    }
    CHECK(allocations == before);
}
} // namespace

int main()
{
    everyPadFull(44100.0);
    everyPadFull(48000.0);
    runsOut();
    cancelledAgain();
    if (failures != 0)
    {
        std::printf("memory_test: %d failure(s)\n", failures);
        return 1;
    }
    std::printf("memory_test: ok\n");
    return 0;
}
