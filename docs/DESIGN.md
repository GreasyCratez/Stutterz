# Stutterz: design notes

Modelled on the Onward pedal ("dynamic sampler": a Glitch side and a Freeze side). Numbers and behaviour only; no text,
artwork or code is copied. The skin has no brand, logo or product name.

## Sources

- Onward manual ("A field guide to Onward", chasebliss.com/s/Onward_Manual_Pedal_Chase-Bliss.pdf), the MIDI manual
  (/s/Onward_MIDI-Manual_Pedal_Chase-Bliss.pdf) and the Quick Start Guide (/s/Onward_Quick-Start-Guide_Pedal_Chase-Bliss.pdf),
  downloaded 2026-12-06 into `briefs/Stutterz-ref/` with their extracted text and a few page renders (face layout, shape and
  error controls). The Quick Start Guide's face picture is where the strip layout and the hidden-option labels come from.
- The maker's product page (feature list: 2 internal presets, 122 via MIDI, ramping, CV / expression, tap tempo, trails).

## What the pedal has (the spec we followed)

Face: knobs SIZE, MIX, OCTAVE (top row), ERROR, SUSTAIN, TEXTURE; toggles TYPE (timing / condition / playback), FADE
(slow / user / fast), ANIMATE (vibrato / none / chorus); footswitches GLITCH (left), FREEZE (right); preset toggle (left slot /
live / right slot). Hidden options (hold both footswitches): SENSITIVITY (under SIZE), BALANCE (under MIX), DUCK DEPTH (under
OCTAVE), USER fade (under SUSTAIN), ERROR BLEND, EQ ("secret tone", under TEXTURE), and the three toggles become routing
(Glitch / Both / Freeze) for Error, Shape (sustain + fade) and Effects. Hidden gestures: DRY KILL (hold Glitch at power-up),
TRAILS (hold Freeze at power-up), TAP TEMPO (tap both twice). 16 dips: CONTROL (ramp SIZE, ERROR, SUSTAIN, TEXTURE, OCTAVE,
BOUNCE, SWEEP, POLARITY) and CUSTOMIZE (MISO, SPREAD, LATCH, SIDECHAIN, DUCK, REVERSE, 1/2 SPEED, MANUAL). MIDI: channel 2,
CC chart in `CC-MAP.md`, 122 presets by program change, clock sync with subdivisions (CC 53).

## How Stutterz does each thing

- **Dynamic sampling.** A fast and a slow envelope of the input; an onset is "fast above the SENSITIVITY threshold and above
  2.2 x slow", then a 50 ms cool-down. A new sample records 2 ms of pre-roll (so the first note's attack is in it) and the
  window; it plays when it is complete (the pedal behaves the same: the repeat follows the recording). Old samples fade out
  over the FADE time while the new one fades in (3 voices per side: recording, playing, fading).
- **Glitch.** A loop of exactly SIZE with a 12 % equal-power crossfade at the join (the recording is L + C long, the loop
  period is L). 1/2 SPEED records at half the sample rate (averaged pairs), doubling SIZE. REVERSE reads backwards.
- **Freeze.** The same loop engine with a 50 % crossfade (L / 2), so a held moment never clicks. Window = half the Glitch
  SIZE clamped to 60..450 ms (our reading: the manual says SIZE sets "the overall timing of Onward's various parts").
- **Sustain / Fade.** SUSTAIN holds 0.5 .. 32 repeats of SIZE (min 200 ms of base for very short sizes) and "forever" from
  knob 124 (the manual gives no numbers; "SUSTAIN also selects exactly how many repeats you get"). FADE: Slow = 1 x SIZE,
  User = 0.01 .. 1.5 x SIZE (the USER hidden knob), Fast = 6 ms; the fade is also the crossfade into a new sample, as the
  manual says. With Sustain routing off for a side that side gets forever + fast, as the manual says.
- **Lock** (hold a footswitch): the sample is kept, sustain ignored, no resampling. **MANUAL**: dynamics off; engaging a side
  or RETRIG samples now; LOCK still holds. Double-tap-to-disengage is not modelled.
- **Octave.** A second read head at 0.5 x or 2 x over the same loop (linear interpolation: a little lo-fi, as the manual
  allows). The voice rises to full by 50 % of the knob, then the straight sample falls away ("completely replace" it).
- **Texture.** Left of noon: sample-and-hold reduction by 1..23 with no anti-alias filter; right: soft clip with 0..9 x drive and
  gain compensation. Noon (+-3 %) is off.
- **Animate.** Vibrato: a modulated delay, rate = 1 / SIZE clamped to 0.5..7 Hz (the manual: "speed set by SIZE"), +-2 ms around 3 ms.
  Chorus: fixed 0.35 Hz, +-4 ms around 9 ms, 50 % blend, the two sides 90 degrees apart.
