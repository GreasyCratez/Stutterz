# Stutterz CC map

Every plugin value is the pedal's own MIDI value, so a CC chart written for the real pedal works on this plugin's parameters
(MIDI channel 2 by default; the MPC gives effects no MIDI, so this is a map to drive the pedal from an MPC MIDI track, or to
automate Stutterz's parameters with the same numbers). Source: the Onward MIDI manual (chasebliss.com, saved in
`briefs/Stutterz-ref/`). Parameter index = the plugin's parameter number.

| CC | Parameter (index) | Values | Notes |
|---|---|---|---|
| 14 | Size (1) | 0-127 | |
| 15 | Mix (5) | 0-127 | |
| 16 | Octave (9) | 0-127 | 64 = off |
| 17 | Error (2) | 0-127 | |
| 18 | Sustain (6) | 0-127 | 124+ = forever (our reading) |
| 19 | Texture (10) | 0-127 | 64 = off |
| 20 | Ramp speed (42) | 0-127 | on the pedal the MIX knob becomes this while ramping |
| 21 | Type (3) | 1 / 2 / 3 | Timing (0-1) / Condition (2) / Playback (3+). **Plugin 0 / 1 / 2** |
| 22 | Fade (7) | 1 / 2 / 3 | Long = Slow (0-1) / User (2) / Short = Fast (3+). **Plugin 0 / 1 / 2** |
| 23 | Animate (11) | 1 / 2 / 3 | Vibrato (0-1) / None (2) / Chorus (3+). **Plugin 0 / 1 / 2** |
| 24 | Sensitivity (15) | 0-127 | |
| 25 | Balance (19) | 0-127 | |
| 26 | Duck depth (22) | 0-127 | |
| 27 | Error blend (16) | 0-127 | |
| 28 | User fade (20) | 0-127 | |
| 29 | EQ / filter (23) | 0-127 | 64 = flat |
| 31 | Error routing (17) | Glitch 0-1 / Both 2 / Freeze 3+ | **Plugin 0 / 1 / 2** |
| 32 | Sustain routing (21) | same | **Plugin 0 / 1 / 2** |
| 33 | Effects routing (24) | same | **Plugin 0 / 1 / 2** |
| 51 | MIDI clock ignore (47, Sync) | 0 = ignore, >0 = follow | Plugin Sync On = follow the MPC / tapped tempo |
| 52 | Ramp / bounce on-off (43, Ramping) | 0 / 1+ | Plugin 0 = Stop, 1 = Run |
| 53 | Sync subdivision | 0-8 | Not a parameter: SIZE picks the note value (1/16 ... 1/1) while synced |
| 56 | Factory reset | any | not implemented |
| 57 | Dry kill (18) | 0 / 1+ | |
| 58 | Trails (25) | 0 / 1+ | |
| 61-68 | CONTROL dips, left to right (26-33) | 0 / 1+ | Size, Error, Sustain, Texture, Octave, Bounce, Sweep (B = 0, T = 1+), Polarity (F = 0, R = 1+) |
| 71-78 | CUSTOMIZE dips (34-41) | 0 / 1+ | Miso, Spread, Latch, Sidechain, Duck, Reverse, 1/2 Speed, Manual |
| 93 / 107 | Tap tempo (48) | any | a touch of TAP |
| 100 | Expression over MIDI (44) | 0-127 | |
| 102 | Freeze bypass (12) | 0 / 1+ | Freeze footswitch |
| 103 | Glitch bypass (4) | 0 / 1+ | Glitch footswitch |
| 104 | Alt menu | 0 exit / 1+ enter | not needed: the HIDDEN tab is always there |
| 105 | Glitch hold (13) | 0 / 1+ | Lock |
| 106 | Freeze hold (14) | 0 / 1+ | Lock |
| 108 | Retrigger glitch (49) | any | |
| 109 | Retrigger freeze (50) | any | |
| 111 | Preset save | 0-122 | the plugin saves to the preset toggle's L / R slot from the MIDI tab instead |
| PC | Presets | 1 = right slot, 2 = left slot, 0 = live | |

Plugin only (no pedal CC): Level (0), Preset toggle (8), Exp Active (45), MIDI Ch (46), Save L / R (51, 52), and the BENT
parameters (53-60).

Off-by-ones to remember: the pedal's three-way toggles are counted 1/2/3 on the wire and 0/1/2 here; the routing CCs treat
0-1 as the first position.
