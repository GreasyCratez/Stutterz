# Stutterz

A dynamic glitch / freeze sampler effect for Akai MPC standalones. It listens to your playing, captures a moment of it and
either **repeats** it (the Glitch side) or **sustains** it (the Freeze side), with an octave voice, texture (sample-rate
reduction or soft-clip drive), vibrato / chorus, three kinds of random errors, ducking and sidechain, tempo sync, ramping,
two preset slots, and a circuit-bent BENT page. Modelled on the Onward pedal (a GreasyCratez recreation: our own
code, no brand, logo or text of the original anywhere in the plugin).

![Stutterz, PEDAL page and options](docs/screenshots/stutterz.png)

- uid `Sttz`, version 0.1.4, effect (stereo in / stereo out), BENT rev GC-38 (peach board, a woodpecker in the copper).
- Needs MPC OS 3.10.1 or later with External Plugin Support on. On the MPC Sample it runs as Knob FX (see below).

## Controls (the pedal's own layout, three vertical strips)

| Strip | Knobs | Toggle | Footswitch |
|---|---|---|---|
| left | SIZE, ERROR | TYPE: Timing / Condition / Playback | GLITCH |
| centre | MIX, SUSTAIN | FADE: Slow / User / Fast; preset toggle L / Live / R | (preset) |
| right | OCTAVE, TEXTURE | ANIMATE: Vibrato / None / Chorus | FREEZE |

- **SIZE** the length of the Glitch sample (25 ms to 1 s; twice that with the 1/2 SPEED dip). The Freeze window follows it
  (60 to 450 ms). With SYNC on and the MPC playing (or a tapped tempo), SIZE picks a note value, 1/16 to 1/1.
- **MIX** dry against wet. **SUSTAIN** how many repeats the sample holds (x0.5 to x32, "Forever" at the top).
- **FADE** how fast a sample fades in / out and crossfades into the next one (linked to SIZE).
- **ERROR + TYPE** the chance (and intensity) of an error each pass: Timing shortens the pass, Condition drops out or
  shifts the sample rate, Playback changes speed and direction.
- **OCTAVE** noon = off, left a half-speed voice, right a double-speed voice. **TEXTURE** noon = off, left sample-rate
  reduction, right soft-clip drive.
- **GLITCH / FREEZE** footswitches (touch buttons, they latch); **LOCK** (ours: "hold the footswitch") keeps the current sample.
- Hidden options (HIDDEN tab, each under the control it hides beneath): Sensitivity, Error Blend, Error Route, Balance,
  User Fade, Sustain Route, Duck Depth, EQ (dark to thin), Fx Route, and the power-up gestures Dry Kill and Trails.
  **LEVEL** (parameter 0) is ours: a trim on the wet signal.
- Dip switches (DIPS tab): CONTROL bank (ramp SIZE / ERROR / SUSTAIN / TEXTURE / OCTAVE, Bounce, Sweep, Polarity) and
  CUSTOMIZE bank (Miso, Spread, Latch, Sidechain, Duck, Reverse, 1/2 Speed, Manual).
- MIDI tab: expression, ramp speed, MIDI channel, ramping, SYNC MPC, TAP tempo, RETRIGGER (resample now), preset save, CC chart.

## Pages and Q-Links

Function keys: PEDAL, HIDDEN, DIPS, MIDI, BENT. Q-Links are vertical columns of four: one per strip on PEDAL and HIDDEN,
four dip banks on DIPS, one row on MIDI, two columns on BENT (Bit Flip, Addr Skip, Drift, Starve | Leak, Hum, RAM, BEND).

## Programs (21)

Init, Auto Repeater, Swelling Delay, True Glitch, Speedy Starter, Living Pad, Sub Synth, Instant Eno, Dancing Drone, Complex
Couple, Frantic Company, Pumping Pad, Ducked Echo, Backwards Phrase, Lo-Fi Loop, Stereo Scatter, and five "Bent:" programs.

## Knob FX (MPC Sample)

shortName `STUTTERZ`. Knobs: Size, Mix, Error. Shift knobs: Sustain, Octave, Texture.

## How it works, and what is measured

See `docs/DESIGN.md` (sources, every "our reading, the manual gives no number") and `docs/CC-MAP.md`. Measured offline by
`tests/dsp_test.cpp`: the Glitch repeat period equals SIZE to the sample (25 ms to 1 s free, 1/16 to 1/1 synced); the Freeze
level drifts 0.04 dB over 11 s with SUSTAIN at forever; the octave voices land within 0.05 cents of 2x / 0.5x; the first
wet sample appears 28 ms (SIZE minimum) to 172 ms (SIZE noon) after a transient on the Glitch side and 90 to 120 ms on the
Freeze side (it records its window, plus the half-window crossfade, before it plays); Bend Off is bit-identical to the stock
sampler; every program renders finite, under full scale and not silent; 8 x 25 s of random-parameter stress is finite.

