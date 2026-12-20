// Stutterz.cpp - Stutterz: a dynamic glitch / freeze sampler insert effect for standalone MPCs, modelled on the
// Onward pedal, with every control on the pedal's own MIDI CC values.
//
// SPDX-License-Identifier: MIT
//
// The DSP lives in src/stutter_engine.h, the parameter list and CC map in src/stutter_params.h, the defaults / settings
// map / factory programs in src/stutter_map.h (all shared with the tests). This file feeds the engine, runs ramping and
// expression, follows the MPC tempo (with tap tempo as the fallback), handles the two preset slots of the preset toggle,
// and formats the values for the screen.
//
// Threads: built the MoodRing 0.1.3 way. Stutterz never calls the host, never writes its own parameters and starts no
// threads:
//   * LEDs are drawn by the skin straight from the GLITCH and FREEZE parameters.
//   * SAVE L/R, TAP and RETRIG act on any change of their parameter (each touch flips it), so nothing has to reset them.
//   * The preset toggle works like the pedal's: recalling a slot changes the sound, not the knobs. Each stored value
//     plays until its control is moved, then the control takes over (updatePresetHold, audio thread only).
//   * prepare()/reset() can arrive on the UI thread while process() runs (host contract), so they only raise a flag
//     and the engine is reset at the start of the next block, on the audio thread.
//
// MIDI: the MPC gives effects no MIDI and drops plugin MIDI output (SDK host contract), so there is no MIDI code. The
// parameter values are the pedal's CC values; docs/CC-MAP.md shows how to drive the real pedal from an MPC MIDI track.

#include "mpc_plugin.h"
#include "gc_preset_report.h"   // the MPC's knobs follow a preset pick
#include "stutter_engine.h"
#include "stutter_map.h"
#include "stutter_params.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>   // std::this_thread::yield only: Stutterz starts no threads
#include <vector>

using namespace sp;

