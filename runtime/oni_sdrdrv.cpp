// SDRDRV.IRX natively: Sony's sound remote driver (sceSdRemote, version 2.0.0, "custamized by Capcom"), libsd served
// to the EE over SIF RPC (0x80000701), its interrupt callbacks sent back to the EE (0x80000704) from a callback thread.
// Onimusha starts it (its thread then sleeps in the RPC loop) but never calls it: the handler and the callback thread
// are written from the module's code and checked only by building, not by any scene (docs/NATIVE_SOUND.md).
//
// Its data stays where the module keeps it (base 0x4a100).
#include "oni_iop.h"
#include "oni_sound_native.h"

#include <cstdint>
#include <stdexcept>

namespace oni::drivers
{
    namespace
    {
        using iop::Call;

        // Imports.
        constexpr uint32_t sceSdInit = 0x4b344, sceSdSetParam = 0x4b34c, sceSdGetParam = 0x4b354, sceSdSetSwitch = 0x4b35c,
                           sceSdGetSwitch = 0x4b364, sceSdSetAddr = 0x4b36c, sceSdGetAddr = 0x4b374,
                           sceSdSetCoreAttr = 0x4b37c, sceSdGetCoreAttr = 0x4b384, sceSdNote2Pitch = 0x4b38c,
                           sceSdPitch2Note = 0x4b394, sceSdProcBatch = 0x4b39c, sceSdProcBatchEx = 0x4b3a4,
                           sceSdVoiceTrans = 0x4b3ac, sceSdBlockTrans = 0x4b3b4, sceSdVoiceTransStatus = 0x4b3bc,
                           sceSdBlockTransStatus = 0x4b3c4, sceSdSetTransCallback = 0x4b3cc, sceSdSetIRQCallback = 0x4b3d4,
                           sceSdSetEffectAttr = 0x4b3dc, sceSdGetEffectAttr = 0x4b3e4, sceSdClearEffectWorkArea = 0x4b3ec,
                           sceSdSetTransIntrHandler = 0x4b3f4, sceSdSetSpu2IntrHandler = 0x4b3fc;
        constexpr uint32_t EnableIntr = 0x4b420, CpuEnableIntr = 0x4b428, FlushDcache = 0x4b44c, sceSifBindRpc = 0x4b470,
                           sceSifCallRpc = 0x4b478, sceSifRegisterRpc = 0x4b480, sceSifSetRpcQueue = 0x4b488,
                           sceSifRpcLoop = 0x4b490, printf_ = 0x4b4b4, look_ctype_table = 0x4b4d8, strncmp_ = 0x4b4e0,
                           strtol_ = 0x4b4e8, CreateThread = 0x4b50c, StartThread = 0x4b514,
                           ChangeThreadPriority = 0x4b51c, GetThreadId = 0x4b524, ReferThreadStatus = 0x4b52c,
                           SleepThread = 0x4b534, iWakeupThread = 0x4b53c;

        // Data.
        constexpr uint32_t gReply = 0x4b6d0;        // the handler's reply (a result word, or GetEffectAttr's)
        constexpr uint32_t gMainPriority = 0x4b6e0; // the server thread's priority (0x18, thpri=)
        constexpr uint32_t gCallbackPriority = 0x4b6e4;
        constexpr uint32_t gMainThread = 0x4b6e8, gCallbackThread = 0x4b6f0;
        constexpr uint32_t gCallback = 0x4b700;     // what the callback thread sends (+0 which, +4 its argument; 0x40 bytes)
        constexpr uint32_t gRpcBuffer = 0x4b740, gClient = 0x4b7a0;

        // Functions.
        constexpr uint32_t kSetPriority = 0x4a484, kServerThread = 0x4a630, kHandler = 0x4a6cc, kCallbackLoop = 0x4afb0,
                           kTransCallback0 = 0x4b054, kTransCallback1 = 0x4b0a0, kIrqCallback = 0x4b0ec,
                           kTransIntr0 = 0x4b138, kTransIntr1 = 0x4b188, kSpu2Intr = 0x4b1d8, kCallbackThread = 0x4b238;

        // A thread priority read from "thpri=main[,callback]": 9..0x7b, else 0x18 (and a complaint).
        uint32_t priority(Call &c, uint32_t text)
        {
            int32_t v = static_cast<int32_t>(c.call(strtol_, {text, 0, 10}));
            if (v < 9 || !(v < 0x7c))
            {
                c.call(printf_, {0x4b59c, uint32_t(v)});
                v = 0x18;
            }
            return uint32_t(v);
        }
        bool digit(Call &c, uint32_t at) { return (c.call(look_ctype_table, {uint32_t(int32_t(c.s8(at)))}) & 4) != 0; }

