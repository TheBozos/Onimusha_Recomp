// The native sound drivers' call layer (runtime/oni_iop.h).
#include "oni_iop.h"

#include <cstdio>
#include <cstdlib>
#include <map>
#include <stdexcept>

namespace oni::iop
{
    namespace
    {
        // The return address a native call's callee goes back to: never code, so the host's call loop stops there.
        constexpr uint32_t kNativeReturn = 0xfffffff4u;
    }

    uint32_t Call::call(uint32_t target, std::initializer_list<uint32_t> args)
    {
        auto &c = e.cpu;
        const uint32_t saved[7] = {c.gpr[4], c.gpr[5], c.gpr[6], c.gpr[7], c.gpr[29], c.gpr[31], c.pc};
        // Arguments beyond four go on a frame of the callee's own below the caller's stack (16 bytes of home area,
        // then the rest), as a compiled caller's outgoing area holds them.
        const uint32_t extra = args.size() > 4 ? static_cast<uint32_t>(args.size()) - 4 : 0;
        const uint32_t frame = (16 + 4 * extra + 15) & ~15u;
        c.gpr[29] -= frame;
        int n = 0;
        for (const uint32_t v : args)
        {
            if (n < 4)
                c.gpr[4 + n] = v;
            else
                e.w32(c.gpr[29] + 16 + 4 * (n - 4), v);
            ++n;
        }
        c.gpr[31] = kNativeReturn;
        if (!e.call(target, kNativeReturn))
            throw std::runtime_error("a native sound function's callee blocked");
        const uint32_t v0 = c.gpr[2];
        c.gpr[4] = saved[0], c.gpr[5] = saved[1], c.gpr[6] = saved[2], c.gpr[7] = saved[3];
        c.gpr[29] = saved[4], c.gpr[31] = saved[5], c.pc = saved[6];
        return v0;
    }

    bool wait(Call &call, uint32_t target, std::initializer_list<uint32_t> args, uint32_t resume, uint32_t &result)
    {
        auto &c = call.e.cpu;
        if (args.size() > 4)
            throw std::runtime_error("a native sound function's blocking call takes at most four arguments");
        int n = 0;
        for (const uint32_t v : args)
            c.gpr[4 + n++] = v;
        c.gpr[31] = resume;
        if (!call.e.call(target, resume))
            return false; // cpu.pc is resume: the host goes on there when the thread wakes
        result = c.gpr[2];
        return true;
    }

    bool enabled()
    {
        static const bool on = [] { const char *v = std::getenv("ONI_NATIVE_SOUND"); return !(v && *v == '0'); }();
        return on;
    }

    namespace
    {
        // ONI_NATIVE_SOUND_COUNT=1: how often each native function ran, printed at exit.
        std::map<uint32_t, uint64_t> &counts()
        {
            static std::map<uint32_t, uint64_t> c;
            return c;
        }
        const bool counting = [] {
            if (!std::getenv("ONI_NATIVE_SOUND_COUNT"))
                return false;
            counts(); // (constructed before the handler is registered, so destroyed after it runs)
            std::atexit([] {
                for (const auto &[address, n] : counts())
                    std::printf("[oni:native-sound] %06x %llu\n", address, (unsigned long long)n);
            });
            return true;
        }();
    } // namespace

    void bind(bozo::native::irx::CompiledLibraries &host, uint32_t address, void (*fn)(Call &))
    {
        if (!enabled())
            return;
        uint64_t *count = counting ? &counts()[address] : nullptr;
        host.bindNative(address, [fn, count](Env &e) {
            if (count)
                ++*count;
            Call call(e);
            fn(call);
        });
    }
    bool bindResume(bozo::native::irx::CompiledLibraries &host, uint32_t address, void (*fn)(Call &))
    {
        if (!enabled())
            return false;
        try
        {
            bind(host, address, fn);
            return true;
        }
        catch (const std::runtime_error &)
        {
            return false; // not an admitted entry
        }
    }
} // namespace oni::iop
