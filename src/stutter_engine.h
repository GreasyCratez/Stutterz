// stutter_engine.h - Stutterz DSP: a stereo "dynamic sampler" with a Glitch side and a Freeze side, modelled on the
// Onward pedal. Numbers and behaviour only; every choice the manual leaves open is listed in docs/DESIGN.md.
//
// SPDX-License-Identifier: MIT
//
// Header-only and free of the plugin framework so tests/dsp_test.cpp can drive it directly. Knob values are the pedal's
// MIDI values (0..127 floats), so a value here equals the CC value on the pedal.
//
// Signal path:
//
//   in -> [MISO] -> input ring (8192) -> envelope followers (fast / slow) -> ONSET detector (SENSITIVITY)
//      -> two channels, GLITCH and FREEZE, each with up to 3 voices (one recording, one playing, one fading out):
//           record  : from the ring (2 ms of pre-roll) for L + C frames, SIZE-long (GLITCH: 25 ms..1 s, x2 with 1/2 SPEED,
//                     or a note value of the MPC tempo; FREEZE: half of that, 60..450 ms)
//           play    : a loop of L frames with an equal-power crossfade of C frames at the join (GLITCH: C = 12 % of L,
//                     FREEZE: C = L / 2, so the sustained moment never clicks), read by two heads per side:
//                     the main head (ERROR events: shorter pass, dropouts, sample-rate shifts, speed / reverse) and an
//                     OCTAVE head at half or double speed
//           shape   : SUSTAIN (hold, in repeats of SIZE; max = forever) and FADE (in / out / crossfade time, linked to SIZE)
//      -> effects (per channel, routable): TEXTURE (sample-rate reduction | soft-clip drive), EQ (LP | HP), ANIMATE
//         (vibrato | chorus)
//      -> BALANCE, SIDECHAIN (FREEZE ducks when GLITCH resets), DUCK (both duck while you play), SPREAD, LEVEL
//      -> MIX against the dry signal (DRY KILL removes the dry) -> output limiter (identity below 0.9)
//
// BENT page: circuit bends on the sampler board (BIT FLIP, ADDR SKIP, CLOCK DRIFT, STARVE, LEAK, HUM, RAM word size).
// All of them are skipped while Bend is down (the stock sampler, bit for bit) and draw from their own random generator.
//
// Memory per instance: 6 voice buffers of 192000 stereo float frames (9.2 MB), plus small rings.
// Realtime: nothing is allocated, locked or logged after construction.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace stt {

constexpr float kPi = 3.14159265358979f;
constexpr int kCap = 192000;            // frames per voice buffer (4 s at 48 kHz)
constexpr int kInRing = 8192;
constexpr int kInMask = kInRing - 1;
constexpr int kDly = 8192;              // ANIMATE delay line
constexpr int kDlyMask = kDly - 1;
constexpr int kWide = 2048;             // SPREAD widening delay
constexpr int kWideMask = kWide - 1;
constexpr int kVoices = 3;
constexpr int kPre = 96;                // pre-roll samples (the first note's attack is in the sample)
constexpr int kJumpXf = 96;             // click-free jump (timing errors, skips)

inline float clamp127(float v) { return std::clamp(v, 0.0f, 127.0f); }

struct Rng
{
    uint32_t s = 0x9E3779B9u;
    explicit Rng(uint32_t seed = 0x9E3779B9u) : s(seed ? seed : 1u) {}
    float next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float)(s >> 8) * (1.0f / 8388608.0f) - 1.0f; }   // -1..1
    float uni() { return 0.5f * next() + 0.5f; }
};

inline float softClip(float x)
{
    if (x > -0.25f && x < 0.25f) return x * (1.0f - 0.2963f * x * x);
    x = std::clamp(x, -3.0f, 3.0f);
    return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
}

inline float flush0(float x) { return std::fabs(x) < 1e-18f ? 0.0f : x; }   // flush denormals out of decaying states

inline float limiter(float x)    // identity below 0.9, then a smooth knee that never reaches 1
{
    const float a = std::fabs(x);
    if (a <= 0.9f) return x;
    const float t = (a - 0.9f) * 10.0f;
    const float y = 0.9f + 0.1f * (t / (1.0f + t));
    return x < 0.0f ? -y : y;
}

inline float psin(float ph)      // parabolic sine, ph in [0,1)
{
    const float x = 2.0f * ph - 1.0f;          // -1..1 over one cycle: 4x(1-|x|) is a smooth one-cycle wave
    return 4.0f * x * (1.0f - std::fabs(x));
}

// ---------------------------------------------------------------------------------------------------------------
// Knob maps (the CC value -> what it does). Pure functions so the skin, the tests and the plugin agree.
// ---------------------------------------------------------------------------------------------------------------
constexpr float kSubBeats[9] = { 0.25f, 1.0f / 3.0f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f };
constexpr const char* kSubName[9] = { "1/16", "1/8T", "1/8", "1/8.", "1/4", "1/4.", "1/2", "1/2.", "1/1" };
inline int subIndex(float size) { return std::min(8, (int)(clamp127(size) / 127.0f * 9.0f)); }   // 0 = sixteenth .. 8 = whole
inline float freeLenSec(float size) { return 0.025f * std::pow(40.0f, clamp127(size) / 127.0f); }   // 25 ms .. 1 s

// SIZE in seconds. bpm > 0: a note value of the tempo. Otherwise free (1/2 SPEED doubles it, as the pedal does).
inline float glitchLenSec(float size, double bpm, bool half)
{
    float s;
    if (bpm > 0.0) s = kSubBeats[subIndex(size)] * (float)(60.0 / std::max(20.0, std::min(400.0, bpm)));
    else s = freeLenSec(size) * (half ? 2.0f : 1.0f);
    return std::clamp(s, 0.010f, 4.0f);
}
inline float freezeLenSec(float glitchSec) { return std::clamp(0.5f * glitchSec, 0.060f, 0.450f); }

