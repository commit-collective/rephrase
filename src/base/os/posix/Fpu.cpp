// Denormals flush-to-zero and default NaN on the Cortex-A9's VFP/NEON unit (FPSCR.FZ and FPSCR.DN), as NEON
// always runs: filters and grains that fade to silence cost nothing.
#include "base/os/Fpu.h"

namespace base::os
{
namespace
{
unsigned readFpscr() noexcept
{
    unsigned v;
    __asm__ volatile("vmrs %0, fpscr" : "=r"(v));
    return v;
}
void writeFpscr(unsigned v) noexcept
{
    __asm__ volatile("vmsr fpscr, %0" : : "r"(v));
}
constexpr unsigned kFz = (1u << 24) | (1u << 25); // FZ, DN
} // namespace
void setDenormalsFlushToZero(bool on) noexcept
{
    writeFpscr(on ? (readFpscr() | kFz) : (readFpscr() & ~kFz));
}
bool denormalsFlushToZero() noexcept
{
    return (readFpscr() & kFz) != 0;
}
} // namespace base::os
