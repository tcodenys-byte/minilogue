# mlxd sequencer tutorial

mlxd has a 16-step sequencer. Each program carries its own sequence. A step can hold up to 8 notes, each with
its own velocity, and the sequence is saved inside the program when you SAVE it as `.mnlgxdprog`. Sequences
in programs you load (for example from the preset browser) come with them.

## The controls

| Control | What it does |
|---|---|
| **PLAY** | Starts and stops the sequence. Its LED is lit while playing. |
| **REC** | Starts and stops recording. Stopped: step recording. Playing: real-time recording. |
| **REST** | While step recording: leaves the current step empty and moves on. While recording in real time: clears the step that is playing. |
| **SHIFT, then REST** | Clears the whole sequence (all 16 steps, length back to 16). |
| **Buttons 1–16** | Lit = the step has notes and is switched on. The step that is playing or being recorded blinks. Click a step to switch it off (muted) or back on. |
| **TEMPO** (left) | Sequence tempo when the host is stopped or in the standalone app. |
| **Display** | Shows `PLAY`, `STEP REC` or `REC (REAL TIME)` and the current step, for example `STEP 3/8`. |

Notes come from MIDI: your keyboard controller, or a MIDI track in your DAW. In the standalone app, choose your
MIDI input under Options.

## 1. Play a program's sequence

1. Open **BROWSE** and pick a program that has a sequence. Steps light up on buttons 1–16 when there is one.
2. Press **PLAY**. The sequence loops, and the blinking step shows where it is.
3. Turn knobs while it plays: the sequence plays through the current sound. Programs with motion sequences
   also move their recorded knobs (cutoff, levels, pitch, shape, EG and LFO amounts).
4. Press **PLAY** again to stop.

## 2. Record a pattern step by step

This builds a 4-step bass line with a chord on step 2.

1. Press **INIT** for a plain sound (or pick any program).
2. Press **SHIFT**, then **REST**, to clear the old sequence.
3. With the sequencer stopped, press **REC**. Step 1 blinks and the display shows `STEP REC  STEP 1/16`.
4. Play **C2** and release it. It goes into step 1 and step 2 starts blinking.
5. Hold **C3, E3 and G3** together, then let go. All three go into step 2 as a chord. The step is written when
   you let go of the last key, so you can build a chord one key at a time while holding the others.
6. Press **REST**. Step 3 stays empty.
7. Play **G2** and release it (step 4).
8. Press **REC** to finish. The sequence length becomes the number of steps you entered (4 here).
9. Press **PLAY** to hear it loop.

Details:

- The velocity you play with is recorded for each note.
- Each note gets the program's default gate time.
- Recording stops by itself after step 16.

## 3. Add notes while it plays (real-time recording)

1. Press **PLAY**.
2. Press **REC**. The display shows `REC (REAL TIME)`.
3. Play along. Each note you play is added to the step that is playing at that moment, next to the notes already
   there, up to 8 notes per step.
4. To wipe a step while it plays, press **REST** while that step is blinking.
5. Press **REC** to stop recording (the sequence keeps playing), then **PLAY** to stop.

## 4. Voice modes and the sequencer

Sequence notes go through VOICE MODE exactly like notes you play, so you can record a simple line and change
how it sounds afterwards:

- **POLY:** each step note on its own voice. With DEPTH above about a quarter (DUO), each note is doubled and
  detuned.
- **UNISON:** all 4 voices stack on the step's note, detuned by DEPTH. It's a mono mode, so a step with several
  notes plays the last one.
- **CHORD:** every step note becomes the chord chosen with DEPTH (5th, sus2, minor, major, 7ths and so on).
  Record a one-note bass line, switch to CHORD, and it plays chords.
- **ARP / LATCH:** the step's notes feed the arpeggiator as if you were holding them. DEPTH picks the arp type,
  and arp rate and gate come from the program. For more than one arp note per step, use an arp rate faster than
  the step length (a 1/32 arp over 1/16 steps plays two notes per step).

You can switch modes while the sequence plays.

## 5. Mute and unmute steps

Click a step button to switch that step off: its notes stay in the program but don't play, and its light goes
out. Click again to switch it back on. This works while playing, which is handy for variations.

## 6. Tempo and your DAW

- **In a DAW:** when PLAY is on and the host transport is running, mlxd follows the host's tempo and bar
  position, so the sequence lines up with your song. Start the host to start the pattern on the beat.
- **Host stopped, or standalone:** the sequence runs on its own clock at the **TEMPO** knob setting, which is
  saved in the program.
- Steps are 1/16 notes unless the program sets another step resolution (1/8, 1/4, 1/2 or 1/1). Programs made on
  the hardware keep their resolution.

## 7. Keep it

Press **SAVE** (or **WRITE**) to save the program, sequence included, as `.mnlgxdprog`. Your DAW project also
remembers the current program and its sequence.

## Step length, resolution, swing and gate

These are on **EDIT MODE** page 2 (SEQUENCER / ARP); see [EDIT-TUTORIAL.md](EDIT-TUTORIAL.md). Press EDIT MODE
twice, pick a setting with buttons 1–7, and turn PROGRAM / VALUE:

- **Step length:** the number of steps (1–16) before the sequence loops.
- **Step resolution:** 1/16, 1/8, 1/4, 1/2 or 1/1 per step.
- **Swing:** delays (+) or advances (−) every second step.
- **Default gate time:** the length given to newly recorded notes.

## What isn't there yet

- **MOTION MODE** does nothing yet. Motion sequences in loaded programs play back, but you can't record new knob
  motion.
- mlxd has 4 voices. A step chord with more than 4 notes, or long notes overlapping the next step, takes voices
  from each other.