// SUSTAIN: hold time in repeats of the loop, 0.5 .. 32; 124 and up = forever.
inline bool sustainInf(float s) { return s >= 124.0f; }
inline float sustainRepeats(float s) { return 0.5f * std::pow(64.0f, std::min(clamp127(s), 120.0f) / 120.0f); }
// ERROR knob -> chance of an error each pass (and its intensity)
inline float errorChance(float e) { return clamp127(e) / 127.0f; }
// OCTAVE: noon = off, left = half speed, right = double speed
inline float octaveAmount(float o) { const float x = (clamp127(o) - 64.0f) / 64.0f; return std::fabs(x) < 0.03f ? 0.0f : x; }
inline float levelGain(float v) { v = clamp127(v); return v <= 64.0f ? std::pow(v / 64.0f, 1.6f) : 1.0f + (v - 64.0f) / 63.0f; }
inline float userFadeFactor(float v) { return 0.01f * std::pow(150.0f, clamp127(v) / 127.0f); }   // x SIZE: 0.01 .. 1.5
// SENSITIVITY: the onset threshold, linear: 0.1 (-20 dBFS) .. 0.001 (-60 dBFS); noon -40 dB
inline float onsetThreshold(float sens) { return 0.1f * std::pow(0.01f, clamp127(sens) / 127.0f); }
inline float eqLpHz(float f) { return 20000.0f * std::pow(300.0f / 20000.0f, std::fabs(f)); }   // f -1..0
inline float eqHpHz(float f) { return 20.0f * std::pow(2000.0f / 20.0f, f); }                    // f 0..1

// ---------------------------------------------------------------------------------------------------------------
struct Settings
{
    float level = 64, size = 64, error = 0, sustain = 127, mix = 64, octave = 64, texture = 64;
    int type = 1, fade = 2, animate = 1;                     // TYPE timing/condition/playback, FADE slow/user/fast, ANIMATE vib/none/chorus
    bool glitch = true, freeze = true, glitchLock = false, freezeLock = false;
    float sens = 64, errBlend = 0, duckDepth = 64, balance = 64, userFade = 64, eq = 64;
    int errRoute = 1, susRoute = 1, fxRoute = 1;             // 0 = Glitch only, 1 = both, 2 = Freeze only
    bool dryKill = false, trails = false;
    bool miso = false, spread = false, sidechain = false, duck = false, reverse = false, half = false, manual = false;
    bool retrigG = false, retrigF = false;                   // a pulse: resample now
    double bpm = 0.0;                                         // > 0: SIZE picks a note value of this tempo
    // BENT
    bool bend = false;
    float bBitFlip = 0, bSkip = 0, bDrift = 0, bStarve = 0, bLeak = 0, bHum = 0;
    int bRam = 0;                                             // 0 = 16 bit (stock), 1 = 12 bit, 2 = 8 bit
};

// ---------------------------------------------------------------------------------------------------------------
struct Ev { int kind = 0; float speed = 1.0f; float frac = 1.0f; int mute = 0; int sr = 1; };

struct Reader
{
    double p = 0.0, pj = 0.0;
    int xf = 0;
    double dir = 1.0;
    Ev ev;
    int mute = 0; float muteG = 1.0f;
    int srC = 0; float srH[2] = { 0, 0 };
    int slice = -1;
};

struct Voice
{
    std::vector<float> buf[2];
    int L = 0, C = 0, recLen = 0, recStep = 1, recPos = 0, accN = 0;
    float acc[2] = { 0, 0 };
    bool recording = false;
    int stage = 0;                  // 0 idle, 1 attack, 2 hold, 3 release
    double env = 0.0;               // 0..1 progress inside a fade
    double fadeInInc = 0.0, fadeOutInc = 0.0;
    double holdLeft = 0.0;          // seconds
    bool infinite = false;
    float gain = 0.0f;
    Reader rd[2];
    double op[2] = { 0, 0 };        // octave heads
    bool freeze = false;
    bool wrapped = false;

    void alloc() { buf[0].assign(kCap + 8, 0.0f); buf[1].assign(kCap + 8, 0.0f); }
    void clear() { recording = false; stage = 0; gain = 0.0f; env = 0.0; recPos = 0; accN = 0; wrapped = false; }
};

struct Fx
{
    float srH[2] = { 0, 0 };
    int srC = 0;
    float lp1[2] = { 0, 0 }, lp2[2] = { 0, 0 };
    float ph[2] = { 0, 0.25f };
    int wp = 0;
    std::vector<float> dl[2];
    void alloc() { dl[0].assign(kDly, 0.0f); dl[1].assign(kDly, 0.0f); }
    void reset()
    {
        srH[0] = srH[1] = 0; srC = 0; lp1[0] = lp1[1] = lp2[0] = lp2[1] = 0; ph[0] = 0; ph[1] = 0.25f; wp = 0;
        std::fill(dl[0].begin(), dl[0].end(), 0.0f); std::fill(dl[1].begin(), dl[1].end(), 0.0f);
    }
};

struct FxParams
{
    int srFactor = 1;
    float drive = 0.0f, make = 1.0f;
    int eqMode = 0;                  // 0 none, 1 LP, 2 HP
    float eqA = 0.0f;
    int anim = 0;                    // 0 none, 1 vibrato, 2 chorus
    float lfoInc = 0.0f, d0 = 0.0f, depth = 0.0f;
};

