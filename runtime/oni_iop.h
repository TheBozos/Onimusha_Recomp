// The sound drivers written natively (runtime/oni_mod*.cpp, docs/NATIVE_SOUND.md): each function of the disc's IOP
// modules replaced by C++ that acts on the same memory (the modules' data, buffers and banks stay where the drivers put
// them, so save states and the modules still compiled see them unchanged), bound in place of the compiled function
// (bozo::native::irx::CompiledLibraries::bindNative). Calls to libsd and the IOP's services go through the host as the
// compiled code's do.
#pragma once

#include "bozo/native/compiled_libraries.h"

#include <cstdint>
#include <initializer_list>

namespace oni::iop
{
    using bozo::native::irx::Env;

    // A native function's view of its call: arguments, memory, calls out, the return.
    class Call
    {
    public:
        explicit Call(Env &e) : e(e) {}

        // Argument n (a0-a3, then the caller's stack from sp + 16).
        uint32_t arg(int n) const { return n < 4 ? e.cpu.gpr[4 + n] : e.r32(e.cpu.gpr[29] + 16 + 4 * (n - 4)); }
        int32_t sarg(int n) const { return static_cast<int32_t>(arg(n)); }

        uint8_t r8(uint32_t a) const { return e.r8(a); }
        uint16_t r16(uint32_t a) const { return e.r16(a); }
        uint32_t r32(uint32_t a) const { return e.r32(a); }
        int8_t s8(uint32_t a) const { return static_cast<int8_t>(e.r8(a)); }
        int16_t s16(uint32_t a) const { return static_cast<int16_t>(e.r16(a)); }
        int32_t s32(uint32_t a) const { return static_cast<int32_t>(e.r32(a)); }
        void w8(uint32_t a, uint32_t v) { e.w8(a, static_cast<uint8_t>(v)); }
        void w16(uint32_t a, uint32_t v) { e.w16(a, static_cast<uint16_t>(v)); }
        void w32(uint32_t a, uint32_t v) { e.w32(a, v); }

        // A call to an IOP address (an import stub, a function still compiled, a function pointer) with its arguments,
        // as a JAL makes it: the result (v0). The callee must not block (a native function that waits is written as
        // a resumable one instead).
        uint32_t call(uint32_t target, std::initializer_list<uint32_t> args);

        // The function's return: v0, then back to the caller.
        void ret(uint32_t v0 = 0)
        {
            e.cpu.gpr[2] = v0;
            e.cpu.pc = e.cpu.gpr[31];
        }

        Env &e;
    };

    // Local memory on the IOP stack for as long as the object lives (a struct whose address a callee takes, as the
    // compiled function keeps it in its frame): bytes below the stack pointer, given back at the end of the scope.
    class Locals
    {
    public:
        Locals(Call &c, uint32_t bytes) : c(c), size((bytes + 15) & ~15u)
        {
            c.e.cpu.gpr[29] -= size;
            base = c.e.cpu.gpr[29];
        }
        ~Locals() { c.e.cpu.gpr[29] += size; }
        Locals(const Locals &) = delete;
        Locals &operator=(const Locals &) = delete;
        uint32_t base;

    private:
        Call &c;
        uint32_t size;
    };

    // A compiled function's own frame, kept by a native function that can block (DelayThread, WaitSema, the RPC
    // loop): the thread sleeps with that frame on its stack and goes on at the compiled resume address (the return
    // address after the blocking JAL, bound natively as well), so a save state taken while it sleeps resumes in either
    // build. The frame is the modules' (gcc -O0 with a frame pointer): sp lowered by bytes, ra at bytes - 4, the
    // caller's fp at bytes - 8, fp = sp, the arguments homed at bytes (the caller's area), the caller's gp at gpAt
    // (0: a function that keeps gp, as the threads do).
    struct Frame
    {
        uint32_t bytes, gpAt;

        // At the entry: the frame made, gp set to the module's; its address (fp).
        uint32_t enter(Call &c, uint32_t gp, int homed) const
        {
            auto &r = c.e.cpu.gpr;
            r[29] -= bytes;
            c.w32(r[29] + bytes - 4, r[31]);
            c.w32(r[29] + bytes - 8, r[30]);
            r[30] = r[29];
            for (int k = 0; k < homed; ++k)
                c.w32(r[30] + bytes + 4 * k, r[4 + k]);
            if (gpAt)
            {
                c.w32(r[30] + gpAt, r[28]);
                r[28] = gp;
            }
            return r[30];
        }
        // After a resume: the frame.
        static uint32_t at(Call &c) { return c.e.cpu.gpr[30]; }
        // The return: gp, fp, ra and sp the caller's again, v0 to it.
        void leave(Call &c, uint32_t v0) const
        {
            auto &r = c.e.cpu.gpr;
            const uint32_t fp = r[30];
            if (gpAt)
                r[28] = c.r32(fp + gpAt);
            r[29] = fp + bytes;
            r[31] = c.r32(fp + bytes - 4);
            r[30] = c.r32(fp + bytes - 8);
            c.ret(v0);
        }
    };

    // A call that may block, made from a Frame (sp at the frame, at most four arguments), returning to resume:
    // true when it came back (v0 in result); false when the thread sleeps, and the native function returns at once
    // (the bound resume function goes on when it wakes).
    bool wait(Call &c, uint32_t target, std::initializer_list<uint32_t> args, uint32_t resume, uint32_t &result);

    // fn bound at address in place of the compiled function (before the modules run), unless ONI_NATIVE_SOUND=0.
    void bind(bozo::native::irx::CompiledLibraries &host, uint32_t address, void (*fn)(Call &));
    // A resume point (the return address after a call that can sleep) bound the same way when the recompiler admitted
    // it as an entry (it does for calls that can block); false when it did not (the compiled code runs there then).
    bool bindResume(bozo::native::irx::CompiledLibraries &host, uint32_t address, void (*fn)(Call &));
    bool enabled();
} // namespace oni::iop
