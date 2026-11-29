# Native sound drivers

Onimusha's IOP sound modules written natively in C++: Capcom's `SNDDRVCD.IRX` and Sony's `SDRDRV`, `MODHSYN`,
`MODMIDI` and `MODMSIN`. Before this they ran as code statically compiled from the disc's modules
(`tools/oni_bozo_audio.py`, BozoEngine's `tools/native_irx`): a C++ function per MIPS function, registers and all. Now
every function of the five modules is bound to a C++ rewrite that does what the function does, in its own terms (Sony's
`LIBSD` was already answered natively by BozoEngine's mixer). The compiled modules are still built, so the two can be
compared: `ONI_NATIVE_SOUND=0` runs the compiled code.

| File | Module | What it is |
| --- | --- | --- |
| `runtime/oni_iop.h/.cpp` | | the call layer: `Call` (arguments, IOP memory, calls out through the host, the return), `Locals`, `Frame` and `wait` for functions that sleep, `bind` / `bindResume` |
| `runtime/oni_snddrvcd.cpp` | SNDDRVCD | Capcom's driver (named by the module's own symbols): its timer and threads, the EE's commands (`_CpDivideIOPCom`), sequences, banks, sound effects, the SPU2 settings, the ADS voice streams |
| `runtime/oni_modmidi.cpp` | MODMIDI | Sony's MIDI sequencer, its song API included |
| `runtime/oni_modhsyn.cpp` | MODHSYN | Sony's hardware synthesizer: voices, envelopes, LFOs, portamento, voice stealing |
| `runtime/oni_modmsin.cpp` | MODMSIN | Sony's MIDI stream input |
| `runtime/oni_sdrdrv.cpp` | SDRDRV | Sony's sound remote driver (libsd over SIF RPC): started, never called by the game |

## The same memory, the same calls

A native function works on the IOP memory the module uses: its globals stay at the module's addresses (SNDDRVCD's
generated from its symbol table, `0x58d00` + the symbol's offset), its structures where it builds them. So save states
do not change, and a module's remaining compiled code (while this was written, function by function) saw the same
data. Calls to libsd and to the IOP's services (threads, semaphores, timers, SIF, the disc) go through the host's import
stubs as the compiled calls do, with the same arguments. Results that go back to the EE (the commands' reply word)
are kept exact, even where they are whatever the compiled function happened to leave in `v0`.

## Functions that sleep

Some functions block: the driver thread waits for the 4 ms timer (WaitSema), the receiving threads sleep in the RPC
loop, CpBdPlaySE keys voices off and on around 100 us DelayThreads, the ADS stream's fade-outs and its file retries
sleep, its thread waits for the SPU2's interrupts. The host suspends a task at a blocking import and later goes on at
the return address, which the recompiler admits as an entry. A native function that may sleep therefore:

- keeps the compiled function's own frame (`iop::Frame`: the stack lowered by its size, `ra`, the caller's `fp` and
  `gp` at the compiled offsets, the arguments homed) and keeps every value it needs after the sleep at the compiled
  local's offset;
- calls the blocking import (or the native callee that may sleep) with `ra` set to the compiled return address
  (`iop::wait`); if the task sleeps, it returns at once;
- has that return address bound to a native continuation (`iop::bindResume`), which reads its state from the frame and
  goes on. When it finishes it pops the frame and returns to the saved `ra`: the caller's own continuation.

A save state taken while a driver thread sleeps therefore resumes in either build: the native continuation reads a
frame the compiled function made, and the compiled one a frame the native function made. Every save state of the
story was taken with the compiled modules and is played by the native ones.

## A clock that does not count work

The compiled host advanced the IOP's clock by the instructions compiled code executed. A native rewrite executes none,
so it would meet different times (a timer handler's work used to delay its next period). BozoEngine's
`CompiledLibraries::useWorkFreeClock()` keeps the clock to its own events (deadlines, timers, the EE's time); the port
opts in for both builds (`ONI_IOP_WORK_CLOCK=1` for the old clock). With it, polling loops cannot see time pass within
a call: where the compiled code polls (CpWaitBase4ms, a free DMA channel, an EE call still in progress, the stream
stopping), the native code throws if the condition is not already met, instead of spinning; none of them is reached
in the game.

## How it was checked

- `BOZO_IRX_CALLS=<file>` (BozoEngine) logs every import call: the IOP cycle, library, ordinal, a0-a3, the result.
  `tools/normlog.py` (the port's scratch tools) keeps each import's own arguments (a0-a3 beyond its arity are what the
  previous code left there), drops the caller, writes stack addresses as `stk` (native and compiled frames differ in
  depth) and keeps a printf's arguments by its format.
- `--wav` records the mixed audio.
- `tools/sndab.sh <frames> <state>...` runs each state with the compiled modules and with the native ones and compares
  both: the call logs line for line, the audio byte for byte.

Every batch was checked on boot (power-on to the title, 900 frames), r2 and cut5, then the scenes with voice streams
(r3, r7late, room7), then the whole story: all 108 story save states for 600 frames each (12.0 million import calls)
and five story legs played by the bot (the forest cave, the castle gate, the ogre boss, Kaede, the lever trap: room
changes, bank loads, fights; 3.7 million import calls). Every one: identical calls, identical audio.
`ONI_NATIVE_SOUND_COUNT=1` prints how often each native function ran.

Coverage: 152 of the 417 bound addresses (functions and resume points) ran in those runs: what a game uses while it
plays (the timer and the driver thread, the sequencer and synthesizer ticks, sound effects, loads, the voice streams).
The rest were written and read against the modules' code but no run reaches them: SDRDRV's handler and callback
thread (the game never calls the remote driver), MODMIDI's song API (no song is ever selected), most of MODHSYN's
controllers, portamento, LFO shapes and voice stealing, SNDDRVCD's getters and rarely used commands, and the voice
stream's pause, volume and kill commands and looping streams. A difference there would show as a difference in the
call log or the audio the first time a scene reaches it; `ONI_NATIVE_SOUND=0` is the fallback.

Speed: none to speak of. 9,000 frames of r3 (a voice stream playing) headless take about 38 s with either build; the
drivers were a small share of the frame before.
