// The disc's IOP sound modules written natively (runtime/oni_iop.h, docs/NATIVE_SOUND.md): each module's functions
// bound in place of their compiled forms.
#pragma once

#include "bozo/native/compiled_libraries.h"

namespace oni::drivers
{
    void bindModmsin(bozo::native::irx::CompiledLibraries &host);
    void bindModmidi(bozo::native::irx::CompiledLibraries &host);
    void bindModhsyn(bozo::native::irx::CompiledLibraries &host);
    void bindSnddrvcd(bozo::native::irx::CompiledLibraries &host);
    void bindSdrdrv(bozo::native::irx::CompiledLibraries &host);

    // Every module (none with ONI_NATIVE_SOUND=0).
    inline void bindNativeModules(bozo::native::irx::CompiledLibraries &host)
    {
        bindModmsin(host);
        bindModmidi(host);
        bindModhsyn(host);
        bindSnddrvcd(host);
        bindSdrdrv(host);
    }
} // namespace oni::drivers
