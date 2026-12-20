# EDIT MODE, WRITE, EXIT and SHIFT

These four buttons sit left of the sequencer buttons. They reach the settings that have no knob of their own,
save your sound, and give some buttons a second job.

## EDIT MODE: the settings behind the panel

Press **EDIT MODE** and its LED lights. The display switches to an edit page:

```
001  Init Program
EDIT 2/4  SEQUENCER / ARP      <- page number and name
1 STEP LENGTH                  <- selected parameter
16                             <- its value
1-7 SELECT  VALUE KNOB EDITS
```

How to edit:

1. Press **EDIT MODE** until the page you want appears. Each press moves one page on, and after page 4 it
   leaves edit mode. **SHIFT** then **EDIT MODE** goes one page back.
2. Press one of the buttons **1–16** to pick a parameter on that page. The lit button shows which one is
   selected. In edit mode these buttons select parameters instead of muting steps.
3. Turn the **PROGRAM / VALUE** knob to change the value. Changes apply straight away, while you play.
4. Press **EXIT** when you are done (or keep pressing EDIT MODE past page 4).

### The pages

**Page 1 — MULTI ENGINE** (the list depends on the NOISE / VPM / USR switch)

| Button | NOISE | VPM | USR (user oscillator) |
|---|---|---|---|
| 1 | Shift Shape | Shift Shape | Shift Shape |
| 2 | Multi Octave | Feedback | the unit's parameter 1 (shown by its own name) |
| 3 | Multi Routing (pre / post filter) | Noise Depth | parameter 2 |
| 4 | | Shape Mod Int | parameter 3 |
| 5 | | Mod Attack | parameter 4 |
| 6 | | Mod Decay | parameter 5 |
| 7 | | Mod Key Track | parameter 6 |
| 8–9 | | Multi Octave, Multi Routing | Multi Octave, Multi Routing |

**Page 2 — SEQUENCER / ARP:** 1 Step Length · 2 Step Resolution (1/16 … 1/1) · 3 Swing (−75 % … +75 %) ·
4 Default Gate Time (used for recorded notes) · 5 Tempo · 6 Arp Rate · 7 Arp Gate Time

**Page 3 — PROGRAM:** 1 Program Level · 2 Transpose · 3 Tuning · 4 Portamento Mode · 5 EG Legato · 6 Key Trig ·
7 Cutoff Velocity · 8 Amp Velocity · 9 Bend Range + · 10 Bend Range − · 11 Joystick +Y target · 12 +Y range ·
13 Joystick −Y target · 14 −Y range · 15 Aftertouch target

**Page 4 — LFO / EFFECTS:** 1 LFO Key Sync · 2 LFO Voice Sync · 3 LFO Target Osc · 4 Mod FX type · 5–8 Chorus /
Ensemble / Phaser / Flanger sub-type · 9 User Mod FX slot · 10 Delay type · 11 Delay dry/wet · 12 Reverb type ·
13 Reverb dry/wet

### Example: make the joystick open the filter

1. Press **EDIT MODE** three times (page 3, PROGRAM).
2. Press **11** (Joystick +Y target) and turn PROGRAM / VALUE until it reads `CUTOFF`.
3. Press **12** (+Y range) and set it to `+60%`.
4. Press **EXIT**. Pushing the joystick up (or the mod wheel) now opens the filter.

## WRITE: save the sound

- **WRITE** saves the current sound as a `.mnlgxdprog` file (the same as SAVE in the bottom bar). Save into
  `Documents\mlxd` and the preset browser finds it.
- **SHIFT then WRITE** stores the current sound into the current program slot of the loaded library, with no
  file. The display shows `STORED IN SLOT n`. Stepping away with `<` `>` and back now brings back your edited
  version, and the host project keeps it. Without this, stepping to another program discards your edits.

## EXIT: back to normal

**EXIT** leaves edit mode, releases SHIFT, and clears the parameter line on the display. It changes no sound
and stops nothing.

## SHIFT: second functions

**SHIFT** latches: press it once and its LED stays on until you press it again. It releases itself after a
one-shot shifted action.

| With SHIFT on | Does |
|---|---|
| **SHAPE** knob (multi engine) | edits SHIFT SHAPE instead of SHAPE (stays shifted while the LED is on) |
| **EDIT MODE** | goes to the previous edit page |
| **WRITE** | stores the sound in the current library slot (no file) |
| **REST** | clears the whole sequence |
| **SELECT** (effects) | steps the effect type backwards |

## Also in this version

- **SELECT** (effects) steps the type of the effect chosen with DEL / REV / MOD. The current type shows in
  orange under the button. If that effect is off, SELECT switches it on so you hear the change.
- **DARK** in the bottom bar switches between the light panel and the dark charcoal metal panel with
  aluminium-cap knobs. The choice is remembered.
