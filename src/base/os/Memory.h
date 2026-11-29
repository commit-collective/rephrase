// Keeping real-time memory resident: no page fault may happen on the audio path.
#pragma once

#include <cstddef>

namespace base::os
{
// Locks every page mapped now: the program, its libraries, the heap so far (mlockall MCL_CURRENT). Not MCL_FUTURE:
// that would fault in and pin every later mapping too, and the Vivante GPU driver reserves large areas in
// eglInitialize, which then never returns on the unit. The unit has no swap, so pages touched later stay resident.
// False when refused (RLIMIT_MEMLOCK); then lock() the arenas.
bool lockAllMemory() noexcept;
bool lockMemory(const void* address, std::size_t bytes) noexcept;
// Touches every page of [address, address + bytes) so it is mapped now.
void prefault(void* address, std::size_t bytes) noexcept;
// Touches `bytes` of the calling thread's stack (call at thread start).
void prefaultStack(std::size_t bytes) noexcept;
std::size_t pageSize() noexcept;
} // namespace base::os