struct Channel
{
    Voice v[kVoices];
    Fx fx;
    bool freeze = false;
    bool engaged = false, prevEngaged = false, locked = false, prevLocked = false;
    float outGain = 0.0f;
    int cooldown = 0;
    bool wasActive = false;
};

class Engine
{
public:
    Engine()
    {
        for (int c = 0; c < 2; ++c)
        {
            ch_[c].freeze = c == 1;
            ch_[c].fx.alloc();
            for (Voice& v : ch_[c].v) { v.alloc(); v.freeze = c == 1; }
        }
        ring_[0].assign(kInRing, 0.0f); ring_[1].assign(kInRing, 0.0f);
        wide_[0].assign(kWide, 0.0f); wide_[1].assign(kWide, 0.0f);
        reset();
    }

    void prepare(float fs)
    {
        fs_ = std::clamp(fs, 8000.0f, 192000.0f);
        coefs();
        reset();
    }

    void reset()
    {
        for (int c = 0; c < 2; ++c)
        {
            Channel& ch = ch_[c];
            for (Voice& v : ch.v) v.clear();
            ch.fx.reset();
            ch.outGain = 0.0f; ch.cooldown = 0; ch.prevEngaged = false; ch.engaged = false; ch.wasActive = false;
        }
        std::fill(ring_[0].begin(), ring_[0].end(), 0.0f); std::fill(ring_[1].begin(), ring_[1].end(), 0.0f);
        std::fill(wide_[0].begin(), wide_[0].end(), 0.0f); std::fill(wide_[1].begin(), wide_[1].end(), 0.0f);
        rw_ = 0; ww_ = 0;
        fast_ = slow_ = 0.0f; gate_ = 0.0f; sc_ = 0.0f; scClock_ = 0;
        dryG_ = 1.0f; wetG_ = 0.0f;
        fbL_ = fbR_ = 0.0f;
        humPh_ = 0.0f; drift_ = 0.0f; driftTgt_ = 0.0f; driftCnt_ = 0; flipMask_ = 0; flipCnt_ = 0;
        rng_ = Rng(0x2545F491u); bendRng_ = Rng(0x6C8E9CF5u);
    }

    void set(const Settings& s) { s_ = s; derive(); }

    // For tests and the plugin's displays
    float glitchSizeSec() const { return gLen_; }
    float freezeSizeSec() const { return fLen_; }
    bool voicesActive(int c) const { return anyActive(ch_[c]); }
    bool sampling(int c) const { for (const Voice& v : ch_[c].v) if (v.recording) return true; return false; }

