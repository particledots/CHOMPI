# Changelog (IPMOK and dotriaconta-tone)

Both plugins are built from the same sources in this folder, so every entry applies to both unless it says otherwise.
Older versions are described in README.md (the status paragraph and the feature list) and in the project's status notes.

## 0.31.1

**What changed**
- A **ZOOM** menu at the top right of both plugins (60 to 150 %). The drag corner stays and now goes down to 60 %.
- The size is remembered per computer and per plugin, outside projects and presets. The first time, it is fitted to the screen.
- Projects, presets and parameters are unchanged.

**Tested**
- Linux and the build server: all headless tests and both panel checks (sizes, memory, drag corner, saved project unchanged).
- **In Logic (Dec 13, 15-inch Intel MacBook and 14-inch M5 MacBook Pro, informal):** both plugins fit on screen; menu and drag sizes work and come back on reopening; an older project is as before.
- **Not reported or tried:** readability at 60 %; the M4 Mac mini; VST3.

## 0.31.0

**What changed**
- Both plugins restyled in the "gold sections" look of particledots' Anamnesis plugin. Drawing and layout only: sound, controls, projects and presets are unchanged.
- Fonts Space Grotesk and Marcellus, with their OFL licence texts in `Fonts/`.

**Tested**
- Linux and the build server: all headless tests and the new panel checks (controls, a 0.30.0 project and preset, layout, pictures of every view).
- **In Logic (Dec 13, Intel Mac, informal):** install and reopen, an older project, the three step views, preset marker and list, the Chance pop-over, RANDOM then CANCEL, and dotriaconta-tone as a MIDI effect all worked.
  The window opened too big for a laptop screen (also the case before this version); fixed in 0.31.1.

## 0.30.0

**What changed**
- The DIRECTION list now has eleven choices, in the same order as the Fractal-Garden plugin's order menu:
  1 Forward, 2 Reverse, 3 Pendulum, 4 Random, 5 Converge, 6 Diverge, 7 Converge & Diverge, 8 Page Jump, 9 Drunk walk, 10 Random no-repeat, 11 Chance mix.
- Four new step orders: **Converge**, **Diverge**, **Converge & Diverge**, **Page Jump** (what each plays: README, "Converge, Diverge, ...").
  Each is worked out from the step counter alone, with no stored state, so it stays locked to Logic whatever the block size and works in a count-in before bar 1.
  Their code (the converge pass and the page hash) was copied from Fractal-Garden's `Orders.cpp`, the same way that plugin had taken Drunk walk, Random no-repeat and Chance mix from here.
- "Backward" is renamed "Reverse" in the menu. It is the same order, not a second one.
- Every other order plays exactly as before (checked: the 45,600 recorded steps of Drunk walk / Random no-repeat / Chance mix still match; Forward, Reverse, Pendulum, Random are unchanged).
  Chance mix is unchanged and does not include the new orders.
- **Saved projects:** the old choices moved, so a project saved before 0.30 has its Direction converted when it is opened
  (old 5, 6, 7 = Drunk walk, Random no-repeat, Chance mix become 9, 10, 11; the first four keep their places).
  The saved state now carries a state version (`stateVersion` = 2; a missing one means "saved before 0.30"). Control ids and AU version hints are unchanged.
- The Direction box is a little wider so "Converge & Diverge" fits. Plugin version number 0.30.0.

**Not changed:** the loop can still be 1-32 steps; no new parameters; the Fractal-Garden repository was only read.

**Tested**
- Linux (headless): seq_test T35 (sequences for loops of 8, 5 and 4; every order stays inside 1..L for every loop length 1-32, including negative counters;
  Converge, Diverge and Converge & Diverge visit every step exactly once per pass), plugin_test (the eleven menu items and their order; every old Direction value converted;
  new-version states left alone), fx_test (the dotriaconta-tone build). The editor was rendered at two sizes and looked at.
- Build server (GitHub Actions): see the commit's run.
- **In Logic (Nov 11, both Macs, both plugins, informal):** the four new orders sound as described (answered "yes (i think)", so not checked order by order);
  all eleven choices show in the drop-down and "Converge & Diverge" fits; a project saved before 0.30 opens with the same order and sounds the same.
- **Not tested:** Direction automation recorded before 0.30 (none exists to try); VST3.

**Choices I made / where the manual was vague**
- Converge, Diverge and Converge & Diverge are our own reading of the Bloom v2 manual's words, because its pictures did not come out as text.
- Page Jump details are my reading too: a jump after every page of eight, the same page may come up again, a short last page plays round within its own length, and the SEED knob decides the jumps.
- One "pass" (for COND, AT LOOP END and CHAIN) is the loop length for all four new orders.
- The menu caption in the window still says DIRECTION (not renamed).
- Automation lanes for Direction recorded before 0.30 may point at other orders (Logic stores the position, not the name). The value saved in the project itself is converted.
