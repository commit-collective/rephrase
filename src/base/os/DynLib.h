// Dynamic libraries loaded at run time, so the binary links none of them: the Vivante GPU driver's libEGL and
// libGLESv2 (platform/imx6/display/EglSurface).
#pragma once

#include "base/Result.h"

#include <string>

namespace base::os
{
class DynLib
{
public:
    DynLib() noexcept = default;
    ~DynLib();
    DynLib(const DynLib&) = delete;
    DynLib& operator= (const DynLib&) = delete;
    DynLib(DynLib&& o) noexcept;
    DynLib& operator= (DynLib&& o) noexcept;

    // `path` may be a file name searched the system's way ("libEGL.so") or a path. `stayLoaded`: close() and the
    // destructor drop the handle but never unmap the library (for libraries whose global state must outlive us).
    // `global`: its symbols also resolve the libraries loaded after it (RTLD_GLOBAL; the GPU driver needs that).
    static Result<DynLib> open(const std::string& path, bool stayLoaded = false, bool global = false);

    bool loaded() const noexcept { return handle_ != nullptr; }
    void* symbol(const char* name) const noexcept;
    template <typename Fn>
    Fn function(const char* name) const noexcept
    {
        return reinterpret_cast<Fn>(symbol(name));
    }
    // Unloads now (normally only at exit).
    void close() noexcept;

private:
    void* handle_ = nullptr;
};
} // namespace base::os