    void process(const float* inL, const float* inR, float* outL, float* outR, int n)
    {
        if (n <= 0) return;
        Settings& s = s_;
        const bool bend = s.bend;
        if (s.retrigG) retrig_[0] = true;
        if (s.retrigF) retrig_[1] = true;
        ch_[0].engaged = s.glitch; ch_[1].engaged = s.freeze;
        ch_[0].locked = s.glitchLock; ch_[1].locked = s.freezeLock;
        for (int c = 0; c < 2; ++c) edges(ch_[c], c);

        for (int i = 0; i < n; ++i)
        {
            float xl = inL[i], xr = inR[i];
            if (!std::isfinite(xl)) xl = 0.0f;
            if (!std::isfinite(xr)) xr = 0.0f;
            if (s.miso) { xl = xr = 0.5f * (xl + xr); }
            ring_[0][rw_ & kInMask] = xl; ring_[1][rw_ & kInMask] = xr;

            // --- onset detector ---
            const float a = std::max(std::fabs(xl), std::fabs(xr));
            const float slowPrev = slow_;
            fast_ += (a > fast_ ? kFastA : kFastR) * (a - fast_);
            slow_ += (a > slow_ ? kSlowA : kSlowR) * (a - slow_);
            fast_ = flush0(fast_); slow_ = flush0(slow_);
            const bool onset = fast_ > thr_ && fast_ > 2.2f * slowPrev;
            gate_ += (fast_ > thr_ ? kGateA : kGateR) * ((fast_ > thr_ ? 1.0f : 0.0f) - gate_);
            gate_ = flush0(gate_);

            // --- bends on the capture input (LEAK, HUM) ---
            float cl = xl, cr = xr;
            if (bend && s.bLeak > 0.0f) { cl += leakG_ * softClip(fbL_); cr += leakG_ * softClip(fbR_); }
            if (bend && s.bHum > 0.0f)
            {
                humPh_ += humInc_; if (humPh_ >= 1.0f) humPh_ -= 1.0f;
                float h2 = humPh_ * 3.0f; h2 -= (float)(int)h2;
                const float h = humG_ * (psin(humPh_) + 0.4f * psin(h2));
                cl += h; cr += h;
            }

            float wetL = 0.0f, wetR = 0.0f;
            float glitchL = 0.0f, glitchR = 0.0f, freezeL = 0.0f, freezeR = 0.0f;
            bool gWrap = false;
            for (int c = 0; c < 2; ++c)
            {
                Channel& ch = ch_[c];
                if (ch.cooldown > 0) --ch.cooldown;
                const bool want = retrig_[c] || (!s.manual && onset) || (s.manual && manualEdge_[c]);
                if (want && ch.engaged && !ch.locked && ch.cooldown == 0 && !sampling(c))
                {
                    if (startRecord(ch, c)) { ch.cooldown = (int)(0.05f * fs_); }
                    retrig_[c] = false; manualEdge_[c] = false;
                }
                else if (retrig_[c]) retrig_[c] = false;
                float ol = 0.0f, orr = 0.0f;
                bool wrapped = false;
                if (anyActive(ch)) channelTick(ch, c, cl, cr, ol, orr, wrapped);
                // engage gain
                const float tg = (ch.engaged || (s.trails && anyPlaying(ch))) ? 1.0f : 0.0f;
                ch.outGain += (tg - ch.outGain) * (tg > ch.outGain ? 0.02f : 0.01f);
                ch.outGain = flush0(ch.outGain);
                if (ch.outGain < 1e-4f && tg == 0.0f) { ch.outGain = 0.0f; if (anyActive(ch)) killAll(ch); }
                ol *= ch.outGain; orr *= ch.outGain;
                if (c == 0) { glitchL = ol; glitchR = orr; gWrap = wrapped; }
                else { freezeL = ol; freezeR = orr; }
            }
            // --- sidechain clock: FREEZE ducks when GLITCH resets (or on SIZE's own clock when GLITCH is idle) ---
            if (s.sidechain)
            {
                bool trig = gWrap;
                if (trig) scClock_ = (int)(gLen_ * fs_);
                else if (--scClock_ <= 0) { trig = true; scClock_ = std::max(64, (int)(gLen_ * fs_)); }
                if (trig) sc_ = 1.0f;
                sc_ = std::max(0.0f, sc_ - scDec_);
            }
            else sc_ = 0.0f;
            float fg = 1.0f;
            if (s.sidechain) fg *= 1.0f - duckAmt_ * sc_;
            float dg = 1.0f;
            if (s.duck) dg = 1.0f - duckAmt_ * gate_;
            // GLITCH and FREEZE together sum at equal power, not at full level each (0.1.1 summed both at unity and
            // came out up to +6 dB over one alone; user report 2026-12-06). outGain is smoothed, so this is too.
            const float both = std::min(ch_[0].outGain, ch_[1].outGain);
            const float sumN = 1.0f / std::sqrt(1.0f + both);
            wetL = (glitchL * gBal_ + freezeL * fg * fBal_) * dg * sumN;
            wetR = (glitchR * gBal_ + freezeR * fg * fBal_) * dg * sumN;

            if (s.spread)
            {
                const int r = (ww_ - wideD_) & kWideMask;
                const float dl = wide_[0][r], dr = wide_[1][r];
                wide_[0][ww_ & kWideMask] = wetL; wide_[1][ww_ & kWideMask] = wetR;
                ++ww_;
                wetL = 0.8f * wetL + 0.5f * dr;
                wetR = 0.8f * wetR - 0.5f * dl;
            }

            // --- bends on the wet signal ---
            if (bend)
            {
                if (s.bStarve > 0.0f)
                {
                    wetL = starve(wetL); wetR = starve(wetR);
                }
                if (s.bBitFlip > 0.0f)
                {
                    if (--flipCnt_ <= 0)
                    {
                        flipCnt_ = 256 + (int)(bendRng_.uni() * 1792.0f);
                        flipMask_ = 0;
                        const int bits = (int)(s.bBitFlip / 127.0f * 5.0f + bendRng_.uni() * 1.5f);
                        for (int b = 0; b < bits; ++b) flipMask_ |= 1 << (4 + (int)(bendRng_.uni() * 10.99f));
                    }
                    wetL = flip(wetL); wetR = flip(wetR);
                }
                if (s.bHum > 0.0f) { wetL += 0.5f * humG_ * psin(humPh_); wetR += 0.5f * humG_ * psin(humPh_); }
            }
            fbL_ = flush0(wetL); fbR_ = flush0(wetR);
            wetL *= lvl_; wetR *= lvl_;

            // --- mix ---
            const bool anyWet = ch_[0].engaged || ch_[1].engaged || anyPlaying(ch_[0]) || anyPlaying(ch_[1]);
            const float dt = anyWet ? (s.dryKill ? 0.0f : dryT_) : 1.0f;
            const float wt = anyWet ? wetT_ : 0.0f;
            dryG_ += (dt - dryG_) * 0.01f; wetG_ += (wt - wetG_) * 0.01f;
            dryG_ = flush0(dryG_); wetG_ = flush0(wetG_);
            float ol = 0.0f, orr = 0.0f;
            const float dryIL = inL[i], dryIR = inR[i];
            const float diL = s.miso ? xl : dryIL, diR = s.miso ? xr : dryIR;
            if (!anyWet && dryG_ > 0.99995f && wetG_ < 1e-5f)
            {
                ol = diL; orr = diR;      // true bypass: the dry signal untouched
            }
            else
            {
                ol = diL * dryG_ + wetL * wetG_;
                orr = diR * dryG_ + wetR * wetG_;
            }
            ol = limiter(ol); orr = limiter(orr);
            if (!std::isfinite(ol)) ol = 0.0f;
            if (!std::isfinite(orr)) orr = 0.0f;
            outL[i] = ol; outR[i] = orr;
            ++rw_;
            driftTick();
        }
        for (int c = 0; c < 2; ++c) { ch_[c].prevEngaged = ch_[c].engaged; ch_[c].prevLocked = ch_[c].locked; }
    }

private:
    float kFastA = 0.04f, kFastR = 0.002f, kSlowA = 0.001f, kSlowR = 0.0002f, kGateA = 0.007f, kGateR = 0.00008f;
    void coefs()
    {
        auto c = [&](float tau) { return 1.0f - std::exp(-1.0f / (tau * fs_)); };
        kFastA = c(0.0005f); kFastR = c(0.010f); kSlowA = c(0.020f); kSlowR = c(0.120f); kGateA = c(0.003f); kGateR = c(0.250f);
    }

