// SNDDRVCD.IRX natively: Capcom's sound driver for Onimusha (its symbols name every function and global; the names
// below are its own). The game sends it commands by SIF RPC (_CpDivideIOPCom: sequences, banks, sound effects, the
// ADS voice streams); a 4 ms hardware timer (CpTimerHandler) wakes its driver thread (_CpDriverThread), which ticks
// Sony's MIDI sequencer and synthesizer (modmidi, modhsyn) and keeps the sound effect slots.
//
// Its globals stay where the module keeps them (base 0x58d00 + the symbol's offset).
#include "oni_iop.h"
#include "oni_sound_native.h"

#include <cstdint>
#include <stdexcept>
#include <string>

namespace oni::drivers
{
    namespace
    {
        using iop::Call;

        // Imports.
        constexpr uint32_t sceSdInit = 0x656b4, sceSdSetParam = 0x656bc, sceSdGetParam = 0x656c4, sceSdSetSwitch = 0x656cc,
                           sceSdGetSwitch = 0x656d4, sceSdSetAddr = 0x656dc, sceSdGetAddr = 0x656e4, sceSdSetCoreAttr = 0x656ec,
                           sceSdNote2Pitch = 0x656f4, sceSdVoiceTrans = 0x656fc, sceSdVoiceTransStatus = 0x65704,
                           sceSdSetEffectAttr = 0x6570c, sceSdGetEffectAttr = 0x65714, sceSdSetTransIntrHandler = 0x6571c,
                           sceSdSetSpu2IntrHandler = 0x65724;
        constexpr uint32_t sceMidi_Init = 0x65748, sceMidi_ATick = 0x65750, sceMidi_Load = 0x65758,
                           sceMidi_SelectMidi = 0x65760, sceMidi_MidiPlaySwitch = 0x65768, sceMidi_MidiSetLocation = 0x65770,
                           sceMidi_MidiSetVolume = 0x65778, sceMidi_MidiVolumeChange = 0x65780,
                           sceMidi_MidiSetAbsoluteTempo = 0x65788, sceMidi_MidiGetAbsoluteTempo = 0x65790,
                           sceMidi_MidiSetRelativeTempo = 0x65798, sceMidi_MidiGetRelativeTempo = 0x657a0;
        constexpr uint32_t sceHSyn_Init = 0x657c4, sceHSyn_ATick = 0x657cc, sceHSyn_Load = 0x657d4,
                           sceHSyn_SetReservVoice = 0x657dc, sceHSyn_SetVolume = 0x657e4, sceHSyn_ResetAllControler = 0x657ec,
                           sceHSyn_SetVoiceStatBuffer = 0x657f4, sceHSyn_SetOutputMode = 0x657fc, sceMSIn_Init = 0x65820;
        constexpr uint32_t AllocSysMemory = 0x65844, FreeSysMemory = 0x6584c, RegisterIntrHandler = 0x65870,
                           ReleaseIntrHandler = 0x65878, EnableIntr = 0x65880, DisableIntr = 0x65888, CpuDisableIntr = 0x65890,
                           CpuEnableIntr = 0x65898, ioOpen = 0x658bc, ioClose = 0x658c4, ioRead = 0x658cc, ioLseek = 0x658d4,
                           FlushDcache = 0x658f8, RegisterLibraryEntries = 0x65900, sceSifInitRpc = 0x65924,
                           sceSifBindRpc = 0x6592c, sceSifCallRpc = 0x65934, sceSifRegisterRpc = 0x6593c,
                           sceSifCheckStatRpc = 0x65944, sceSifSetRpcQueue = 0x6594c, sceSifRpcLoop = 0x65954,
                           sceSifSetDChain = 0x65978, sceSifSetDma = 0x65980, printf_ = 0x659a4, memcpy_ = 0x659c8,
                           memmove_ = 0x659d0, memset_ = 0x659d8, strcat_ = 0x659e0, strrchr_ = 0x659e8, strtol_ = 0x659f0,
                           CreateThread = 0x65a14, DeleteThread = 0x65a1c, StartThread = 0x65a24, TerminateThread = 0x65a2c,
                           ChangeThreadPriority = 0x65a34, DelayThread = 0x65a3c, CreateSema = 0x65a60, DeleteSema = 0x65a68,
                           SignalSema = 0x65a70, iSignalSema = 0x65a78, WaitSema = 0x65a80, AllocHardTimer = 0x65aa4,
                           FreeHardTimer = 0x65aac, SetTimerMode = 0x65ab4, GetTimerStatus = 0x65abc,
                           GetTimerCounter = 0x65ac4, SetTimerCompare = 0x65acc, GetHardTimerIntrCode = 0x65ad4;