- **EQ.** Left of noon a 12 dB/oct low-pass 20 kHz .. 300 Hz, right a high-pass 20 .. 2000 Hz. Applied with Effects routing.
- **Errors.** Rolled at each pass (each loop join) per side: probability = ERROR / 127. The type is TYPE, or with ERROR BLEND
  probability one of the other two. Timing: the pass ends after 3/4, 1/2, 1/3, 1/4 or 1/8 of the loop (a higher ERROR allows the
  shorter ones; a 96-sample crossfade hides the jump). Condition: half the time a dropout of 20..100 % of the pass, half the time a sample-rate shift of 2..15.
  Playback: speed 2 x, 0.5 x or reversed, and with ERROR above 40 % also 4 x, 0.25 x and reversed double speed. SPREAD gives
  each stereo side its own rolls ("errors land on one side or the other"); without it both sides share them.
- **Sidechain.** The Freeze ducks by DUCK DEPTH at every Glitch loop join, decaying over half a loop; with no Glitch sample it
  uses its own clock at SIZE. **Duck**: both sides dip while the input is above the threshold (3 ms in, 250 ms out).
- **Balance.** Noon = even; turning one way attenuates the other side (down to silence at the end stops, our reading).
- **MIX.** Equal-power (dry cosine, wet sine; 0.1.1 had wet x 1.41, too loud). GLITCH and FREEZE together sum at equal
  power (x 1/sqrt 2 when both play). Bypassed (both sides off) is the untouched dry signal.
- **Tempo.** SYNC (default on) follows the MPC transport when it plays; else a tapped tempo; else SIZE is free. Synced SIZE
  picks 1/16, 1/8T, 1/8, 1/8., 1/4, 1/4., 1/2, 1/2., 1/1 (the pedal's own subdivision list, CC 53). Our reading: lengths above
  4 s are clamped.
- **Ramping.** Same behaviour as the family's: the five dips pick the knobs, BOUNCE = triangle, off = one ramp on engage, SWEEP
  B/T, POLARITY; RAMP SPEED is its own knob because MIX stays MIX here. EXPRESSION moves the same knobs (MIX when none).
- **Presets.** The preset toggle works like the pedal's (MoodRing's hold): SAVE L / R store the current settings; recalling a
  slot plays the stored values until each control is touched. The two factory slots are not pre-filled.

## Guesses (the manual gives no number)

SUSTAIN range and "forever" point; FADE times; the Freeze window length; the onset detector and its cool-down; the TEXTURE
ranges and curves; EQ cut-offs; vibrato and chorus depth; error probabilities and the error event sets; BALANCE law; DUCK
DEPTH range (15..100 % dip); the enclosure colour (a warm greige, from the Quick Start Guide picture, not the exact paint).

## BENT page (REV GC-38, peach mask, woodpecker)

The sampler board: codec U1, sample RAM U2, DSP U3, sample-clock crystal Y1, supply trimmer RV1, 9 V battery. Eight appended
parameters, all inert while Bend is down (the stock output is bit-identical, tested), own random generator:

| Bend | What the bender did | What happens |
|---|---|---|
| Bit Flip | a wire tapped onto a RAM data line | random bits of the 16-bit output word XOR-ed, re-rolled every 256..2048 samples: crackle to crunch |
| Addr Skip | a jumper across two address pins | the playhead jumps to a random eighth of the sample at each eighth boundary, up to 60 % |
| Drift | brass contacts on the crystal | the sample clock wanders +-15 % (random walk, 0.4 s steps, smoothed) |
| Starve | trimmer in the supply | 15 down to 5 bits, sag on loud peaks, noise |
| Leak | output bodged back to the input | each new sample records the previous output, 0.75 x soft-clipped: bounded |
| Hum | two body contacts | 60 Hz + 180 Hz hum in the samples and the output |
| RAM | jumpers on the word size | samples stored at 16 (stock) / 12 / 8 bits |
| Bend | the master toggle | down = stock |

Sources for the bend ideas: general circuit-bending practice (bit flips / stuck address lines / starved supplies), as in the
family's other boards; see the BENT guide. Rev GC-38 was free on disk on 2026-12-06.

## Layout notes

Vertical Q-Link columns of four, one per strip, knobs above the toggle above the footswitch. The hidden panel mirrors the
face: each column holds the options hiding under that strip, routing toggles at the toggle height, and the bottom row holds
Dry Kill, LEVEL (ours) and Trails. The LOCK buttons sit above each footswitch LED (touch only, not Q-Link controls).

## 3D face (0.2.0, 2026-12-22)

Skin only; `skins/Q-Links.json` is byte-identical to 0.1.4's. PEDAL and HIDDEN are one baked page: `tools/face3d.py` holds the
artwork and the flat positions, `tools/stomp3d/` is the family kit (its README has the loop), `tools/chassis/` the checked-in
results. Re-bake with `python tools/stomp3d/bake.py` (Blender 5.1); `build_all.py` never needs Blender. TIMING, CONDITION and
PLAYBACK fill their strip and run a little to the right. The wordmark spans all three strips and stands 4 px left of centre,
so the Q-Link frames pass between its letters.