        // start(argc, argv): the priorities (thpri= arguments), the server thread made (2 KB) and started. 0, or 1.
        void start(Call &c)
        {
            const iop::Frame frame{0x40, 0};
            const uint32_t fp = frame.enter(c, 0, 2);
            const int32_t argc = c.s32(fp + 0x40);
            const uint32_t argv = c.r32(fp + 0x44);
            c.call(FlushDcache, {});
            c.call(printf_, {0x4b55c});
            c.w32(gMainPriority, 0x18);
            c.w32(gCallbackPriority, 0x18);
            c.w32(gMainThread, 0);
            c.w32(gCallbackThread, 0);
            for (int32_t k = 1; k < argc; ++k)
            {
                c.w32(fp + 0x28, k);
                const uint32_t arg = c.r32(argv + 4 * k);
                if (c.call(strncmp_, {0x4b594, arg, 6}))
                    continue;
                uint32_t p = arg + 6;
                if (digit(c, p))
                    c.w32(gMainPriority, priority(c, p));
                while (digit(c, p))
                    ++p;
                if (c.s8(p) == ',' && digit(c, p + 1))
                    c.w32(gCallbackPriority, priority(c, ++p));
                if (c.r32(gCallbackPriority) < c.r32(gMainPriority))
                {
                    c.call(printf_, {0x4b5c4});
                    c.w32(gCallbackPriority, c.r32(gMainPriority));
                }
                c.call(printf_, {0x4b610, c.r32(gMainPriority), c.r32(gCallbackPriority)});
            }
            c.w32(fp + 0x10, 0x2000000);
            c.w32(fp + 0x18, kServerThread);
            c.w32(fp + 0x20, c.r32(gMainPriority));
            c.w32(fp + 0x1c, 0x800);
            c.w32(fp + 0x14, 0);
            c.w32(gMainThread, c.call(CreateThread, {fp + 0x10}));
            if (c.s32(gMainThread) <= 0)
                return frame.leave(c, 1);
            c.call(StartThread, {c.r32(gMainThread), 0});
            c.call(printf_, {0x4b644});
            frame.leave(c, 0);
        }

        // (main, callback): both threads' priorities (9..0x7b, -403 otherwise), the caller's kept.
        void setPriority(Call &c)
        {
            const iop::Frame frame{0x68, 0};
            const uint32_t fp = frame.enter(c, 0, 2);
            const int32_t main = c.s32(fp + 0x68);
            int32_t callback = c.s32(fp + 0x6c);
            if (main < 9 || !(main < 0x7c) || callback < 9 || !(callback < 0x7c))
                return frame.leave(c, 0xfffffe6du);
            if (callback < main)
            {
                c.call(printf_, {0x4b5c4});
                c.w32(fp + 0x6c, callback = main);
            }
            c.call(ReferThreadStatus, {0, fp + 0x10});
            c.call(ChangeThreadPriority, {0, 8});
            if (c.s32(gMainThread) > 0)
            {
                c.w32(fp + 0x58, c.call(ChangeThreadPriority, {c.r32(gMainThread), uint32_t(main)}));
                if (c.s32(fp + 0x58) < 0)
                    return frame.leave(c, c.r32(fp + 0x58));
            }
            if (c.s32(gCallbackThread) > 0)
            {
                c.w32(fp + 0x58, c.call(ChangeThreadPriority, {c.r32(gCallbackThread), uint32_t(callback)}));
                if (c.s32(fp + 0x58) < 0)
                    return frame.leave(c, c.r32(fp + 0x58));
            }
            else
                c.w32(gCallbackPriority, uint32_t(callback));
            c.call(ChangeThreadPriority, {0, c.r32(fp + 0x30)}); // the priority it had (ReferThreadStatus)
            frame.leave(c, 0);
        }