    // ------------------------------------------------------------------------------------------------------
    void derive()
    {
        const Settings& s = s_;
        gLen_ = glitchLenSec(s.size, s.bpm, s.half);
        fLen_ = freezeLenSec(glitchLenSec(s.size, s.bpm, false));
        thr_ = onsetThreshold(s.sens);
        const float m = clamp127(s.mix) / 127.0f;
        dryT_ = std::cos(m * kPi * 0.5f);
        wetT_ = std::sin(m * kPi * 0.5f);   // plain equal power (0.1.1 had +3 dB more wet: 12 % sat at -11.6 dB, now -14.6 dB)
        lvl_ = levelGain(s.level);
        const float bal = clamp127(s.balance);
        gBal_ = bal >= 64.0f ? 1.0f - (bal - 64.0f) / 63.0f : 1.0f;
        fBal_ = bal <= 64.0f ? 1.0f - (64.0f - bal) / 64.0f : 1.0f;
        duckAmt_ = 0.15f + 0.85f * clamp127(s.duckDepth) / 127.0f;
        scDec_ = 1.0f / std::max(64.0f, 0.5f * gLen_ * fs_);
        wideD_ = std::min(kWide - 2, (int)(0.009f * fs_));
        leakG_ = 0.75f * s.bLeak / 127.0f;
        humG_ = 0.07f * s.bHum / 127.0f;
        humInc_ = 60.0f / fs_;
        s_.bBitFlip = clamp127(s.bBitFlip); s_.bSkip = clamp127(s.bSkip) ; s_.bDrift = clamp127(s.bDrift);
        s_.bStarve = clamp127(s.bStarve); s_.bLeak = clamp127(s.bLeak); s_.bHum = clamp127(s.bHum);
        // per-channel FX
        for (int c = 0; c < 2; ++c) fxp_[c] = fxFor(c);
    }

    bool routed(int route, int c) const { return route == 1 || route == (c == 0 ? 0 : 2); }

    FxParams fxFor(int c) const
    {
        FxParams f;
        const Settings& s = s_;
        if (!routed(s.fxRoute, c)) return f;
        const float t = (clamp127(s.texture) - 64.0f) / 64.0f;
        if (t < -0.03f) f.srFactor = 1 + (int)(-t * 22.0f);
        else if (t > 0.03f) { f.drive = 9.0f * std::pow(t, 1.5f); f.make = 1.0f / std::pow(1.0f + f.drive, 0.5f); }
        const float e = (clamp127(s.eq) - 64.0f) / 64.0f;
        if (e < -0.03f) { f.eqMode = 1; f.eqA = 1.0f - std::exp(-2.0f * kPi * eqLpHz(e) / fs_); }
        else if (e > 0.03f) { f.eqMode = 2; f.eqA = 1.0f - std::exp(-2.0f * kPi * eqHpHz(e) / fs_); }
        f.anim = s.animate == 0 ? 1 : (s.animate == 2 ? 2 : 0);
        if (f.anim == 1) { f.lfoInc = std::clamp(1.0f / gLen_, 0.5f, 7.0f) / fs_; f.d0 = 0.0030f * fs_; f.depth = 0.0020f * fs_; }
        if (f.anim == 2) { f.lfoInc = 0.35f / fs_; f.d0 = 0.0090f * fs_; f.depth = 0.0040f * fs_; }
        return f;
    }

    bool anyActive(const Channel& ch) const { for (const Voice& v : ch.v) if (v.recording || v.stage) return true; return false; }
    bool anyPlaying(const Channel& ch) const { for (const Voice& v : ch.v) if (v.stage) return true; return false; }

    void killAll(Channel& ch) { for (Voice& v : ch.v) v.clear(); }

    // engage / lock edges, once per block
    void edges(Channel& ch, int c)
    {
        if (ch.engaged && !ch.prevEngaged)
        {
            manualEdge_[c] = true;
            // engaging while sound is already present samples it (auto mode)
            if (!s_.manual && fast_ > thr_) retrig_[c] = true;
        }
        if (!ch.engaged && ch.prevEngaged)
        {
            // bypass: fade away (TRAILS) or cut with a short fade; stop any recording
            const double fadeSec = s_.trails ? 0.8 : 0.003;
            for (Voice& v : ch.v)
            {
                if (v.recording) { v.recording = false; v.stage = 0; }
                else if (v.stage) { v.stage = 3; v.env = 0.0; v.fadeOutInc = 1.0 / std::max(8.0, fadeSec * fs_); v.infinite = false; }
            }
        }
        if (ch.locked && !ch.prevLocked) for (Voice& v : ch.v) if (v.stage) v.infinite = true;
        if (!ch.locked && ch.prevLocked) for (Voice& v : ch.v) if (v.stage) v.infinite = false;
    }

    // ------------------------------------------------------------------------------------------------------
    bool startRecord(Channel& ch, int c)
    {
        Voice* v = nullptr;
        for (Voice& x : ch.v) if (!x.recording && x.stage == 0) { v = &x; break; }
        if (!v) return false;
        const bool fz = c == 1;
        const bool half = !fz && s_.half;
        v->recStep = half ? 2 : 1;
        const float sec = fz ? fLen_ : gLen_;
        int L = (int)std::lround(sec * fs_ / v->recStep);
        int C = fz ? L / 2 : std::clamp((int)std::lround(0.12f * L), (int)(0.0005f * fs_ / v->recStep) + 1, std::max(1, (int)(0.012f * fs_ / v->recStep)));
        C = std::min(C, std::max(1, L / 2));
        L = std::max(32, std::min(L, kCap - C - 8));
        v->L = L; v->C = C; v->recLen = L + C; v->recPos = 0; v->accN = 0; v->recording = true; v->stage = 0;
        v->infinite = false; v->wrapped = false;
        // pre-roll from the input ring
        for (int k = kPre - 1; k >= 1; --k)
        {
            const int idx = (rw_ - k) & kInMask;
            store(*v, ring_[0][idx], ring_[1][idx]);
        }
        return true;
    }

