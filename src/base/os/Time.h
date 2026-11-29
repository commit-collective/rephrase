// Clocks and sleeping. All engine/MIDI timing uses the monotonic clock in nanoseconds; the wall clock is for file
// dates and logs only (on the unit it starts at 2016 every boot).
#pragma once

#include <cstdint>

namespace base::os
{
std::int64_t monotonicNs() noexcept; // never jumps; arbitrary origin
std::int64_t wallNs() noexcept;      // Unix time

// Sleep until an absolute monotonic time (no drift accumulates over repeated periods). Returns early only on a
// signal; callers re-check their own condition.
void sleepUntilNs(std::int64_t monotonicDeadline) noexcept;
void sleepForNs(std::int64_t duration) noexcept;

} // namespace base::os