        // Globals (0x58d00 + the symbol's offset; generated from the module's symbol table).
        constexpr uint32_t gCpDriverComStr = 0x65f60; // 0 bytes
        constexpr uint32_t gToSPU2HandlerData = 0x66020; // 0 bytes
        constexpr uint32_t Module = 0x660b0; // 0 bytes
        constexpr uint32_t gAdsSem = 0x660f0; // 0 bytes
        constexpr uint32_t gAdsThreadID = 0x660f4; // 0 bytes
        constexpr uint32_t gAdsOneChBuf_size = 0x660f8; // 0 bytes
        constexpr uint32_t gAdsOneChBuf_half = 0x660fc; // 0 bytes
        constexpr uint32_t gBufIOPFile = 0x66100; // 0 bytes
        constexpr uint32_t gBufIop = 0x66104; // 0 bytes
        constexpr uint32_t gFd = 0x6610c; // 0 bytes
        constexpr uint32_t gAdsInitialFlag = 0x66110; // 0 bytes
        constexpr uint32_t gTransStat = 0x66114; // 0 bytes
        constexpr uint32_t gTransLastRemainFlag = 0x66118; // 0 bytes
        constexpr uint32_t gReadSizeRemain = 0x6611c; // 0 bytes
        constexpr uint32_t gBufSide = 0x66120; // 0 bytes
        constexpr uint32_t gAdsStart = 0x66124; // 0 bytes
        constexpr uint32_t gAdsStop = 0x66128; // 0 bytes
        constexpr uint32_t gAdsStatus = 0x6612c; // 0 bytes
        constexpr uint32_t gAdsStatusBack = 0x66130; // 0 bytes
        constexpr uint32_t gAdsVolumeBack = 0x66134; // 0 bytes
        constexpr uint32_t gAdsIsPlaying = 0x66138; // 0 bytes
        constexpr uint32_t gAdsPauseFlag = 0x6613c; // 0 bytes
        constexpr uint32_t gAdsPausePos = 0x66140; // 0 bytes
        constexpr uint32_t retVal_22 = 0x66150; // 4 bytes
        constexpr uint32_t retVal_25 = 0x66154; // 4 bytes
        constexpr uint32_t transBsmSt = 0x66158; // 4 bytes
        constexpr uint32_t bufSampleSetParam_17 = 0x66160; // 4 bytes
        constexpr uint32_t bufVagParam_19 = 0x66168; // 8 bytes
        constexpr uint32_t gNowAdsPlaying = 0x66170; // 4 bytes
        constexpr uint32_t gAdsPadingSize = 0x66174; // 4 bytes
        constexpr uint32_t gOldstat = 0x66178; // 4 bytes
        constexpr uint32_t gMOutBfCtx = 0x66180; // 8 bytes
        constexpr uint32_t gDriveTHSemaID = 0x66188; // 4 bytes
        constexpr uint32_t gBDTransBufPtr = 0x6618c; // 4 bytes
        constexpr uint32_t gIOPComRecieveTHID = 0x66190; // 4 bytes
        constexpr uint32_t gArg_CpDriverThread = 0x66198; // 8 bytes
        constexpr uint32_t gTimerID = 0x661a0; // 4 bytes
        constexpr uint32_t gCounter_8ms = 0x661a4; // 4 bytes
        constexpr uint32_t gWaitFlag = 0x661a8; // 4 bytes
        constexpr uint32_t gSEMasterVol = 0x661ac; // 4 bytes
        constexpr uint32_t gIOPComRecieve_2THID = 0x661b0; // 4 bytes
        constexpr uint32_t gSEKeyOnSwBuf = 0x661b4; // 4 bytes
        constexpr uint32_t gSynthGrp = 0x661b8; // 8 bytes
        constexpr uint32_t gDriveTHID = 0x661c0; // 4 bytes
        constexpr uint32_t gCounter_4ms = 0x661c4; // 4 bytes
        constexpr uint32_t gOutputMode = 0x661c8; // 4 bytes
        constexpr uint32_t gAdrEEStat = 0x661cc; // 4 bytes
        constexpr uint32_t gTransDmaDataIOPToEECueNo = 0x661d0; // 4 bytes
        constexpr uint32_t gBGMMasterVol = 0x661d4; // 4 bytes
        constexpr uint32_t gMSInCtx = 0x661d8; // 8 bytes
        constexpr uint32_t gCounter_16ms = 0x661e0; // 4 bytes
        constexpr uint32_t gExtendMidMsg = 0x661e8; // 7 bytes
        constexpr uint32_t gMyDebugVal = 0x661f0; // 4 bytes
        constexpr uint32_t IopQd_10 = 0x66200; // 24 bytes
        constexpr uint32_t IopSd_11 = 0x66218; // 68 bytes
        constexpr uint32_t IopQd_2_16 = 0x66260; // 24 bytes
        constexpr uint32_t IopSd_2_17 = 0x66278; // 68 bytes
        constexpr uint32_t bufHdChunk_10 = 0x662c0; // 36 bytes
        constexpr uint32_t bufPrgChunk_11 = 0x662e8; // 16 bytes
        constexpr uint32_t bufSampleSetChunk_12 = 0x662f8; // 16 bytes
        constexpr uint32_t bufSampleChunk_13 = 0x66308; // 16 bytes
        constexpr uint32_t bufVagInfoChunk_14 = 0x66318; // 16 bytes
        constexpr uint32_t bufProgramParam_15 = 0x66328; // 36 bytes
        constexpr uint32_t bufSplitBlock_16 = 0x66350; // 20 bytes
        constexpr uint32_t bufSampleParam_18 = 0x66368; // 42 bytes
        constexpr uint32_t jc_48 = 0x66398; // 32 bytes
        constexpr uint32_t gAdsEnv = 0x663c0; // 108 bytes
        constexpr uint32_t gAdsInfo = 0x66430; // 56 bytes
        constexpr uint32_t gToTransHandlerData = 0x66468; // 112 bytes
        constexpr uint32_t gMidInBfCtx = 0x664e0; // 64 bytes
        constexpr uint32_t gIOPComRecieveTHParam = 0x66520; // 20 bytes
        constexpr uint32_t gJamTB = 0x66540; // 5632 bytes
        constexpr uint32_t gDriveTHParam = 0x67b40; // 20 bytes
        constexpr uint32_t gEffectAtr = 0x67b60; // 40 bytes
        constexpr uint32_t gIOP_CliendData = 0x67b90; // 40 bytes
        constexpr uint32_t gIOPStat = 0x67bc0; // 128 bytes
        constexpr uint32_t gIOPComRecieve_2THParam = 0x67c40; // 20 bytes
        constexpr uint32_t gTransDmaDataIOPToEE = 0x67c60; // 16 bytes
        constexpr uint32_t gMidiEnv = 0x67c70; // 2208 bytes
        constexpr uint32_t gMidiCtx = 0x68510; // 20 bytes
        constexpr uint32_t gSPU2Reg = 0x68530; // 64 bytes
        constexpr uint32_t gRing_buf = 0x68570; // 163840 bytes
        constexpr uint32_t gDriveTHSemaParam = 0x90570; // 16 bytes
        constexpr uint32_t gSESlot = 0x90580; // 1168 bytes
        constexpr uint32_t gIOPJSLCom = 0x90a10; // 32 bytes
        constexpr uint32_t gBgmSmooth = 0x90a30; // 64 bytes
        constexpr uint32_t gMSInGrp = 0x90a70; // 16 bytes
        constexpr uint32_t gSndDrvParam = 0x90a80; // 16 bytes
        constexpr uint32_t gSynthCtx = 0x90a90; // 20 bytes
        constexpr uint32_t gMidiStreamBf_SE = 0x90ab0; // 1032 bytes
        constexpr uint32_t gIOPRpcArg = 0x90ec0; // 512 bytes
        constexpr uint32_t gMidiGrp = 0x910c0; // 16 bytes
        constexpr uint32_t gSInBfCtx = 0x910d0; // 32 bytes
        constexpr uint32_t gBGMReqTablePtr = 0x910f0; // 16 bytes
        constexpr uint32_t gMidiStreamBf_Song = 0x91100; // 1032 bytes
        constexpr uint32_t gIOPRpcArg_2 = 0x91510; // 512 bytes
        constexpr uint32_t gSynthEnv = 0x91710; // 2608 bytes
        constexpr uint32_t gSynVstat = 0x92140; // 152 bytes
        constexpr uint32_t gMSinCtx = 0x921e0; // 20 bytes
        constexpr uint32_t gDataFromHD = 0x92200; // 232 bytes
        constexpr uint32_t gIOP_RetBuf = 0x922f0; // 512 bytes

