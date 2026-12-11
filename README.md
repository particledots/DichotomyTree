# Dichotomy Tree

Two coin-toss gates for MIDI notes: an AU MIDI effect for Logic Pro (a VST3 is built too). Each note that arrives goes to
output **A** or output **B**, by chance. It is a port of the firmware of the Mutable Instruments Branches module (a dual
Bernoulli gate) from gate voltages to MIDI.

**Not affiliated with or endorsed by Mutable Instruments.** The coin-toss logic comes from the open-source firmware by
**Emilie Gillet** ([github.com/pichenettes/eurorack](https://github.com/pichenettes/eurorack), folder `branches`) and
**has been changed**: rewritten in portable C++ for MIDI notes. Licence: **GNU GPL version 3 or later** (see `LICENSE`).
The panel is an original design.

Status: **version 0.1.0 is finished: one milestone of one, tested in Logic on 2026-12-11.**

0.1.0 test result (Bryn, M4 Mac mini with macOS Tahoe and Logic 11.2.2, and Intel Mac with macOS 12.7.8 and Logic 10.7.8):
"everything works as described", against the ten-step test list (install, both coins, the knob ends, Latch, Toggle,
Repeatable, CV from CC, the mapper, save and reopen, no stuck notes). CI (run 48670251226): engine test 4,800,379 checks,
firmware comparison 19,392,263 checks, mapper test 30 checks, plugin-layer check 197 checks, all with no failures; auval
succeeded (aumi), pluginval level 5 passed (AU and VST3).

Install: unzip the build, double-click `Install-Unofficial-Plugin.command` (see `INSTALL.txt`). In Logic it is in a MIDI FX
slot under **Audio Units > particledots > Dichotomy Tree**.

## What it does

With the settings of a new instance, every key you play tosses two coins: gate 1 plays **C1** (A) or **D1** (B), gate 2
plays **F#1** (A) or **A#1** (B): on a drum kit, kick or snare, and closed or open hat. The output notes use the
velocity of the key and last as long as you hold it.

| Control | Module | In the plugin | Default |
|---|---|---|---|
| Gate 1 Trigger | IN 1 jack | Any note, or one note | Any note |
| Gate 2 Trigger | IN 2 jack (copies IN 1 if empty) | Same as Gate 1, Any note, or one note | Same as Gate 1 |
| Chance of B | knob | 0 to 100 % (0 = always A, 100 = always B). With Toggle on: chance of switching sides | 50 % |
| Toggle | button, held | Stay on the same side or switch, instead of choosing A or B | off |
| Latch | button, pressed | An output stays on until the other one of that gate fires | off |
| CV from CC | CV jack | A MIDI CC added to the knob (127 = +100 %). That CC is used up | Off |
| A Note, B Note | outputs A and B | A note, Off, or As played (the key's own pitch) | C1, D1, F#1, A#1 |
| Send as | | Note, CC, or Both | Note |
| MIDI Out Channel | | 1 to 16 | 11 |
| Repeatable, Seed | | See below. Seed 1 to 99 | off, 1 |

A gate 2 with its own note takes that note away from gate 1's "Any note", as separate jacks would. Notes that trigger
neither gate pass through, as do pitch bend, aftertouch and other CC.

**On the panel**, the A and B lamps blink for each coin toss and stay lit while the output is on. The line from Gate 1's
trigger menu to Gate 2's shows that gate 2 is copying it; the dotted lines show a CV controller in use. Zoom is 75 to
200 % and is saved with the project.

### Held notes

- Every key press gets its own coin toss and holds its output until the key is released. Note-offs come from what was
  sent, never from the current settings, so a setting changed while a key is held applies from the next note.
- Two outputs set to the same note share it: a new hit retriggers it and the last key to let go ends it.
- **Latch:** the same side twice does not retrigger. Switched on while a key is held, it latches that key's output.
- These end what is sounding at once: Latch switched off (a key still held keeps its note), Send as, MIDI Out Channel,
  transport stop, All Notes Off, and bypass (latched notes).

### Repeatable

Off: a new run of coin tosses every time. On, while Logic is playing: each toss comes from the Seed, the gate, the note
and its position in the song, so two bounces from the same start match and every lap of a Cycle repeats. With Toggle on,
the side also depends on the tosses before, so starting from a different bar can swap A and B. With Logic stopped the
coin is random.

### Where it differs from the module

- Switching Latch off releases the held note at once (the module waits for the next trigger to end).
- A stop in Logic releases latched notes (the module has no transport).
- Chance is read at the moment of each toss, with no smoothing (as the module reads its knob).
- Left out: the manual trigger button.

## The mapper (outputs move knobs)

With **Send as** CC or Both, the outputs 1A, 1B, 2A, 2B send **CC 75, 76, 77, 78** on the MIDI out channel: 127 when on,
0 when off. `tools/mapper/Dichotomy-Mapper.js` is a Scripter preset that turns them into jumps of knobs on plugins below
it on the same track (8 lanes, each with Min and Max). Steps are in `INSTALL.txt` and at the top of the script. These are
switches, not smooth values, so they are ordinary 7-bit CC.

## Checks (on every push)

- **Against the firmware:** the unchanged firmware file is compiled next to the engine; both get the same triggers, knob
  positions, Toggle and Latch settings and random numbers, and all four outputs must match after every pass of its loop.
- **Engine:** the rules above, chance results, Repeatable at different buffer sizes and in Cycle, heavy random
  stuck-note tests, and engine processor time under 0.5 % of one core at 1,000 triggers a second.
- **Mapper:** the real script run on the engine's real MIDI.
- **Plugin layer:** other MIDI passes through, saved settings reload, the control list is unchanged from 0.1.0, no stuck
  notes through the plugin, and panel pictures with the title fit at five sizes, no overlaps and a light redraw.
- **On macOS:** universal build (Apple Silicon and Intel, macOS 11 or newer), ad-hoc signature, Apple's `auval`,
  `pluginval` on the AU and VST3 (any failure turns the run red), and the name macOS reads.

## Fixed identifiers

Manufacturer code `Pdot`, plugin code `Dtre`, AU type `aumi`, bundle id `com.particledots.dichotomytree`. These and the
18 controls (ids, order, ranges, menu lists) never change; new controls are only added at the end.

## Code

`engine/` plain C++ (no JUCE), `plugin/` controls and panel (JUCE), `check/` plugin-layer check, `tools/` installer and
mapper. The repository layout, workflow, check program and installer follow
[Continuo](https://github.com/particledots/Continuo); the panel style is the "gold sections" look of
[Anamnesis](https://github.com/particledots/Anamnesis-), with fonts Space Grotesk and Marcellus (SIL Open Font License,
`plugin/Fonts`). Built by GitHub Actions; nothing is compiled by hand.

## Later (not built)

Manual trigger button, a CV amount knob, tempo sync, factory presets.
