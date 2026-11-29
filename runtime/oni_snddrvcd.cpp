// SNDDRVCD.IRX natively: Capcom's sound driver for Onimusha (its symbols name every function and global; the names
// below are its own). The game sends it commands by SIF RPC (_CpDivideIOPCom: sequences, banks, sound effects, the
// ADS voice streams); a 4 ms hardware timer (CpTimerHandler) wakes its driver thread (_CpDriverThread), which ticks
// Sony's MIDI sequencer and synthesizer (modmidi, modhsyn) and keeps the sound effect slots.
//
// Its globals stay where the module keeps them (base 0x58d00 + the symbol's offset).
#include "oni_iop.h"
#include "oni_sound_native.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>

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
        constexpr uint32_t kGp = 0x6e0a0; // the module's gp (_gp)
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

        // The module's functions (generated from its symbol table), for the calls still made through the host.
        namespace fn
        {
            constexpr uint32_t CpTimerHandler = 0x58d00;
            constexpr uint32_t CpSetTimer = 0x58dc4;
            constexpr uint32_t CpStartTimer = 0x58e6c;
            constexpr uint32_t CpStopTimer = 0x58eb0;
            constexpr uint32_t CpClrTimer = 0x58ef8;
            constexpr uint32_t CpWaitBase4ms = 0x58f60;
            constexpr uint32_t _CpSoundInitEntry = 0x58fd0;
            constexpr uint32_t CpIOPInit_RpcClient = 0x59144;
            constexpr uint32_t _CpDriverThread = 0x59210;
            constexpr uint32_t CpCreateSndDriveThread = 0x59700;
            constexpr uint32_t _CpIOPComRecieveThread = 0x59804;
            constexpr uint32_t CpCreateIOPComRecieveThread = 0x59888;
            constexpr uint32_t _CpIOPComRecieve_2Thread = 0x5994c;
            constexpr uint32_t CpCreateIOPComRecieve_2Thread = 0x599d0;
            constexpr uint32_t _CpDivideIOPCom = 0x59a94;
            constexpr uint32_t _CpDivideIOPCom_2 = 0x5a3c8;
            constexpr uint32_t CpInitGvar = 0x5a510;
            constexpr uint32_t CpIOPWait = 0x5a550;
            constexpr uint32_t CpShowIOPRemainMemory = 0x5a598;
            constexpr uint32_t CpSlot2Voice = 0x5a5b4;
            constexpr uint32_t CpVoice2Slot = 0x5a64c;
            constexpr uint32_t CpGetCoreNoFromVoice = 0x5a6c4;
            constexpr uint32_t CpGetVoiceNoFromVoice = 0x5a710;
            constexpr uint32_t CpGetFileSize = 0x5a768;
            constexpr uint32_t CpAllSlotKeyOff = 0x5a7d8;
            constexpr uint32_t CpGetFreeDMAChan = 0x5a814;
            constexpr uint32_t CpSetVPSlotVolume = 0x5a8d4;
            constexpr uint32_t CpGetVPSlotVolume = 0x5aa18;
            constexpr uint32_t CpSetVPSlotPitch = 0x5aab8;
            constexpr uint32_t CpGetVPSlotPitch = 0x5abb0;
            constexpr uint32_t CpSetVPSlotEnvelope = 0x5ac08;
            constexpr uint32_t CpGetVPSlotEnvelope = 0x5ae00;
            constexpr uint32_t CpGetVPSlotNowEnvlopeVal = 0x5afd4;
            constexpr uint32_t CpSetCoreOutputSelect = 0x5b02c;
            constexpr uint32_t CpGetCoreOutputSelect = 0x5b0b0;
            constexpr uint32_t CpSetCoreMasterVol = 0x5b100;
            constexpr uint32_t CpGetCoreMasterVol = 0x5b270;
            constexpr uint32_t CpSetCoreEffectRetVol = 0x5b2f0;
            constexpr uint32_t CpGetCoreEffectRetVol = 0x5b3bc;
            constexpr uint32_t CpSetCoreInputVol = 0x5b4c4;
            constexpr uint32_t CpGetCoreInputVol = 0x5b540;
            constexpr uint32_t CpSetCoreSoundInputVol = 0x5b5c0;
            constexpr uint32_t CpGetCoreSoundInputVol = 0x5b63c;
            constexpr uint32_t CpSetCoreEffectAttr = 0x5b6bc;
            constexpr uint32_t CpGetCoreEffectAttr = 0x5b71c;
            constexpr uint32_t CpSetSWSlotPitchMod = 0x5b7a4;
            constexpr uint32_t CpGetSWSlotPitchMod = 0x5b85c;
            constexpr uint32_t CpSetSWNoiseSrcToVoice = 0x5b8fc;
            constexpr uint32_t CpGetSWNoiseSrcToVoice = 0x5b9a4;
            constexpr uint32_t CpSetSWVoiceKeyOn = 0x5ba24;
            constexpr uint32_t CpSetSWVoiceKeyOff = 0x5bb14;
            constexpr uint32_t CpCheckKeyStatus = 0x5bc04;
            constexpr uint32_t CpSearchFreeSlot = 0x5bc9c;
            constexpr uint32_t CpSetSWVoiceMixing = 0x5bd38;
            constexpr uint32_t CpSetADREffectWorkStart = 0x5bf38;
            constexpr uint32_t CpGetADREffectWorkStart = 0x5bf94;
            constexpr uint32_t CpSetADREffectWorkEnd = 0x5bfe4;
            constexpr uint32_t CpGetADREffectWorkEnd = 0x5c040;
            constexpr uint32_t CpSetADRTransStart = 0x5c090;
            constexpr uint32_t CpGetADRTransStart = 0x5c0ec;
            constexpr uint32_t CpSetADRInterrupt = 0x5c13c;
            constexpr uint32_t CpGetADRInterrupt = 0x5c198;
            constexpr uint32_t CpSetADRWaveStart = 0x5c1e8;
            constexpr uint32_t CpGetADRWaveStart = 0x5c24c;
            constexpr uint32_t CpSetADRWaveLoop = 0x5c2a4;
            constexpr uint32_t CpGetADRWaveLoop = 0x5c308;
            constexpr uint32_t CpGetADRNextTransWave = 0x5c360;
            constexpr uint32_t _metaMsgCB = 0x5c3c0;
            constexpr uint32_t _repeatCB = 0x5c3f8;
            constexpr uint32_t CrearJamLoadSet = 0x5c424;
            constexpr uint32_t TransrateEESE_IOPSE = 0x5c504;
            constexpr uint32_t GetDataFromHD = 0x5ca3c;
            constexpr uint32_t PrintDataFromHD = 0x5d1a0;
            constexpr uint32_t CpInitCapcomSoundDriver = 0x5d200;
            constexpr uint32_t CpInitModuleContext = 0x5d3d8;
            constexpr uint32_t CpInitHardSynth = 0x5d670;
            constexpr uint32_t CpInitMidiSeqencer = 0x5d77c;
            constexpr uint32_t CpInitModmsin = 0x5daa4;
            constexpr uint32_t CpGetgIOPStatAddress = 0x5db20;
            constexpr uint32_t CpSelectReserveVoice = 0x5db68;
            constexpr uint32_t CpGetStatusFlag = 0x5dc04;
            constexpr uint32_t CpGetStatusParam = 0x5dcac;
            constexpr uint32_t CpSaveSPU2Register = 0x5dd30;
            constexpr uint32_t CpRestoreSPU2Register = 0x5dea4;
            constexpr uint32_t CpSifDmaTransIOPToEE = 0x5e060;
            constexpr uint32_t CpTransDma_IOPToEE = 0x5e214;
            constexpr uint32_t CpGetHSynVoiceStat = 0x5e2d8;
            constexpr uint32_t CpGetSECoreKeyOnStatus = 0x5e304;
            constexpr uint32_t CpInitSnddrv = 0x5e330;
            constexpr uint32_t CpRegisterJLS = 0x5e3d8;
            constexpr uint32_t CpClearJLS = 0x5e4b8;
            constexpr uint32_t CpConnectHdWithBD = 0x5e5f8;
            constexpr uint32_t CpConnectSqWithSlot = 0x5e828;
            constexpr uint32_t CpSqLoadToIOP = 0x5eabc;
            constexpr uint32_t CpHdLoadToIOP = 0x5edc0;
            constexpr uint32_t CpSDTLoadToIOP = 0x5f0c4;
            constexpr uint32_t CpSendWaveToSPU2 = 0x5f3c8;
            constexpr uint32_t CpSendDataIOPToSPU2 = 0x5f8b8;
            constexpr uint32_t CpSetEffect = 0x5fa00;
            constexpr uint32_t CpSetOutputMode = 0x5fcbc;
            constexpr uint32_t CpSqSelectMidiPlayBlock = 0x5fd5c;
            constexpr uint32_t CpSqSeek = 0x5fe4c;
            constexpr uint32_t CpSqStart = 0x5ff1c;
            constexpr uint32_t CpSqStop = 0x600f4;
            constexpr uint32_t CpSqSetMasterVolume = 0x6031c;
            constexpr uint32_t CpSqSetChannelVol = 0x603bc;
            constexpr uint32_t CpSqSetChannelRelativeVol = 0x604a8;
            constexpr uint32_t CpSqSetTempo = 0x60594;
            constexpr uint32_t CpSqGetTempo = 0x60664;
            constexpr uint32_t CpSqSetRelativeTempo = 0x60704;
            constexpr uint32_t CpSqGetRelativeTempo = 0x607d0;
            constexpr uint32_t CpSqCulcTempo = 0x60870;
            constexpr uint32_t CpSDTSetMasterVolume = 0x60900;
            constexpr uint32_t CpBdSetDinamicAllocVoice = 0x60968;
            constexpr uint32_t CpBdPlaySE = 0x609d4;
            constexpr uint32_t CpBdStopSE = 0x62240;
            constexpr uint32_t CpCall_EESndDriver = 0x62604;
            constexpr uint32_t _adsSpu2TransInt = 0x626f0;
            constexpr uint32_t _adsSpu2Int = 0x627d8;
            constexpr uint32_t _adsPlayTask = 0x62958;
            constexpr uint32_t adsSetVolumeDirect = 0x63054;
            constexpr uint32_t adsGetVolumeDirect = 0x633e4;
            constexpr uint32_t adsTransData = 0x63468;
            constexpr uint32_t adsMakeData = 0x6352c;
            constexpr uint32_t adsLoadData = 0x63964;
            constexpr uint32_t adsSpuStop = 0x640ec;
            constexpr uint32_t print_gAdsEnv = 0x641b0;
            constexpr uint32_t adsMakeFreeThread = 0x641ec;
            constexpr uint32_t showADSFileHeada = 0x64294;
            constexpr uint32_t adsAllocMemory = 0x64314;
            constexpr uint32_t adsMakeFreeMemory = 0x643c8;
            constexpr uint32_t adsThreadPrioDown = 0x644d4;
            constexpr uint32_t adsThreadPrioUp = 0x64550;
            constexpr uint32_t adsInit = 0x645cc;
            constexpr uint32_t adsOpen = 0x64748;
            constexpr uint32_t adsClose = 0x64ed8;
            constexpr uint32_t adsPlay = 0x64f8c;
            constexpr uint32_t adsStop = 0x651d4;
            constexpr uint32_t adsPause = 0x6524c;
            constexpr uint32_t adsVolumeSet = 0x65454;
            constexpr uint32_t adsVolumeGet = 0x654cc;
            constexpr uint32_t adsCheckPlayEnd = 0x6552c;
            constexpr uint32_t adsKillThread = 0x6555c;
        } // namespace fn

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
                return c.ret(c.call(sceSdSetParam, {(voiceOf(slot) | 0x400) & 0xffff, raw & 0xffff}));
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

        // --- Sequencer callbacks and bank lookups.
        // The MIDI player's meta event and loop callbacks: 1 (the sequencer's own handling).
        void _metaMsgCB(Call &c) { c.ret(1); }
        void _repeatCB(Call &c) { c.ret(1); }
        // A JLS (a jam: a sequence's load set) cleared to its defaults.
        void CrearJamLoadSet(Call &c)
        {
            const uint32_t p = c.arg(0);
            c.w8(p, 0);
            c.w32(p + 0x80, 0);
            c.w32(p + 0x84, 0);
            c.w32(p + 0x88, 0x5010);
            for (uint32_t off = 0x8c; off <= 0xa4; off += 4)
                c.w32(p + off, 0);
            c.w8(p + 0xa8, 0xff);
            c.w8(p + 0xa9, 0xff);
            c.w8(p + 0xaa, 0xff);
            c.w8(p + 0xab, 0xff);
            c.w32(p + 0xac, 0);
            c.ret(p);
        }
        // An EE sound effect request (type 1: 10 bytes, type 2: 11) as the driver's 20-byte form: flags (+0: 1, 2, 4,
        // 8, 0x10, 0x20), its program / sound number, volumes, pan, priority...
        void TransrateEESE_IOPSE(Call &c)
        {
            const uint32_t s = c.arg(0), d = c.arg(1);
            c.call(memset_, {d, 0, 0x14});
            auto orFlags = [&](uint32_t v) { c.w32(d, c.r32(d) | (v & 0xff)); };
            const uint32_t type = c.r8(s);
            if (type == 1)
            {
                c.w8(d + 4, c.r8(s + 1));
                orFlags((c.r8(s + 2) >> 7) & 1);
                c.w8(d + 8, c.r8(s + 2) & 0x7f);
                orFlags((c.r8(s + 3) >> 5) & 4);
                orFlags((c.r8(s + 3) >> 3) & 8);
                orFlags(c.r8(s + 3) & 0x20);
                c.w8(d + 7, c.r8(s + 3) & 0x1f);
                orFlags((c.r8(s + 4) >> 6) & 2);
                c.w8(d + 9, c.r8(s + 4) & 0x7f);
                c.w8(d + 0xa, c.r8(s + 5));
                c.w8(d + 0xb, c.r8(s + 6));
                c.w8(d + 0xc, (c.r8(s + 7) >> 4) & 0xf);
                c.w8(d + 0xd, c.r8(s + 7) & 7);
                c.w32(d, c.r32(d) | ((c.r8(s + 7) << 1) & 0x10));
                c.w8(d + 5, c.r8(s + 8) & 0x7f);
                c.w8(d + 6, c.r8(s + 9) & 0x7f);
                return c.ret(d);
            }
            if (type == 2)
            {
                c.w32(d + 4, (c.r8(s + 1) << 8) | c.r8(s + 2));
                orFlags((c.r8(s + 3) >> 7) & 1);
                c.w8(d + 0xb, c.r8(s + 3) & 0x7f);
                orFlags((c.r8(s + 4) >> 5) & 4);
                orFlags((c.r8(s + 4) >> 3) & 8);
                orFlags(c.r8(s + 4) & 0x20);
                c.w8(d + 0xa, c.r8(s + 4) & 0x1f);
                orFlags((c.r8(s + 5) >> 6) & 2);
                c.w8(d + 0xc, c.r8(s + 5) & 0x7f);
                c.w8(d + 0xd, c.r8(s + 6));
                c.w8(d + 0xe, c.r8(s + 7));
                c.w8(d + 0xf, (c.r8(s + 8) >> 4) & 0xf);
                c.w8(d + 0x10, c.r8(s + 8) & 7);
                c.w32(d, c.r32(d) | ((c.r8(s + 8) << 1) & 0x10));
                c.w8(d + 8, c.r8(s + 9) & 0x7f);
                c.w8(d + 9, c.r8(s + 0xa) & 0x7f);
                return c.ret(d);
            }
            c.ret(type);
        }
        // GetDataFromHD(request, -, hd, bd): a program's (request +5) split (+6) of an HD looked up into gDataFromHD
        // (+0 the programs, +4 the program, +8 the split, +0xc.. its parameters, +0x20 its sample set and +0x24 its
        // count, +0x26 its sample numbers, +0x3c / +0x44 the samples' and VAGs' tables, +0x48 each sample's 20 bytes,
        // its VAG's address in the BD at +0xc), through the module's chunk buffers.
        void GetDataFromHD(Call &c)
        {
            const uint32_t request = c.arg(0), hd = c.arg(2), bd = c.arg(3);
            c.call(memset_, {gDataFromHD, 0, 0xe8});
            c.call(memmove_, {bufHdChunk_10, hd + 0x10, 0x24});
            c.call(memmove_, {bufPrgChunk_11, hd + c.r32(bufHdChunk_10 + 0x14), 0x10});
            c.call(memmove_, {bufSampleSetChunk_12, hd + c.r32(bufHdChunk_10 + 0x18), 0x10});
            c.call(memmove_, {bufSampleChunk_13, hd + c.r32(bufHdChunk_10 + 0x1c), 0x10});
            c.call(memmove_, {bufVagInfoChunk_14, hd + c.r32(bufHdChunk_10 + 0x20), 0x10});
            c.w32(gDataFromHD, c.r32(bufPrgChunk_11 + 0xc));
            const uint32_t programs = hd + c.r32(bufHdChunk_10 + 0x14);
            c.w32(gDataFromHD + 4, programs + c.r32(programs + 0x10 + static_cast<uint32_t>(c.s8(request + 5)) * 4));
            c.call(memmove_, {bufProgramParam_15, c.r32(gDataFromHD + 4), 0x24});
            c.w32(gDataFromHD + 8, c.r32(gDataFromHD + 4) + c.r32(bufProgramParam_15) +
                                       static_cast<uint32_t>(c.s8(request + 6)) * c.r8(bufProgramParam_15 + 5));
            for (uint32_t k = 0; k < 6; ++k)
                c.w8(gDataFromHD + 0xc + k, c.r8(bufProgramParam_15 + 4 + k));
            c.call(memmove_, {bufSplitBlock_16, c.r32(gDataFromHD + 8), 0x14});
            c.w16(gDataFromHD + 0x12, c.r16(bufSplitBlock_16));
            c.w8(gDataFromHD + 0x14, c.r8(bufSplitBlock_16 + 2));
            c.w8(gDataFromHD + 0x15, c.r8(bufSplitBlock_16 + 4));
            c.w8(gDataFromHD + 0x16, c.r8(bufSplitBlock_16 + 5));
            for (uint32_t k = 0; k < 4; ++k)
                c.w8(gDataFromHD + 0x17 + k, c.r8(bufSplitBlock_16 + 0x10 + k));
            c.w32(gDataFromHD + 0x1c, c.r32(bufSampleSetChunk_12 + 0xc));
            const uint32_t sets = hd + c.r32(bufHdChunk_10 + 0x18);
            c.w32(gDataFromHD + 0x20, sets + c.r32(sets + 0x10 + c.r16(gDataFromHD + 0x12) * 4));
            c.call(memmove_, {bufSampleSetParam_17, c.r32(gDataFromHD + 0x20), 4});
            c.w8(gDataFromHD + 0x24, c.r8(bufSampleSetParam_17 + 3));
            uint32_t p = c.r32(gDataFromHD + 0x20) + 4;
            for (uint32_t i = 0; i < c.r8(gDataFromHD + 0x24); ++i, p += 2)
                c.call(memmove_, {gDataFromHD + 0x26 + 2 * i, p, 2});
            c.w32(gDataFromHD + 0x38, c.r32(bufSampleChunk_13 + 0xc));
            c.w32(gDataFromHD + 0x3c, hd + c.r32(bufHdChunk_10 + 0x1c) + ((c.r32(gDataFromHD + 0x38) + 1) << 2) + 0x10);
            c.w32(gDataFromHD + 0x40, c.r32(bufVagInfoChunk_14 + 0xc));
            c.w32(gDataFromHD + 0x44, hd + c.r32(bufHdChunk_10 + 0x20) + ((c.r32(gDataFromHD + 0x40) + 1) << 2) + 0x10);
            for (uint32_t i = 0; i < c.r8(gDataFromHD + 0x24); ++i)
            {
                const uint32_t index = c.r16(gDataFromHD + 0x26 + 2 * i);
                c.call(memmove_, {bufSampleParam_18, c.r32(gDataFromHD + 0x3c) + index * 42, 0x2a});
                const uint32_t e = gDataFromHD + 0x48 + i * 20;
                c.w8(e + 0, c.r8(bufSampleParam_18 + 0xb));
                c.w8(e + 1, c.r8(bufSampleParam_18 + 0xc));
                c.w8(e + 2, c.r8(bufSampleParam_18 + 0xd));
                c.w8(e + 3, c.r8(bufSampleParam_18 + 0x10));
                c.w16(e + 4, c.r16(bufSampleParam_18 + 0x12));
                c.w16(e + 6, c.r16(bufSampleParam_18 + 0x14));
                c.w8(e + 8, c.r8(bufSampleParam_18 + 0x29));
                c.call(memmove_, {bufVagParam_19, c.r32(gDataFromHD + 0x44) + c.r16(bufSampleParam_18) * 8, 8});
                c.w32(e + 0xc, c.r32(bufVagParam_19) + bd);
                c.w16(e + 0x10, c.r16(bufVagParam_19 + 4));
                c.w8(e + 0x12, c.r8(bufVagParam_19 + 6));
            }
            c.ret(0);
        }
        void PrintDataFromHD(Call &c) { c.ret(c.r8(c.arg(0) + 0x24)); }

        // CpInitCapcomSoundDriver: libsd started (-1 when it fails), both cores silent and keyed off, the SPU2's
        // interrupts on, each core's effect area at its end (the driver's parameters) with no effect, the master
        // volumes up, effect returns 0, every JLS cleared, effects and noise clock enabled.
        void CpInitCapcomSoundDriver(Call &c)
        {
            c.call(fn::CpInitGvar, {});
            c.call(CpuDisableIntr, {});
            if (c.call(sceSdInit, {0}) != 0)
                return c.ret(0xffffffffu);
            c.call(fn::CpSetCoreMasterVol, {0, 0, 0, 0});
            c.call(fn::CpSetCoreMasterVol, {1, 0, 0, 0});
            c.call(fn::CpAllSlotKeyOff, {});
            c.call(CpuEnableIntr, {});
            c.call(EnableIntr, {0x24});
            c.call(EnableIntr, {0x28});
            c.call(EnableIntr, {9});
            for (uint32_t core = 0; core < 2; ++core)
            {
                c.call(fn::CpSetADREffectWorkEnd, {core, c.r32(c.r32(gDriveTHParam + 4) + 4 * core)});
                const uint32_t a = gEffectAtr + 20 * core;
                c.w32(a + 4, 0x100);
                c.w16(a + 8, 0);
                c.w16(a + 0xa, 0);
                c.w32(a + 0xc, 0);
                c.w32(a + 0x10, 0);
                c.call(fn::CpSetCoreEffectAttr, {core});
            }
            c.call(fn::CpSetCoreMasterVol, {0, 0x3fff, 0x3fff, 0});
            c.call(fn::CpSetCoreMasterVol, {1, 0x3fff, 0x3fff, 0});
            c.call(fn::CpSetCoreEffectRetVol, {0, 0, 0});
            c.call(fn::CpSetCoreEffectRetVol, {1, 0, 0});
            c.call(fn::CpClearJLS, {0xffffffffu});
            c.call(sceSdSetCoreAttr, {2, 1});
            c.call(sceSdSetCoreAttr, {3, 1});
            c.call(sceSdSetCoreAttr, {10, 0x880});
            c.ret(0);
        }

        // --- The modules' contexts: Sony's sequencer (gMidiCtx: one port group, four MIDI players in gMidiEnv
        // (0x228 bytes each) writing to the song stream), its synthesizer (gSynthCtx: the song and sound effect
        // streams, gSynthEnv), the stream input (gMSinCtx: the sound effect stream).
        void CpInitModuleContext(Call &c)
        {
            c.w32(gMidiStreamBf_Song, 0x408);
            c.w32(gMidiStreamBf_Song + 4, 0);
            c.w32(gMidiStreamBf_SE, 0x408);
            c.w32(gMidiStreamBf_SE + 4, 0);
            c.w32(gMidiCtx, 2);
            c.w32(gMidiCtx + 4, gMidiGrp);
            c.w32(gMidiCtx + 0x10, 0);
            c.w32(gMidiCtx + 0xc, 0);
            c.w32(gMidiGrp, 8);
            c.w32(gMidiGrp + 4, gMidInBfCtx);
            c.w32(gMidiGrp + 8, 1);
            c.w32(gMidiGrp + 0xc, gMOutBfCtx);
            for (uint32_t k = 0; k < 4; ++k)
            {
                c.w32(gMidInBfCtx + 16 * k, 0);
                c.w32(gMidInBfCtx + 16 * k + 4, 0);
                c.w32(gMidInBfCtx + 16 * k + 8, 0);
                c.w32(gMidInBfCtx + 16 * k + 0xc, gMidiEnv + 0x228 * k);
            }
            c.w32(gMOutBfCtx, 0);
            c.w32(gMOutBfCtx + 4, gMidiStreamBf_Song);
            c.w32(gSynthCtx, 1);
            c.w32(gSynthCtx + 4, gSynthGrp);
            c.w32(gSynthCtx + 0x10, 0);
            c.w32(gSynthCtx + 0xc, 0);
            c.w32(gSynthGrp, 4);
            c.w32(gSynthGrp + 4, gSInBfCtx);
            c.w32(gSInBfCtx, 0);
            c.w32(gSInBfCtx + 4, gMidiStreamBf_Song);
            c.w32(gSInBfCtx + 8, 0);
            c.w32(gSInBfCtx + 0xc, gSynthEnv);
            c.w32(gSInBfCtx + 0x10, 0);
            c.w32(gSInBfCtx + 0x14, gMidiStreamBf_SE);
            c.w32(gSInBfCtx + 0x18, 0);
            c.w32(gSInBfCtx + 0x1c, gSynthEnv + 0x518);
            c.w32(gMSinCtx, 2);
            c.w32(gMSinCtx + 4, gMSInGrp);
            c.w32(gMSinCtx + 0x10, 0);
            c.w32(gMSinCtx + 0xc, 0);
            c.w32(gMSInGrp, 0);
            c.w32(gMSInGrp + 4, 0);
            c.w32(gMSInGrp + 8, 1);
            c.w32(gMSInGrp + 0xc, gMSInCtx);
            c.w32(gMSInCtx, 0);
            c.w32(gMSInCtx + 4, gMidiStreamBf_SE);
            c.ret(gMidiStreamBf_SE);
        }
        // CpInitHardSynth: the synthesizer started (its tick 0x1047), its two ports' states reset, its voice stats
        // kept in gSynVstat, every voice of core 1 reserved for the driver. -1 when it failed.
        void CpInitHardSynth(Call &c)
        {
            uint32_t result = 0xffffffffu;
            if (c.call(sceHSyn_Init, {gSynthCtx, 0x1047}) == 0)
            {
                c.w8(gSynthEnv, 0);
                c.w8(gSynthEnv + 1, 0x30);
                for (uint32_t off = 4; off <= 0x10; off += 4)
                    c.w32(gSynthEnv + off, 0);
                c.w8(gSynthEnv + 0x518, 0);
                c.w8(gSynthEnv + 0x519, 0x18);
                for (uint32_t off = 0x51c; off <= 0x528; off += 4)
                    c.w32(gSynthEnv + off, 0);
                c.call(sceHSyn_SetVoiceStatBuffer, {gSynVstat});
                result = 0;
            }
            iop::Locals request(c, 0x10);
            c.w32(request.base + 8, 0);
            c.w32(request.base + 0xc, 0xffffffffu);
            c.call(fn::CpSelectReserveVoice, {request.base});
            c.ret(result);
        }
        // CpInitMidiSeqencer: the sequencer started (tick 0x1047), each player's channels and master on output 0,
        // its meta and loop callbacks the driver's. -1 when it failed.
        void CpInitMidiSeqencer(Call &c)
        {
            if (c.call(sceMidi_Init, {gMidiCtx, 0x1047}) != 0)
                return c.ret(0xffffffffu);
            for (uint32_t ch = 0; ch < 16; ++ch)
                for (uint32_t k = 0; k < 4; ++k)
                    c.w16(gMidiEnv + 0x228 * k + 0x10 + 2 * ch, 1);
            for (uint32_t k = 0; k < 4; ++k)
            {
                const uint32_t p = gMidiEnv + 0x228 * k;
                c.w16(p + 0x30, 1);
                c.w32(p + 0x34, 0);
                c.w32(p + 0x38, gMidiStreamBf_Song);
                c.w32(p + 0x3c, fn::_metaMsgCB);
                c.w32(p + 0x40, gMidiStreamBf_Song);
                c.w32(p + 0x44, 0);
                c.w32(p + 0x48, gMidiStreamBf_Song);
                c.w32(p + 0x4c, fn::_repeatCB);
                c.w32(p + 0x50, gMidiStreamBf_Song);
            }
            c.ret(0);
        }
        void CpInitModmsin(Call &c) { c.ret(c.call(sceMSIn_Init, {gMSinCtx}) != 0 ? 0xffffffffu : 0); }
        // CpGetgIOPStatAddress(request): the EE's status buffer kept (request +8); the driver's status block.
        void CpGetgIOPStatAddress(Call &c)
        {
            c.w32(gAdrEEStat, c.r32(c.arg(0) + 8));
            c.ret(gIOPStat);
        }
        // CpSelectReserveVoice(request): the cores' reserved voice masks (request +8, +0xc) given to the synthesizer:
        // 0, or -1 when it refused.
        void CpSelectReserveVoice(Call &c)
        {
            iop::Locals masks(c, 8);
            c.w32(masks.base, c.r32(c.arg(0) + 8));
            c.w32(masks.base + 4, c.r32(c.arg(0) + 0xc));
            c.ret(c.call(sceHSyn_SetReservVoice, {masks.base}) == 0 ? 0 : 0xffffffffu);
        }
        // CpGetStatusFlag(jam): a JLS's status word (gJamTB: 32 of 0xb0 bytes, +0xac); 0 out of range.
        void CpGetStatusFlag(Call &c)
        {
            const int32_t jam = c.sarg(0);
            c.ret(jam >= 0 && jam < 0x20 ? c.r32(gJamTB + 0xb0 * static_cast<uint32_t>(jam) + 0xac) : 0);
        }
        // CpGetStatusParam: the BGM and SE master volumes and the output mode, in gSndDrvParam.
        void CpGetStatusParam(Call &c)
        {
            c.w32(gSndDrvParam, c.r32(gBGMMasterVol));
            c.w32(gSndDrvParam + 4, c.r32(gSEMasterVol));
            c.w32(gSndDrvParam + 8, c.r32(gOutputMode));
            c.ret(gSndDrvParam);
        }

        // --- The SPU2's master, input and mixing settings kept (gSPU2Reg) and put back.
        constexpr uint32_t kSavedParams[10] = {0x980, 0xa80, 0x981, 0xa81, 0xf80, 0x1080, 0xf81, 0x1081, 0x800, 0x801};
        constexpr uint32_t kSavedSwitches[8] = {0x1800, 0x1a00, 0x1801, 0x1a01, 0x1900, 0x1b00, 0x1901, 0x1b01};
        void CpSaveSPU2Register(Call &c)
        {
            for (uint32_t k = 0; k < 10; ++k)
                c.w16(gSPU2Reg + 2 * k, c.call(sceSdGetParam, {kSavedParams[k]}));
            for (uint32_t k = 0; k < 8; ++k)
                c.w32(gSPU2Reg + 0x20 + 4 * k, c.call(sceSdGetSwitch, {kSavedSwitches[k]}));
            c.ret(0);
        }
        void CpRestoreSPU2Register(Call &c)
        {
            for (uint32_t k = 0; k < 10; ++k)
                c.call(sceSdSetParam, {kSavedParams[k], c.r16(gSPU2Reg + 2 * k)});
            for (uint32_t k = 0; k < 8; ++k)
                c.call(sceSdSetSwitch, {kSavedSwitches[k], c.r32(gSPU2Reg + 0x20 + 4 * k)});
            c.ret(0);
        }

        // CpSifDmaTransIOPToEE(request: +8 source, +0xc destination, +0x10 size, +0x14 attribute, +0x18 mode): IOP
        // memory sent to the EE (sceSifSetDma, retried until it is queued). -1 too large, -2 a bad mode.
        void CpSifDmaTransIOPToEE(Call &c)
        {
            const uint32_t r = c.arg(0);
            if (0xffff0u < c.r32(r + 0x10))
                return c.ret(0xffffffffu);
            if (!(c.r32(r + 0x18) < 2))
                return c.ret(0xfffffffeu);
            for (int attempt = 0;; ++attempt)
            {
                for (uint32_t k = 0; k < 4; ++k)
                    c.w32(gTransDmaDataIOPToEE + 4 * k, c.r32(r + 8 + 4 * k));
                c.call(FlushDcache, {});
                c.call(CpuDisableIntr, {});
                c.w32(gTransDmaDataIOPToEECueNo, c.call(sceSifSetDma, {gTransDmaDataIOPToEE, 1}));
                c.call(CpuEnableIntr, {});
                if (c.r32(gTransDmaDataIOPToEECueNo))
                    break;
                if (attempt > 1000)
                    throw std::runtime_error("SNDDRVCD: sceSifSetDma never queues the transfer");
                c.call(fn::CpIOPWait, {1000});
            }
            c.ret(c.r32(gTransDmaDataIOPToEECueNo) ? 0 : 0xfffffffdu);
        }
        // CpTransDma_IOPToEE(source, destination, size, attribute, mode): the same through the module's request.
        void CpTransDma_IOPToEE(Call &c)
        {
            for (int k = 0; k < 5; ++k)
                c.w32(jc_48 + 8 + 4 * k, c.arg(k));
            c.ret(c.call(fn::CpSifDmaTransIOPToEE, {jc_48}) ? 0xffffffffu : 0);
        }
        void CpGetHSynVoiceStat(Call &c) { c.ret(gSynVstat); }
        void CpGetSECoreKeyOnStatus(Call &c) { c.ret(gSEKeyOnSwBuf); }
        // CpInitSnddrv: the timer stopped, everything set up again, every JLS cleared, the timer started.
        void CpInitSnddrv(Call &c)
        {
            c.call(fn::CpStopTimer, {});
            c.call(fn::CpInitCapcomSoundDriver, {});
            c.call(fn::CpInitModuleContext, {});
            c.call(fn::CpInitHardSynth, {});
            c.call(fn::CpInitMidiSeqencer, {});
            c.call(fn::CpInitModmsin, {});
            c.w32(gCounter_4ms, 0);
            c.w32(gCounter_8ms, 0);
            c.w32(gCounter_16ms, 0);
            c.call(fn::CpClearJLS, {0xffffffffu});
            c.call(fn::CpStartTimer, {});
            c.ret(0);
        }

        // CpRegisterJLS(set, n): a jam load set copied into gJamTB[n]. CpClearJLS(n): one cleared, or all with -1.
        void CpRegisterJLS(Call &c)
        {
            const uint32_t set = c.arg(0);
            const int32_t n = c.sarg(1);
            if (set == 0 || n < 0 || n >= 0x20)
                return c.ret(0xffffffffu);
            c.call(memcpy_, {gJamTB + 0xb0u * n, set, 0xb0});
            c.ret(0);
        }
        void CpClearJLS(Call &c)
        {
            const int32_t n = c.sarg(0);
            if (n == -1)
            {
                for (uint32_t k = 0; k < 0x20; ++k)
                    c.call(fn::CrearJamLoadSet, {gJamTB + 0xb0u * k});
                return c.ret(0);
            }
            if (n < 0 || n >= 0x20)
                return c.ret(0xffffffffu);
            c.call(fn::CrearJamLoadSet, {gJamTB + 0xb0u * n});
            c.ret(0);
        }

        // A jam load set's entry: +0x80 bank data (BD), +0x88 header (HD), +0x8c sequence (SQ), +0xa8 synth port,
        // +0xa9 bank number, +0xaa MIDI player, +0xac connected flags (1 HD/BD in the synth, 2 SQ in a player).
        uint32_t jamEntry(Call &c, uint32_t request) { return gJamTB + 0xb0u * c.r32(request); }
        // CpConnectHdWithBD(&n): the set's HD and BD loaded into its synth port. -1 one is missing, -2 refused.
        void CpConnectHdWithBD(Call &c)
        {
            const uint32_t e = jamEntry(c, c.arg(0));
            const uint32_t hd = c.r32(e + 0x88), bd = c.r32(e + 0x80);
            const uint32_t port = c.s8(e + 0xa8), bank = c.s8(e + 0xa9);
            if (hd == 0 || bd == 0)
                return c.ret(0xffffffffu);
            if (c.call(sceHSyn_Load, {gSynthCtx, port, hd, bd, bank}))
                return c.ret(0xfffffffeu);
            c.w32(e + 0xac, c.r32(e + 0xac) | 1);
            c.ret(0);
        }
        // CpConnectSqWithSlot(&n): the set's SQ given to its MIDI player (gBGMReqTablePtr[player] = the set).
        // -1 the player is busy (its stream flag 2), -2 refused.
        void CpConnectSqWithSlot(Call &c)
        {
            const uint32_t e = jamEntry(c, c.arg(0));
            const uint32_t sq = c.r32(e + 0x8c);
            const uint32_t player = c.s8(e + 0xaa);
            const uint32_t slot = (player << 4) + c.r32(c.r32(gMidiCtx + 4) + 4);
            auto busy = [&] { return (c.r32(c.r32(slot + 0xc) + 0xc) & 2) != 0; };
            if (busy())
                return c.ret(0xffffffffu);
            c.w32(slot + 4, sq);
            if (busy()) // the module waits for the flag to clear; nothing here could set it
                throw std::runtime_error("SNDDRVCD: CpConnectSqWithSlot waits on a busy MIDI player");
            if (c.call(sceMidi_Load, {gMidiCtx, player}))
                return c.ret(0xfffffffeu);
            c.w32(e + 0xac, c.r32(e + 0xac) | 2);
            c.w32(gBGMReqTablePtr + 4 * player, e);
            c.ret(0);
        }

        // Cp{Sq,Hd,SDT}LoadToIOP(&n): the set's file (its name at +0 plus an extension) read whole into the set's
        // buffer, the size kept, the loaded flag set; the receiving thread raised to 0x51 meanwhile, 0x1b after.
        // -1 no name or buffer, -5 the priority not changed. The module retries open and read forever.
        void loadToIOP(Call &c, uint32_t bufferAt, uint32_t sizeAt, uint32_t flag, uint32_t extension)
        {
            const uint32_t e = jamEntry(c, c.arg(0));
            const uint32_t buffer = c.r32(e + bufferAt);
            if (c.s8(e) == 0 || buffer == 0)
                return c.ret(0xffffffffu);
            c.call(strcat_, {e, extension});
            if (c.call(ChangeThreadPriority, {c.r32(gIOPComRecieveTHID), 0x51}))
                return c.ret(0xfffffffbu);
            const uint32_t fd = c.call(ioOpen, {e, 1});
            if (static_cast<int32_t>(fd) < 0)
                throw std::runtime_error("SNDDRVCD: a sound file does not open (the module retries forever)");
            c.w32(e + sizeAt, c.call(fn::CpGetFileSize, {fd}));
            if (static_cast<int32_t>(c.call(ioRead, {fd, buffer, c.r32(e + sizeAt)})) < 0)
                throw std::runtime_error("SNDDRVCD: a sound file does not read (the module retries forever)");
            c.w32(e + 0xac, c.r32(e + 0xac) | flag);
            c.call(ioClose, {fd});
            if (c.call(strrchr_, {e, '.'}))
                c.w8(c.call(strrchr_, {e, '.'}), 0);
            if (c.call(ChangeThreadPriority, {c.r32(gIOPComRecieveTHID), 0x1b}))
                return c.ret(0xfffffffbu);
            c.ret(0);
        }
        void CpSqLoadToIOP(Call &c) { loadToIOP(c, 0x8c, 0xa0, 4, 0x660c0); }
        void CpHdLoadToIOP(Call &c) { loadToIOP(c, 0x80, 0x94, 8, 0x660c4); }
        void CpSDTLoadToIOP(Call &c) { loadToIOP(c, 0x90, 0xa4, 0x20, 0x660c8); }

        // CpSendWaveToSPU2(&n): the set's bank data file read in chunks (+0x98 bytes) through its buffer (+0x84)
        // and sent to SPU2 memory at +0x88 on DMA channel 0, each send waited for. -1 no name, buffer or chunk
        // size, -5 a send refused (the file left open), -7 the priority of the second receiving thread not changed.
        void CpSendWaveToSPU2(Call &c)
        {
            const uint32_t e = jamEntry(c, c.arg(0));
            const uint32_t buffer = c.r32(e + 0x84), chunk = c.r32(e + 0x98);
            uint32_t spu = c.r32(e + 0x88);
            if (c.s8(e) == 0 || buffer == 0 || chunk == 0)
                return c.ret(0xffffffffu);
            c.call(strcat_, {e, 0x660d0});
            if (c.call(ChangeThreadPriority, {c.r32(gIOPComRecieve_2THID), 0x51}))
                return c.ret(0xfffffff9u);
            const uint32_t fd = c.call(ioOpen, {e, 1});
            if (static_cast<int32_t>(fd) < 0)
                throw std::runtime_error("SNDDRVCD: a wave file does not open (the module retries forever)");
            const int32_t size = static_cast<int32_t>(c.call(fn::CpGetFileSize, {fd}));
            const int32_t whole = size / static_cast<int32_t>(chunk);
            const uint32_t rest = static_cast<uint32_t>(size) - chunk * static_cast<uint32_t>(whole);
            auto send = [&](uint32_t bytes) {
                if (static_cast<int32_t>(c.call(ioRead, {fd, buffer, bytes})) < 0)
                    throw std::runtime_error("SNDDRVCD: a wave file does not read (the module retries forever)");
                if (static_cast<int32_t>(c.call(sceSdVoiceTrans, {0, 0, buffer, spu, bytes})) < 0)
                    return false;
                c.call(sceSdVoiceTransStatus, {0, 1});
                return true;
            };
            for (int32_t k = 0; k < whole; ++k, spu += chunk)
                if (!send(chunk))
                    return c.ret(0xfffffffbu);
            if (rest != 0 && !send(rest))
                return c.ret(0xfffffffbu);
            c.call(ioClose, {fd});
            c.w32(e + 0xac, c.r32(e + 0xac) | 0x10);
            if (c.call(strrchr_, {e, '.'}))
                c.w8(c.call(strrchr_, {e, '.'}), 0);
            if (c.call(ChangeThreadPriority, {c.r32(gIOPComRecieve_2THID), 0x1b}))
                return c.ret(0xfffffff9u);
            c.ret(0);
        }
        // CpSendDataIOPToSPU2(request: +8 IOP source, +0xc SPU2 destination, +0x10 size): one send on channel 0,
        // waited for. -1 a field is zero, -3 refused.
        void CpSendDataIOPToSPU2(Call &c)
        {
            const uint32_t r = c.arg(0);
            const uint32_t from = c.r32(r + 8), to = c.r32(r + 0xc), size = c.r32(r + 0x10);
            if (from == 0 || to == 0 || size == 0)
                return c.ret(0xffffffffu);
            if (static_cast<int32_t>(c.call(sceSdVoiceTrans, {0, 0, from, to, size})) < 0)
                return c.ret(0xfffffffdu);
            c.call(sceSdVoiceTransStatus, {0, 1});
            c.ret(0);
        }

        // CpSetEffect(request: +8 core, +0xc effect mode, +0x10/+0x14 return volumes, +0x18 0 volumes only, 1 a new
        // effect: the timer stopped, the core's effect off and silent, gEffectAtr[core] = mode | 0x100 with no
        // depth, delay or feedback, then set, given its volumes and turned on). -1 not core 0 or 1.
        void CpSetEffect(Call &c)
        {
            const uint32_t r = c.arg(0);
            const uint32_t core = c.r32(r + 8);
            if (core != 0 && core != 1)
                return c.ret(0xffffffffu);
            const uint32_t core16 = c.r16(r + 8), left = c.r16(r + 0x10), right = c.r16(r + 0x14);
            switch (c.r32(r + 0x18))
            {
            case 0: c.call(fn::CpSetCoreEffectRetVol, {core16, left, right}); break;
            case 1:
            {
                c.call(fn::CpStopTimer, {});
                c.call(fn::CpSetCoreEffectRetVol, {core16, 0, 0});
                c.call(sceSdSetCoreAttr, {(core16 | 2) & 0xffff, 0});
                const uint32_t attr = gEffectAtr + 20 * core;
                c.w32(attr + 4, c.r32(r + 0xc) | 0x100);
                c.w16(attr + 8, 0);
                c.w16(attr + 0xa, 0);
                c.w32(attr + 0xc, 0);
                c.w32(attr + 0x10, 0);
                c.call(fn::CpSetCoreEffectAttr, {core16});
                c.call(fn::CpSetCoreEffectRetVol, {core16, c.r16(r + 0x10), c.r16(r + 0x14)});
                c.call(sceSdSetCoreAttr, {(core16 | 2) & 0xffff, 1});
                c.call(fn::CpStartTimer, {});
                break;
            }
            default: break;
            }
            c.ret(0);
        }
        // CpSetOutputMode(request: +8 mode): the synthesizer's output mode, kept in gOutputMode when it takes it.
        void CpSetOutputMode(Call &c)
        {
            const uint32_t mode = c.r32(c.arg(0) + 8);
            const uint32_t v = c.call(sceHSyn_SetOutputMode, {mode});
            if (v == 0)
                c.w32(gOutputMode, mode);
            c.ret(v);
        }

        // --- The song requests: +0 the MIDI player's request number (gBGMReqTablePtr[n] = the jam load set).
        uint32_t songSet(Call &c, uint32_t request) { return c.r32(gBGMReqTablePtr + 4 * c.r32(request)); }
        uint32_t songPlayer(Call &c, uint32_t request) { return c.s8(songSet(c, request) + 0xaa); }
        bool playerPlaying(Call &c, uint32_t player)
        {
            const uint32_t slot = (player << 4) + c.r32(c.r32(gMidiCtx + 4) + 4);
            return (c.r32(c.r32(slot + 0xc) + 0xc) & 2) != 0;
        }
        // CpSqSelectMidiPlayBlock(&n): the set's block (+0xab) selected in its player. -1 refused.
        void CpSqSelectMidiPlayBlock(Call &c)
        {
            const uint32_t set = songSet(c, c.arg(0));
            c.ret(c.call(sceMidi_SelectMidi, {gMidiCtx, static_cast<uint32_t>(c.s8(set + 0xaa)),
                                               static_cast<uint32_t>(c.s8(set + 0xab))}) ? 0xffffffffu : 0);
        }
        // CpSqSeek(request: +8 location).
        void CpSqSeek(Call &c)
        {
            const uint32_t r = c.arg(0);
            c.ret(c.call(sceMidi_MidiSetLocation, {gMidiCtx, songPlayer(c, r), c.r32(r + 8)}) ? 0xffffffffu : 0);
        }
        // CpSqStart(request: +8 1 to reset the synth's controllers first): -3 the set has no file, -1 playing
        // already, -2 refused; the set's flag 0x40 set.
        void CpSqStart(Call &c)
        {
            const uint32_t r = c.arg(0);
            const uint32_t player = songPlayer(c, r);
            if (c.s8(songSet(c, r)) == 0)
                return c.ret(0xfffffffdu);
            if (playerPlaying(c, player))
                return c.ret(0xffffffffu);
            if (c.r32(r + 8) == 1)
                c.call(sceHSyn_ResetAllControler, {gSynthCtx, 0});
            if (c.call(sceMidi_MidiPlaySwitch, {gMidiCtx, player, 1}))
                return c.ret(0xfffffffeu);
            const uint32_t set = songSet(c, r);
            c.w32(set + 0xac, c.r32(set + 0xac) | 0x40);
            c.ret(0);
        }
        // CpSqStop(request: +8 1 to silence the player, +0xc release rate): -1 not playing, -2 refused; every
        // one of the 24 slots given a release envelope; the set's flag 0x40 cleared.
        void CpSqStop(Call &c)
        {
            const uint32_t r = c.arg(0);
            const uint32_t player = songPlayer(c, r);
            if (!playerPlaying(c, player))
                return c.ret(0xffffffffu);
            if (c.call(sceMidi_MidiPlaySwitch, {gMidiCtx, player, 0}))
                return c.ret(0xfffffffeu);
            {
                iop::Locals env(c, 8);
                const uint8_t bytes[8] = {0, 0x7f, 15, 15, 2, 0x7f, 0, static_cast<uint8_t>(c.r8(r + 0xc))};
                for (uint32_t k = 0; k < 8; ++k)
                    c.w8(env.base + k, bytes[k]);
                for (uint32_t slot = 0; slot < 0x18; ++slot)
                    c.call(fn::CpSetVPSlotEnvelope, {slot, env.base, 0});
            }
            if (c.r32(r + 8) == 1)
                c.call(sceMidi_MidiVolumeChange, {gMidiCtx, player, 0xff, 0});
            const uint32_t set = songSet(c, r);
            c.w32(set + 0xac, c.r32(set + 0xac) & ~0x40u);
            c.ret(0);
        }
        // CpSqSetMasterVolume(request: +8 volume): the synth's song volume; kept in gBGMMasterVol even if refused.
        void CpSqSetMasterVolume(Call &c)
        {
            const uint32_t r = c.arg(0);
            const uint32_t v = c.call(sceHSyn_SetVolume, {gSynthCtx, 0, c.r16(r + 8)}) ? 0xffffffffu : 0;
            c.w32(gBGMMasterVol, c.r32(r + 8));
            c.ret(v);
        }
        // CpSqSetChannelVol(request: +8 channel, +0xc volume).
        void CpSqSetChannelVol(Call &c)
        {
            const uint32_t r = c.arg(0);
            c.ret(c.call(sceMidi_MidiVolumeChange, {gMidiCtx, songPlayer(c, r), c.r8(r + 8), c.r8(r + 0xc)})
                      ? 0xffffffffu : 0);
        }

        // CpSqSetChannelRelativeVol(request: +8 channel, +0xc volume), CpSqSetTempo(+8 tempo),
        // CpSqSetRelativeTempo(+8 tempo): -1 refused. CpSqGetTempo (a byte), CpSqGetRelativeTempo (a halfword).
        void CpSqSetChannelRelativeVol(Call &c)
        {
            const uint32_t r = c.arg(0);
            c.ret(c.call(sceMidi_MidiSetVolume, {gMidiCtx, songPlayer(c, r), c.r8(r + 8), c.r8(r + 0xc)}) ? 0xffffffffu
                                                                                                       : 0);
        }
        void CpSqSetTempo(Call &c)
        {
            const uint32_t r = c.arg(0);
            c.ret(c.call(sceMidi_MidiSetAbsoluteTempo, {gMidiCtx, songPlayer(c, r), c.r8(r + 8)}) ? 0xffffffffu : 0);
        }
        void CpSqGetTempo(Call &c)
        {
            c.ret(c.call(sceMidi_MidiGetAbsoluteTempo, {gMidiCtx, songPlayer(c, c.arg(0))}) & 0xff);
        }
        void CpSqSetRelativeTempo(Call &c)
        {
            const uint32_t r = c.arg(0);
            c.ret(c.call(sceMidi_MidiSetRelativeTempo, {gMidiCtx, songPlayer(c, r), c.r16(r + 8)}) ? 0xffffffffu : 0);
        }
        void CpSqGetRelativeTempo(Call &c)
        {
            c.ret(c.call(sceMidi_MidiGetRelativeTempo, {gMidiCtx, songPlayer(c, c.arg(0))}) & 0xffff);
        }
        // CpSqCulcTempo(request: +8 tempo, +0xc relative tempo): the tempo they make.
        void CpSqCulcTempo(Call &c)
        {
            const uint32_t r = c.arg(0);
            c.ret((c.r8(r + 8) * c.r16(r + 0xc)) >> 8);
        }

        void CpSDTSetMasterVolume(Call &c)
        {
            c.w32(gSEMasterVol, c.r32(c.arg(0) + 8));
            c.ret(0);
        }
        void CpBdSetDinamicAllocVoice(Call &c)
        {
            c.w32(gSESlot + 0x480, c.r32(c.arg(0) + 8) + 0x18);
            c.ret(0);
        }

        // CpBdStopSE(request: +0 the set, +8 the sound effect's number): the set's SDT (+0x90) holds 16-byte records,
        // each effect a run of them (flag 4: another follows). Every record of the effect that starts voices (type 1)
        // has its voices (the core-1 slots from 0x18 + its first, its count + 1 of them) marked free and keyed off,
        // then 100 us waited (DelayThread: the function sleeps there, in the compiled frame below).
        constexpr iop::Frame kStopSE{0x68, 0x10};
        constexpr uint32_t kStopSEResume = 0x625a8; // after DelayThread
        // From the record v34 (+0x34) of v54 (+0x54) of the effect starting at v50 (+0x50) in the SDT at +0x38.
        void stopSERecords(Call &c, uint32_t fp)
        {
            for (;; c.w32(fp + 0x34, c.r32(fp + 0x34) + 1))
            {
                const int32_t k = c.s32(fp + 0x34);
                if (!(k < c.s32(fp + 0x54)))
                    break;
                const uint32_t record = ((c.r32(fp + 0x50) + k) << 4) + c.r32(fp + 0x38);
                for (uint32_t b = 0; b < 16; b += 4)
                    c.w32(fp + 0x40 + b, c.r32(record + b));
                c.call(fn::TransrateEESE_IOPSE, {fp + 0x40, fp + 0x18});
                if (c.r8(fp + 0x40) != 1) // the record's type
                    continue;
                const uint32_t first = static_cast<uint16_t>(c.s8(fp + 0x1f) + 0x18);
                c.w16(fp + 0x30, first);
                uint32_t mask = 0;
                c.w32(fp + 0x5c, 0);
                for (int32_t v = 0; v < c.s8(fp + 0x25) + 1; ++v)
                {
                    c.w32(fp + 0x58, v);
                    const uint32_t voice = c.call(fn::CpGetVoiceNoFromVoice, {first});
                    mask |= 1u << ((voice & 0xffff) + v);
                    c.w32(fp + 0x5c, mask);
                    c.w8(gSESlot + 24 * (static_cast<int16_t>(first) + v), 0);
                }
                c.w32(fp + 0x58, c.s8(fp + 0x25) + 1);
                c.call(fn::CpSetSWVoiceKeyOff, {0x8001, mask});
                uint32_t ignored;
                if (!iop::wait(c, DelayThread, {100}, kStopSEResume, ignored))
                    return;
            }
            kStopSE.leave(c, c.r32(fp + 0x14));
        }
        void CpBdStopSE(Call &c)
        {
            const uint32_t fp = kStopSE.enter(c, kGp, 1);
            c.w32(fp + 0x14, 0);
            const uint32_t request = c.r32(fp + 0x68);
            const uint32_t sdt = c.r32(jamEntry(c, request) + 0x90);
            c.w32(fp + 0x38, sdt);
            uint32_t at = 0;
            auto flags = [&](uint32_t index) {
                c.call(fn::TransrateEESE_IOPSE, {(index << 4) + sdt, fp + 0x18});
                return c.r32(fp + 0x18);
            };
            for (uint32_t effect = 0; effect < c.r32(request + 8); ++effect) // skip the effects before it
                while (flags(at++) & 4)
                    ;
            c.w32(fp + 0x50, at);
            uint32_t records = 1;
            while (flags(at + records - 1) & 4)
                ++records;
            c.w32(fp + 0x54, records);
            c.w32(fp + 0x34, 0);
            stopSERecords(c, fp);
        }
        void CpBdStopSEResume(Call &c)
        {
            const uint32_t fp = iop::Frame::at(c);
            c.w32(fp + 0x34, c.r32(fp + 0x34) + 1);
            stopSERecords(c, fp);
        }

        // CpBdPlaySE(request: +0 the set, +8 the effect's number (low 16 bits) and flags, +0xc overrides): every
        // record of the effect that starts voices (type 1; its form, TransrateEESE_IOPSE's, at fp + 0x18: +0 flags,
        // +4 the set its bank is in, +7 first slot, +8 priority, +9 pan, +0xa level, +0xb note, +0xd voices - 1)
        // takes the slots it asks for (or a free one, flag 0x10) unless they play something of higher priority, reads
        // its bank's tone (GetDataFromHD) and starts each voice: wave, pitch (the tone's note at 48 kHz scaled to its
        // rate), envelope, level and pan, effect mixing, priority. Request flags (with 0x20000000): 0x10000 pan,
        // 0x20000 pan offset, 0x40000 level (cubed), 0x80000/0x100000 level offsets, 0x200000 note, 0x400000 note
        // offset, 0x800000 slot, 0x1000000 slot offset (each from +0xc's bytes); 0x40000000 the tone printed;
        // 0x80000000 the slots keyed off before (100 us) and on after (100 us), the function sleeping in DelayThread
        // there in the compiled frame below. -1 no such set, -2 the record is marked off, -3 no free slot.
        constexpr iop::Frame kPlaySE{0xa8, 0x10};
        constexpr uint32_t kPlaySEKeyedOff = 0x610c0, kPlaySEKeyedOn = 0x621e0; // after each DelayThread
        enum class PlayStep { voices, sleeping, done };
        uint32_t seVoiceMask(Call &c, uint32_t fp)
        {
            uint32_t mask = 0;
            const int32_t voices = c.s8(fp + 0x25) + 1;
            for (int32_t v = 0; v < voices; ++v)
            {
                c.w32(fp + 0x60, v);
                mask |= 1u << ((c.call(fn::CpGetVoiceNoFromVoice, {c.r16(fp + 0x30)}) & 0xffff) + v);
                c.w32(fp + 0x64, mask);
            }
            c.w32(fp + 0x60, std::max(voices, 0));
            return mask;
        }
        // A record's slots chosen and its tone read, up to the key off.
        PlayStep playSESlots(Call &c, uint32_t fp)
        {
            const uint32_t request = c.r32(fp + 0xa8);
            auto flag = [&](uint32_t bit) { return (c.r32(request + 8) & 0x20000000) && (c.r32(request + 8) & bit); };
            if (!(c.r8(fp + 0x1c) < 0x20))
                return c.w32(fp + 0x14, 0xffffffffu), PlayStep::done;
            if (c.r32(fp + 0x18) & 0x20)
                return c.w32(fp + 0x14, 0xfffffffeu), PlayStep::done;
            if (flag(0x800000))
                c.w16(fp + 0x30, ((c.r32(request + 0xc) >> 24) & 0xff) + 0x18);
            else
            {
                if ((c.r32(fp + 0x18) & 0x10) == 0)
                    c.w16(fp + 0x30, c.s8(fp + 0x1f) + 0x18);
                else
                {
                    c.w16(fp + 0x30, c.call(fn::CpSearchFreeSlot, {c.r16(gSESlot + 0x480)}));
                    if (c.s16(fp + 0x30) == -1)
                        return c.w32(fp + 0x14, 0xfffffffdu), PlayStep::done;
                }
                if (flag(0x1000000))
                {
                    c.w16(fp + 0x30, c.r16(fp + 0x30) + static_cast<int8_t>(c.r32(request + 0xc) >> 24));
                    if (c.s16(fp + 0x30) >= 0x30)
                        c.w16(fp + 0x30, 0x2f);
                    else if (c.s16(fp + 0x30) < 0)
                        c.w16(fp + 0x30, 0);
                }
            }
            const int32_t priority = c.s8(fp + 0x20), playing = c.s8(gSESlot + 24 * c.s16(fp + 0x30));
            if (priority < playing || (priority == playing && !(c.r32(fp + 0x18) & 1)))
                return PlayStep::done;
            const uint32_t set = gJamTB + 0xb0u * c.r8(fp + 0x1c);
            c.w32(fp + 0x34, c.r32(set + 0x80));
            c.w32(fp + 0x38, c.r32(set + 0x88));
            c.call(fn::GetDataFromHD, {fp + 0x18, gDataFromHD, c.r32(fp + 0x34), c.r32(fp + 0x38)});
            if (c.r32(request + 8) & 0x40000000)
                c.call(fn::PrintDataFromHD, {gDataFromHD});
            if (c.r32(request + 8) & 0x80000000)
            {
                c.w32(fp + 0x64, 0);
                c.call(fn::CpSetSWVoiceKeyOff, {0x8001, seVoiceMask(c, fp)});
                uint32_t ignored;
                if (!iop::wait(c, DelayThread, {100}, kPlaySEKeyedOff, ignored))
                    return PlayStep::sleeping;
            }
            return PlayStep::voices;
        }
        // A record's voices started, then the key on. False: sleeping.
        bool playSEVoices(Call &c, uint32_t fp)
        {
            const uint32_t request = c.r32(fp + 0xa8);
            auto flag = [&](uint32_t bit) { return (c.r32(request + 8) & 0x20000000) && (c.r32(request + 8) & bit); };
            auto overrides = [&] { return c.r32(request + 0xc); };
            auto div170 = [](uint32_t x) { return static_cast<uint32_t>((uint64_t{x} * 0xc0c0c0c1u) >> 32) >> 7; };
            auto div255 = [](uint32_t x) { return static_cast<uint32_t>((uint64_t{x} * 0x80808081u) >> 32) >> 7; };
            constexpr uint32_t tone = gDataFromHD;
            for (int32_t v = 0;; ++v)
            {
                c.w32(fp + 0x60, v);
                if (!(v < c.s8(fp + 0x25) + 1))
                    break;
                c.w32(fp + 0x74, 0);
                const uint32_t s = gSESlot + 24 * (c.s16(fp + 0x30) + v); // the slot's state
                const uint32_t h = gDataFromHD + 0x48 + 20 * v;             // the voice's part of the tone
                auto slotNo = [&] { return (c.r16(fp + 0x30) + v) & 0xffff; };
                c.w32(s + 0x10, c.r32(h + 0xc));
                c.call(fn::CpSetADRWaveStart, {slotNo(), c.r32(s + 0x10)});

                int32_t pan;
                if (c.r32(fp + 0x18) & 2)
                    pan = c.s8(fp + 0x21);
                else if (flag(0x10000))
                    pan = overrides() & 0x7f;
                else
                {
                    pan = (c.s8(tone + 0xf) + c.s8(tone + 0x18) + c.s8(h + 2)) / 3;
                    if (flag(0x20000))
                    {
                        pan += overrides() & 0x7f;
                        pan = !(pan < 0x80) ? 0x7f : pan < 0 ? 0 : pan;
                    }
                }
                c.w32(fp + 0x7c, pan);

                uint32_t note;
                if (flag(0x200000))
                    note = (overrides() >> 16) & 0x7f;
                else
                {
                    note = (c.r8(h) + c.s8(tone + 0x19) + c.s8(tone + 0x10)) & 0xffff;
                    note = (note + c.s8(fp + 0x23)) & 0xffff;
                    if (flag(0x400000))
                    {
                        note = (note + static_cast<int8_t>(overrides() >> 16)) & 0xffff;
                        if (!(note < 0x80))
                            note = 0x7f;
                    }
                }
                c.w16(fp + 0x78, note);
                c.w32(fp + 0x74, c.s8(tone + 0x10) + c.s8(tone + 0x1a) + c.s8(h + 1));
                c.w16(s + 8, c.call(sceSdNote2Pitch, {c.r8(h), 0, note, 0}));
                const int32_t scaled = static_cast<int32_t>(uint32_t{c.r16(s + 8)} * c.r16(h + 0x10));
                const int32_t high = static_cast<int32_t>((int64_t{scaled} * 0x57619f1) >> 32);
                c.w16(fp + 0x82, static_cast<uint32_t>((high >> 10) - (scaled >> 31))); // / 48000
                c.w16(s + 8, c.r16(fp + 0x82));
                c.call(sceSdSetParam, {(c.call(fn::CpSlot2Voice, {slotNo(), uint32_t(v)}) | 0x200) & 0xffff, c.r16(s + 8)});
                c.w16(s + 0xa, c.r16(h + 4));
                c.call(sceSdSetParam, {(c.call(fn::CpSlot2Voice, {slotNo(), uint32_t(v)}) | 0x300) & 0xffff, c.r16(s + 0xa)});
                c.w16(s + 0xc, c.r16(h + 6));
                c.call(sceSdSetParam, {(c.call(fn::CpSlot2Voice, {slotNo(), uint32_t(v)}) | 0x400) & 0xffff, c.r16(s + 0xc)});

                // The record's level (+0xa, signed) spread over the tone's three levels, each kept within 0..0x80.
                int32_t levels[3] = {c.r8(tone + 0xe), c.r8(tone + 0x17), c.r8(h + 3)};
                int8_t give = c.s8(fp + 0x22);
                for (int32_t &level : levels)
                {
                    if (give == 0)
                        break;
                    if (give > 0)
                    {
                        if (give + level < 0x81)
                            level += give, give = 0;
                        else
                            give = static_cast<int8_t>(give + (level - 0x80)), level = 0x80;
                    }
                    else
                    {
                        if (give + level >= 0)
                            level += give, give = 0;
                        else
                            give = static_cast<int8_t>(give + level), level = 0;
                    }
                }
                c.w8(fp + 0x84, give);
                c.w32(fp + 0x88, levels[0]);
                c.w32(fp + 0x8c, levels[1]);
                c.w32(fp + 0x90, levels[2]);
                const uint32_t product = uint32_t(levels[0]) * uint32_t(levels[1]) * uint32_t(levels[2]);
                uint32_t level;
                if (flag(0x40000))
                {
                    const uint32_t q = (overrides() >> 8) & 0x7f;
                    level = div170(q * q * q);
                }
                else if (flag(0x80000))
                {
                    level = div170(product) + (static_cast<int32_t>(static_cast<int8_t>(overrides() >> 8)) << 5);
                    if (!(level < 0x4000))
                        level = 0x3fff;
                }
                else if (flag(0x100000))
                {
                    level = div170(product) << 8;
                    level = (level + div255(level) * static_cast<uint32_t>(static_cast<int8_t>(overrides() >> 8))) >> 8;
                    if (!(level < 0x4000))
                        level = 0x3fff;
                }
                else
                    level = div170(product);
                level = (div255(level << 8) * c.r32(gSEMasterVol)) >> 8;

                if (c.r32(gOutputMode) == 0)
                    c.w32(fp + 0x7c, pan = 0x40);
                uint32_t left = level, right = level;
                if (pan >= 0 && pan < 0x40)
                    right = (level * uint32_t(pan)) >> 7;
                else if (pan >= 0x41 && pan < 0x80)
                    left = (uint32_t(0x7f - pan) * level) >> 7;
                c.w32(fp + 0x6c, left);
                c.w32(fp + 0x70, right);
                c.w32(s + 4, (left << 16) | (right & 0x3fff));
                c.call(fn::CpSetVPSlotVolume, {slotNo(), left & 0xffff, right & 0xffff, 0});
                const uint32_t m = c.r8(h + 8);
                const uint32_t mixing = ((m & 1) << 12) | ((m & 2) << 7) | ((m & 4) << 2) | ((m >> 3) & 1);
                c.w16(fp + 0x80, mixing);
                c.call(fn::CpSetSWVoiceMixing, {slotNo(), mixing});
                c.w8(s, c.r8(fp + 0x20));
            }
            if (c.r32(request + 8) & 0x80000000)
            {
                c.w32(fp + 0x64, 0);
                c.call(fn::CpSetSWVoiceKeyOn, {0x8001, seVoiceMask(c, fp)});
                uint32_t ignored;
                if (!iop::wait(c, DelayThread, {100}, kPlaySEKeyedOn, ignored))
                    return false;
            }
            return true;
        }
        // From the record v3c (+0x3c) of v5c (+0x5c), the effect starting at v58 (+0x58) in the SDT at +0x40.
        void playSERecords(Call &c, uint32_t fp)
        {
            for (;; c.w32(fp + 0x3c, c.r32(fp + 0x3c) + 1))
            {
                const int32_t k = c.s32(fp + 0x3c);
                if (!(k < c.s32(fp + 0x5c)))
                    break;
                const uint32_t record = ((c.r32(fp + 0x58) + k) << 4) + c.r32(fp + 0x40);
                for (uint32_t b = 0; b < 16; b += 4)
                    c.w32(fp + 0x48 + b, c.r32(record + b));
                c.call(fn::TransrateEESE_IOPSE, {fp + 0x48, fp + 0x18});
                c.w32(fp + 0x60, std::max(c.s8(fp + 0x25) + 1, 0));
                if (c.r8(fp + 0x48) != 1) // the record's type
                    continue;
                const PlayStep step = playSESlots(c, fp);
                if (step == PlayStep::sleeping)
                    return;
                if (step == PlayStep::done)
                    break;
                if (!playSEVoices(c, fp))
                    return;
            }
            kPlaySE.leave(c, c.r32(fp + 0x14));
        }
        void CpBdPlaySE(Call &c)
        {
            const uint32_t fp = kPlaySE.enter(c, kGp, 1);
            c.w32(fp + 0x14, 0);
            c.w32(fp + 0x34, 0);
            c.w32(fp + 0x38, 0);
            const uint32_t request = c.r32(fp + 0xa8);
            const uint32_t sdt = c.r32(jamEntry(c, request) + 0x90);
            c.w32(fp + 0x40, sdt);
            uint32_t at = 0;
            auto flags = [&](uint32_t index) {
                c.call(fn::TransrateEESE_IOPSE, {(index << 4) + sdt, fp + 0x18});
                return c.r32(fp + 0x18);
            };
            for (uint32_t effect = 0; effect < (c.r32(request + 8) & 0xffff); ++effect) // skip the effects before it
                while (flags(at++) & 4)
                    ;
            c.w32(fp + 0x58, at);
            uint32_t records = 1;
            while (flags(at + records - 1) & 4)
                ++records;
            c.w32(fp + 0x5c, records);
            c.w32(fp + 0x3c, 0);
            playSERecords(c, fp);
        }
        void CpBdPlaySEKeyedOff(Call &c)
        {
            const uint32_t fp = iop::Frame::at(c);
            if (!playSEVoices(c, fp))
                return;
            c.w32(fp + 0x3c, c.r32(fp + 0x3c) + 1);
            playSERecords(c, fp);
        }
        void CpBdPlaySEKeyedOn(Call &c)
        {
            const uint32_t fp = iop::Frame::at(c);
            c.w32(fp + 0x3c, c.r32(fp + 0x3c) + 1);
            playSERecords(c, fp);
        }

        // --- Start-up and the threads.
        // _CpSoundInitEntry(argc, argv): the module's start: its library registered (1 if it already is), the banner,
        // the driver's two arguments (argv[1], argv[2], hexadecimal: the EE's status and parameter addresses), SIF RPC,
        // the three threads (priority 0x1b, 8 KB stacks). 0, or 1 if anything fails.
        void CpSoundInitEntry(Call &c)
        {
            const uint32_t argc = c.arg(0), argv = c.arg(1);
            c.call(FlushDcache, {});
            if (c.call(RegisterLibraryEntries, {0x655d0})) // CpSound_entry
                return c.ret(1);
            c.call(printf_, {0x65b04});
            c.call(printf_, {0x65b10, 0x65b2c, 1, 7, 5});
            c.call(printf_, {0x65b6c, 0x65b80});
            if (argc != 3)
                return c.ret(1);
            {
                iop::Locals end(c, 0x10);
                c.w32(gArg_CpDriverThread, c.call(strtol_, {c.r32(argv + 4), end.base, 0x10}));
                c.w32(gArg_CpDriverThread + 4, c.call(strtol_, {c.r32(argv + 8), end.base, 0x10}));
            }
            c.call(sceSifInitRpc, {0});
            if (c.call(fn::CpCreateSndDriveThread, {0x1b, 0x2000, gArg_CpDriverThread}) ||
                c.call(fn::CpCreateIOPComRecieveThread, {0x1b, 0x2000}) ||
                c.call(fn::CpCreateIOPComRecieve_2Thread, {0x1b, 0x2000}))
                return c.ret(1);
            c.ret(0);
        }
        // CpIOPInit_RpcClient: the EE sound driver's service (0x77777779) bound; the module tries again (forever)
        // until the EE has it.
        void CpIOPInit_RpcClient(Call &c)
        {
            if (static_cast<int32_t>(c.call(sceSifBindRpc, {gIOP_CliendData, 0x77777779, 0})) < 0)
                throw std::runtime_error("SNDDRVCD: the EE sound driver's service does not bind (the module hangs)");
            if (c.r32(gIOP_CliendData + 0x24) == 0)
                throw std::runtime_error("SNDDRVCD: the EE sound driver's service is not there yet");
            c.ret(c.r32(gIOP_CliendData + 0x24));
        }
        // A thread made (attributes 0x2000000) and started: 0, or -1 if it is not made.
        uint32_t startThread(Call &c, uint32_t param, uint32_t entry, uint32_t priority, uint32_t stack, uint32_t option,
                             uint32_t id)
        {
            c.w32(param, 0x2000000);
            c.w32(param + 8, entry);
            c.w32(param + 0x10, priority);
            c.w32(param + 0xc, stack);
            c.w32(param + 4, option);
            c.w32(id, c.call(CreateThread, {param}));
            if (c.s32(id) <= 0)
                return 0xffffffffu;
            c.call(StartThread, {c.r32(id), 0});
            return 0;
        }
        // CpCreateSndDriveThread(priority, stack, argument): the driver thread and the semaphore the timer wakes it with.
        void CpCreateSndDriveThread(Call &c)
        {
            c.w32(gDriveTHSemaParam + 8, 0);
            c.w32(gDriveTHSemaParam + 0xc, 1);
            c.w32(gDriveTHSemaParam, 0);
            c.w32(gDriveTHSemaID, c.call(CreateSema, {gDriveTHSemaParam}));
            c.ret(startThread(c, gDriveTHParam, fn::_CpDriverThread, c.arg(0), c.arg(1), c.arg(2), gDriveTHID));
        }
        void CpCreateIOPComRecieveThread(Call &c)
        {
            c.ret(startThread(c, gIOPComRecieveTHParam, fn::_CpIOPComRecieveThread, c.arg(0), c.arg(1), 0,
                              gIOPComRecieveTHID));
        }
        void CpCreateIOPComRecieve_2Thread(Call &c)
        {
            c.ret(startThread(c, gIOPComRecieve_2THParam, fn::_CpIOPComRecieve_2Thread, c.arg(0), c.arg(1), 0,
                              gIOPComRecieve_2THID));
        }

        // The receiving threads: the EE's commands (services 0x77777777 and 0x77777778) served by _CpDivideIOPCom and
        // _CpDivideIOPCom_2 (512-byte buffers) from the thread's queue; the thread then sleeps in the RPC loop.
        constexpr iop::Frame kReceive{0x28, 0};
        void receive(Call &c, uint32_t queue, uint32_t server, uint32_t service, uint32_t handler, uint32_t buffer,
                     uint32_t thread, uint32_t woke)
        {
            kReceive.enter(c, 0, 0);
            c.call(sceSifSetRpcQueue, {queue, c.r32(thread)});
            c.call(sceSifRegisterRpc, {server, service, handler, buffer, 0, 0, queue});
            uint32_t v;
            if (iop::wait(c, sceSifRpcLoop, {queue}, woke, v))
                kReceive.leave(c, v);
        }
        void CpIOPComRecieveThread(Call &c)
        {
            receive(c, IopQd_10, IopSd_11, 0x77777777, fn::_CpDivideIOPCom, gIOPRpcArg, gIOPComRecieveTHID, 0x59874);
        }
        void CpIOPComRecieve_2Thread(Call &c)
        {
            receive(c, IopQd_2_16, IopSd_2_17, 0x77777778, fn::_CpDivideIOPCom_2, gIOPRpcArg_2, gIOPComRecieve_2THID,
                    0x599bc);
        }
        void receiveDone(Call &c) { kReceive.leave(c, c.e.cpu.gpr[2]); }

        // _CpDriverThread: everything set up, the timer started, then each 4 ms tick (the timer signals its
        // semaphore): the sequencer and the synthesizer ticked, the core-1 slots' key states read into gSESlot and
        // gSEKeyOnSwBuf, the four MIDI players' playing flags into their sets (0x40) and gSndDrvParam+0xc, which is
        // sent to the EE's status (+0x30) when it changes.
        constexpr iop::Frame kDriver{0x40, 0};
        constexpr uint32_t kDriverWoke = 0x5929c; // after WaitSema
        void driverTick(Call &c, uint32_t fp)
        {
            c.call(sceMidi_ATick, {gMidiCtx});
            c.call(sceHSyn_ATick, {gSynthCtx});
            c.w32(gSEKeyOnSwBuf, 0);
            const uint32_t ended = c.call(sceSdGetSwitch, {0x1701});
            c.w32(fp + 0x1c, ended);
            for (int32_t k = 0; k < 0x18; ++k)
            {
                c.w32(fp + 0x18, k);
                const uint32_t slot = gSESlot + 24 * (k + 0x18);
                c.w8(slot + 1, ((ended >> k) ^ 1) & 1);
                if (c.s8(slot + 1) == 0)
                    c.w8(slot, 0);
                c.w32(gSEKeyOnSwBuf, c.r32(gSEKeyOnSwBuf) | ((c.r8(slot + 1) & 1u) << k));
            }
            c.w32(fp + 0x18, 0x18);
            for (uint32_t p = 0; p < 4; ++p)
                c.w32(fp + 0x20 + 4 * p, playerPlaying(c, p) ? 2 : 0);
            c.w32(fp + 0x30, c.r32(gSndDrvParam + 0xc));
            c.w32(gSndDrvParam + 0xc, 0);
            for (uint32_t p = 0; p < 4; ++p)
            {
                c.w32(fp + 0x18, p);
                const uint32_t set = c.r32(gBGMReqTablePtr + 4 * p);
                if (c.r32(fp + 0x20 + 4 * p))
                {
                    c.w32(set + 0xac, c.r32(set + 0xac) | 0x40);
                    c.w32(gSndDrvParam + 0xc, c.r32(gSndDrvParam + 0xc) | (1u << p));
                }
                else
                {
                    c.w32(set + 0xac, c.r32(set + 0xac) & ~0x40u);
                    c.w32(gSndDrvParam + 0xc, c.r32(gSndDrvParam + 0xc) & ~(1u << p));
                }
            }
            c.w32(fp + 0x18, 4);
            if (c.r32(gSndDrvParam + 0xc) != c.r32(fp + 0x30))
            {
                c.w32(transBsmSt, c.r32(gSndDrvParam + 0xc));
                c.call(fn::CpTransDma_IOPToEE, {transBsmSt, c.r32(gAdrEEStat) + 0x30, 4, 0, 0});
            }
            if (c.r32(gWaitFlag) == 0)
            {
                c.w32(fp + 0x34, 4);
                c.w32(gWaitFlag, 1);
            }
        }
        void driverLoop(Call &c, uint32_t fp)
        {
            for (;;)
            {
                uint32_t v;
                if (!iop::wait(c, WaitSema, {c.r32(gDriveTHSemaID)}, kDriverWoke, v))
                    return;
                driverTick(c, fp);
            }
        }
        void CpDriverThread(Call &c)
        {
            const uint32_t fp = kDriver.enter(c, 0, 0);
            c.call(fn::CpIOPInit_RpcClient, {});
            c.call(fn::CpInitCapcomSoundDriver, {});
            c.call(fn::CpInitModuleContext, {});
            c.call(fn::CpInitHardSynth, {});
            c.call(fn::CpInitMidiSeqencer, {});
            c.call(fn::CpInitModmsin, {});
            c.w32(gCounter_4ms, 0);
            c.w32(gCounter_8ms, 0);
            c.w32(gCounter_16ms, 0);
            c.call(fn::CpSetTimer, {});
            c.call(fn::CpStartTimer, {});
            c.w32(gWaitFlag, 0);
            driverLoop(c, fp);
        }
        void CpDriverThreadWoke(Call &c)
        {
            const uint32_t fp = iop::Frame::at(c);
            driverTick(c, fp);
            driverLoop(c, fp);
        }

        // --- ADS: one stream (mono or stereo ADPCM, from a disc file or EE memory) played through two core voices
        // from double buffers in SPU2 memory, refilled by its own thread (_adsPlayTask) each time the SPU2 interrupt or
        // a transfer's end signals gAdsSem. gAdsEnv (0x6c bytes, the EE's request): +0 source (0 file, 1 EE; 0x8000
        // the thread raised while reading), +4 EE address, +8 file name, +0x48 loop, +0x4c/+0x50 the channels' SPU2
        // buffers, +0x54/+0x58 a channel's buffer size and half, +0x5c core, +0x60/+0x64 the voices, +0x68 volume.
        // gAdsInfo: the file's header (+8 kind, +0xc rate, +0x10 channels, +0x14 interleave, +0x18 loop start,
        // +0x24 data size), then +0x28 size, +0x2c interleave, +0x30 data offset, +0x34 read so far.
        constexpr uint32_t kAdsDone = 0x66034;      // the stream has ended (adsCheckPlayEnd)
        constexpr uint32_t gBufIop2 = 0x66108;      // gBufIop's second word: the right channel's buffer
        constexpr uint32_t gAdsPausePos2 = 0x66144; // gAdsPausePos's second word
        uint32_t adsSlot(Call &c, uint32_t voiceAt) { return (c.r32(gAdsEnv + 0x5c) * 24 + c.r16(gAdsEnv + voiceAt)) & 0xffff; }
        uint32_t adsVoices(Call &c) { return (1u << (c.r32(gAdsEnv + 0x60) & 31)) | (1u << (c.r32(gAdsEnv + 0x64) & 31)); }
        uint32_t adsCore(Call &c, uint32_t bits) { return (c.r16(gAdsEnv + 0x5c) | bits) & 0xffff; }
        uint32_t div48000(int32_t x)
        {
            const int32_t high = static_cast<int32_t>((int64_t{x} * 0x57619f1) >> 32);
            return static_cast<uint32_t>((high >> 10) - (x >> 31));
        }

        // The SPU2's interrupts: a transfer's end (_adsSpu2TransInt(channel, data)) and the voice address reached
        // (_adsSpu2Int(cores, data): at the end of a last, unlooped block, the stream stopped).
        void _adsSpu2TransInt(Call &c)
        {
            const uint32_t channel = c.arg(0), data = c.arg(1);
            const uint32_t sem = c.r32(data);
            c.call(sceSdSetCoreAttr, {(c.r16(data + 0x60) | 4) & 0xffff, 0});
            c.call(DisableIntr, {9, gOldstat});
            if (channel == 1)
                c.call(iSignalSema, {sem});
            c.call(EnableIntr, {9});
            c.ret(1);
        }
        void _adsSpu2Int(Call &c)
        {
            const uint32_t cores = c.arg(0), data = c.arg(1);
            const uint32_t sem = c.r32(data);
            c.call(sceSdSetCoreAttr, {(c.r16(data + 0x74) | 4) & 0xffff, 0});
            c.call(DisableIntr, {9, gOldstat});
            if ((cores & 3) == 2)
            {
                if (c.r32(c.r32(data + 8)) == 1 && c.r32(c.r32(data + 0xc)) == 0)
                {
                    c.w32(c.r32(data + 4), 1);
                    c.w32(c.r32(data + 0x10), 0x7000);
                }
                c.call(iSignalSema, {sem});
            }
            c.call(EnableIntr, {9});
            c.ret(1);
        }

        // adsSetVolumeDirect(volume: left << 16 | right, 8 bits each, cubed): the voices' levels; 0 fades them out
        // (100 us steps until the second is silent: the function sleeps there in its compiled frame).
        constexpr iop::Frame kAdsVolume{0x28, 0x10};
        constexpr uint32_t kAdsVolumeFirst = 0x63300, kAdsVolumeSecond = 0x63350, kAdsVolumeWait = 0x633b4;
        void adsVolumeSilent(Call &c)
        {
            for (;;)
            {
                if (c.call(fn::CpGetVPSlotVolume, {adsSlot(c, 0x64)}) == 0)
                    return kAdsVolume.leave(c, 0);
                uint32_t v;
                if (!iop::wait(c, DelayThread, {100}, kAdsVolumeWait, v))
                    return;
            }
        }
        void adsVolumeFadeSecond(Call &c)
        {
            c.call(fn::CpSetVPSlotVolume, {adsSlot(c, 0x64), 0x10, 0x10, 0xe000});
            uint32_t v;
            if (iop::wait(c, DelayThread, {100}, kAdsVolumeSecond, v))
                adsVolumeSilent(c);
        }
        void adsSetVolumeDirect(Call &c)
        {
            const uint32_t fp = kAdsVolume.enter(c, kGp, 1);
            const uint32_t volume = c.r32(fp + 0x28);
            if (volume == 0)
            {
                c.call(fn::CpSetVPSlotVolume, {adsSlot(c, 0x60), 0x10, 0x10, 0xe000});
                uint32_t v;
                if (iop::wait(c, DelayThread, {100}, kAdsVolumeFirst, v))
                    adsVolumeFadeSecond(c);
                return;
            }
            const uint32_t l = (volume >> 16) & 0xff, r = volume & 0xff;
            const uint32_t left = (l * l * l) >> 10, right = (r * r * r) >> 10;
            c.w32(fp + 0x14, left);
            c.w32(fp + 0x18, right);
            if (c.r32(gAdsInfo + 0x10) == 1)
            {
                c.call(fn::CpSetVPSlotVolume, {adsSlot(c, 0x60), left & 0x3fff, right & 0x3fff, 0});
                c.call(fn::CpSetVPSlotVolume, {adsSlot(c, 0x64), 0, 0, 0});
            }
            else if (c.r32(gAdsInfo + 0x10) == 2)
            {
                c.call(fn::CpSetVPSlotVolume, {adsSlot(c, 0x60), left & 0x3fff, 0, 0});
                c.call(fn::CpSetVPSlotVolume, {adsSlot(c, 0x64), 0, right & 0x3fff, 0});
            }
            kAdsVolume.leave(c, 0);
        }
        void adsGetVolumeDirect(Call &c)
        {
            const uint32_t volume = c.r32(gAdsEnv + 0x68);
            c.ret((((volume >> 16) & 0xff) << 16) | (volume & 0xff));
        }
        // adsTransData(channel, half): a channel's buffered half sent to its SPU2 buffer.
        void adsTransData(Call &c)
        {
            const uint32_t channel = c.arg(0), side = c.arg(1);
            const uint32_t half = c.r32(gAdsOneChBuf_half);
            c.call(sceSdVoiceTrans, {static_cast<uint32_t>(c.s16(gAdsEnv + 0x5c)), 0, c.r32(gBufIop + 4 * channel),
                                     half * side + c.r32(gAdsEnv + 0x4c + 4 * channel), half});
            c.ret(0);
        }
        // The loop flags of an ADPCM half: the first half starts a loop (6), the second ends it (3) back to it.
        void adsMarkHalf(Call &c, uint32_t buffer, uint32_t bytes, uint32_t side)
        {
            c.w8(buffer + 1, side == 0 ? 6 : 2);
            c.w8(buffer + 0x11, 2);
            c.w8(buffer + bytes - 0xf, side == 0 ? 2 : 3);
            c.call(FlushDcache, {});
        }
        // adsMakeData(bytes, half): what was read (gBufIOPFile) split into the channels' buffers (stereo: blocks of
        // the interleave, alternately), the loop flags set.
        void adsMakeData(Call &c)
        {
            const int32_t bytes = c.sarg(0);
            const uint32_t side = c.arg(1);
            if (c.r32(gAdsInfo + 0x10) == 1)
            {
                c.call(memmove_, {c.r32(gBufIop), c.r32(gBufIOPFile), uint32_t(bytes)});
                if (side <= 1)
                    adsMarkHalf(c, c.r32(gBufIop), uint32_t(bytes), side);
            }
            else if (c.r32(gAdsInfo + 0x10) == 2)
            {
                for (int32_t at = 0; at < bytes; at += 2 * c.s32(gAdsInfo + 0x2c))
                {
                    c.call(memmove_, {c.r32(gBufIop) + uint32_t(at / 2), c.r32(gBufIOPFile) + uint32_t(at), c.r32(gAdsInfo + 0x2c)});
                    c.call(memmove_, {c.r32(gBufIop2) + uint32_t(at / 2),
                                      c.r32(gBufIOPFile) + c.r32(gAdsInfo + 0x2c) + uint32_t(at), c.r32(gAdsInfo + 0x2c)});
                }
                if (side <= 1)
                {
                    adsMarkHalf(c, c.r32(gBufIop), uint32_t(bytes / 2), side);
                    adsMarkHalf(c, c.r32(gBufIop2), uint32_t(bytes / 2), side);
                }
            }
            c.ret(0);
        }
        // The thread's priority raised to 0x51 while it reads from the disc (source 0x8000), then back to 0x1b.
        void adsThreadPrioDown(Call &c)
        {
            if (c.r32(gAdsEnv) != 0x8000)
                return c.ret(0);
            c.ret(c.call(ChangeThreadPriority, {c.r32(gAdsThreadID), 0x51}) ? 0xffffffffu : 0);
        }
        void adsThreadPrioUp(Call &c)
        {
            if (c.r32(gAdsEnv) != 0x8000)
                return c.ret(0);
            c.ret(c.call(ChangeThreadPriority, {c.r32(gAdsThreadID), 0x1b}) ? 0xffffffffu : 0);
        }
        // `bytes` of the stream read from the EE (source 1) into `to`.
        void adsFromEE(Call &c, uint32_t from, uint32_t to, uint32_t bytes)
        {
            c.w32(gIOPJSLCom + 8, from);
            c.w32(gIOPJSLCom + 0xc, to);
            c.w32(gIOPJSLCom + 0x10, bytes);
            c.w32(gIOPJSLCom + 0x14, 0);
            c.w32(gIOPJSLCom + 0x18, 0);
            c.call(fn::CpCall_EESndDriver, {0x10000, gIOPJSLCom});
        }
        // The end of what was read padded with silent blocks (0x20 bytes a channel).
        void adsPad(Call &c, uint32_t end)
        {
            const uint32_t channels = c.r32(gAdsInfo + 0x10);
            if (channels == 1 || channels == 2)
            {
                c.w32(gAdsPadingSize, channels == 1 ? 0x20 : 0x40);
                for (uint32_t k = 0; k < (channels == 1 ? 2u : 4u); ++k)
                    c.w8(c.r32(gBufIOPFile) + end - 0xf - 0x10 * k, 0);
                c.call(FlushDcache, {});
            }
            else
                c.w32(gAdsPadingSize, 0);
        }
        // adsLoadData(half): the next half buffer's worth of the stream read and split (-5 if the thread's priority
        // does not change); at the end the rest, padded, ending the stream (or, looping, the start read after it).
        void adsLoadData(Call &c)
        {
            const uint32_t side = c.arg(0);
            const uint32_t want = c.r32(gAdsOneChBuf_half) * c.r32(gAdsInfo + 0x10);
            const uint32_t left = c.r32(gAdsInfo + 0x28) - c.r32(gAdsInfo + 0x34);
            const uint32_t source = c.r32(gAdsEnv) & 0x7fff;
            uint32_t got = 0;
            auto readFile = [&](uint32_t to, uint32_t bytes) {
                if (c.call(fn::adsThreadPrioDown, {}))
                    return false;
                got = c.call(ioRead, {c.r32(gFd), to, bytes});
                return c.call(fn::adsThreadPrioUp, {}) == 0;
            };
            if (static_cast<int32_t>(want) < static_cast<int32_t>(left))
            {
                if (source == 0)
                {
                    if (!readFile(c.r32(gBufIOPFile), want))
                        return c.ret(0xfffffffbu);
                }
                else if (source == 1)
                {
                    adsFromEE(c, c.r32(gAdsEnv + 4) + c.r32(gAdsInfo + 0x34), c.r32(gBufIOPFile), want);
                    got = want;
                }
                c.w32(gAdsInfo + 0x34, c.r32(gAdsInfo + 0x34) + want);
                c.call(fn::adsMakeData, {want, side});
                c.w32(gTransLastRemainFlag, 0);
                return c.ret(0);
            }
            if (c.r32(gAdsEnv + 0x48) == 0)
                c.call(memset_, {c.r32(gBufIOPFile), 0, c.r32(gAdsOneChBuf_size)});
            if (source == 0)
            {
                if (!readFile(c.r32(gBufIOPFile), left))
                    return c.ret(0xfffffffbu);
            }
            else if (source == 1)
            {
                adsFromEE(c, c.r32(gAdsEnv + 4) + c.r32(gAdsInfo + 0x34), c.r32(gBufIOPFile), left);
                got = left;
            }
            adsPad(c, got);
            if (c.r32(gAdsEnv + 0x48) == 0)
            {
                int32_t bytes = static_cast<int32_t>(got - c.r32(gAdsPadingSize));
                if (bytes < 0)
                    bytes = 0;
                c.w8(c.r32(gBufIOPFile) + 1, 2);
                c.w8(c.r32(gBufIOPFile) + 0x11, 2);
                c.w8(c.r32(gBufIOPFile) + uint32_t(bytes) - 0xf, 3);
                c.call(FlushDcache, {});
                c.call(fn::adsMakeData, {uint32_t(bytes), side});
                c.w32(gReadSizeRemain, uint32_t(bytes));
            }
            else if (c.r32(gAdsEnv + 0x48) == 1)
            {
                const uint32_t pad = c.r32(gAdsPadingSize);
                const uint32_t to = c.r32(gBufIOPFile) + left - pad, bytes = (want - left) + pad;
                if (source == 0)
                {
                    if (c.call(fn::adsThreadPrioDown, {}))
                        return c.ret(0xfffffffbu);
                    c.call(ioLseek, {c.r32(gFd), (c.r32(gAdsInfo + 0x18) << 4) + 0x28, 0});
                    got = c.call(ioRead, {c.r32(gFd), to, bytes});
                    if (c.call(fn::adsThreadPrioUp, {}))
                        return c.ret(0xfffffffbu);
                }
                else if (source == 1)
                {
                    adsFromEE(c, c.r32(gAdsEnv + 4) + (c.r32(gAdsInfo + 0x18) << 4), to, bytes);
                    got = bytes;
                }
                c.w32(gAdsInfo + 0x34, got + (c.r32(gAdsInfo + 0x18) << 4));
                const uint32_t channels = c.r32(gAdsInfo + 0x10);
                if (channels == 1 || channels == 2)
                {
                    for (uint32_t k = 0; k < (channels == 1 ? 2u : 4u); ++k)
                        c.w8(c.r32(gBufIOPFile) + want - 0xf - 0x10 * k, 0);
                    c.call(FlushDcache, {});
                }
                c.call(fn::adsMakeData, {want, side});
            }
            c.w32(gTransLastRemainFlag, 1);
            c.ret(0);
        }
        // adsSpuStop: the voices faded out (sleeping, as adsSetVolumeDirect does) and keyed off, the interrupt off.
        constexpr iop::Frame kAdsSpuStop{0x20, 0x10};
        constexpr uint32_t kAdsSpuStopFaded = 0x64114;
        void adsSpuStopFaded(Call &c)
        {
            c.call(fn::CpSetSWVoiceKeyOff, {adsCore(c, 0x8000), adsVoices(c)});
            c.call(sceSdSetCoreAttr, {adsCore(c, 4), 0});
            c.w32(gAdsStatus, 0);
            c.w32(gAdsStop, 0);
            kAdsSpuStop.leave(c, 0);
        }
        void adsSpuStop(Call &c)
        {
            kAdsSpuStop.enter(c, kGp, 0);
            uint32_t v;
            if (iop::wait(c, fn::adsSetVolumeDirect, {0}, kAdsSpuStopFaded, v))
                adsSpuStopFaded(c);
        }
        void print_gAdsEnv(Call &c) { c.ret(c.e.cpu.gpr[28]); }     // (prints nothing in this build)
        void showADSFileHeada(Call &c) { c.ret(c.e.cpu.gpr[28]); } // (prints nothing in this build)
        // adsMakeFreeThread: the stream's thread and semaphore deleted.
        void adsMakeFreeThread(Call &c)
        {
            if (c.r32(gAdsThreadID))
            {
                c.call(TerminateThread, {c.r32(gAdsThreadID)});
                c.call(DeleteThread, {c.r32(gAdsThreadID)});
                c.w32(gAdsThreadID, 0);
            }
            uint32_t v = 0;
            if (c.r32(gAdsSem))
            {
                v = c.call(DeleteSema, {c.r32(gAdsSem)});
                c.w32(gAdsSem, 0);
            }
            c.w32(gAdsInitialFlag, 0);
            c.ret(v);
        }
        // adsAllocMemory / adsMakeFreeMemory: the read buffer (a channel's size, 0x100 bytes of header before it)
        // and the two channels' half buffers.
        void adsAllocMemory(Call &c)
        {
            c.call(CpuDisableIntr, {});
            c.w32(gBufIOPFile, c.call(AllocSysMemory, {0, c.r32(gAdsOneChBuf_size) + 0x100, 0}));
            c.w32(gBufIOPFile, c.r32(gBufIOPFile) + 0x100);
            c.w32(gBufIop, c.call(AllocSysMemory, {0, c.r32(gAdsOneChBuf_half), 0}));
            c.w32(gBufIop2, c.call(AllocSysMemory, {0, c.r32(gAdsOneChBuf_half), 0}));
            c.call(CpuEnableIntr, {});
            c.call(fn::CpShowIOPRemainMemory, {});
            c.ret(0);
        }
        void adsMakeFreeMemory(Call &c)
        {
            c.call(CpuDisableIntr, {});
            if (c.r32(gBufIOPFile) != 0xffffffffu)
            {
                c.w32(gBufIOPFile, c.r32(gBufIOPFile) - 0x100);
                c.call(FreeSysMemory, {c.r32(gBufIOPFile)});
            }
            if (c.r32(gBufIop) != 0xffffffffu)
                c.call(FreeSysMemory, {c.r32(gBufIop)});
            if (c.r32(gBufIop2) != 0xffffffffu)
                c.call(FreeSysMemory, {c.r32(gBufIop2)});
            c.call(CpuEnableIntr, {});
            c.w32(gBufIOPFile, 0xffffffffu);
            c.w32(gBufIop, 0xffffffffu);
            c.w32(gBufIop2, 0xffffffffu);
            c.ret(0);
        }
        // adsInit(env): buffers sized from the request, any stream stopped and closed, the memory, semaphore and
        // thread (priority 0x1b, 8 KB) made again.
        constexpr iop::Frame kAdsInit{0x48, 0x10};
        constexpr uint32_t kAdsInitStopped = 0x64650;
        void adsInitMake(Call &c, uint32_t fp)
        {
            c.call(fn::adsMakeFreeMemory, {});
            c.call(fn::adsMakeFreeThread, {});
            c.call(fn::adsAllocMemory, {});
            if (c.r32(gAdsSem) == 0)
            {
                c.w32(fp + 0x20, 0);
                c.w32(fp + 0x24, 1);
                c.w32(fp + 0x18, 0);
                c.w32(gAdsSem, c.call(CreateSema, {fp + 0x18}));
            }
            if (c.r32(gAdsThreadID) == 0)
            {
                c.w32(fp + 0x28, 0x2000000);
                c.w32(fp + 0x30, fn::_adsPlayTask);
                c.w32(fp + 0x38, 0x1b);
                c.w32(fp + 0x34, 0x2000);
                c.w32(fp + 0x2c, 0);
                c.w32(gAdsThreadID, c.call(CreateThread, {fp + 0x28}));
                c.call(StartThread, {c.r32(gAdsThreadID), 0});
            }
            c.w32(gAdsInitialFlag, 1);
            c.w32(gAdsIsPlaying, 0);
            kAdsInit.leave(c, 0);
        }
        void adsInitStopped(Call &c)
        {
            if (c.r32(gAdsStop))
                throw std::runtime_error("SNDDRVCD: adsInit waits for the stream to stop");
            c.call(fn::adsClose, {});
            adsInitMake(c, iop::Frame::at(c));
        }
        void adsInit(Call &c)
        {
            const uint32_t fp = kAdsInit.enter(c, kGp, 1);
            const uint32_t env = c.r32(fp + 0x48);
            c.call(sceSdSetCoreAttr, {adsCore(c, 4), 0});
            c.w32(gAdsOneChBuf_size, c.r32(env + 0x54));
            c.w32(gAdsOneChBuf_half, c.r32(env + 0x58));
            if (c.r32(gAdsInitialFlag) == 1)
            {
                uint32_t v;
                if (iop::wait(c, fn::adsSpuStop, {}, kAdsInitStopped, v))
                    adsInitStopped(c);
                return;
            }
            adsInitMake(c, fp);
        }
        // adsOpen(env): the EE told a stream plays (its status +0x20), the request kept, any stream stopped and closed,
        // the interrupt handlers set, the file opened (tried again every 100 us: the function sleeps there) and its
        // header read (or both read from the EE), the voices set up (raw pitch from the rate, the stream's envelope,
        // the buffers, effect mixing). -5 the thread's priority does not change.
        constexpr iop::Frame kAdsOpen{0x28, 0x18};
        constexpr uint32_t kAdsOpenStopped = 0x647d0, kAdsOpenRetry = 0x6496c;
        void adsOpenVoices(Call &c)
        {
            c.w32(gAdsInfo + 0x28, c.r32(gAdsInfo + 0x24));
            c.w32(gAdsInfo + 0x2c, c.r32(gAdsInfo + 0x14));
            c.w32(gAdsInfo + 0x30, 0x28);
            c.w32(gAdsInfo + 0x34, 0);
            if (c.s32(gAdsInfo + 0x18) < 0)
                c.w32(gAdsInfo + 0x18, 0);
            if (c.s32(gAdsInfo + 0x1c) < 0)
                c.w32(gAdsInfo + 0x1c, 0);
            c.call(fn::showADSFileHeada, {});
            for (const auto [voiceAt, bufferAt] : {std::pair{0x60u, 0x4cu}, std::pair{0x64u, 0x50u}})
            {
                const uint32_t slot = adsSlot(c, voiceAt);
                c.call(fn::CpSetVPSlotVolume, {slot, 0, 0, 0});
                const uint32_t pitch = div48000(static_cast<int32_t>(c.r32(gAdsInfo + 0xc) << 12)) & 0xffff;
                c.call(fn::CpSetVPSlotPitch, {(slot | 0x8000) & 0xffff, 0, 0, 0, 0, pitch});
                c.call(fn::CpSetVPSlotEnvelope, {(slot | 0x8000) & 0xffff, 0, 0xf1fc0});
                c.call(fn::CpSetADRWaveStart, {slot, c.r32(gAdsEnv + bufferAt)});
            }
            c.call(fn::CpSetSWVoiceMixing, {adsSlot(c, 0x60), 0x1100});
            c.call(fn::CpSetSWVoiceMixing, {adsSlot(c, 0x64), 0x1100});
            kAdsOpen.leave(c, 0);
        }
        void adsOpenFile(Call &c)
        {
            for (;;)
            {
                c.w32(gFd, c.call(ioOpen, {gAdsEnv + 8, 1}));
                if (c.s32(gFd) >= 0)
                    break;
                uint32_t v;
                if (!iop::wait(c, DelayThread, {100}, kAdsOpenRetry, v))
                    return;
            }
            c.call(ioLseek, {c.r32(gFd), 0, 0});
            c.call(ioRead, {c.r32(gFd), gAdsInfo, 0x20});
            c.call(ioRead, {c.r32(gFd), gAdsInfo + 0x20, 8});
            if (c.call(fn::adsThreadPrioUp, {}))
                return kAdsOpen.leave(c, 0xfffffffbu);
            adsOpenVoices(c);
        }
        void adsOpenHandlers(Call &c, uint32_t fp)
        {
            const uint32_t env = c.r32(fp + 0x28);
            c.call(fn::print_gAdsEnv, {gAdsEnv});
            c.call(DisableIntr, {9, gOldstat});
            c.call(sceSdSetCoreAttr, {adsCore(c, 4), 0});
            c.w32(gToTransHandlerData, c.r32(gAdsSem));
            c.call(memcpy_, {gToTransHandlerData + 4, env, 0x6c});
            c.call(sceSdSetTransIntrHandler, {c.r32(gAdsEnv + 0x5c), fn::_adsSpu2TransInt, gToTransHandlerData});
            c.w32(gToSPU2HandlerData, c.r32(gAdsSem));
            c.w32(gToSPU2HandlerData + 4, gAdsStop);
            c.w32(gToSPU2HandlerData + 8, gTransLastRemainFlag);
            c.w32(gToSPU2HandlerData + 0xc, gAdsEnv + 0x48);
            c.w32(gToSPU2HandlerData + 0x10, gAdsStatus);
            c.call(memcpy_, {gToSPU2HandlerData + 0x18, env, 0x6c});
            c.call(sceSdSetSpu2IntrHandler, {fn::_adsSpu2Int, gToSPU2HandlerData});
            c.call(EnableIntr, {9});
            const uint32_t source = c.r32(gAdsEnv) & 0x7fff;
            if (source == 0)
            {
                if (c.call(fn::adsThreadPrioDown, {}))
                    return kAdsOpen.leave(c, 0xfffffffbu);
                return adsOpenFile(c);
            }
            if (source == 1)
            {
                adsFromEE(c, c.r32(gAdsEnv + 4), gAdsInfo, 0x20);
                adsFromEE(c, c.r32(gAdsEnv + 4) + 0x20, gIOPStat + 0x40, 0x10);
                c.call(memmove_, {gAdsInfo + 0x20, gIOPStat + 0x40, 8});
                c.w32(gAdsEnv + 4, c.r32(gAdsEnv + 4) + 0x30);
            }
            adsOpenVoices(c);
        }
        void adsOpenStopped(Call &c)
        {
            if (c.r32(gAdsStop))
                throw std::runtime_error("SNDDRVCD: adsOpen waits for the stream to stop");
            c.call(fn::adsClose, {});
            c.w32(gAdsIsPlaying, 0);
            c.w32(gAdsPauseFlag, 0);
            adsOpenHandlers(c, iop::Frame::at(c));
        }
        void adsOpen(Call &c)
        {
            const uint32_t fp = kAdsOpen.enter(c, kGp, 1);
            c.w32(gNowAdsPlaying, 1);
            c.call(fn::CpTransDma_IOPToEE, {gNowAdsPlaying, c.r32(gAdrEEStat) + 0x20, 4, 0, 0});
            c.call(memcpy_, {gAdsEnv, c.r32(fp + 0x28), 0x6c});
            if (c.r32(gAdsInitialFlag) == 1)
            {
                uint32_t v;
                if (iop::wait(c, fn::adsSpuStop, {}, kAdsOpenStopped, v))
                    adsOpenStopped(c);
                return;
            }
            adsOpenHandlers(c, fp);
        }
        void adsOpenRetry(Call &c) { adsOpenFile(c); }
        // adsClose: the file closed. -5 the thread's priority does not change.
        void adsClose(Call &c)
        {
            if ((c.r32(gAdsEnv) & 0x7fff) == 0 && c.s32(gFd) >= 0)
            {
                if (c.call(fn::adsThreadPrioDown, {}))
                    return c.ret(0xfffffffbu);
                c.call(ioClose, {c.r32(gFd)});
                if (c.call(fn::adsThreadPrioUp, {}))
                    return c.ret(0xfffffffbu);
                c.w32(gFd, 0xffffffffu);
            }
            c.ret(0);
        }
        // adsPlay: a paused stream resumed where it was (its volume back), or a stream started (silent, status
        // 0x1100: the thread fills both buffers first); the thread woken.
        constexpr iop::Frame kAdsPlay{0x20, 0x10};
        constexpr uint32_t kAdsPlayResumed = 0x64fe8, kAdsPlayStarted = 0x65190;
        void adsPlayWake(Call &c)
        {
            c.call(SignalSema, {c.r32(gAdsSem)});
            kAdsPlay.leave(c, 0);
        }
        void adsPlayResumed(Call &c)
        {
            c.w32(gAdsVolumeBack, 0);
            const uint32_t channels = c.r32(gAdsInfo + 0x10);
            if (channels == 1)
            {
                c.call(fn::CpSetADRWaveStart, {adsSlot(c, 0x60), c.r32(gAdsPausePos)});
                c.call(fn::CpSetSWVoiceKeyOn, {(c.r16(gAdsEnv + 0x60) + 0x18) & 0xffff, 0});
            }
            else if (channels == 2)
            {
                c.call(fn::CpSetADRWaveStart, {adsSlot(c, 0x60), c.r32(gAdsPausePos)});
                c.call(fn::CpSetADRWaveStart, {adsSlot(c, 0x64), c.r32(gAdsPausePos2)});
                c.call(fn::CpSetSWVoiceKeyOn, {adsCore(c, 0x8000), adsVoices(c)});
            }
            c.w32(gAdsStatus, c.r32(gAdsStatusBack));
            adsPlayWake(c);
        }
        void adsPlayStarted(Call &c)
        {
            c.w32(gAdsStatus, 0x1100);
            c.w32(gAdsIsPlaying, 1);
            adsPlayWake(c);
        }
        void adsPlay(Call &c)
        {
            kAdsPlay.enter(c, kGp, 0);
            if (c.r32(gAdsInitialFlag) == 0)
                return kAdsPlay.leave(c, 0);
            c.w32(kAdsDone, 0);
            uint32_t v;
            if (c.r32(gAdsStatus) == 0x6000)
            {
                if (iop::wait(c, fn::adsSetVolumeDirect, {c.r32(gAdsVolumeBack)}, kAdsPlayResumed, v))
                    adsPlayResumed(c);
                return;
            }
            if (c.r32(gAdsIsPlaying) == 0)
            {
                if (iop::wait(c, fn::adsSetVolumeDirect, {0}, kAdsPlayStarted, v))
                    adsPlayStarted(c);
                return;
            }
            adsPlayWake(c);
        }
        // adsStop: faded out; the thread stops the stream (0x7000) when it next runs.
        constexpr iop::Frame kAdsStop{0x20, 0x10};
        constexpr uint32_t kAdsStopFaded = 0x65204;
        void adsStopFaded(Call &c)
        {
            if (c.r32(gAdsStatus) != 0)
            {
                c.w32(gAdsStop, 1);
                c.w32(gAdsStatus, 0x7000);
            }
            kAdsStop.leave(c, 0);
        }
        void adsStop(Call &c)
        {
            kAdsStop.enter(c, kGp, 2);
            uint32_t v;
            if (iop::wait(c, fn::adsSetVolumeDirect, {0}, kAdsStopFaded, v))
                adsStopFaded(c);
        }
        // adsPause: where the voices are kept (32-byte blocks), the volume kept, faded out, keyed off.
        constexpr iop::Frame kAdsPause{0x20, 0x10};
        constexpr uint32_t kAdsPauseFaded = 0x653d8;
        void adsPauseFaded(Call &c)
        {
            c.call(fn::CpSetSWVoiceKeyOff, {adsCore(c, 0x8000), adsVoices(c)});
            c.w32(gAdsPauseFlag, 1);
            kAdsPause.leave(c, 0);
        }
        void adsPause(Call &c)
        {
            kAdsPause.enter(c, kGp, 2);
            if (c.r32(gAdsStatus) == 0x6000 || c.r32(gAdsPauseFlag) == 1)
                return kAdsPause.leave(c, 0);
            const uint32_t channels = c.r32(gAdsInfo + 0x10);
            if (channels == 1)
                c.w32(gAdsPausePos, c.call(fn::CpGetADRNextTransWave, {adsSlot(c, 0x60)}));
            else if (channels == 2)
            {
                c.w32(gAdsPausePos, c.call(fn::CpGetADRNextTransWave, {adsSlot(c, 0x60)}));
                c.w32(gAdsPausePos2, c.call(fn::CpGetADRNextTransWave, {adsSlot(c, 0x64)}));
                c.w32(gAdsPausePos, c.r32(gAdsPausePos) & ~0x1fu);
                c.w32(gAdsPausePos2, c.r32(gAdsPausePos2) & ~0x1fu);
            }
            c.w32(gAdsVolumeBack, c.call(fn::adsGetVolumeDirect, {}));
            uint32_t v;
            if (iop::wait(c, fn::adsSetVolumeDirect, {0}, kAdsPauseFaded, v))
                adsPauseFaded(c);
        }
        // adsVolumeSet(_, env): the request's volume (+0x68) kept and set (0 fades out, sleeping).
        constexpr iop::Frame kAdsVolumeSet{0x20, 0x10};
        constexpr uint32_t kAdsVolumeSetDone = 0x654a4;
        void adsVolumeSetDone(Call &c) { kAdsVolumeSet.leave(c, 0); }
        void adsVolumeSet(Call &c)
        {
            const uint32_t fp = kAdsVolumeSet.enter(c, kGp, 2);
            c.w32(gAdsEnv + 0x68, c.r32(c.r32(fp + 0x24) + 0x68));
            uint32_t v;
            if (iop::wait(c, fn::adsSetVolumeDirect, {c.r32(gAdsEnv + 0x68)}, kAdsVolumeSetDone, v))
                adsVolumeSetDone(c);
        }
        void adsVolumeGet(Call &c) { c.ret(c.call(fn::adsGetVolumeDirect, {})); }
        void adsCheckPlayEnd(Call &c) { c.ret(c.r32(kAdsDone)); }
        // adsKillThread: the stream stopped unless it ended, closed, its thread and memory freed.
        constexpr iop::Frame kAdsKill{0x20, 0x10};
        constexpr uint32_t kAdsKillStopped = 0x65590;
        void adsKillStopped(Call &c)
        {
            c.call(fn::adsClose, {});
            c.call(fn::adsMakeFreeThread, {});
            c.call(fn::adsMakeFreeMemory, {});
            kAdsKill.leave(c, 0);
        }
        void adsKillThread(Call &c)
        {
            kAdsKill.enter(c, kGp, 0);
            if (c.call(fn::adsCheckPlayEnd, {}) == 0)
            {
                uint32_t v;
                if (!iop::wait(c, fn::adsSpuStop, {}, kAdsKillStopped, v))
                    return;
            }
            adsKillStopped(c);
        }

        // _adsPlayTask: each time gAdsSem is signalled, the stream's state moves on: 0x1100 the first half read and
        // sent (0x1300 stereo's second channel), 0x1200 the second half (0x1400), 0x1500 the voices started (the
        // interrupt at the second half), 0x5000 playing: a half read and sent (gTransStat 0, 1 for stereo's other
        // channel), then (2) the interrupt moved to the other half (or the stream's end) and the halves swapped;
        // 0x6000 paused; 0x7000 stopped (the EE told, status +0x20). Its sleeps (WaitSema, and in adsSpuStop and
        // adsSetVolumeDirect) are in its compiled frame.
        constexpr iop::Frame kAdsTask{0x28, 0x18};
        constexpr uint32_t kAdsTaskWoke = 0x62998, kAdsTaskStopped = 0x62ecc, kAdsTaskStarted = 0x62f4c;
        enum class TaskStep { start, loop, away };
        void adsTaskStopped(Call &c)
        {
            c.w32(kAdsDone, 1);
            c.w32(gNowAdsPlaying, 0);
            c.call(fn::CpTransDma_IOPToEE, {gNowAdsPlaying, c.r32(gAdrEEStat) + 0x20, 4, 0, 0});
        }
        void adsTaskStarted(Call &c)
        {
            c.w32(gAdsStatus, 0x5000);
            c.call(sceSdSetCoreAttr, {adsCore(c, 4), 1});
            const uint32_t channels = c.r32(gAdsInfo + 0x10);
            if (channels == 1)
                c.call(fn::CpSetSWVoiceKeyOn, {(c.r16(gAdsEnv + 0x60) + 0x18) & 0xffff, 0});
            else if (channels == 2)
                c.call(fn::CpSetSWVoiceKeyOn, {adsCore(c, 0x8000), adsVoices(c)});
            c.w32(gAdsStart, 0);
        }
        TaskStep adsTaskStep(Call &c)
        {
            auto byChannels = [&](uint32_t mono, uint32_t stereo, uint32_t at) {
                const uint32_t channels = c.r32(gAdsInfo + 0x10);
                if (channels == 1)
                    c.w32(at, mono);
                else if (channels == 2)
                    c.w32(at, stereo);
            };
            if (c.r32(gAdsPauseFlag) == 1)
            {
                c.w32(gAdsPauseFlag, 0);
                c.w32(gAdsStatusBack, c.r32(gAdsStatus));
                c.w32(gAdsStatus, 0x6000);
            }
            switch (c.r32(gAdsStatus))
            {
            case 0x1100:
                c.call(fn::adsLoadData, {0});
                c.call(fn::adsTransData, {0, 0});
                byChannels(0x1200, 0x1300, gAdsStatus);
                break;
            case 0x1300:
                c.call(fn::adsTransData, {1, 0});
                c.w32(gAdsStatus, 0x1200);
                break;
            case 0x1200:
                c.call(fn::adsLoadData, {1});
                c.call(fn::adsTransData, {0, 1});
                byChannels(0x1500, 0x1400, gAdsStatus);
                break;
            case 0x1400:
                c.call(fn::adsTransData, {1, 1});
                c.w32(gAdsStatus, 0x1500);
                break;
            case 0x1500:
                c.w32(kAdsDone, 0);
                c.call(sceSdSetCoreAttr, {adsCore(c, 4), 0});
                c.call(fn::CpSetADRInterrupt, {c.r16(gAdsEnv + 0x5c), c.r32(gAdsEnv + 0x4c) + c.r32(gAdsOneChBuf_half)});
                c.call(sceSdSetCoreAttr, {adsCore(c, 4), 1});
                c.w32(gAdsStart, 1);
                c.w32(gAdsStatus, 0x5000);
                c.w32(gTransStat, 0);
                c.w32(gBufSide, 0);
                break;
            case 0x5000:
                switch (c.r32(gTransStat))
                {
                case 0:
                    c.call(fn::adsLoadData, {c.r32(gBufSide)});
                    if (c.r32(gBufSide) == 0)
                        c.call(fn::adsTransData, {0, 0});
                    else if (c.r32(gBufSide) == 1)
                        c.call(fn::adsTransData, {0, 1});
                    byChannels(2, 1, gTransStat);
                    break;
                case 1:
                    if (c.r32(gBufSide) == 0)
                        c.call(fn::adsTransData, {1, 0});
                    else if (c.r32(gBufSide) == 1)
                        c.call(fn::adsTransData, {1, 1});
                    c.w32(gTransStat, 2);
                    break;
                case 2:
                    c.call(sceSdSetCoreAttr, {adsCore(c, 4), 0});
                    if (c.r32(gTransLastRemainFlag) == 1 && c.r32(gAdsEnv + 0x48) == 0)
                        c.call(fn::CpSetADRInterrupt, {c.r16(gAdsEnv + 0x5c), c.r32(gAdsEnv + 0x4c) + c.r32(gReadSizeRemain)});
                    else
                        c.call(fn::CpSetADRInterrupt, {c.r16(gAdsEnv + 0x5c),
                                                       c.r32(gAdsOneChBuf_half) * c.r32(gBufSide) + c.r32(gAdsEnv + 0x4c)});
                    c.call(sceSdSetCoreAttr, {adsCore(c, 4), 1});
                    c.w32(gBufSide, c.r32(gBufSide) == 0 ? 1 : 0);
                    c.w32(gTransStat, 0);
                    if (c.r32(gAdsStop) == 1)
                        c.w32(gAdsStatus, 0x7000);
                    break;
                default: break;
                }
                break;
            case 0x6000: c.w32(kAdsDone, 1); break;
            case 0x7000:
            {
                if (c.call(fn::adsThreadPrioUp, {}))
                {
                    kAdsTask.leave(c, 0xfffffffbu); // the thread ends
                    return TaskStep::away;
                }
                uint32_t v;
                if (!iop::wait(c, fn::adsSpuStop, {}, kAdsTaskStopped, v))
                    return TaskStep::away;
                adsTaskStopped(c);
                return TaskStep::loop;
            }
            default: break;
            }
            return TaskStep::start;
        }
        // From the head of the loop (or, start, the voices' start after a step).
        void adsTaskLoop(Call &c, uint32_t fp, TaskStep step)
        {
            for (;;)
            {
                if (step == TaskStep::start && c.r32(gAdsStart) == 1)
                {
                    uint32_t v;
                    if (!iop::wait(c, fn::adsSetVolumeDirect, {c.r32(gAdsEnv + 0x68)}, kAdsTaskStarted, v))
                        return;
                    adsTaskStarted(c);
                }
                uint32_t v;
                if (!iop::wait(c, WaitSema, {c.r32(gAdsSem)}, kAdsTaskWoke, v))
                    return;
                c.w32(fp + 0x1c, v);
                step = adsTaskStep(c);
                if (step == TaskStep::away)
                    return;
            }
        }
        void _adsPlayTask(Call &c)
        {
            const uint32_t fp = kAdsTask.enter(c, kGp, 1);
            adsTaskLoop(c, fp, TaskStep::loop);
        }
        void adsTaskWoke(Call &c)
        {
            const uint32_t fp = iop::Frame::at(c);
            c.w32(fp + 0x1c, c.e.cpu.gpr[2]);
            const TaskStep step = adsTaskStep(c);
            if (step != TaskStep::away)
                adsTaskLoop(c, fp, step);
        }
        void adsTaskStoppedResume(Call &c)
        {
            adsTaskStopped(c);
            adsTaskLoop(c, iop::Frame::at(c), TaskStep::loop);
        }
        void adsTaskStartedResume(Call &c)
        {
            adsTaskStarted(c);
            adsTaskLoop(c, iop::Frame::at(c), TaskStep::loop);
        }

        // --- The EE's commands: _CpDivideIOPCom(command, data, size) and _CpDivideIOPCom_2 for the two wave sends
        // (their own thread, so a long send does not hold up the rest), the RPC servers' handlers. The command's
        // high 16 bits pick the export, its low byte is an argument for a few; the result goes back in the
        // retVal word (or the pointer itself for the status getters), whose address is the reply. CpBdPlaySE and
        // CpBdStopSE can sleep (DelayThread): the handler then waits in its compiled frame and goes on at the
        // compiled return address, bound to divideResume where the recompiler admitted it.
        enum class Args : uint8_t { none, data, dataAndLow, low, zeros, zeroAndData };
        enum class Result : uint8_t { word, pointer, byte, half };
        struct Command
        {
            uint32_t key, target;
            Args args;
            Result result;
            uint32_t call; // the compiled JAL (its return address + 8 is where the handler goes on)
            uint32_t retVal;
        };
        constexpr uint32_t kRet = retVal_22, kRet2 = retVal_25;
        constexpr Command kCommands[] = {
            {0x10000, fn::CpSaveSPU2Register, Args::none, Result::word, 0x59e64, kRet},
            {0x20000, fn::CpRestoreSPU2Register, Args::none, Result::word, 0x59e7c, kRet},
            {0x30000, fn::CpSifDmaTransIOPToEE, Args::data, Result::word, 0x59e98, kRet},
            {0x40000, fn::CpGetgIOPStatAddress, Args::data, Result::word, 0x59eb4, kRet},
            {0x50000, fn::CpGetHSynVoiceStat, Args::none, Result::pointer, 0x59ecc, kRet},
            {0x60000, fn::CpGetSECoreKeyOnStatus, Args::none, Result::pointer, 0x59edc, kRet},
            {0x70000, fn::CpSelectReserveVoice, Args::data, Result::word, 0x59ef0, kRet},
            {0x80000, fn::CpInitSnddrv, Args::none, Result::word, 0x59f08, kRet},
            {0x90000, fn::CpRegisterJLS, Args::dataAndLow, Result::word, 0x59f30, kRet},
            {0xa0000, fn::CpClearJLS, Args::low, Result::word, 0x59f54, kRet},
            {0xb0000, fn::CpConnectHdWithBD, Args::data, Result::word, 0x59f70, kRet},
            {0xc0000, fn::CpConnectSqWithSlot, Args::data, Result::word, 0x59f8c, kRet},
            {0xd0000, fn::CpSqLoadToIOP, Args::data, Result::word, 0x59fa8, kRet},
            {0xe0000, fn::CpHdLoadToIOP, Args::data, Result::word, 0x59fc4, kRet},
            {0xf0000, fn::CpSDTLoadToIOP, Args::data, Result::word, 0x59fe0, kRet},
            {0x120000, fn::CpGetStatusFlag, Args::low, Result::word, 0x5a004, kRet},
            {0x130000, fn::CpGetStatusParam, Args::none, Result::pointer, 0x5a01c, kRet},
            {0x140000, fn::CpSetEffect, Args::data, Result::word, 0x5a030, kRet},
            {0x150000, fn::CpSetOutputMode, Args::data, Result::word, 0x5a04c, kRet},
            {0x160000, fn::CpSqSelectMidiPlayBlock, Args::data, Result::word, 0x5a068, kRet},
            {0x170000, fn::CpSqSeek, Args::data, Result::word, 0x5a084, kRet},
            {0x180000, fn::CpSqStart, Args::data, Result::word, 0x5a0a0, kRet},
            {0x190000, fn::CpSqStop, Args::data, Result::word, 0x5a0bc, kRet},
            {0x1a0000, fn::CpSqSetMasterVolume, Args::data, Result::word, 0x5a0d8, kRet},
            {0x1b0000, fn::CpSqSetChannelVol, Args::data, Result::word, 0x5a0f4, kRet},
            {0x1c0000, fn::CpSqSetChannelRelativeVol, Args::data, Result::word, 0x5a110, kRet},
            {0x1d0000, fn::CpSqSetTempo, Args::data, Result::word, 0x5a12c, kRet},
            {0x1e0000, fn::CpSqGetTempo, Args::data, Result::byte, 0x5a148, kRet},
            {0x1f0000, fn::CpSqSetRelativeTempo, Args::data, Result::word, 0x5a168, kRet},
            {0x200000, fn::CpSqGetRelativeTempo, Args::data, Result::half, 0x5a184, kRet},
            {0x210000, fn::CpSqCulcTempo, Args::data, Result::word, 0x5a1a4, kRet},
            {0x220000, fn::CpSDTSetMasterVolume, Args::data, Result::word, 0x5a1c0, kRet},
            {0x230000, fn::CpBdSetDinamicAllocVoice, Args::data, Result::word, 0x5a1dc, kRet},
            {0x240000, fn::CpBdPlaySE, Args::data, Result::word, 0x5a1f8, kRet},
            {0x250000, fn::CpBdStopSE, Args::data, Result::word, 0x5a214, kRet},
            {0x260000, fn::adsInit, Args::data, Result::word, 0x5a230, kRet},
            {0x270000, fn::adsOpen, Args::data, Result::word, 0x5a24c, kRet},
            {0x280000, fn::adsPlay, Args::none, Result::word, 0x5a264, kRet},
            {0x290000, fn::adsStop, Args::zeros, Result::word, 0x5a280, kRet},
            {0x2a0000, fn::adsPause, Args::zeros, Result::word, 0x5a2b4, kRet},
            {0x2b0000, fn::adsClose, Args::none, Result::word, 0x5a298, kRet},
            {0x2c0000, fn::adsCheckPlayEnd, Args::none, Result::word, 0x5a2cc, kRet},
            {0x2d0000, fn::adsVolumeSet, Args::zeroAndData, Result::word, 0x5a2ec, kRet},
            {0x2e0000, fn::adsKillThread, Args::none, Result::word, 0x5a304, kRet},
        };
        constexpr Command kCommands2[] = {
            {0x100000, fn::CpSendWaveToSPU2, Args::data, Result::word, 0x5a42c, kRet2},
            {0x110000, fn::CpSendDataIOPToSPU2, Args::data, Result::word, 0x5a448, kRet2},
        };
        constexpr iop::Frame kDivide{0x28, 0}; // +0x10 the reply, +0x14 data, +0x18 the command's high bits
        void divideDone(Call &c, uint32_t fp, const Command &command, uint32_t v)
        {
            switch (command.result)
            {
            case Result::pointer: c.w32(fp + 0x10, v); break;
            case Result::word: c.w32(command.retVal, v); c.w32(fp + 0x10, command.retVal); break;
            case Result::byte: c.w32(command.retVal, v & 0xff); c.w32(fp + 0x10, command.retVal); break;
            case Result::half: c.w32(command.retVal, v & 0xffff); c.w32(fp + 0x10, command.retVal); break;
            }
            kDivide.leave(c, c.r32(fp + 0x10));
        }
        template <size_t N> void divide(Call &c, const Command (&commands)[N])
        {
            const uint32_t fp = kDivide.enter(c, 0, 3);
            const uint32_t number = c.r32(fp + 0x28), data = c.r32(fp + 0x2c);
            c.w32(fp + 0x10, 0);
            c.w32(fp + 0x14, data);
            c.w32(fp + 0x18, number & 0xffff0000u);
            for (const Command &command : commands)
            {
                if (command.key != (number & 0xffff0000u))
                    continue;
                std::initializer_list<uint32_t> none{}, one{data}, two{data, number & 0xff}, low{number & 0xff},
                    zeros{0, 0}, zeroData{0, data};
                const auto &args = command.args == Args::none         ? none
                                   : command.args == Args::data       ? one
                                   : command.args == Args::dataAndLow ? two
                                   : command.args == Args::low        ? low
                                   : command.args == Args::zeros      ? zeros
                                                                      : zeroData;
                uint32_t v;
                if (iop::wait(c, command.target, args, command.call + 8, v))
                    divideDone(c, fp, command, v);
                return;
            }
            kDivide.leave(c, 0); // 0, or a command it does not know
        }
        void CpDivideIOPCom(Call &c) { divide(c, kCommands); }
        void CpDivideIOPCom_2(Call &c) { divide(c, kCommands2); }
        // Back from a sleeping export (pc: the compiled return address names the command).
        void divideResume(Call &c)
        {
            for (const std::span<const Command> list : {std::span<const Command>(kCommands), std::span<const Command>(kCommands2)})
                for (const Command &command : list)
                    if (command.call + 8 == c.e.cpu.pc)
                        return divideDone(c, iop::Frame::at(c), command, c.e.cpu.gpr[2]);
            throw std::runtime_error("SNDDRVCD: a command handler resumed somewhere unknown");
        }

        // CpCall_EESndDriver(command, data): a 0x1xxxx command sent to the EE's sound driver (its 32 bytes of data,
        // 4 bytes back in gIOP_RetBuf, waited for); gIOP_RetBuf. The module waits for a call still in progress.
        void CpCall_EESndDriver(Call &c)
        {
            const uint32_t command = c.arg(0), data = c.arg(1);
            if (c.call(sceSifCheckStatRpc, {gIOP_CliendData}) == 1)
                throw std::runtime_error("SNDDRVCD: an EE sound driver call still in progress");
            if ((command & 0xffff0000u) == 0x10000)
            {
                c.call(sceSifSetDChain, {});
                c.call(sceSifCallRpc, {gIOP_CliendData, command, 0, data, 0x20, gIOP_RetBuf, 4, 0, 0});
            }
            c.ret(gIOP_RetBuf);
        }

        void CpGetVPSlotNowEnvlopeVal(Call &c)
        {
            c.ret(c.call(sceSdGetParam, {(CpSlot2Voice(c.arg(0) & 0xffff) | 0x500) & 0xffff}) & 0xffff);
        }
    } // namespace

    namespace
    {
        // A resume point the recompiler did not admit as an entry (ONI_NATIVE_SOUND_COUNT=1 lists them): nothing
        // sleeps under that call, so nothing ever goes on there.
        void unadmitted(uint32_t address)
        {
            if (std::getenv("ONI_NATIVE_SOUND_COUNT"))
                std::fprintf(stderr, "[oni:native-sound] resume %06x is not an entry\n", address);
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
        iop::bind(host, 0x58fd0, CpSoundInitEntry);
        iop::bind(host, 0x59144, CpIOPInit_RpcClient);
        iop::bind(host, 0x59210, CpDriverThread);
        iop::bind(host, 0x5929c, CpDriverThreadWoke);
        iop::bind(host, 0x59700, CpCreateSndDriveThread);
        iop::bind(host, 0x59804, CpIOPComRecieveThread);
        iop::bind(host, 0x59874, receiveDone);
        iop::bind(host, 0x59888, CpCreateIOPComRecieveThread);
        iop::bind(host, 0x5994c, CpIOPComRecieve_2Thread);
        iop::bind(host, 0x599bc, receiveDone);
        iop::bind(host, 0x599d0, CpCreateIOPComRecieve_2Thread);
        iop::bind(host, 0x626f0, _adsSpu2TransInt);
        iop::bind(host, 0x627d8, _adsSpu2Int);
        iop::bind(host, 0x62958, _adsPlayTask);
        iop::bind(host, 0x63054, adsSetVolumeDirect);
        iop::bind(host, 0x633e4, adsGetVolumeDirect);
        iop::bind(host, 0x63468, adsTransData);
        iop::bind(host, 0x6352c, adsMakeData);
        iop::bind(host, 0x63964, adsLoadData);
        iop::bind(host, 0x640ec, adsSpuStop);
        iop::bind(host, 0x641b0, print_gAdsEnv);
        iop::bind(host, 0x641ec, adsMakeFreeThread);
        iop::bind(host, 0x64294, showADSFileHeada);
        iop::bind(host, 0x64314, adsAllocMemory);
        iop::bind(host, 0x643c8, adsMakeFreeMemory);
        iop::bind(host, 0x644d4, adsThreadPrioDown);
        iop::bind(host, 0x64550, adsThreadPrioUp);
        iop::bind(host, 0x645cc, adsInit);
        iop::bind(host, 0x64748, adsOpen);
        iop::bind(host, 0x64ed8, adsClose);
        iop::bind(host, 0x64f8c, adsPlay);
        iop::bind(host, 0x651d4, adsStop);
        iop::bind(host, 0x6524c, adsPause);
        iop::bind(host, 0x65454, adsVolumeSet);
        iop::bind(host, 0x654cc, adsVolumeGet);
        iop::bind(host, 0x6552c, adsCheckPlayEnd);
        iop::bind(host, 0x6555c, adsKillThread);
        if (!iop::bindResume(host, 0x62998, adsTaskWoke))
            unadmitted(0x62998);
        if (!iop::bindResume(host, 0x62ecc, adsTaskStoppedResume))
            unadmitted(0x62ecc);
        if (!iop::bindResume(host, 0x62f4c, adsTaskStartedResume))
            unadmitted(0x62f4c);
        if (!iop::bindResume(host, 0x63300, adsVolumeFadeSecond))
            unadmitted(0x63300);
        if (!iop::bindResume(host, 0x63350, adsVolumeSilent))
            unadmitted(0x63350);
        if (!iop::bindResume(host, 0x633b4, adsVolumeSilent))
            unadmitted(0x633b4);
        if (!iop::bindResume(host, 0x64114, adsSpuStopFaded))
            unadmitted(0x64114);
        if (!iop::bindResume(host, 0x64650, adsInitStopped))
            unadmitted(0x64650);
        if (!iop::bindResume(host, 0x647d0, adsOpenStopped))
            unadmitted(0x647d0);
        if (!iop::bindResume(host, 0x6496c, adsOpenRetry))
            unadmitted(0x6496c);
        if (!iop::bindResume(host, 0x64fe8, adsPlayResumed))
            unadmitted(0x64fe8);
        if (!iop::bindResume(host, 0x65190, adsPlayStarted))
            unadmitted(0x65190);
        if (!iop::bindResume(host, 0x65204, adsStopFaded))
            unadmitted(0x65204);
        if (!iop::bindResume(host, 0x653d8, adsPauseFaded))
            unadmitted(0x653d8);
        if (!iop::bindResume(host, 0x654a4, adsVolumeSetDone))
            unadmitted(0x654a4);
        if (!iop::bindResume(host, 0x65590, adsKillStopped))
            unadmitted(0x65590);
        iop::bind(host, 0x59a94, CpDivideIOPCom);
        iop::bind(host, 0x5a3c8, CpDivideIOPCom_2);
        for (const std::span<const Command> list : {std::span<const Command>(kCommands), std::span<const Command>(kCommands2)})
            for (const Command &command : list)
                iop::bindResume(host, command.call + 8, divideResume);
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
        iop::bind(host, 0x5c3c0, _metaMsgCB);
        iop::bind(host, 0x5c3f8, _repeatCB);
        iop::bind(host, 0x5c424, CrearJamLoadSet);
        iop::bind(host, 0x5c504, TransrateEESE_IOPSE);
        iop::bind(host, 0x5ca3c, GetDataFromHD);
        iop::bind(host, 0x5d1a0, PrintDataFromHD);
        iop::bind(host, 0x5d200, CpInitCapcomSoundDriver);
        iop::bind(host, 0x5d3d8, CpInitModuleContext);
        iop::bind(host, 0x5d670, CpInitHardSynth);
        iop::bind(host, 0x5d77c, CpInitMidiSeqencer);
        iop::bind(host, 0x5daa4, CpInitModmsin);
        iop::bind(host, 0x5db20, CpGetgIOPStatAddress);
        iop::bind(host, 0x5db68, CpSelectReserveVoice);
        iop::bind(host, 0x5dc04, CpGetStatusFlag);
        iop::bind(host, 0x5dcac, CpGetStatusParam);
        iop::bind(host, 0x5dd30, CpSaveSPU2Register);
        iop::bind(host, 0x5dea4, CpRestoreSPU2Register);
        iop::bind(host, 0x5e060, CpSifDmaTransIOPToEE);
        iop::bind(host, 0x5e214, CpTransDma_IOPToEE);
        iop::bind(host, 0x5e2d8, CpGetHSynVoiceStat);
        iop::bind(host, 0x5e304, CpGetSECoreKeyOnStatus);
        iop::bind(host, 0x5e330, CpInitSnddrv);
        iop::bind(host, 0x5e3d8, CpRegisterJLS);
        iop::bind(host, 0x5e4b8, CpClearJLS);
        iop::bind(host, 0x5e5f8, CpConnectHdWithBD);
        iop::bind(host, 0x5e828, CpConnectSqWithSlot);
        iop::bind(host, 0x5eabc, CpSqLoadToIOP);
        iop::bind(host, 0x5edc0, CpHdLoadToIOP);
        iop::bind(host, 0x5f0c4, CpSDTLoadToIOP);
        iop::bind(host, 0x5f3c8, CpSendWaveToSPU2);
        iop::bind(host, 0x5f8b8, CpSendDataIOPToSPU2);
        iop::bind(host, 0x5fa00, CpSetEffect);
        iop::bind(host, 0x5fcbc, CpSetOutputMode);
        iop::bind(host, 0x5fd5c, CpSqSelectMidiPlayBlock);
        iop::bind(host, 0x5fe4c, CpSqSeek);
        iop::bind(host, 0x5ff1c, CpSqStart);
        iop::bind(host, 0x600f4, CpSqStop);
        iop::bind(host, 0x6031c, CpSqSetMasterVolume);
        iop::bind(host, 0x603bc, CpSqSetChannelVol);
        iop::bind(host, 0x604a8, CpSqSetChannelRelativeVol);
        iop::bind(host, 0x60594, CpSqSetTempo);
        iop::bind(host, 0x60664, CpSqGetTempo);
        iop::bind(host, 0x60704, CpSqSetRelativeTempo);
        iop::bind(host, 0x607d0, CpSqGetRelativeTempo);
        iop::bind(host, 0x60870, CpSqCulcTempo);
        iop::bind(host, 0x60900, CpSDTSetMasterVolume);
        iop::bind(host, 0x60968, CpBdSetDinamicAllocVoice);
        iop::bind(host, 0x609d4, CpBdPlaySE);
        iop::bind(host, 0x610c0, CpBdPlaySEKeyedOff);
        iop::bind(host, 0x621e0, CpBdPlaySEKeyedOn);
        iop::bind(host, 0x62240, CpBdStopSE);
        iop::bind(host, 0x625a8, CpBdStopSEResume);
        iop::bind(host, 0x62604, CpCall_EESndDriver);
    }
} // namespace oni::drivers