class Stutterz : public mpc::Plugin
{
public:
    Stutterz() : mpc::Plugin(makeInfo())
    {
        using namespace mpc;
        auto knob = [&](const char* id, const char* name, int idx) { addParam(floatParam(id, name, 0.0f, 127.0f, kDef[idx], "", 0)); };
        auto tri = [&](const char* id, const char* name, std::vector<std::string> c, int idx) { addParam(choiceParam(id, name, std::move(c), (int)kDef[idx])); };
        auto sw = [&](const char* id, const char* name, int idx) { addParam(boolParam(id, name, kDef[idx] >= 0.5f)); };
        auto pulse = [&](const char* id, const char* name) { Param p = boolParam(id, name, false); p.automatable = false; addParam(p); };
        const std::vector<std::string> route = { "Glitch", "Both", "Freeze" };
        knob("level", "Level", kLevel);
        // pedal face
        knob("size", "Size", kSize);
        knob("error", "Error", kError);
        tri("type", "Type", { "Timing", "Condition", "Playback" }, kType);
        sw("glitch", "Glitch", kGlitch);
        knob("mix", "Mix", kMix);
        knob("sustain", "Sustain", kSustain);
        tri("fade", "Fade", { "Slow", "User", "Fast" }, kFade);
        tri("preset", "Preset", { "Left", "Live", "Right" }, kPreset);
        knob("octave", "Octave", kOctave);
        knob("texture", "Texture", kTexture);
        tri("animate", "Animate", { "Vibrato", "None", "Chorus" }, kAnimate);
        sw("freeze", "Freeze", kFreeze);
        sw("glitchlock", "Glitch Lock", kGlitchLock);
        sw("freezelock", "Freeze Lock", kFreezeLock);
        // hidden options
        knob("sens", "Sensitivity", kSensitivity);
        knob("errblend", "Error Blend", kErrBlend);
        tri("errroute", "Error Route", route, kErrRoute);
        sw("drykill", "Dry Kill", kDryKill);
        knob("balance", "Balance", kBalance);
        knob("userfade", "User Fade", kUserFade);
        tri("susroute", "Sustain Route", route, kSusRoute);
        knob("duckdepth", "Duck Depth", kDuckDepth);
        knob("eq", "EQ", kEQ);
        tri("fxroute", "Fx Route", route, kFxRoute);
        sw("trails", "Trails", kTrails);
        // dip switches
        sw("dip_size", "Ramp Size", kDipSize);
        sw("dip_error", "Ramp Error", kDipError);
        sw("dip_sustain", "Ramp Sustain", kDipSustain);
        sw("dip_texture", "Ramp Texture", kDipTexture);
        sw("dip_octave", "Ramp Octave", kDipOctave);
        sw("dip_bounce", "Bounce", kDipBounce);
        tri("dip_sweep", "Sweep", { "Bottom", "Top" }, kDipSweep);
        tri("dip_polarity", "Polarity", { "Fwd", "Rev" }, kDipPolarity);
        sw("dip_miso", "Miso", kDipMiso);
        sw("dip_spread", "Spread", kDipSpread);
        sw("dip_latch", "Latch", kDipLatch);
        sw("dip_sidechain", "Sidechain", kDipSidechain);
        sw("dip_duck", "Duck", kDipDuck);
        sw("dip_reverse", "Reverse", kDipReverse);
        sw("dip_half", "Half Speed", kDipHalf);
        sw("dip_manual", "Manual", kDipManual);
        // MIDI / misc
        knob("rampspeed", "Ramp Speed", kRampSpeed);
        tri("ramping", "Ramping", { "Stop", "Run" }, kRamping);
        knob("expr", "Expression", kExpression);
        sw("expactive", "Exp Active", kExpActive);
        addParam(intParam("midich", "MIDI Ch", 1, 16, 2));
        sw("sync", "Sync", kSync);
        pulse("tap", "Tap");
        pulse("retrigg", "Retrig G");
        pulse("retrigf", "Retrig F");
        pulse("savel", "Save Left");
        pulse("saver", "Save Right");
        // BENT page: circuit bends on the sampler board. Plugin-only (no pedal CC); inert while Bend is down.
        knob("b_bitflip", "Bit Flip", kBBitFlip);   // stray bits in the sample RAM: crackle and crunch
        knob("b_skip", "Addr Skip", kBSkip);        // a stuck address line: the playhead jumps between slices
        knob("b_drift", "Drift", kBDrift);          // finger on the clock crystal: the sample clock wanders
        knob("b_starve", "Starve", kBStarve);       // starved supply: fewer bits, sag, noise
        knob("b_leak", "Leak", kBLeak);             // output bodged back to the input: each sample records the last
        knob("b_hum", "Hum", kBHum);                // body contact: mains hum in the samples
        tri("b_ram", "RAM", { "16 bit", "12 bit", "8 bit" }, kBRam);   // word size of the sample memory
        addParam(boolParam("b_bend", "Bend", false));                   // the master toggle: down = stock
        if (numParams() != kNumParams) mpc::log("Stutterz: parameter count mismatch");

        addPrograms();
        for (int i = 0; i < kNumParams; ++i) { eff_[i].store(getNormalised(i)); held_[i].store(false); }
        for (auto& sl : slots_) { sl.valid.store(false); for (auto& v : sl.v) v.store(0.0f); }
    }

    void prepare(double sampleRate, int /*maxBlockSize*/) override
    {
        pendingFs_.store(sampleRate > 1000.0 ? sampleRate : 48000.0, std::memory_order_release);
        resetPending_.store(true, std::memory_order_release);
    }

    void reset() override { resetPending_.store(true, std::memory_order_release); }