## CPU and memory

About 0.9 % of one PC core with both sides, every effect, spread, sidechain and duck all on (PC figure; the MPC is slower
and has not been measured). Memory: 6 voice buffers of 192000 stereo float frames = 9.2 MB plus small rings, allocated
once in the constructor. Nothing is allocated, locked, logged or read from disk in `process()`.

## Not implemented / honest notes

- Latch dip is saved with presets but does nothing (the footswitches are touch buttons that always latch). Momentary
  bypass and double-tap-to-disengage in MANUAL are not modelled.
- Dry Kill and Trails are plain switches here (the pedal sets them with power-up gestures).
- The Freeze is a smoothly crossfaded loop of the captured window, not a spectral freeze: spiky playing gives audible
  repetition, as the manual describes.
- There is no CV / expression jack: the EXPRESSION knob stands in for it (it moves the ramp targets, or MIX when none is set).
- MIDI clock sync follows the MPC transport tempo (or the tapped tempo), not a MIDI clock pulse stream.

## Look

Skin 0.1.1: putty enclosure with the red dip window on the top edge, taupe knurled knobs with a dark cap and thin white
pointer, thin routing lines round the knob sets, chrome bat toggles with arrows and tiny position icons, and a dark
warm-grey lower third carrying a fine vector wireframe-terrain mesh, the STUTTERZ name in heavy white italic caps,
black-bezel LEDs, chrome stomps (no mascot on the face since 0.1.2). HIDDEN / DIPS / MIDI share the same materials. No maker
logo or name anywhere.

## Status

0.2.0 (2026-12-22): new 3D look on the PEDAL and HIDDEN pages. Sound, parameters and Q-Links unchanged; tested on the MPC Key 61 (MPC OS 3.11.0.12), 2026-12-22.

0.1.4 (2026-12-20): BENT page only: the Greasy.wtf mark replaces the old crate logo. Tested on the MPC Key 61 (MPC OS 3.11.0.12) on 2026-12-20: the content is the same as 0.1.3 (skin art on the BENT page only), which was tested on the Key 61 on 2026-12-12.

0.1.2 built 2026-12-06: the woodpecker taken off the playing pages, and the wet level fixed (MIX is plain equal power,
GLITCH + FREEZE together sum at equal power; 12 % MIX now sits within 0.3 dB of bypass).
0.1.2 is the first public release (GitHub + OpenMPC catalog, 2026-12-06). Verified working on the MPC Key 61
(MPC OS 3.10.1.12) 2026-12-06, recorded in `tested.json`.
0.1.2 also level-matched against bypass (2026-12-06, trims only, no version bump): Level 42 on Sub Synth, 52 on Complex Couple, 40 on Bent: Bit Rot. Ducked Echo sits at -4.9 dB, inside the window.

Built and tested offline 2026-12-06 (python tools/build_all.py: DSP tests, validator 0 errors / 0 warnings, native + arm32 +
arm64, host_sim PASS; tools/check_linux.sh under WSL: ASan/UBSan DSP tests, arm32 libc imports, end-to-end plugin test).
0.1.1 seen and heard on the Key 61 2026-12-06 (too loud at low MIX, fixed in 0.1.2).

## Contact

Found a bug? Open an issue here with the plugin version, your MPC model and MPC OS version.
Anything else: [support@greasy.wtf](mailto:support@greasy.wtf). New releases and announcements:
[Discord](https://greasy.wtf/discord). Made something with it? We love being tagged:
[X @GreasyCratez](https://x.com/GreasyCratez) · [Instagram @greasy.wtf](https://instagram.com/greasy.wtf),
or post it in #show-and-tell on [Discord](https://greasy.wtf/discord).
All GreasyCratez plugins: [greasy.wtf/cratez](https://greasy.wtf/cratez).

## Changes

* **0.2.0** (2026-12-22): the PEDAL and HIDDEN pages in 3D: the pedal and its hidden-options panel on a wooden desk, bigger print and symbols, glass value windows. Sound, parameters, Q-Links unchanged. Tested on the MPC Key 61 (MPC OS 3.11.0.12) on 2026-12-22.
* **0.1.4** (2026-12-20): BENT page: the Greasy.wtf mark replaces the old crate logo. Sound, parameters, Q-Links unchanged.
* **0.1.3** (2026-12-12): picking a preset in the MPC's PRESET menu now moves the knobs on the screen to the preset's values. Before, the sound changed but the knobs kept showing the old settings. Sound and parameters unchanged.

## Licence

MIT licence. Copyright (c) 2026 GreasyCratez. No third-party DSP code; Barlow Semi Condensed, Barlow Black Italic and Sedgwick Ave (OFL) are used
for the skin art (licences in tools/fonts).