        // The server thread: interrupts on, the service registered (its queue and server data in the frame), then the
        // RPC loop, where it sleeps.
        constexpr iop::Frame kServer{0x88, 0};
        constexpr uint32_t kServerDone = 0x4a6b0; // after sceSifRpcLoop
        void serverThread(Call &c)
        {
            const uint32_t fp = kServer.enter(c, 0, 0);
            c.call(CpuEnableIntr, {});
            c.call(EnableIntr, {0x24});
            c.call(EnableIntr, {0x28});
            c.call(EnableIntr, {9});
            c.call(sceSifSetRpcQueue, {fp + 0x20, c.call(GetThreadId, {})});
            c.call(sceSifRegisterRpc, {fp + 0x38, 0x80000701, kHandler, gRpcBuffer, 0, 0, fp + 0x20});
            uint32_t v;
            if (iop::wait(c, sceSifRpcLoop, {fp + 0x20}, kServerDone, v))
                kServer.leave(c, 0);
        }
        void serverDone(Call &c) { kServer.leave(c, 0); }

        // handler(command, data, size): command & 0xfff0 picks the libsd call (its arguments from data + 4 on), the
        // result in gReply (gReply's address is the reply). 0xe620 makes the callback thread.
        void handler(Call &c)
        {
            const iop::Frame frame{0x38, 0};
            const uint32_t fp = frame.enter(c, 0, 3);
            const uint32_t command = c.r32(fp + 0x38), d = c.r32(fp + 0x3c);
            auto u16 = [&](uint32_t at) { return uint32_t(c.r16(d + at)); };
            auto s16 = [&](uint32_t at) { return uint32_t(int32_t(c.s16(d + at))); };
            auto u32 = [&](uint32_t at) { return c.r32(d + at); };
            auto reply = [&](uint32_t v) { c.w32(gReply, v); };
            switch (command & 0xfff0)
            {
            case 0x8000: reply(c.call(sceSdInit, {u32(4)})); break;
            case 0x8010: c.call(sceSdSetParam, {u16(4), u16(8)}); break;
            case 0x8030: c.call(sceSdSetSwitch, {u16(4), u32(8)}); break;
            case 0x8050: c.call(sceSdSetAddr, {u16(4), u32(8)}); break;
            case 0x8070: c.call(sceSdSetCoreAttr, {u16(4), u16(8)}); break;
            case 0x8020: reply(c.call(sceSdGetParam, {u16(4)}) & 0xffff); break;
            case 0x8040: reply(c.call(sceSdGetSwitch, {u16(4)})); break;
            case 0x8060: reply(c.call(sceSdGetAddr, {u16(4)})); break;
            case 0x8080: reply(c.call(sceSdGetCoreAttr, {u16(4)}) & 0xffff); break;
            case 0x8090: reply(c.call(sceSdNote2Pitch, {u16(4), u16(8), u16(0xc), s16(0x10)}) & 0xffff); break;
            case 0x80a0: reply(c.call(sceSdPitch2Note, {u16(4), u16(8), u16(0xc)}) & 0xffff); break;
            case 0x80b0: reply(c.call(sceSdProcBatch, {u32(4), u32(8), u32(0xc)})); break;
            case 0x80c0: reply(c.call(sceSdProcBatchEx, {u32(4), u32(8), u32(0xc), u32(0x10)})); break;
            case 0x80d0: reply(c.call(sceSdVoiceTrans, {s16(4), u16(8), u32(0xc), u32(0x10), u32(0x14)})); break;
            case 0x80e0: reply(c.call(sceSdBlockTrans, {s16(4), u16(8), u32(0xc), u32(0x10), u32(0x14)})); break;
            case 0x80f0: reply(c.call(sceSdVoiceTransStatus, {s16(4), s16(8)})); break;
            case 0x8100: reply(c.call(sceSdBlockTransStatus, {s16(4), s16(8)})); break;
            case 0x8110:
                reply(u32(4) == 0 ? c.call(sceSdSetTransCallback, {0, kTransCallback0})
                                  : c.call(sceSdSetTransCallback, {1, kTransCallback1}));
                break;
            case 0x8120: reply(c.call(sceSdSetIRQCallback, {kIrqCallback})); break;
            case 0x8160:
                reply(u32(4) == 0 ? c.call(sceSdSetTransIntrHandler, {0, kTransIntr0, 0})
                                  : c.call(sceSdSetTransIntrHandler, {1, kTransIntr1, 0}));
                break;
            case 0x8170: reply(c.call(sceSdSetSpu2IntrHandler, {kSpu2Intr, 0})); break;
            case 0x8130: reply(c.call(sceSdSetEffectAttr, {command & 0xf, d})); break;
            case 0x8140: c.call(sceSdGetEffectAttr, {command & 0xf, gReply}); break;
            case 0x8150: reply(c.call(sceSdClearEffectWorkArea, {u32(4), u32(8), u32(0xc)})); break;
            case 0x8f10: reply(c.call(kSetPriority, {u32(4), u32(8)})); break;
            case 0xe620:
                c.w32(fp + 0x18, 0x2000000);
                c.w32(fp + 0x20, kCallbackThread);
                c.w32(fp + 0x28, c.r32(gCallbackPriority));
                c.w32(fp + 0x24, 0x800);
                c.w32(fp + 0x1c, 0);
                c.w32(gCallbackThread, c.call(CreateThread, {fp + 0x18}));
                c.call(StartThread, {c.r32(gCallbackThread), 0});
                c.call(printf_, {0x4b660});
                break;
            default: c.call(printf_, {0x4b680, u32(0)}); break;
            }
            frame.leave(c, gReply);
        }