    void process(mpc::ProcessContext& ctx) override
    {
        const double newFs = pendingFs_.exchange(0.0, std::memory_order_acq_rel);
        if (newFs > 0.0) { fs_ = newFs; engine_.prepare((float)fs_); resetPending_.store(true); }
        if (resetPending_.exchange(false, std::memory_order_acq_rel)) audioReset();
        int ready = kStageReady;
        if (stage_.compare_exchange_strong(ready, kStageReading, std::memory_order_acq_rel))
        {
            applyStaged();
            stage_.store(kStageIdle, std::memory_order_release);
        }
        updatePresetHold();

        const int n = ctx.numFrames;
        const double dt = (double)n / fs_;
        float v[kNumParams];
        for (int i = 0; i < kNumParams; ++i) v[i] = eff(i);
        stt::Settings s = toSettings(v);

        // --- tempo: the MPC's while it plays, else the tapped one, else free ---
        double bpm = 0.0;
        if (effBool(kSync))
        {
            if (ctx.transport.playing && ctx.transport.tempoValid) bpm = std::clamp(ctx.transport.bpm, 20.0, 400.0);
            else if (tapBpm_ > 0.0) bpm = tapBpm_;
        }
        s.bpm = bpm;
        lastBpm_.store((float)bpm, std::memory_order_relaxed);
        // TAP: each touch flips the parameter; two taps within 2 s set the tempo
        {
            tapAge_ += (double)n / fs_;
            const float t = getNormalised(kTap);
            if (t != lastTap_)
            {
                lastTap_ = t;
                if (tapAge_ > 0.15 && tapAge_ < 2.0) tapBpm_ = std::clamp(60.0 / tapAge_, 20.0, 400.0);
                tapAge_ = 0.0;
            }
        }
        const float rg = getNormalised(kRetrigG), rf = getNormalised(kRetrigF);
        s.retrigG = rg != lastRG_; s.retrigF = rf != lastRF_;
        lastRG_ = rg; lastRF_ = rf;

        // --- ramping / expression on the knobs whose CONTROL dips are on ---
        const bool engaged = s.glitch || s.freeze;
        const bool bounce = effBool(kDipBounce);
        if (engaged && !prevEngage_ && !bounce) ramper_.trigger();   // RAMP: one movement when the pedal is engaged
        prevEngage_ = engaged;
        const bool targets = effBool(kDipSize) || effBool(kDipError) || effBool(kDipSustain) || effBool(kDipTexture) || effBool(kDipOctave);
        const bool rev = effInt(kDipPolarity) == 1;
        const bool top = effInt(kDipSweep) == 1;
        if (effBool(kExpActive))
        {
            float w = eff(kExpression) / 127.0f;
            if (rev) w = 1.0f - w;
            if (targets) applyTargets(w, top, s);
            else s.mix = stt::Ramper::apply(s.mix, w, top);     // no targets: expression is the MIX
        }
        else if (targets)
        {
            float w = ramper_.advance(dt, eff(kRampSpeed), bounce, effInt(kRamping) == 1);
            if (rev) w = 1.0f - w;
            applyTargets(w, top, s);
        }
        lastSize_.store(s.size, std::memory_order_relaxed);

        engine_.set(s);
        const float* inL = ctx.inputs[0];
        const float* inR = ctx.numInputs > 1 ? ctx.inputs[1] : ctx.inputs[0];
        float* outL = ctx.outputs[0];
        float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] : ctx.outputs[0];
        engine_.process(inL, inR, outL, outR, n);
    }

    bool formatValue(int index, float v, std::string& out) override
    {
        char buf[40];
        const int iv = (int)std::lround(v);
        auto secs = [&](double t) {
            if (t < 1.0) std::snprintf(buf, sizeof buf, "%.0f ms", t * 1000.0);
            else std::snprintf(buf, sizeof buf, "%.2f s", t);
            return std::string(buf);
        };
        auto pct = [&](float x) { std::snprintf(buf, sizeof buf, "%d %%", (int)std::lround(x / 127.0f * 100.0f)); return std::string(buf); };
        switch (index)
        {
            case kLevel:
            {
                const float g = stt::levelGain(v);
                if (g <= 0.0f) { out = "Off"; return true; }
                std::snprintf(buf, sizeof buf, "%+.1f dB", 20.0 * std::log10((double)g));
                out = buf; return true;
            }
            case kSize:
            {
                const double bpm = lastBpm_.load(std::memory_order_relaxed);
                if (bpm > 0.0) { out = stt::kSubName[stt::subIndex(v)]; return true; }
                out = secs(stt::freeLenSec(v) * (getBool(kDipHalf) ? 2.0 : 1.0)); return true;
            }
            case kError: case kMix: case kErrBlend: case kDuckDepth:
                out = pct(v); return true;
            case kSustain:
                if (stt::sustainInf(v)) { out = "Forever"; return true; }
                std::snprintf(buf, sizeof buf, "x%.1f", (double)stt::sustainRepeats(v));
                out = buf; return true;
            case kOctave:
            {
                const float o = stt::octaveAmount(v);
                if (o == 0.0f) out = "Off";
                else { std::snprintf(buf, sizeof buf, "%s %d %%", o < 0 ? "-1 oct" : "+1 oct", (int)std::lround(std::fabs(o) * 100.0f)); out = buf; }
                return true;
            }
            case kTexture:
            {
                const float t = (v - 64.0f) / 64.0f;
                if (std::fabs(t) < 0.03f) out = "Off";
                else if (t < 0) { std::snprintf(buf, sizeof buf, "SRR 1/%d", 1 + (int)(-t * 22.0f)); out = buf; }
                else { std::snprintf(buf, sizeof buf, "Drive %d", (int)std::lround(t * 100.0f)); out = buf; }
                return true;
            }
            case kEQ:
            {
                const float e = (v - 64.0f) / 64.0f;
                if (std::fabs(e) < 0.03f) { out = "Flat"; return true; }
                const float hz = e < 0 ? stt::eqLpHz(e) : stt::eqHpHz(e);
                if (hz < 1000.0f) std::snprintf(buf, sizeof buf, "%s %.0f", e < 0 ? "LP" : "HP", (double)hz);
                else std::snprintf(buf, sizeof buf, "%s %.1fk", e < 0 ? "LP" : "HP", (double)hz * 0.001);
                out = buf; return true;
            }
            case kBalance:
                if (iv == 64) out = "Even";
                else { std::snprintf(buf, sizeof buf, iv < 64 ? "Frz -%d" : "Gli -%d", iv < 64 ? 64 - iv : iv - 64); out = buf; }
                return true;
            case kSensitivity:
            {
                std::snprintf(buf, sizeof buf, "%.0f dB", 20.0 * std::log10((double)stt::onsetThreshold(v)));
                out = buf; return true;
            }
            case kUserFade:
                std::snprintf(buf, sizeof buf, "x%.2f", (double)stt::userFadeFactor(v));
                out = buf; return true;
            case kRampSpeed:
            {
                const double p = stt::Ramper::periodSec(v);
                std::snprintf(buf, sizeof buf, p < 1.0 ? "%.2f s" : "%.1f s", p);
                out = buf; return true;
            }
            case kBBitFlip: case kBSkip: case kBDrift: case kBStarve: case kBLeak: case kBHum:
                if (iv <= 0) { out = "Off"; return true; }
                out = pct(v); return true;
            case kSaveL: case kSaveR: case kTap: case kRetrigG: case kRetrigF: out = ""; return true;
            default: break;
        }
        if (index < kNumParams && param(index).kind == mpc::Param::Kind::Float)
        {
            std::snprintf(buf, sizeof buf, "%d", iv);
            out = buf; return true;
        }
        return false;
    }

    // ----- preset slots: saved with the project ---------------------------------------------------------------
    // "STZ1" | u32 nParams | slot L {u8 valid, f32 x n} | slot R {...} | held {u8 x n} | held values {f32 x n}
    void saveExtraState(std::vector<uint8_t>& out) override
    {
        out.clear();
        auto put = [&](const void* p, size_t n) { const uint8_t* b = (const uint8_t*)p; out.insert(out.end(), b, b + n); };
        const uint32_t magic = kMagic, np = kNumParams;
        put(&magic, 4); put(&np, 4);
        for (const SlotA& sl : slots_)
        {
            const uint8_t valid = sl.valid.load() ? 1 : 0;
            put(&valid, 1);
            for (const auto& v : sl.v) { const float f = v.load(); put(&f, 4); }
        }
        for (const auto& h : held_) { const uint8_t b = h.load() ? 1 : 0; put(&b, 1); }
        for (const auto& e : eff_) { const float f = e.load(); put(&f, 4); }
    }

    void loadExtraState(const uint8_t* data, size_t size) override
    {
        uint32_t magic = 0, np = 0;
        if (data == nullptr || size < 8) return;
        std::memcpy(&magic, data, 4); std::memcpy(&np, data + 4, 4);
        // 0.2.0 appended the BENT parameters: a state from 0.1.x holds fewer, the rest keep their current values.
        if (magic != kMagic || np == 0 || np > (uint32_t)kNumParams) return;
        const size_t slotBytes = 1 + sizeof(float) * np;
        if (size < 8 + 2 * slotBytes + np * (1 + sizeof(float))) return;
        // Take the staging buffer: wait (UI thread, microseconds) while the audio thread is reading a previous one.
        for (;;)
        {
            int st = stage_.load(std::memory_order_acquire);
            if (st != kStageReading && stage_.compare_exchange_weak(st, kStageWriting, std::memory_order_acq_rel)) break;
            std::this_thread::yield();
        }
        size_t pos = 8;
        for (int k = 0; k < 2; ++k)
        {
            staged_.valid[k] = data[pos] != 0; pos += 1;
            for (int i = (int)np; i < kNumParams; ++i) staged_.v[k][i] = getNormalised(i);
            std::memcpy(staged_.v[k], data + pos, sizeof(float) * np); pos += sizeof(float) * np;
        }
        for (int i = 0; i < kNumParams; ++i) staged_.held[i] = i < (int)np && data[pos + i] != 0;
        pos += np;
        for (int i = (int)np; i < kNumParams; ++i) staged_.heldV[i] = getNormalised(i);
        std::memcpy(staged_.heldV, data + pos, sizeof(float) * np);
        stage_.store(kStageReady, std::memory_order_release);   // taken over by the audio thread (applyStaged)
    }

