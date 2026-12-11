# Changelog

## 0.1.0 — first version (built 2026-12-10, tested in Logic 2026-12-11)

- Logic test result (Bryn, M4 Mac mini with Logic 11.2.2 and Intel Mac with macOS 12.7.8 and Logic 10.7.8): "everything works
  as described" against the ten-step test list. CI (run 48670251226): engine test 4,800,379 checks, firmware comparison
  19,392,263 checks, plugin-layer check 197 checks, auval succeeded (aumi), pluginval level 5 passed (AU and VST3).

- Two coin-toss gates for MIDI notes, ported (changed) from the Mutable Instruments Branches firmware by Emilie Gillet:
  Chance of B, Toggle, Latch, gate 2 following gate 1's trigger, CV from a MIDI CC.
- Outputs as notes (a note each, Off, or As played), as CC 75 to 78, or both. Repeatable with a Seed.
- Panel in the gold "sections" look with live A and B lamps; Zoom 75 to 200 %.
- "Dichotomy Mapper" Scripter preset. AU and VST3, universal, macOS 11 or newer. Shared installer.
- 18 controls fixed from this version.