        // --- The 4 ms timer.

        // CpTimerHandler (the timer's interrupt): when the timer reached its compare value (status bit 0x800), the
        // counters move (4, 8 and 16 ms) and the driver thread is signalled. 1: keep the handler.
        void CpTimerHandler(Call &c)
        {
            if (c.call(GetTimerStatus, {c.r32(gTimerID)}) & 0x800)
            {
                c.call(GetTimerCounter, {c.r32(gTimerID)});
                c.w32(gCounter_4ms, c.r32(gCounter_4ms) + 1);
                c.w32(gCounter_8ms, c.r32(gCounter_4ms) >> 1);
                c.w32(gCounter_16ms, c.r32(gCounter_4ms) >> 2);
                c.call(iSignalSema, {c.r32(gDriveTHSemaID)});
            }
            c.ret(1);
        }

        // CpSetTimer: a hardware timer (source 4, 16-bit, priority 1) with CpTimerHandler on its interrupt, compare
        // value 0x42, mode 0x158.
        constexpr uint32_t kTimerHandler = 0x58d00, kTimerHandlerArg = gWaitFlag;
        void CpSetTimer(Call &c)
        {
            c.w32(gTimerID, c.call(AllocHardTimer, {4, 0x10, 1}));
            const uint32_t code = c.call(GetHardTimerIntrCode, {c.r32(gTimerID)});
            c.call(RegisterIntrHandler, {code, 1, kTimerHandler, kTimerHandlerArg});
            c.call(SetTimerCompare, {c.r32(gTimerID), 0x42});
            c.ret(c.call(SetTimerMode, {c.r32(gTimerID), 0x158}));
        }
        void CpStartTimer(Call &c)
        {
            const uint32_t code = c.call(GetHardTimerIntrCode, {c.r32(gTimerID)});
            c.ret(c.call(EnableIntr, {code}));
        }
        void CpStopTimer(Call &c)
        {
            iop::Locals old(c, 8);
            const uint32_t code = c.call(GetHardTimerIntrCode, {c.r32(gTimerID)});
            c.ret(c.call(DisableIntr, {code, old.base}));
        }
        void CpClrTimer(Call &c)
        {
            iop::Locals old(c, 8);
            c.call(DisableIntr, {c.call(GetHardTimerIntrCode, {c.r32(gTimerID)}), old.base});
            c.call(ReleaseIntrHandler, {c.call(GetHardTimerIntrCode, {c.r32(gTimerID)})});
            c.ret(c.call(FreeHardTimer, {c.r32(gTimerID)}));
        }
        // CpWaitBase4ms(n): waits n timer periods by polling the counter (the IOP's clock does not move inside a call:
        // a wait that has not passed at once never would).
        void CpWaitBase4ms(Call &c)
        {
            const uint32_t start = c.r32(gCounter_4ms);
            if (c.r32(gCounter_4ms) - start < c.arg(0))
                throw std::runtime_error("SNDDRVCD: CpWaitBase4ms polls a counter that cannot move");
            c.ret(0);
        }