private:
    static constexpr uint32_t kMagic = 0x315A5453;   // "STZ1"
    struct SlotA { std::atomic<bool> valid; std::atomic<float> v[kNumParams]; };
    struct Staged { bool valid[2]; float v[2][kNumParams]; bool held[kNumParams]; float heldV[kNumParams]; };

    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name = "Stutterz";
        i.vendor = "GreasyCratez";
        i.uniqueId = MPC_FOURCC('S', 't', 't', 'z');   // == "uid" in plugin.json
        i.version = 1040;
        i.isInstrument = false;
        i.numInputs = 2;
        i.numOutputs = 2;
        i.sendsMidi = false;   // the MPC drops plugin MIDI output and gives effects no MIDI (host contract)
        i.wantsMidi = false;
        i.tailSamples = 0;
        return i;
    }

    void applyTargets(float w, bool top, stt::Settings& s)
    {
        if (effBool(kDipSize)) s.size = stt::Ramper::apply(s.size, w, top);
        if (effBool(kDipError)) s.error = stt::Ramper::apply(s.error, w, top);
        if (effBool(kDipSustain)) s.sustain = stt::Ramper::apply(s.sustain, w, top);
        if (effBool(kDipTexture)) s.texture = stt::Ramper::apply(s.texture, w, top);
        if (effBool(kDipOctave)) s.octave = stt::Ramper::apply(s.octave, w, top);
    }

    // Parameters that a preset slot stores: everything that shapes the sound, not the footswitches (AUX, BYPASS),
    // the toggle itself, the save buttons or the MIDI channel.
    static bool inPreset(int i)
    {
        return i != kGlitch && i != kFreeze && i != kGlitchLock && i != kFreezeLock && i != kPreset && i != kMidiCh && i != kSaveL &&
               i != kSaveR && i != kTap && i != kRetrigG && i != kRetrigF;
    }

    // ----- effective values: the parameters, except where a recalled preset slot still holds them -------------
    float eff(int i) const { return param(i).toPlain(eff_[i].load(std::memory_order_relaxed)); }
    int effInt(int i) const { return (int)std::lround(eff(i)); }
    bool effBool(int i) const { return eff(i) >= 0.5f; }

    // Audio thread only. The preset toggle, the pedal's way: moving it to L or R plays that slot's values without
    // moving any control; each held value is released as soon as its own control is touched. LIVE releases them all.
    void updatePresetHold()
    {
        for (int k = 0; k < 2; ++k)
        {
            const int p = k == 0 ? kSaveL : kSaveR;
            const float sv = getNormalised(p);
            if (sv == lastSave_[k]) continue;
            lastSave_[k] = sv;
            for (int i = 0; i < kNumParams; ++i) slots_[k].v[i].store(inPreset(i) ? eff_[i].load() : 0.0f);
            slots_[k].valid.store(true);
        }
        const int pr = getInt(kPreset);
        if (pr != lastPreset_)
        {
            lastPreset_ = pr;
            const bool recall = pr != 1 && slots_[pr == 0 ? 0 : 1].valid.load();
            for (int i = 0; i < kNumParams; ++i)
            {
                const bool hold = recall && inPreset(i);
                held_[i].store(hold);
                if (hold) { eff_[i].store(slots_[pr == 0 ? 0 : 1].v[i].load()); heldAt_[i] = getNormalised(i); }
            }
        }
        for (int i = 0; i < kNumParams; ++i)
        {
            const float cur = getNormalised(i);
            if (held_[i].load(std::memory_order_relaxed))
            {
                if (cur == heldAt_[i]) continue;          // control untouched: the slot keeps playing
                held_[i].store(false, std::memory_order_relaxed);
            }
            eff_[i].store(cur, std::memory_order_relaxed);
        }
    }

    void audioReset()
    {
        engine_.reset();
        ramper_.reset();
        tapBpm_ = 0.0; tapAge_ = 1e9;
        prevEngage_ = getBool(kGlitch) || getBool(kFreeze);
        lastTap_ = getNormalised(kTap); lastRG_ = getNormalised(kRetrigG); lastRF_ = getNormalised(kRetrigF);
        lastSave_[0] = getNormalised(kSaveL); lastSave_[1] = getNormalised(kSaveR);
        lastPreset_ = getInt(kPreset);           // a loaded or restored toggle position recalls nothing by itself
        for (int i = 0; i < kNumParams; ++i) { held_[i].store(false); eff_[i].store(getNormalised(i)); }
    }

    void applyStaged()
    {
        for (int k = 0; k < 2; ++k)
        {
            for (int i = 0; i < kNumParams; ++i) slots_[k].v[i].store(staged_.v[k][i]);
            slots_[k].valid.store(staged_.valid[k]);
        }
        for (int i = 0; i < kNumParams; ++i)
        {
            const bool hold = staged_.held[i] && inPreset(i);
            held_[i].store(hold);
            if (hold) { eff_[i].store(staged_.heldV[i]); heldAt_[i] = getNormalised(i); }
        }
    }

    // ----- factory programs ------------------------------------------------------------------------------------
    void addPrograms()
    {
        for (const ProgDef& pd : programs())
        {
            std::vector<float> v((size_t)numParams());
            for (int i = 0; i < numParams(); ++i) v[(size_t)i] = param(i).def;
            for (const KV& x : pd.kv) v[(size_t)x.p] = x.v;
            addProgram(pd.name, v);
        }
    }

    stt::Engine engine_;
    stt::Ramper ramper_;
    double fs_ = 48000.0;
    bool prevEngage_ = true;
    double tapBpm_ = 0.0, tapAge_ = 1e9;
    float lastTap_ = 0.0f, lastRG_ = 0.0f, lastRF_ = 0.0f;
    std::atomic<float> lastBpm_{ 0.0f };      // the tempo SIZE is following (screen text only)
    std::atomic<float> lastSize_{ 64.0f };
    // deferred prepare / reset (set from any thread, done on the audio thread)
    std::atomic<double> pendingFs_{ 0.0 };
    std::atomic<bool> resetPending_{ true };
    // preset slots: written by the audio thread, read by saveExtraState (UI thread)
    SlotA slots_[2];
    std::atomic<float> eff_[kNumParams];
    std::atomic<bool> held_[kNumParams];
    float heldAt_[kNumParams] = {};
    float lastSave_[2] = { 0.0f, 0.0f };
    int lastPreset_ = 1;
    // a loaded state, handed from loadExtraState (UI thread) to the audio thread
    enum { kStageIdle, kStageWriting, kStageReady, kStageReading };
    Staged staged_{};
    std::atomic<int> stage_{ kStageIdle };
};

GC_PLUGIN_ENTRY(Stutterz)
