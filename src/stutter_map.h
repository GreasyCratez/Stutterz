// stutter_map.h - parameter defaults, the plain-value -> engine Settings map and the factory programs.
//
// SPDX-License-Identifier: MIT
//
// Shared by the plugin and tests/dsp_test.cpp, so the tests render exactly the programs the user gets.

#pragma once

#include "stutter_engine.h"
#include "stutter_params.h"

#include <cmath>
#include <initializer_list>

namespace sp {

// Plain defaults, in parameter order (knobs 0..127, choices = index, switches 0/1, MIDI channel 1..16).
constexpr float kDef[kNumParams] = {
    64,                       // Level
    64, 0, 1, 1,              // Size, Error, Type (condition), Glitch on
    64, 90, 2, 1,             // Mix, Sustain, Fade (fast), Preset (live)
    64, 64, 1, 1,             // Octave, Texture, Animate (none), Freeze on
    0, 0,                     // locks
    64, 0, 1, 0,              // Sensitivity, Error Blend, Error route (both), Dry Kill
    64, 64, 1,                // Balance, User Fade, Sustain route (both)
    64, 64, 1, 0,             // Duck Depth, EQ, Effects route (both), Trails
    0, 0, 0, 0, 0, 0, 0, 0,   // CONTROL dips
    0, 0, 0, 0, 0, 0, 0, 0,   // CUSTOMIZE dips
    64, 1, 0, 0, 2, 1, 0, 0, 0, 0, 0,   // Ramp Speed, Ramping (run), Expression, Exp active, MIDI ch, Sync, Tap, retrigs, saves
    0, 0, 0, 0, 0, 0, 0, 0,   // BENT
};

// The engine's settings from plain parameter values (what the plugin does before ramping / expression).
inline stt::Settings toSettings(const float* v)
{
    auto i = [&](int k) { return (int)std::lround(v[k]); };
    auto b = [&](int k) { return v[k] >= 0.5f; };
    stt::Settings s;
    s.level = v[kLevel]; s.size = v[kSize]; s.error = v[kError]; s.sustain = v[kSustain]; s.mix = v[kMix];
    s.octave = v[kOctave]; s.texture = v[kTexture];
    s.type = std::clamp(i(kType), 0, 2); s.fade = std::clamp(i(kFade), 0, 2); s.animate = std::clamp(i(kAnimate), 0, 2);
    s.glitch = b(kGlitch); s.freeze = b(kFreeze); s.glitchLock = b(kGlitchLock); s.freezeLock = b(kFreezeLock);
    s.sens = v[kSensitivity]; s.errBlend = v[kErrBlend]; s.balance = v[kBalance]; s.userFade = v[kUserFade];
    s.duckDepth = v[kDuckDepth]; s.eq = v[kEQ];
    s.errRoute = std::clamp(i(kErrRoute), 0, 2); s.susRoute = std::clamp(i(kSusRoute), 0, 2); s.fxRoute = std::clamp(i(kFxRoute), 0, 2);
    s.dryKill = b(kDryKill); s.trails = b(kTrails);
    s.miso = b(kDipMiso); s.spread = b(kDipSpread); s.sidechain = b(kDipSidechain); s.duck = b(kDipDuck);
    s.reverse = b(kDipReverse); s.half = b(kDipHalf); s.manual = b(kDipManual);
    s.bend = b(kBend);
    s.bBitFlip = v[kBBitFlip]; s.bSkip = v[kBSkip]; s.bDrift = v[kBDrift]; s.bStarve = v[kBStarve]; s.bLeak = v[kBLeak];
    s.bHum = v[kBHum]; s.bRam = std::clamp(i(kBRam), 0, 2);
    return s;
}

struct KV { int p; float v; };
struct ProgDef { const char* name; std::initializer_list<KV> kv; };

// Factory programs: each is built around a different part of the pedal. The last five carry bends.
inline const std::initializer_list<ProgDef>& programs()
{
    static const std::initializer_list<ProgDef> p = {
        { "Init", {} },
        { "Auto Repeater", { { kFreeze, 0 }, { kSize, 70 }, { kSustain, 127 }, { kMix, 80 } } },
        { "Swelling Delay", { { kFreeze, 0 }, { kSize, 84 }, { kFade, 0 }, { kSustain, 66 }, { kMix, 76 } } },
        { "True Glitch", { { kFreeze, 0 }, { kSize, 40 }, { kType, 1 }, { kError, 92 }, { kSustain, 110 }, { kMix, 82 } } },
        { "Speedy Starter", { { kFreeze, 0 }, { kSize, 58 }, { kOctave, 127 }, { kSustain, 96 }, { kMix, 84 } } },
        { "Living Pad", { { kGlitch, 0 }, { kType, 2 }, { kError, 50 }, { kFade, 0 }, { kSustain, 127 }, { kAnimate, 2 }, { kMix, 92 } } },
        { "Sub Synth", { { kGlitch, 0 }, { kOctave, 0 }, { kTexture, 92 }, { kAnimate, 0 }, { kFade, 0 }, { kSustain, 112 }, { kMix, 96 }, { kLevel, 42 } } },
        { "Instant Eno", { { kGlitch, 0 }, { kSize, 118 }, { kFade, 0 }, { kSustain, 127 }, { kAnimate, 2 }, { kOctave, 92 }, { kMix, 100 } } },
        { "Dancing Drone", { { kGlitch, 0 }, { kType, 2 }, { kError, 84 }, { kFade, 1 }, { kUserFade, 70 }, { kSustain, 127 }, { kMix, 96 } } },
        { "Complex Couple", { { kFxRoute, 2 }, { kErrRoute, 0 }, { kTexture, 96 }, { kOctave, 20 }, { kError, 78 }, { kType, 0 },
                              { kSustain, 120 }, { kAnimate, 2 }, { kMix, 86 }, { kLevel, 52 } } },
        { "Frantic Company", { { kFxRoute, 0 }, { kErrRoute, 0 }, { kSusRoute, 0 }, { kError, 110 }, { kOctave, 110 }, { kTexture, 30 },
                               { kSize, 50 }, { kSustain, 40 }, { kMix, 88 } } },
        { "Pumping Pad", { { kDipSidechain, 1 }, { kSize, 60 }, { kFade, 0 }, { kSustain, 127 }, { kAnimate, 2 }, { kMix, 90 } } },
        { "Ducked Echo", { { kDipDuck, 1 }, { kDuckDepth, 100 }, { kFreeze, 0 }, { kSize, 76 }, { kSustain, 100 }, { kMix, 80 } } },
        { "Backwards Phrase", { { kDipReverse, 1 }, { kFreeze, 0 }, { kSize, 90 }, { kFade, 0 }, { kSustain, 80 }, { kMix, 80 } } },
        { "Lo-Fi Loop", { { kDipHalf, 1 }, { kFreeze, 0 }, { kTexture, 22 }, { kSize, 66 }, { kSustain, 127 }, { kMix, 78 } } },
        { "Stereo Scatter", { { kDipMiso, 1 }, { kDipSpread, 1 }, { kType, 1 }, { kError, 100 }, { kErrBlend, 40 }, { kSize, 52 },
                              { kSustain, 118 }, { kMix, 86 } } },
        { "Bent: Bit Rot", { { kFreeze, 0 }, { kSize, 64 }, { kSustain, 127 }, { kBend, 1 }, { kBBitFlip, 80 }, { kBRam, 2 }, { kMix, 80 }, { kLevel, 40 } } },
        { "Bent: Scrambled Memory", { { kFreeze, 0 }, { kSize, 96 }, { kSustain, 127 }, { kError, 60 }, { kBend, 1 }, { kBSkip, 110 }, { kMix, 84 } } },
        { "Bent: Feedback Loop", { { kFreeze, 0 }, { kSize, 54 }, { kSustain, 120 }, { kBend, 1 }, { kBLeak, 96 }, { kMix, 80 } } },
        { "Bent: Wobbly Crystal", { { kSize, 70 }, { kAnimate, 0 }, { kFade, 0 }, { kSustain, 127 }, { kBend, 1 }, { kBDrift, 100 }, { kMix, 86 } } },
        { "Bent: Starved Sampler", { { kGlitch, 0 }, { kSize, 80 }, { kFade, 0 }, { kSustain, 127 }, { kBend, 1 }, { kBStarve, 96 }, { kBHum, 70 },
                                     { kMix, 90 } } },
    };
    return p;
}

}  // namespace sp