        // --- Small helpers.
        void CpInitGvar(Call &c)
        {
            c.w32(gMyDebugVal, 0);
            c.ret(c.call(memset_, {gSESlot, 0, 0x490}));
        }
        // CpIOPWait(n): a busy count down (nothing else).
        void CpIOPWait(Call &c)
        {
            const int32_t n = c.sarg(0);
            c.ret(static_cast<uint32_t>(n > 0 ? -1 : n - 1));
        }
        void CpShowIOPRemainMemory(Call &c) { c.ret(c.e.cpu.gpr[2]); }
        // A slot (0..47) as libsd's voice (core | voice << 1) and back.
        uint32_t CpSlot2Voice(uint32_t slot)
        {
            slot &= 0xffff;
            return slot < 0x18 ? (slot << 1) & 0xffff : (1 | ((slot - 0x18) << 1)) & 0xffff;
        }
        uint32_t CpVoice2Slot(uint32_t voice)
        {
            voice &= 0xffff;
            return (voice & 1) ? ((voice >> 1) + 0x18) & 0xffff : (voice >> 1) & 0xffff;
        }
        void CpGetFileSize(Call &c)
        {
            const uint32_t fd = c.arg(0);
            const uint32_t at = c.call(ioLseek, {fd, 0, 1});
            const uint32_t size = c.call(ioLseek, {fd, 0, 2});
            c.call(ioLseek, {fd, at, 0});
            c.ret(size);
        }
        void CpAllSlotKeyOff(Call &c)
        {
            c.call(sceSdSetSwitch, {0x1600, 0xffffffffu});
            c.ret(c.call(sceSdSetSwitch, {0x1601, 0xffffffffu}));
        }
        // CpGetFreeDMAChan: waits for a free transfer channel, then the first free one (0, 1; -1 none). The wait polls
        // (see CpWaitBase4ms).
        void CpGetFreeDMAChan(Call &c)
        {
            if (c.call(sceSdVoiceTransStatus, {0, 0}) == 0 && c.call(sceSdVoiceTransStatus, {1, 0}) == 0)
                throw std::runtime_error("SNDDRVCD: CpGetFreeDMAChan polls transfers that cannot end");
            if (c.call(sceSdVoiceTransStatus, {0, 0}) == 1)
                return c.ret(0);
            if (c.call(sceSdVoiceTransStatus, {1, 0}) == 1)
                return c.ret(1);
            c.ret(0xffffffffu);
        }

