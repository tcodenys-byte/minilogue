# mlxd — by byte

A 4-voice polyphonic synthesizer plugin (VST3 for Windows, plus a standalone app) with the voice structure of a
popular compact analogue polysynth: two VCOs, a digital multi engine (noise, VPM and user oscillators), a
resonant low-pass filter with drive and key track, amp EG, EG, LFO, voice modes with arpeggiator, a 16-step
sequencer with motion, and mod / delay / reverb effects.

It is compatible with that synth's files:

- **Programs:** loads `.mnlgxdprog` (single program) and `.mnlgxdlib` / `.mnlgxdpreset` (libraries), all
  parameters and the step sequence, and saves `.mnlgxdprog`.
- **logue SDK units:** loads `.mnlgxdunit` oscillators, mod FX, delay and reverb units into user slots and runs
  them in a built-in ARM Cortex-M4 emulator, the way the hardware runs them.

mlxd is not made by or affiliated with KORG; see [NOTICE.md](NOTICE.md).

## Download

Every push builds mlxd with GitHub Actions: open the **Actions** tab, pick the latest "Build Windows VST3" run
and download **mlxd-windows-x64**. It contains `mlxd.vst3` (copy the whole folder to
`C:\Program Files\Common Files\VST3\`) and `mlxd.exe` (standalone). Pushing a tag like `v0.1.0` also attaches
`mlxd-windows-x64.zip` to a GitHub release.

## Using it

- **LOAD** (bottom bar): pick `.mnlgxdprog`, `.mnlgxdlib` or `.mnlgxdunit` files (several at once is fine).
  A library's programs appear as the host's program list; step through them with `<` `>` or the
  PROGRAM / VALUE knob.
- **UNITS**: see what is in the 16 oscillator, 16 mod FX, 8 delay and 8 reverb user slots, load into a
  specific slot or clear one. A program that uses USER oscillator 3 plays whatever unit is in slot 3.
- **MULTI ENGINE:** the switch picks NOISE / VPM / USR, TYPE picks the noise type, VPM type or user slot, SHAPE
  is the shape. Turn **SHIFT** on to make the SHAPE knob edit SHIFT SHAPE.
- **EFFECTS:** DEL / REV / MOD selects which effect the ON/OFF, SELECT, TIME and DEPTH controls edit. SELECT
  steps that effect's type (shown under the button) and switches the effect on.
- **Sequencer:** PLAY runs the program's 16-step sequence (following the host transport when it is playing),
  REC records step by step or in real time, REST enters rests. See the
  [sequencer tutorial](docs/SEQUENCER-TUTORIAL.md).
- **BROWSE** opens the preset browser: every program in `C:\Users\hg\Documents\mlxd` and its sub-folders,
  with a folder tree on the left (click a folder to list it and its sub-folders) and a search box. Click to
  load, double-click to load and close; FOLDER picks another folder. The list you load from becomes the program
  list, so `<` `>` step through it.
- **Joystick:** left/right bends pitch; up/down drives the program's joystick assignments. MIDI pitch bend,
  mod wheel (CC1, joystick up), CC2 (joystick down) and aftertouch work too.
- **EDIT MODE / WRITE / EXIT / SHIFT:** the settings without knobs (VPM and user-unit parameters, sequencer
  length / resolution / swing / gate, arp rate, bend and joystick assignments, effect dry/wet, and more), saving,
  and second functions. See the [edit tutorial](docs/EDIT-TUTORIAL.md).
- **DARK** switches to the dark charcoal metal panel with aluminium-cap knobs (remembered).
- **WRITE / SAVE** saves the current program as `.mnlgxdprog`. The plugin's saved state keeps the program, the
  loaded library and all loaded units.

## How close is it?

The analogue part (VCOs, filter, envelopes) is mlxd's own model of the circuit's behaviour, and the VPM
oscillator and the effects are mlxd's own designs with the same controls and sub-types; they are close in
character, not identical. User units run their real code. The functions and tables units call are mlxd's own,
including its own wavetable banks, so wavetable-based units sound different from the hardware.

## Building

See [BUILD-WINDOWS.md](BUILD-WINDOWS.md).

## Source layout

- `core/mlxd_engine.h` — voices, voice modes, arpeggiator, sequencer, effect chain
- `core/mlxd_dsp.h`, `core/mlxd_fx.h` — oscillators, filter, envelopes, LFO; chorus / ensemble / phaser / flanger, delay, reverb
- `core/mlxd_program.h` — the 1024-byte program format
- `core/arm/cm4.h` — ARM Cortex-M4 (Thumb-2 + FPU) interpreter
- `core/logue/logue_host.h` — logue SDK unit loader and runtime
- `plugin/Source/` — JUCE plugin and panel
- `tests/` — command-line render test and the interpreter's differential test