        // The callbacks (interrupt context): which one fired kept, the callback thread woken. 1.
        void wake(Call &c, uint32_t which, int homed)
        {
            const iop::Frame frame{0x18, 0};
            frame.enter(c, 0, homed);
            c.w32(gCallback, which);
            c.call(iWakeupThread, {c.r32(gCallbackThread)});
            frame.leave(c, 1);
        }
        void transCallback0(Call &c) { wake(c, 1, 1); }
        void transCallback1(Call &c) { wake(c, 2, 1); }
        void irqCallback(Call &c) { wake(c, 3, 1); }
        void transIntr0(Call &c) { wake(c, 11, 2); }
        void transIntr1(Call &c) { wake(c, 12, 2); }
        void spu2Intr(Call &c)
        {
            const iop::Frame frame{0x18, 0};
            const uint32_t fp = frame.enter(c, 0, 2);
            c.w32(gCallback, 13);
            c.w32(gCallback + 4, c.r32(fp + 0x18));
            c.call(iWakeupThread, {c.r32(gCallbackThread)});
            frame.leave(c, 1);
        }

        // The callback thread: the EE's callback service (0x80000704) bound (the module hangs if it cannot be, and
        // tries again until the EE has it), then forever: what fired sent to the EE, then asleep until the next.
        constexpr iop::Frame kCallbacks{0x30, 0};
        constexpr uint32_t kCallbacksWoke = 0x4b030; // after SleepThread
        void callbackLoop(Call &c)
        {
            for (;;)
            {
                if (c.r32(gCallback))
                {
                    c.call(sceSifCallRpc, {gClient, 0, 0, gCallback, 0x40, 0, 0, 0, 0});
                    c.w32(gCallback, 0);
                }
                uint32_t v;
                if (!iop::wait(c, SleepThread, {}, kCallbacksWoke, v))
                    return;
            }
        }
        void callbackLoopStart(Call &c)
        {
            kCallbacks.enter(c, 0, 0);
            callbackLoop(c);
        }
        void callbacksWoke(Call &c) { callbackLoop(c); }
        void callbackThread(Call &c)
        {
            const iop::Frame frame{0x20, 0};
            frame.enter(c, 0, 0);
            c.w32(gCallback, 0);
            if (static_cast<int32_t>(c.call(sceSifBindRpc, {gClient, 0x80000704, 0})) < 0)
            {
                c.call(printf_, {0x4b6b0});
                throw std::runtime_error("SDRDRV: the EE's callback service does not bind (the module hangs)");
            }
            if (c.r32(gClient + 0x24) == 0)
                throw std::runtime_error("SDRDRV: the EE's callback service is not there yet");
            uint32_t v;
            if (iop::wait(c, kCallbackLoop, {}, 0x4b308, v)) // (it never returns)
                frame.leave(c, 0);
        }
    } // namespace

    void bindSdrdrv(bozo::native::irx::CompiledLibraries &host)
    {
        iop::bind(host, 0x4a100, start);
        iop::bind(host, kSetPriority, setPriority);
        iop::bind(host, kServerThread, serverThread);
        iop::bindResume(host, kServerDone, serverDone);
        iop::bind(host, kHandler, handler);
        iop::bind(host, kCallbackLoop, callbackLoopStart);
        iop::bindResume(host, kCallbacksWoke, callbacksWoke);
        iop::bind(host, kTransCallback0, transCallback0);
        iop::bind(host, kTransCallback1, transCallback1);
        iop::bind(host, kIrqCallback, irqCallback);
        iop::bind(host, kTransIntr0, transIntr0);
        iop::bind(host, kTransIntr1, transIntr1);
        iop::bind(host, kSpu2Intr, spu2Intr);
        iop::bind(host, kCallbackThread, callbackThread);
    }
} // namespace oni::drivers
