// Threads with their scheduling set before they run any work. Every long-lived thread of the program is
// created through base::threads::spawn(Role, …), which turns a Role into a ThreadSpec; this is the OS primitive below.
#pragma once

#include "base/Result.h"

#include <cstdint>
#include <functional>
#include <string>

namespace base::os
{
enum class SchedClass
{
    Normal,   // time-shared; `priority` is a nice value (−20…19)
    Realtime, // fixed-priority FIFO; `priority` 1…98 (never 99)
};

struct ThreadSpec
{
    std::string name;                  // ≤ 15 characters are visible in ps/top
    std::size_t stackBytes = 256 * 1024;
    SchedClass sched = SchedClass::Normal;
    int priority = 0;
    std::uint64_t cores = 0;           // bit n = core n; 0 = keep the inherited mask
    bool prefaultStack = false;        // touch the stack once at start (real-time threads: no page faults later)
};

// What the OS actually granted (best effort: without real-time rights a thread runs Normal).
struct Applied
{
    bool realtime = false;
    bool pinned = false;
    bool niced = false;
    int priority = 0; // as granted
};

class Thread
{
public:
    Thread() noexcept = default;
    ~Thread(); // joins if still joinable
    Thread(const Thread&) = delete;
    Thread& operator= (const Thread&) = delete;
    Thread(Thread&& o) noexcept;
    Thread& operator= (Thread&& o) noexcept;

    // Starts `body` on a new thread with `spec` applied before `body` runs. `onApplied` (optional) is called on the
    // new thread with the result, before `body`.
    static Result<Thread> start(ThreadSpec spec, std::function<void()> body,
                                std::function<void(const Applied&)> onApplied = {});

    bool joinable() const noexcept { return impl_ != nullptr; }
    void join() noexcept;
    std::uint64_t id() const noexcept; // the OS thread id (Linux tid), 0 if not started

    struct Impl; // opaque; defined by the OS implementation

private:
    Impl* impl_ = nullptr;
};

// Applies scheduling to the calling thread (also used for the main thread).
Applied applyToCurrentThread(const ThreadSpec& spec) noexcept;
void setCurrentThreadName(const char* name) noexcept;
std::uint64_t currentThreadId() noexcept;
// Widens the calling thread's core mask to every online core (the unit's boot scripts leave us on core 0 only).
bool widenCurrentAffinity() noexcept;
// Highest real-time priority this process can use: 98 with CAP_SYS_NICE, else RLIMIT_RTPRIO, and 0 when a probe
// shows the system refuses real-time scheduling anyway. Computed once. (The unit runs apps as root.)
int realtimePriorityLimit() noexcept;
} // namespace base::os