    void store(Voice& v, float l, float r)
    {
        if (!v.recording) return;
        if (s_.bend && s_.bRam > 0)
        {
            const float q = s_.bRam == 1 ? 2048.0f : 128.0f;
            l = std::floor(l * q + 0.5f) / q; r = std::floor(r * q + 0.5f) / q;
        }
        if (v.recStep == 2)
        {
            v.acc[0] += l; v.acc[1] += r;
            if (++v.accN < 2) return;
            l = 0.5f * v.acc[0]; r = 0.5f * v.acc[1]; v.acc[0] = v.acc[1] = 0.0f; v.accN = 0;
        }
        if (v.recPos < v.recLen) { v.buf[0][v.recPos] = l; v.buf[1][v.recPos] = r; ++v.recPos; }
        if (v.recPos >= v.recLen) { v.recPos = v.recLen; }
    }

    void beginPlay(Channel& ch, Voice& v, int c)
    {
        v.recording = false;
        // the older voices crossfade out over this channel's FADE time
        const double fadeOut = fadeSec(c);
        for (Voice& o : ch.v)
            if (&o != &v && (o.stage == 1 || o.stage == 2))
            {
                o.stage = 3; o.env = 0.0; o.fadeOutInc = 1.0 / std::max(8.0, fadeOut * fs_);
            }
        v.stage = 1; v.env = 0.0;
        v.fadeInInc = 1.0 / std::max(8.0, fadeSec(c) * fs_);
        v.fadeOutInc = v.fadeInInc;
        const bool susOk = routed(s_.susRoute, c);
        v.infinite = ch.locked || !susOk || sustainInf(s_.sustain);
        const float base = std::max(0.2f, gLen_);
        v.holdLeft = susOk ? sustainRepeats(s_.sustain) * base : 1e9;
        v.gain = 0.0f; v.wrapped = false;
        const double dir0 = (c == 0 && s_.reverse) ? -1.0 : 1.0;
        for (int k = 0; k < 2; ++k)
        {
            Reader& r = v.rd[k];
            r = Reader();
            r.dir = dir0;
            r.p = dir0 > 0 ? 0.0 : (double)v.recLen - 1.01;
            r.pj = r.p;
            v.op[k] = r.p;
        }
    }

    double fadeSec(int c) const
    {
        const Settings& s = s_;
        if (!routed(s.susRoute, c)) return 0.006;
        double f;
        if (s.fade == 0) f = 1.0;
        else if (s.fade == 1) f = userFadeFactor(s.userFade);
        else return 0.006;
        return std::max(0.006, f * (double)gLen_);
    }

    // ------------------------------------------------------------------------------------------------------
    float readAt(const Voice& v, int k, double p) const
    {
        if (p < 0.0) p = 0.0;
        if (p > v.recLen - 1.001) p = v.recLen - 1.001;
        const float* b = v.buf[k].data();
        auto at = [&](double q) { const int j = (int)q; const float f = (float)(q - j); return b[j] + f * (b[j + 1] - b[j]); };
        const float a = at(p);
        if (p < v.L) return a;
        const float t = (float)((p - v.L) / v.C);
        return a * std::sqrt(std::max(0.0f, 1.0f - t)) + at(p - v.L) * std::sqrt(std::min(1.0f, t));
    }

    void wrapPos(const Voice& v, double& p) const
    {
        if (p >= v.recLen) p -= v.L;
        if (p < 0.0) p += v.L;
        p = std::clamp(p, 0.0, (double)v.recLen - 1.01);
    }

    Ev rollEvent(bool fz, float chance, float intensity)
    {
        Ev e;
        if (chance <= 0.0f || rng_.uni() >= chance) return e;
        int type = s_.type;
        if (s_.errBlend > 0.0f && rng_.uni() < clamp127(s_.errBlend) / 127.0f) { type = (type + 1 + (rng_.uni() < 0.5f ? 0 : 1)) % 3; }
        e.kind = type + 1;
        if (type == 0)   // TIMING: a shorter pass
        {
            static const float f[5] = { 0.75f, 0.5f, 0.3333f, 0.25f, 0.125f };
            const int k = std::min(4, (int)(rng_.uni() * (2.0f + 3.0f * intensity)));
            e.frac = f[k];
        }
        else if (type == 1)   // CONDITION: a dropout or a sample-rate shift
        {
            if (rng_.uni() < 0.5f) e.mute = 1 + (int)((0.2f + 0.8f * rng_.uni() * (0.4f + 0.6f * intensity)) * 1000.0f);   // per mille of a pass
            else e.sr = 2 + (int)(rng_.uni() * (3.0f + 10.0f * intensity));
        }
        else   // PLAYBACK: speed and direction
        {
            static const float sp[6] = { 2.0f, 0.5f, -1.0f, 4.0f, 0.25f, -2.0f };
            const int k = (int)(rng_.uni() * (intensity < 0.4f ? 3.0f : 6.0f));
            e.speed = sp[std::min(5, k)];
        }
        (void)fz;
        return e;
    }

    void applyEvent(Reader& r, const Ev& e) { r.ev = e; r.mute = 0; r.srC = 0; }

