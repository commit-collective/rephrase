// A GLES2 render surface on the frame buffer through EGL, from the Vivante GC2000's -fb driver flavour loaded at run
// time (freesp16 v2 EglSurface). The unit ships its driver in -fb and -x11 flavours that share sonames and must never
// be mixed in one process, so nothing links libEGL/libGLESv2: the libraries are opened with dlopen and the
// hal::Gles2Api table is resolved from them.
#pragma once

#include "hal/Display.h"

#include <cstdint>
#include <functional>
#include <memory>

namespace platform::imx6::gl
{
struct GlDriver
{
    const char* flavour; // ≤ 15 characters, logged; one flavour per process
    const char* gal;     // loaded first with RTLD_GLOBAL (Vivante GAL); may be null
    const char* egl;
    const char* gles;
};

// The native window (the -fb flavour's fbCreateWindow) and its display, the window size, and the pixel format.
struct EglTarget
{
    void* nativeDisplay = nullptr;
    std::uintptr_t nativeWindow = 0;
    std::function<hal::Size()> size;
    bool rgb565 = false; // a 16-bit screen (the unit's frame buffer): ask for a 5/6/5 configuration
};

// Creates the context and the window surface (vsync on). The context is current on the calling thread afterwards;
// call makeCurrent() on the render thread before drawing.
base::Result<std::unique_ptr<hal::RenderSurface>> makeEglSurface(const EglTarget& target, const GlDriver& driver);

// The flavour loaded in this process (nullptr before the first makeEglSurface).
const char* loadedFlavour() noexcept;
} // namespace platform::imx6::gl