        // --- A voice slot's settings (slot 0..47; bit 15 of the slot or of the argument: raw values).
        uint32_t voiceOf(uint32_t slot) { return CpSlot2Voice(slot & 0x7fff); }
        // CpSetVPSlotVolume(slot, left, right, mode): VOLL / VOLR, 15-bit levels, or with mode bit 15 the sweep mode
        // and its 8-bit rate.
        void CpSetVPSlotVolume(Call &c)
        {
            const uint32_t slot = c.arg(0) & 0xffff, left = c.arg(1) & 0xffff, right = c.arg(2) & 0xffff,
                           mode = c.arg(3) & 0xffff;
            if (!(mode & 0x8000))
            {
                c.call(sceSdSetParam, {CpSlot2Voice(slot) & 0xffff, left & 0x7fff});
                return c.ret(c.call(sceSdSetParam, {(CpSlot2Voice(slot) | 0x100) & 0xffff, right & 0x7fff}));
            }
            c.call(sceSdSetParam, {CpSlot2Voice(slot) & 0xffff, (mode | (left & 0xff)) & 0xffff});
            c.ret(c.call(sceSdSetParam, {(CpSlot2Voice(slot) | 0x100) & 0xffff, (mode | (right & 0xff)) & 0xffff}));
        }
        // CpGetVPSlotVolume(slot): the current levels (VOLXL << 16 | VOLXR).
        void CpGetVPSlotVolume(Call &c)
        {
            const uint32_t slot = c.arg(0) & 0xffff;
            const uint32_t left = c.call(sceSdGetParam, {(CpSlot2Voice(slot) | 0x600) & 0xffff});
            const uint32_t right = c.call(sceSdGetParam, {(CpSlot2Voice(slot) | 0x700) & 0xffff});
            c.ret(((left & 0xffff) << 16) | (right & 0xffff));
        }
        // CpSetVPSlotPitch(slot, centre note, centre fine, note, fine, pitch): libsd's pitch for the note, or with slot
        // bit 15 the pitch itself.
        void CpSetVPSlotPitch(Call &c)
        {
            const uint32_t slot = c.arg(0) & 0xffff;
            if (slot & 0x8000)
                return c.ret(c.call(sceSdSetParam, {(voiceOf(slot) | 0x200) & 0xffff, c.arg(5) & 0xffff}));
            const uint32_t id = (voiceOf(slot) | 0x200) & 0xffff;
            const uint32_t pitch = c.call(sceSdNote2Pitch, {c.arg(1) & 0xffff, c.arg(2) & 0xffff, c.arg(3) & 0xffff,
                                                            static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(c.arg(4))))});
            c.ret(c.call(sceSdSetParam, {id, pitch & 0xffff}));
        }
        void CpGetVPSlotPitch(Call &c)
        {
            c.ret(c.call(sceSdGetParam, {(CpSlot2Voice(c.arg(0) & 0xffff) | 0x200) & 0xffff}) & 0xffff);
        }
        // CpSetVPSlotEnvelope(slot, params, raw): ADSR1 / ADSR2 from eight bytes (attack mode and rate, decay, sustain
        // level; sustain mode, rate, release mode and rate), or with slot bit 15 the raw words (raw >> 16, raw).
        void CpSetVPSlotEnvelope(Call &c)
        {
            const uint32_t slot = c.arg(0) & 0xffff, p = c.arg(1), raw = c.arg(2);
            if (slot & 0x8000)
            {
                c.call(sceSdSetParam, {(voiceOf(slot) | 0x300) & 0xffff, (raw >> 16) & 0xffff});
                return c.ret(c.call(sceSdSetParam, {(voiceOf(slot) | 0x400) & 0xffff, raw}));
            }
            const uint32_t adsr1 = ((c.r8(p) << 8) | ((c.r8(p + 1) & 0x7f) << 8) | ((c.r8(p + 2) & 0xf) << 4) | (c.r8(p + 3) & 0xf)) & 0xffff;
            c.call(sceSdSetParam, {(voiceOf(slot) | 0x300) & 0xffff, adsr1});
            const uint32_t adsr2 = (c.r8(p + 6) | (c.r8(p + 4) << 13) | ((c.r8(p + 5) & 0x7f) << 6) | (c.r8(p + 7) & 0x1f)) & 0xffff;
            c.ret(c.call(sceSdSetParam, {(voiceOf(slot) | 0x400) & 0xffff, adsr2}));
        }
        // CpGetVPSlotEnvelope(slot, params): the reverse (raw words at +8 / +0xa with slot bit 15).
        void CpGetVPSlotEnvelope(Call &c)
        {
            const uint32_t slot = c.arg(0) & 0xffff, p = c.arg(1);
            if (slot & 0x8000)
            {
                c.w16(p + 8, c.call(sceSdGetParam, {(voiceOf(slot) | 0x300) & 0xffff}));
                const uint32_t r = c.call(sceSdGetParam, {(voiceOf(slot) | 0x400) & 0xffff});
                c.w16(p + 0xa, r);
                return c.ret(r);
            }
            const uint32_t adsr1 = c.call(sceSdGetParam, {(voiceOf(slot) | 0x300) & 0xffff}) & 0xffff;
            c.w8(p, (adsr1 >> 8) & 0x80);
            c.w8(p + 1, (adsr1 >> 8) & 0x7f);
            c.w8(p + 2, (adsr1 >> 4) & 0xf);
            c.w8(p + 3, adsr1 & 0xf);
            const uint32_t adsr2 = c.call(sceSdGetParam, {(voiceOf(slot) | 0x400) & 0xffff}) & 0xffff;
            c.w8(p + 4, (adsr2 >> 13) & 7);
            c.w8(p + 5, (adsr2 >> 6) & 0x7f);
            c.w8(p + 6, adsr2 & 0x20);
            c.w8(p + 7, adsr2 & 0x1f);
            c.ret(p);
        }
        // --- A core's settings (core 0, 1; gEffectAtr: 20 bytes a core, +8 / +0xa the effect depths).
        void CpSetCoreOutputSelect(Call &c)
        {
            const uint32_t core = c.arg(0) & 0xffff;
            c.ret(c.call(sceSdSetParam, {(core | 0x800) & 0xffff, ((c.arg(1) & 0xffff) | (c.arg(2) & 0xffff) | (c.arg(3) & 0xffff)) & 0xffff}));
        }
        void CpGetCoreOutputSelect(Call &c)
        {
            c.ret(c.call(sceSdGetParam, {((c.arg(0) & 0xffff) | 0x800) & 0xffff}) & 0xffff);
        }
        // Two 16-bit core parameters as one word (first << 16 | second).
        uint32_t getPair(Call &c, uint32_t core, uint32_t first, uint32_t second)
        {
            const uint32_t a = c.call(sceSdGetParam, {(core | first) & 0xffff});
            const uint32_t b = c.call(sceSdGetParam, {(core | second) & 0xffff});
            return ((a & 0xffff) << 16) | (b & 0xffff);
        }
        // CpSetCoreMasterVol(core, left, right, mode): MVOLL / MVOLR, 15-bit, or with mode bit 15 its sweep (printed).
        constexpr uint32_t kMasterVolumeFormat = 0x65b90; // "L:%x, R:%x\n"
        void CpSetCoreMasterVol(Call &c)
        {
            const uint32_t core = c.arg(0) & 0xffff, left = c.arg(1) & 0xffff, right = c.arg(2) & 0xffff,
                           mode = c.arg(3) & 0xffff;
            if (!(mode & 0x8000))
            {
                c.call(sceSdSetParam, {(core | 0x980) & 0xffff, left & 0x7fff});
                return c.ret(c.call(sceSdSetParam, {(core | 0xa80) & 0xffff, right & 0x7fff}));
            }
            const uint32_t l = (mode | (left & 0xff)) & 0xffff, r = (mode | (right & 0xff)) & 0xffff;
            c.call(sceSdSetParam, {(core | 0x980) & 0xffff, l});
            c.call(sceSdSetParam, {(core | 0xa80) & 0xffff, r});
            c.ret(c.call(printf_, {kMasterVolumeFormat, l, r}));
        }
        void CpGetCoreMasterVol(Call &c) { c.ret(getPair(c, c.arg(0) & 0xffff, 0x980, 0xa80)); }
        // CpSetCoreEffectRetVol(core, left, right): EVOLL / EVOLR, kept in gEffectAtr.
        void CpSetCoreEffectRetVol(Call &c)
        {
            const uint32_t core = c.arg(0) & 0xffff, left = c.arg(1) & 0xffff, right = c.arg(2) & 0xffff;
            c.call(sceSdSetParam, {(core | 0xb80) & 0xffff, left});
            c.call(sceSdSetParam, {(core | 0xc80) & 0xffff, right});
            c.w16(gEffectAtr + core * 20 + 8, left);
            c.w16(gEffectAtr + core * 20 + 0xa, right);
            c.ret(core * 20);
        }
        void CpGetCoreEffectRetVol(Call &c)
        {
            const uint32_t core = c.arg(0) & 0xffff;
            c.w16(gEffectAtr + core * 20 + 8, c.call(sceSdGetParam, {(core | 0xb80) & 0xffff}));
            c.w16(gEffectAtr + core * 20 + 0xa, c.call(sceSdGetParam, {(core | 0xc80) & 0xffff, core}));
            c.ret((c.r16(gEffectAtr + core * 20 + 8) << 16) | c.r16(gEffectAtr + core * 20 + 0xa));
        }
        // AVOLL / AVOLR (the core's input) and BVOLL / BVOLR (the sound data input).
        void CpSetCoreInputVol(Call &c)
        {
            const uint32_t core = c.arg(0) & 0xffff;
            c.call(sceSdSetParam, {(core | 0xd80) & 0xffff, c.arg(1) & 0xffff});
            c.ret(c.call(sceSdSetParam, {(core | 0xe80) & 0xffff, c.arg(2) & 0xffff}));
        }
        void CpGetCoreInputVol(Call &c) { c.ret(getPair(c, c.arg(0) & 0xffff, 0xd80, 0xe80)); }
        void CpSetCoreSoundInputVol(Call &c)
        {
            const uint32_t core = c.arg(0) & 0xffff;
            c.call(sceSdSetParam, {(core | 0xf80) & 0xffff, c.arg(1) & 0xffff});
            c.ret(c.call(sceSdSetParam, {(core | 0x1080) & 0xffff, c.arg(2) & 0xffff}));
        }
        void CpGetCoreSoundInputVol(Call &c) { c.ret(getPair(c, c.arg(0) & 0xffff, 0xf80, 0x1080)); }
        // The core's effect attributes from / into gEffectAtr.
        void CpSetCoreEffectAttr(Call &c)
        {
            const uint32_t core = c.arg(0) & 0xffff;
            c.ret(c.call(sceSdSetEffectAttr, {core, gEffectAtr + core * 20}));
        }
        void CpGetCoreEffectAttr(Call &c)
        {
            const uint32_t core = c.arg(0) & 0xffff;
            if (core != 0 && core != 1)
                return c.ret(core);
            c.ret(c.call(sceSdGetEffectAttr, {core, gEffectAtr + core * 20}));
        }

        // --- Per-slot switches (a core's mask: the slot's voice bit).
        uint32_t coreOf(uint32_t slot) { return CpSlot2Voice(slot) & 1; }
        uint32_t numberOf(uint32_t slot) { return (CpSlot2Voice(slot) >> 1) & 0x1f; }
        // Pitch modulation (PMON) on for a slot (not voice 0: nothing modulates it); its state (-1 for voice 0).
        void CpSetSWSlotPitchMod(Call &c)
        {
            const uint32_t slot = c.arg(0) & 0xffff, n = numberOf(slot);
            if (!n)
                return c.ret(0);
            const uint32_t mask = c.call(sceSdGetSwitch, {(coreOf(slot) | 0x1300) & 0xffff}) | (1u << n);
            c.ret(c.call(sceSdSetSwitch, {(coreOf(slot) | 0x1300) & 0xffff, mask}));
        }
        void CpGetSWSlotPitchMod(Call &c)
        {
            const uint32_t slot = c.arg(0) & 0xffff, n = numberOf(slot);
            if (!n)
                return c.ret(0xffffffffu);
            c.ret((c.call(sceSdGetSwitch, {(coreOf(slot) | 0x1300) & 0xffff}) >> n) & 1);
        }
        // The noise generator as a slot's source (NON).
        void CpSetSWNoiseSrcToVoice(Call &c)
        {
            const uint32_t slot = c.arg(0) & 0xffff, n = numberOf(slot);
            const uint32_t mask = c.call(sceSdGetSwitch, {(coreOf(slot) | 0x1400) & 0xffff}) | (1u << n);
            c.ret(c.call(sceSdSetSwitch, {(coreOf(slot) | 0x1400) & 0xffff, mask}));
        }
        void CpGetSWNoiseSrcToVoice(Call &c)
        {
            const uint32_t slot = c.arg(0) & 0xffff, n = numberOf(slot);
            c.ret((c.call(sceSdGetSwitch, {(coreOf(slot) | 0x1400) & 0xffff}) >> n) & 1);
        }
        // Key on / off a slot, or with bit 15 a core's mask (the slot's low bits the core).
        void keySwitch(Call &c, uint32_t which)
        {
            const uint32_t slot = c.arg(0) & 0xffff;
            if (slot & 0x8000)
                return c.ret(c.call(sceSdSetSwitch, {((slot & 0x7fff) | which) & 0xffff, c.arg(1)}));
            const uint32_t mask = 1u << numberOf(slot & 0x7fff);
            c.ret(c.call(sceSdSetSwitch, {(coreOf(slot & 0x7fff) | which) & 0xffff, mask}));
        }
        // 0 when the slot's voice has ended (ENDX), else 1.
        uint32_t CpCheckKeyStatus(Call &c, uint32_t slot)
        {
            slot &= 0xffff;
            const uint32_t n = numberOf(slot);
            const uint32_t ended = c.call(sceSdGetSwitch, {(coreOf(slot) | 0x1700) & 0xffff});
            return ((ended >> n) & 1) ? 0 : 1;
        }
        // The first slot from start whose voice has ended; -1 when none.
        void CpSearchFreeSlot(Call &c)
        {
            for (uint32_t slot = c.arg(0) & 0xffff; slot < 0x30; slot = (slot + 1) & 0xffff)
                if (!(CpCheckKeyStatus(c, slot) & 0xffff))
                    return c.ret(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(slot))));
            c.ret(0xffffffffu);
        }
        // CpSetSWVoiceMixing(slot, mix: 0x1000 dry left, 0x100 dry right, 0x10 wet left, 1 wet right): the dry masks
        // get the slot's bit, the wet masks are replaced by it (as the driver does).
        void CpSetSWVoiceMixing(Call &c)
        {
            const uint32_t slot = c.arg(0) & 0xffff, mix = c.arg(1) & 0xffff;
            const uint32_t n = numberOf(slot), core = coreOf(slot);
            uint32_t m = c.call(sceSdGetSwitch, {(core | 0x1800) & 0xffff}) | (((mix >> 12) & 1) << n);
            c.call(sceSdSetSwitch, {(core | 0x1800) & 0xffff, m});
            m = c.call(sceSdGetSwitch, {(core | 0x1a00) & 0xffff}) | (((mix >> 8) & 1) << n);
            c.call(sceSdSetSwitch, {(core | 0x1a00) & 0xffff, m});
            c.call(sceSdGetSwitch, {(core | 0x1900) & 0xffff});
            c.call(sceSdSetSwitch, {(core | 0x1900) & 0xffff, ((mix >> 4) & 1) << n});
            c.call(sceSdGetSwitch, {(core | 0x1b00) & 0xffff});
            c.ret(c.call(sceSdSetSwitch, {(core | 0x1b00) & 0xffff, (mix & 1) << n}));
        }

        // --- Sound memory addresses: a core's ESA (0x1c00), EEA (0x1d00), TSA (0x1e00), IRQA (0x1f00); a slot's SSA
        // (0x2040), LSAX (0x2140), NAX (0x2240).
        void setCoreAddress(Call &c, uint32_t which, uint32_t value)
        {
            c.ret(c.call(sceSdSetAddr, {((c.arg(0) & 0xffff) | which) & 0xffff, value}));
        }
        void getCoreAddress(Call &c, uint32_t which) { c.ret(c.call(sceSdGetAddr, {((c.arg(0) & 0xffff) | which) & 0xffff})); }
        void setSlotAddress(Call &c, uint32_t which)
        {
            c.ret(c.call(sceSdSetAddr, {(CpSlot2Voice(c.arg(0) & 0xffff) | which) & 0xffff, c.arg(1) & 0x7ffff0}));
        }
        void getSlotAddress(Call &c, uint32_t which)
        {
            c.ret(c.call(sceSdGetAddr, {(CpSlot2Voice(c.arg(0) & 0xffff) | which) & 0xffff}));
        }

        void CpGetVPSlotNowEnvlopeVal(Call &c)
        {
            c.ret(c.call(sceSdGetParam, {(CpSlot2Voice(c.arg(0) & 0xffff) | 0x500) & 0xffff}) & 0xffff);
        }
    } // namespace

    void bindSnddrvcd(bozo::native::irx::CompiledLibraries &host)
    {
        using iop::Call;
        iop::bind(host, 0x58d00, CpTimerHandler);
        iop::bind(host, 0x58dc4, CpSetTimer);
        iop::bind(host, 0x58e6c, CpStartTimer);
        iop::bind(host, 0x58eb0, CpStopTimer);
        iop::bind(host, 0x58ef8, CpClrTimer);
        iop::bind(host, 0x58f60, CpWaitBase4ms);
        iop::bind(host, 0x5a510, CpInitGvar);
        iop::bind(host, 0x5a550, CpIOPWait);
        iop::bind(host, 0x5a598, CpShowIOPRemainMemory);
        iop::bind(host, 0x5a5b4, [](Call &c) { c.ret(CpSlot2Voice(c.arg(0))); });
        iop::bind(host, 0x5a64c, [](Call &c) { c.ret(CpVoice2Slot(c.arg(0))); });
        iop::bind(host, 0x5a6c4, [](Call &c) { c.ret(CpSlot2Voice(c.arg(0)) & 1); });
        iop::bind(host, 0x5a710, [](Call &c) { c.ret((CpSlot2Voice(c.arg(0)) >> 1) & 0x1f); });
        iop::bind(host, 0x5a768, CpGetFileSize);
        iop::bind(host, 0x5a7d8, CpAllSlotKeyOff);
        iop::bind(host, 0x5a814, CpGetFreeDMAChan);
        iop::bind(host, 0x5a8d4, CpSetVPSlotVolume);
        iop::bind(host, 0x5aa18, CpGetVPSlotVolume);
        iop::bind(host, 0x5aab8, CpSetVPSlotPitch);
        iop::bind(host, 0x5abb0, CpGetVPSlotPitch);
        iop::bind(host, 0x5ac08, CpSetVPSlotEnvelope);
        iop::bind(host, 0x5ae00, CpGetVPSlotEnvelope);
        iop::bind(host, 0x5afd4, CpGetVPSlotNowEnvlopeVal);
        iop::bind(host, 0x5b02c, CpSetCoreOutputSelect);
        iop::bind(host, 0x5b0b0, CpGetCoreOutputSelect);
        iop::bind(host, 0x5b100, CpSetCoreMasterVol);
        iop::bind(host, 0x5b270, CpGetCoreMasterVol);
        iop::bind(host, 0x5b2f0, CpSetCoreEffectRetVol);
        iop::bind(host, 0x5b3bc, CpGetCoreEffectRetVol);
        iop::bind(host, 0x5b4c4, CpSetCoreInputVol);
        iop::bind(host, 0x5b540, CpGetCoreInputVol);
        iop::bind(host, 0x5b5c0, CpSetCoreSoundInputVol);
        iop::bind(host, 0x5b63c, CpGetCoreSoundInputVol);
        iop::bind(host, 0x5b6bc, CpSetCoreEffectAttr);
        iop::bind(host, 0x5b71c, CpGetCoreEffectAttr);
        iop::bind(host, 0x5b7a4, CpSetSWSlotPitchMod);
        iop::bind(host, 0x5b85c, CpGetSWSlotPitchMod);
        iop::bind(host, 0x5b8fc, CpSetSWNoiseSrcToVoice);
        iop::bind(host, 0x5b9a4, CpGetSWNoiseSrcToVoice);
        iop::bind(host, 0x5ba24, [](Call &c) { keySwitch(c, 0x1500); });
        iop::bind(host, 0x5bb14, [](Call &c) { keySwitch(c, 0x1600); });
        iop::bind(host, 0x5bc04, [](Call &c) { c.ret(CpCheckKeyStatus(c, c.arg(0))); });
        iop::bind(host, 0x5bc9c, CpSearchFreeSlot);
        iop::bind(host, 0x5bd38, CpSetSWVoiceMixing);
        iop::bind(host, 0x5bf38, [](Call &c) { setCoreAddress(c, 0x1c00, c.arg(1) & 0x7fffff); });
        iop::bind(host, 0x5bf94, [](Call &c) { getCoreAddress(c, 0x1c00); });
        iop::bind(host, 0x5bfe4, [](Call &c) { setCoreAddress(c, 0x1d00, c.arg(1) | 0x1ffff); });
        iop::bind(host, 0x5c040, [](Call &c) { getCoreAddress(c, 0x1d00); });
        iop::bind(host, 0x5c090, [](Call &c) { setCoreAddress(c, 0x1e00, c.arg(1) & 0x7ffff0); });
        iop::bind(host, 0x5c0ec, [](Call &c) { getCoreAddress(c, 0x1e00); });
        iop::bind(host, 0x5c13c, [](Call &c) { setCoreAddress(c, 0x1f00, c.arg(1) & 0x7ffff0); });
        iop::bind(host, 0x5c198, [](Call &c) { getCoreAddress(c, 0x1f00); });
        iop::bind(host, 0x5c1e8, [](Call &c) { setSlotAddress(c, 0x2040); });
        iop::bind(host, 0x5c24c, [](Call &c) { getSlotAddress(c, 0x2040); });
        iop::bind(host, 0x5c2a4, [](Call &c) { setSlotAddress(c, 0x2140); });
        iop::bind(host, 0x5c308, [](Call &c) { getSlotAddress(c, 0x2140); });
        iop::bind(host, 0x5c360, [](Call &c) { getSlotAddress(c, 0x2240); });
    }
} // namespace oni::drivers