    // One output sample of one channel (all voices, both stereo sides), then the effects.
    void channelTick(Channel& ch, int c, float cl, float cr, float& outL, float& outR, bool& wrapped)
    {
        const Settings& s = s_;
        const bool fz = c == 1;
        const float errChance = routed(s.errRoute, c) ? errorChance(s.error) : 0.0f;
        const float oct = octaveAmount(s.octave);
        const bool fxOn = routed(s.fxRoute, c);
        const float octB = fxOn ? std::fabs(oct) : 0.0f;
        const float octVoice = std::min(1.0f, 2.0f * octB);
        const float octMain = 1.0f - std::max(0.0f, 2.0f * octB - 1.0f);
        const double octRate = oct < 0.0f ? 0.5 : 2.0;
        const double drift = (s.bend && s.bDrift > 0.0f) ? 1.0 + 0.15 * (s.bDrift / 127.0f) * drift_ : 1.0;
        float sumL = 0.0f, sumR = 0.0f;
        for (Voice& v : ch.v)
        {
            if (v.recording)
            {
                store(v, cl, cr);
                if (v.recPos >= v.recLen) beginPlay(ch, v, c);
                continue;
            }
            if (!v.stage) continue;
            // --- envelope ---
            if (v.stage == 1)
            {
                v.env += v.fadeInInc;
                if (v.env >= 1.0) { v.env = 1.0; v.stage = 2; }
                const float t = (float)v.env; v.gain = t * t * (3.0f - 2.0f * t);
            }
            else if (v.stage == 2)
            {
                v.gain = 1.0f;
                if (!(v.infinite || ch.locked)) { v.holdLeft -= 1.0 / fs_; if (v.holdLeft <= 0.0) { v.stage = 3; v.env = 0.0; } }
            }
            else
            {
                v.env += v.fadeOutInc;
                if (v.env >= 1.0) { v.stage = 0; v.gain = 0.0f; continue; }
                const float t = (float)(1.0 - v.env); v.gain = t * t * (3.0f - 2.0f * t);
            }
            const double baseRate = 1.0 / v.recStep;
            float mo[2];
            for (int k = 0; k < 2; ++k)
            {
                Reader& r = v.rd[k];
                float m = readAt(v, k, r.p);
                if (r.xf > 0) { const float t = (float)r.xf / (float)kJumpXf; m = t * readAt(v, k, r.pj) + (1.0f - t) * m; }
                // CONDITION: sample-rate shift
                if (r.ev.kind == 2 && r.ev.sr > 1)
                {
                    if (r.srC-- <= 0) { r.srC = r.ev.sr - 1; r.srH[0] = m; }
                    m = r.srH[0];
                }
                // dropout
                const float mt = r.mute > 0 ? 0.0f : 1.0f;
                if (r.mute > 0) --r.mute;
                r.muteG += (mt - r.muteG) * 0.03f;
                r.muteG = flush0(r.muteG);
                m *= r.muteG;
                float o = 0.0f;
                if (octVoice > 0.0f) o = readAt(v, k, v.op[k]);
                mo[k] = (m * octMain + o * octVoice) * v.gain;
                // advance the heads
                advance(v, r, c, baseRate * drift, errChance, k);
                if (octVoice > 0.0f)
                {
                    v.op[k] += baseRate * octRate * drift * (v.rd[k].dir);
                    if (v.op[k] >= v.recLen) v.op[k] -= v.L;
                    if (v.op[k] < 0.0) v.op[k] += v.L;
                }
                else v.op[k] = r.p;
            }
            sumL += mo[0]; sumR += mo[1];
            if (v.wrapped) { wrapped = true; v.wrapped = false; }
        }
        // --- effects ---
        fxApply(ch.fx, fxp_[c], sumL, sumR);
        outL = sumL; outR = sumR;
        (void)fz;
    }

    // moves a reader on by one output sample; rolls the next pass' event at the join
    void advance(Voice& v, Reader& r, int c, double rate, float chance, int k)
    {
        const double spd = std::fabs((double)r.ev.speed);
        const double sgn = (r.ev.speed < 0.0f ? -1.0 : 1.0) * r.dir;
        const double inc = sgn * spd * rate;
        r.p += inc;
        if (r.xf > 0) { r.pj += inc; --r.xf; wrapPos(v, r.pj); }
        bool newPass = false;
        const double sl = (double)v.L;
        if (r.ev.kind == 1 && r.ev.frac < 1.0f)
        {
            // TIMING: the pass ends early; jump back (with a click-free crossfade)
            if (sgn > 0 && r.p >= v.C + r.ev.frac * sl) { r.pj = r.p; r.xf = kJumpXf; r.p = v.C; newPass = true; }
            else if (sgn < 0 && r.p <= v.recLen - r.ev.frac * sl) { r.pj = r.p; r.xf = kJumpXf; r.p = v.recLen - 1.01; newPass = true; }
        }
        if (!newPass)
        {
            if (sgn > 0 && r.p >= v.recLen) { r.p -= sl; newPass = true; }
            else if (sgn < 0 && r.p < v.C) { r.p += sl; newPass = true; }
        }
        if (s_.bend && s_.bSkip > 0.0f && !newPass)
        {
            const double slice = std::max(16.0, sl / 8.0);
            const int si = (int)(r.p / slice);
            if (si != r.slice)
            {
                r.slice = si;
                if (bendRng_.uni() < 0.6f * s_.bSkip / 127.0f)
                {
                    r.pj = r.p; r.xf = kJumpXf;
                    r.p = std::clamp(v.C + std::floor(bendRng_.uni() * 8.0f) * slice, (double)v.C, (double)v.recLen - 1.01);
                }
            }
        }
        if (newPass)
        {
            if (k == 0) v.wrapped = true;
            Ev e;
            if (k == 0 || s_.spread) e = rollEvent(c == 1, chance, chance);
            else e = v.rd[0].ev;
            applyEvent(r, e);
            if (r.ev.kind == 2 && r.ev.mute > 0) r.mute = (int)((double)r.ev.mute * 0.001 * sl / std::max(1e-3, rate));
        }
    }

