// stutter_params.h - Stutterz parameter list and its map onto the Onward's MIDI CCs.
//
// SPDX-License-Identifier: MIT
//
// PARAMETER ORDER IS FROZEN (saved projects, the skin and Q-Links depend on it). Only ever append.
//
// Every knob parameter holds the pedal's own MIDI value (0..127) and every switch the pedal's step, so a plugin value
// is the CC value the real pedal wants (Onward MIDI manual). kCC below is that map; it is also printed in
// docs/CC-MAP.md and drawn on the skin's MIDI tab. Default MIDI channel 2 (the pedal's default).

#pragma once

namespace sp {

enum P
{
    kLevel,                                            // ours: wet level trim (parameter 0 is nudged by the host on load)
    // --- pedal face: one column per vertical strip (the Q-Link banks of the PEDAL tab) ------------------------------
    kSize, kError, kType, kGlitch,                     // left strip:   SIZE, ERROR, TYPE toggle (timing/condition/playback), GLITCH footswitch
    kMix, kSustain, kFade, kPreset,                    // centre strip: MIX, SUSTAIN, FADE toggle (slow/user/fast), preset toggle
    kOctave, kTexture, kAnimate, kFreeze,              // right strip:  OCTAVE, TEXTURE, ANIMATE toggle (vibrato/none/chorus), FREEZE footswitch
    kGlitchLock, kFreezeLock,                          // "hold the footswitch": lock the current sample (touch buttons)
    // --- hidden options (HIDDEN tab, each under the control it hides beneath) -----------------------------------------
    kSensitivity, kErrBlend, kErrRoute, kDryKill,      // under SIZE, ERROR, TYPE; DRY KILL (power-up gesture on the pedal)
    kBalance, kUserFade, kSusRoute,                    // under MIX, SUSTAIN, FADE
    kDuckDepth, kEQ, kFxRoute, kTrails,                // under OCTAVE, TEXTURE, ANIMATE; TRAILS (power-up gesture)
    // --- dip switches: left bank CONTROL (CC 61-68), right bank CUSTOMIZE (CC 71-78), left to right ----------------------
    kDipSize, kDipError, kDipSustain, kDipTexture, kDipOctave, kDipBounce, kDipSweep, kDipPolarity,
    kDipMiso, kDipSpread, kDipLatch, kDipSidechain, kDipDuck, kDipReverse, kDipHalf, kDipManual,
    // --- MIDI / misc -------------------------------------------------------------------------------------------------
    kRampSpeed, kRamping, kExpression, kExpActive, kMidiCh, kSync, kTap, kRetrigG, kRetrigF, kSaveL, kSaveR,
    // --- BENT page (appended): circuit bends on the sampler board, all inert while Bend is down -------------------------
    kBBitFlip, kBSkip, kBDrift, kBStarve, kBLeak, kBHum, kBRam, kBend,
    kNumParams
};

// CC number per parameter (-1 = plugin only, no pedal CC).
constexpr int kCC[kNumParams] = {
    -1,
    14, 17, 21, 103,
    15, 18, 22, -1,
    16, 19, 23, 102,
    105, 106,
    24, 27, 31, 57,
    25, 28, 32,
    26, 29, 33, 58,
    61, 62, 63, 64, 65, 66, 67, 68,
    71, 72, 73, 74, 75, 76, 77, 78,
    20, 52, 100, -1, -1, 51, 93, 108, 109, -1, -1,
    -1, -1, -1, -1, -1, -1, -1, -1,
};

// Three-way toggles send 1 / 2 / 3 on the pedal (left / centre / right; the MIDI manual's 0-1 / 2 / 3+).
constexpr int kTriOut[3] = { 1, 2, 3 };
inline int triFromCC(int v) { return v <= 1 ? 0 : (v == 2 ? 1 : 2); }

}  // namespace sp