    // ------------------------------------------------------------------------------------------------------
    void fxApply(Fx& fx, const FxParams& f, float& l, float& r)
    {
        float* x[2] = { &l, &r };
        // TEXTURE
        if (f.srFactor > 1)
        {
            if (fx.srC-- <= 0) { fx.srC = f.srFactor - 1; fx.srH[0] = l; fx.srH[1] = r; }
            l = fx.srH[0]; r = fx.srH[1];
        }
        else if (f.drive > 0.0f)
        {
            l = softClip(l * (1.0f + f.drive)) * f.make * 1.4f;
            r = softClip(r * (1.0f + f.drive)) * f.make * 1.4f;
        }
        // EQ
        if (f.eqMode)
            for (int k = 0; k < 2; ++k)
            {
                float v = *x[k];
                fx.lp1[k] = flush0(fx.lp1[k] + f.eqA * (v - fx.lp1[k]));
                if (f.eqMode == 1) { fx.lp2[k] = flush0(fx.lp2[k] + f.eqA * (fx.lp1[k] - fx.lp2[k])); *x[k] = fx.lp2[k]; }
                else { const float h = v - fx.lp1[k]; fx.lp2[k] = flush0(fx.lp2[k] + f.eqA * (h - fx.lp2[k])); *x[k] = h - fx.lp2[k]; }
            }
        // ANIMATE
        if (f.anim)
        {
            fx.dl[0][fx.wp & kDlyMask] = l; fx.dl[1][fx.wp & kDlyMask] = r;
            for (int k = 0; k < 2; ++k)
            {
                fx.ph[k] += f.lfoInc; if (fx.ph[k] >= 1.0f) fx.ph[k] -= 1.0f;
                const float d = f.d0 + f.depth * psin(fx.ph[k]);
                const float rp = (float)fx.wp - d;
                const int i0 = (int)std::floor(rp);
                const float fr = rp - (float)i0;
                const float a = fx.dl[k][i0 & kDlyMask], b = fx.dl[k][(i0 + 1) & kDlyMask];
                const float del = a + fr * (b - a);
                *x[k] = f.anim == 1 ? del : 0.5f * (*x[k] + del) * 1.2f;
            }
            ++fx.wp;
        }
    }

    float starve(float x)
    {
        const float a = s_.bStarve / 127.0f;
        const float q = std::pow(2.0f, 15.0f - a * 10.0f);
        x = std::floor(x * q + 0.5f) / q;
        x *= 1.0f - 0.35f * a * std::min(1.0f, std::fabs(x) * 2.0f);
        return x + 0.002f * a * bendRng_.next();
    }
    float flip(float x) const
    {
        const int v = (int)std::lround(std::clamp(x, -1.0f, 1.0f) * 32767.0f) ^ flipMask_;
        return (float)std::clamp(v, -32768, 32767) / 32767.0f;
    }
    void driftTick()
    {
        if (!(s_.bend && s_.bDrift > 0.0f)) return;
        if (--driftCnt_ <= 0) { driftCnt_ = (int)(0.4f * fs_); driftTgt_ = bendRng_.next(); }
        drift_ += (driftTgt_ - drift_) * (1.0f / (0.5f * fs_));
    }

    // --------------------------------------------------------------------------------------------------------
    Settings s_;
    float fs_ = 48000.0f;
    Channel ch_[2];
    std::vector<float> ring_[2], wide_[2];
    int rw_ = 0, ww_ = 0, wideD_ = 400;
    FxParams fxp_[2];
    float fast_ = 0, slow_ = 0, gate_ = 0, sc_ = 0, scDec_ = 0.001f;
    int scClock_ = 0;
    float thr_ = 0.01f, dryT_ = 1.0f, wetT_ = 0.0f, dryG_ = 1.0f, wetG_ = 0.0f, lvl_ = 1.0f;
    float gBal_ = 1.0f, fBal_ = 1.0f, duckAmt_ = 0.5f;
    float gLen_ = 0.2f, fLen_ = 0.1f;
    bool retrig_[2] = { false, false }, manualEdge_[2] = { false, false };
    float fbL_ = 0, fbR_ = 0, leakG_ = 0, humG_ = 0, humInc_ = 0, humPh_ = 0;
    float drift_ = 0, driftTgt_ = 0; int driftCnt_ = 0;
    int flipMask_ = 0, flipCnt_ = 0;
    Rng rng_{ 0x2545F491u }, bendRng_{ 0x6C8E9CF5u };
};

// ---------------------------------------------------------------------------------------------------------------
// RAMP / BOUNCE (the five CONTROL dips pick the knobs)
// ---------------------------------------------------------------------------------------------------------------
class Ramper
{
public:
    // RAMP SPEED (CC20): 0 = one cycle in 30 s, 127 = ten cycles a second.
    static double periodSec(float speed) { return 30.0 * std::pow(1.0 / 300.0, std::clamp(speed, 0.0f, 127.0f) / 127.0); }
    void trigger() { rampPos_ = 0.0; }
    void reset() { phase_ = 0.0; rampPos_ = 1.0; }
    float advance(double dt, float speed, bool bounce, bool running)
    {
        const double P = periodSec(speed);
        if (!bounce)
        {
            if (running && rampPos_ < 1.0) rampPos_ = std::min(1.0, rampPos_ + dt / (0.5 * P));
            return (float)rampPos_;
        }
        if (running) { phase_ += dt / P; while (phase_ >= 1.0) phase_ -= 1.0; }
        const float ph = (float)phase_;
        return ph < 0.5f ? 2.0f * ph : 2.0f - 2.0f * ph;
    }
    static float apply(float knob, float w, bool sweepTop) { return sweepTop ? knob + (127.0f - knob) * (1.0f - w) : knob * w; }
private:
    double phase_ = 0.0, rampPos_ = 1.0;
};

}  // namespace stt
