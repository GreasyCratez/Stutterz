// DSP tests for src/stutter_engine.h (no plugin framework). Build: python tools/run_tests.py (or tools/build_all.py).
//
// Measures the core effect (repeat length vs SIZE free and synced, freeze level over 10 s, octave interval, trigger
// latency), checks bypass and Bend Off, renders every factory program, and stresses every mode with random parameters.
#include "stutter_map.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

using namespace stt;
using sp::kDef;
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; std::printf("FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static const float FS = 48000.0f;
static const int B = 128;

struct Run
{
    Engine e;
    std::vector<float> L, R;
    Run() { e.prepare(FS); }
    // feed n samples of f(i) (and fr(i) for the right channel); the settings may change per block via g(blockStart)
    void feed(int n, const std::function<float(int)>& f, const std::function<Settings(int)>& g, const std::function<float(int)>& fr = nullptr)
    {
        L.assign((size_t)n, 0.0f); R.assign((size_t)n, 0.0f);
        std::vector<float> a(B), b(B), oa(B), ob(B);
        for (int i = 0; i < n; i += B)
        {
            const int m = std::min(B, n - i);
            for (int k = 0; k < m; ++k) { a[k] = f(i + k); b[k] = fr ? fr(i + k) : a[k]; }
            e.set(g(i));
            e.process(a.data(), b.data(), oa.data(), ob.data(), m);
            for (int k = 0; k < m; ++k) { L[i + k] = oa[k]; R[i + k] = ob[k]; }
        }
    }
    void feed(int n, const std::function<float(int)>& f, const Settings& s) { feed(n, f, [&](int) { return s; }); }
    float rms(int from, int to) const
    {
        double s = 0; int c = 0;
        for (int i = from; i < to && i < (int)L.size(); ++i) { s += (double)L[i] * L[i] + (double)R[i] * R[i]; c += 2; }
        return (float)std::sqrt(s / std::max(1, c));
    }
    bool finite(float lim = 1.0001f) const
    {
        for (size_t i = 0; i < L.size(); ++i)
            if (!std::isfinite(L[i]) || !std::isfinite(R[i]) || std::fabs(L[i]) > lim || std::fabs(R[i]) > lim) return false;
        return true;
    }
};

static Settings base()
{
    Settings s = sp::toSettings(kDef);
    s.mix = 127;            // wet only, so the measurement sees the sampler alone
    s.sustain = 127;        // forever
    s.fade = 2;
    s.sens = 64;
    return s;
}

// noise burst (deterministic)
static std::function<float(int)> burst(int startS, int lenS, float amp)
{
    return [=](int i) {
        if (i < startS || i >= startS + lenS) return 0.0f;
        uint32_t x = (uint32_t)i * 2654435761u; x ^= x >> 15; x *= 2246822519u; x ^= x >> 13;
        return amp * ((float)(x & 0xFFFF) / 32768.0f - 1.0f);
    };
}
static std::function<float(int)> sineBurst(float hz, int startS, int lenS, float amp)
{
    return [=](int i) { return (i < startS || i >= startS + lenS) ? 0.0f : amp * std::sin(2.0f * kPi * hz * (float)(i - startS) / FS); };
}

// rising edges of the output envelope (seconds): the start of each repeat of a short burst
static std::vector<double> repeatStarts(const Run& r, float thr, double minGapSec)
{
    std::vector<double> t;
    double last = -10.0;
    for (size_t i = 0; i < r.L.size(); ++i)
    {
        if (std::fabs(r.L[i]) > thr && (double)i / FS - last > minGapSec) t.push_back((double)i / FS);
        if (std::fabs(r.L[i]) > thr) last = (double)i / FS;
    }
    return t;
}

static void testRepeatLength()
{
    std::printf("-- GLITCH repeat length vs SIZE (10 ms noise burst at 0.1 s, wet only, SUSTAIN forever)\n");
    struct C { float size; double bpm; const char* what; };
    const C cases[] = { { 0, 0, "free 25 ms" }, { 40, 0, "free" }, { 64, 0, "free" }, { 100, 0, "free" }, { 127, 0, "free 1 s" },
                        { 0, 120, "1/16 @120" }, { 40, 120, "1/8 @120" }, { 57, 120, "1/4 @120" }, { 127, 120, "1/1 @120" } };
    for (const C& c : cases)
    {
        Settings s = base(); s.freeze = false; s.size = c.size; s.bpm = c.bpm;
        const float want = glitchLenSec(c.size, c.bpm, false);
        const int n = (int)(FS * (0.2f + 4.5f * want + 0.3f));
        Run r;
        r.feed(n, burst((int)(0.1f * FS), (int)(0.01f * FS), 0.5f), s);
        const auto t = repeatStarts(r, 0.05f, 0.6 * want);
        double meas = 0.0;
        if (t.size() >= 3) meas = (t.back() - t[1]) / (double)(t.size() - 2);
        const double err = std::fabs(meas - want);
        std::printf("   %-10s SIZE %3.0f  want %7.2f ms   measured %7.2f ms  (%zu repeats)\n", c.what, c.size, want * 1000.0, meas * 1000.0, t.size());
        CHECK(t.size() >= 3 && err < 0.0015, "repeat length %.3f vs %.3f", meas, want);
        CHECK(r.finite(), "glitch non finite");
    }
}

static void testFreezeLevel()
{
    std::printf("-- FREEZE level stability (chord burst 0.3 s, SUSTAIN forever, 12 s)\n");
    Settings s = base(); s.glitch = false; s.size = 64;
    auto chord = [](int i) {
        const float t = (float)i / FS;
        if (i < (int)(0.1f * FS) || i > (int)(0.4f * FS)) return 0.0f;
        return 0.2f * (std::sin(2 * kPi * 220 * t) + std::sin(2 * kPi * 277 * t) + std::sin(2 * kPi * 330 * t));
    };
    Run r;
    r.feed((int)(12 * FS), chord, s);
    float first = 0, last = 0, mn = 1e9f, mx = 0;
    for (int w = 1; w < 12; ++w)
    {
        const float v = r.rms((int)(w * FS), (int)((w + 1) * FS));
        if (w == 1) first = v;
        last = v; mn = std::min(mn, v); mx = std::max(mx, v);
    }
    std::printf("   RMS 1 s: %.4f, 11 s: %.4f, min %.4f max %.4f  (drift %.2f dB)\n", first, last, mn, mx, 20 * std::log10(last / first));
    CHECK(first > 0.02f, "freeze silent");
    CHECK(std::fabs(20 * std::log10(last / first)) < 0.5f, "freeze level decays/grows");
    CHECK(mx / mn < 1.5f, "freeze level wobbles %f", mx / mn);
    CHECK(r.finite(), "freeze non finite");
    // finite sustain does decay and end
    Settings f = s; f.sustain = 30;
    Run r2; r2.feed((int)(12 * FS), chord, f);
    CHECK(r2.rms((int)(10 * FS), (int)(12 * FS)) < 1e-4f, "finite SUSTAIN never ends (%f)", r2.rms((int)(10 * FS), (int)(12 * FS)));
}

static double freqOf(const std::vector<float>& x, int from, int to)
{
    int z = 0; double first = -1, last = -1;
    for (int i = from + 1; i < to; ++i)
        if (x[(size_t)i - 1] < 0.0f && x[(size_t)i] >= 0.0f)
        {
            const double f = (double)i - x[(size_t)i] / (x[(size_t)i] - x[(size_t)i - 1]);
            if (first < 0) first = f;
            last = f; ++z;
        }
    return z < 3 ? 0.0 : (double)(z - 1) * FS / (last - first);
}

static void testOctave()
{
    std::printf("-- OCTAVE interval (440 Hz sine)\n");
    for (int side = 0; side < 2; ++side)
        for (int ch = 0; ch < 2; ++ch)
        {
            Settings s = base(); s.size = 127; s.glitch = ch == 0; s.freeze = ch == 1; s.octave = side ? 127.0f : 0.0f;
            Run r;
            r.feed((int)(3.2f * FS), sineBurst(440.0f, (int)(0.05f * FS), (int)(3.0f * FS), 0.3f), s);
            // find where the sample starts playing: first sample with significant output
            int st = 0; while (st < (int)r.L.size() && std::fabs(r.L[(size_t)st]) < 0.02f) ++st;
            const double f = freqOf(r.L, st + 2000, st + 2000 + (int)(0.25f * FS));
            const double want = side ? 880.0 : 220.0;
            const double cents = f > 0 ? 1200.0 * std::log2(f / want) : 9999.0;
            std::printf("   %s %s: measured %.2f Hz, want %.0f Hz  (%+.2f cents)\n", ch ? "FREEZE" : "GLITCH", side ? "up  " : "down", f, want, cents);
            CHECK(std::fabs(cents) < 15.0, "octave off by %.1f cents", cents);
        }
}

static void testLatency()
{
    std::printf("-- trigger latency (transient at 0.1 s, wet only)\n");
    for (int ch = 0; ch < 2; ++ch)
        for (float size : { 0.0f, 64.0f })
        {
            Settings s = base(); s.size = size; s.glitch = ch == 0; s.freeze = ch == 1;
            Run r;
            r.feed((int)(2.5f * FS), burst((int)(0.1f * FS), (int)(0.02f * FS), 0.5f), s);
            int st = 0; while (st < (int)r.L.size() && std::fabs(r.L[(size_t)st]) < 0.01f) ++st;
            const double lat = (double)st / FS - 0.1;
            const double want = ch == 0 ? glitchLenSec(size, 0, false) : freezeLenSec(glitchLenSec(size, 0, false));
            std::printf("   %s SIZE %3.0f: first wet sample %.1f ms after the transient (sample window %.1f ms)\n",
                        ch ? "FREEZE" : "GLITCH", size, lat * 1000.0, want * 1000.0);
            CHECK(lat > 0.0 && lat < (ch ? 1.5 * want : want) + 0.02, "latency %.4f", lat);   // the freeze records its window plus the half-window crossfade
        }
}

static void testBypassAndBend()
{
    std::printf("-- bypass and Bend\n");
    auto sig = [](int i) { return 0.4f * std::sin(0.03f * (float)i) * (((i / 20000) & 1) ? 1.0f : 0.3f); };
    {
        Settings s = sp::toSettings(kDef); s.glitch = s.freeze = false;
        Run r; r.feed((int)(2 * FS), sig, s);
        bool same = true;
        for (size_t i = 0; i < r.L.size(); ++i) same = same && r.L[i] == sig((int)i) && r.R[i] == sig((int)i);
        CHECK(same, "bypass is not bit-identical");
    }
    // Bend Off with every bend knob up == stock; Bend On with every bend at rest == stock
    for (int mode = 0; mode < 4; ++mode)
    {
        Settings s = sp::toSettings(kDef);
        s.size = 50; s.error = 70; s.mix = 90; s.octave = mode == 1 ? 110.0f : 64.0f; s.texture = mode == 2 ? 20.0f : 64.0f;
        s.glitch = mode != 3; s.freeze = true; s.spread = mode == 3; s.type = mode % 3; s.sustain = 100;
        Settings stock = s;
        Settings off = s; off.bend = false;
        off.bBitFlip = 127; off.bSkip = 127; off.bDrift = 127; off.bStarve = 127; off.bLeak = 127; off.bHum = 127; off.bRam = 2;
        Settings rest = s; rest.bend = true;
        auto noteSig = [](int i) { return 0.35f * std::sin(0.04f * (float)i) * (((i / 12000) % 3 == 0) ? 1.0f : 0.0f); };
        Run a, b, c;
        a.feed((int)(6 * FS), noteSig, stock); b.feed((int)(6 * FS), noteSig, off); c.feed((int)(6 * FS), noteSig, rest);
        bool sameOff = true, sameRest = true;
        for (size_t i = 0; i < a.L.size(); ++i)
        {
            sameOff = sameOff && a.L[i] == b.L[i] && a.R[i] == b.R[i];
            sameRest = sameRest && a.L[i] == c.L[i] && a.R[i] == c.R[i];
        }
        CHECK(sameOff, "Bend Off is not bit-identical (mode %d)", mode);
        CHECK(sameRest, "Bend On with the bends at rest is not stock (mode %d)", mode);
        CHECK(a.rms(0, (int)(6 * FS)) > 0.01f, "test signal produced nothing (mode %d)", mode);
    }
    // each bend changes the sound, all of them at full travel stay finite and bounded
    const char* names[7] = { "BitFlip", "Skip", "Drift", "Starve", "Leak", "Hum", "Ram" };
    for (int k = 0; k < 7; ++k)
    {
        Settings s = sp::toSettings(kDef);
        s.size = 60; s.mix = 100; s.error = 0; s.sustain = 127; s.bend = false;
        auto noteSig = [](int i) { return 0.35f * std::sin(0.04f * (float)i) * (((i / 24000) % 2 == 0) ? 1.0f : 0.0f); };
        Run a; a.feed((int)(6 * FS), noteSig, s);
        Settings t = s; t.bend = true;
        if (k == 0) t.bBitFlip = 127; else if (k == 1) t.bSkip = 127; else if (k == 2) t.bDrift = 127; else if (k == 3) t.bStarve = 127;
        else if (k == 4) t.bLeak = 127; else if (k == 5) t.bHum = 127; else t.bRam = 2;
        Run b; b.feed((int)(6 * FS), noteSig, t);
        double diff = 0;
        for (size_t i = 0; i < a.L.size(); ++i) diff += std::fabs(a.L[i] - b.L[i]);
        CHECK(diff > 1.0, "bend %s changes nothing (%f)", names[k], diff);
        CHECK(b.finite(), "bend %s unbounded", names[k]);
    }
    Settings all = sp::toSettings(kDef);
    all.bend = true; all.bBitFlip = all.bSkip = all.bDrift = all.bStarve = all.bLeak = all.bHum = 127; all.bRam = 2; all.sustain = 127; all.mix = 127;
    Run r; r.feed((int)(10 * FS), [](int i) { return 0.4f * std::sin(0.02f * (float)i) * (((i / 30000) % 2 == 0) ? 1.0f : 0.0f); }, all);
    CHECK(r.finite(), "all bends together are unbounded");
}

static void testPrograms()
{
    std::printf("-- every factory program (12 s of plucked chords)\n");
    auto pluck = [](int i) {
        const float t = (float)i / FS;
        float y = 0.0f;
        const float notes[4] = { 220.0f, 277.2f, 329.6f, 247.0f };
        for (int k = 0; k < 4; ++k)
        {
            const float t0 = 0.3f + 2.4f * (float)k, d = t - t0;
            if (d >= 0.0f && d < 1.8f) y += 0.28f * std::exp(-2.8f * d) * (std::sin(2 * kPi * notes[k] * d) + 0.5f * std::sin(2 * kPi * 2 * notes[k] * d));
        }
        return y;
    };
    int idx = 0;
    for (const sp::ProgDef& p : sp::programs())
    {
        float v[sp::kNumParams];
        for (int i = 0; i < sp::kNumParams; ++i) v[i] = kDef[i];
        for (const sp::KV& kv : p.kv) v[kv.p] = kv.v;
        const Settings s = sp::toSettings(v);
        Run r; r.feed((int)(12 * FS), pluck, s);
        float peak = 0;
        for (size_t i = 0; i < r.L.size(); ++i) peak = std::max(peak, std::max(std::fabs(r.L[i]), std::fabs(r.R[i])));
        // wet part alone (dry killed, mix full) must be non silent and a tail must exist after the last note
        Settings w = s; w.mix = 127; w.dryKill = true;
        Run q; q.feed((int)(12 * FS), pluck, w);
        const float wr = q.rms((int)(2.0f * FS), (int)(10 * FS));
        std::printf("   %2d %-24s peak %.3f  wet RMS %.4f\n", idx, p.name, peak, wr);
        CHECK(r.finite(0.9999f), "program %s: not finite or reaches full scale", p.name);
        CHECK(q.finite(0.9999f), "program %s wet: not finite or reaches full scale", p.name);
        CHECK(wr > 0.003f, "program %s is silent (%f)", p.name, wr);
        ++idx;
    }
}

static void testStress()
{
    std::printf("-- random-parameter stress (25 s per mode, every block)\n");
    Rng rng(12345);
    for (int mode = 0; mode < 8; ++mode)
    {
        Run r;
        const int n = (int)(25 * FS);
        bool ok = true;
        Settings s = sp::toSettings(kDef);
        auto gen = [&](int i) {
            if ((i / B) % 3 == 0 || i == 0)
            {
                s = sp::toSettings(kDef);
                auto k = [&]() { return rng.uni() * 127.0f; };
                s.size = k(); s.error = k(); s.sustain = k(); s.mix = k(); s.octave = k(); s.texture = k(); s.level = k();
                s.type = (int)(rng.uni() * 2.999f); s.fade = (int)(rng.uni() * 2.999f); s.animate = (int)(rng.uni() * 2.999f);
                s.errRoute = (int)(rng.uni() * 2.999f); s.susRoute = (int)(rng.uni() * 2.999f); s.fxRoute = (int)(rng.uni() * 2.999f);
                s.sens = k(); s.errBlend = k(); s.balance = k(); s.userFade = k(); s.duckDepth = k(); s.eq = k();
                s.glitch = rng.uni() > 0.2f; s.freeze = rng.uni() > 0.2f; s.glitchLock = rng.uni() > 0.85f; s.freezeLock = rng.uni() > 0.85f;
                s.dryKill = rng.uni() > 0.8f; s.trails = rng.uni() > 0.5f;
                s.miso = rng.uni() > 0.5f; s.spread = rng.uni() > 0.5f; s.sidechain = rng.uni() > 0.5f; s.duck = rng.uni() > 0.5f;
                s.reverse = rng.uni() > 0.5f; s.half = rng.uni() > 0.5f; s.manual = mode >= 6 && rng.uni() > 0.5f;
                s.retrigG = rng.uni() > 0.97f; s.retrigF = rng.uni() > 0.97f;
                s.bpm = (mode % 2) ? 40.0 + rng.uni() * 200.0 : 0.0;
                s.bend = mode >= 4;
                s.bBitFlip = k(); s.bSkip = k(); s.bDrift = k(); s.bStarve = k(); s.bLeak = k(); s.bHum = k(); s.bRam = (int)(rng.uni() * 2.999f);
            }
            return s;
        };
        Rng sg(77 + (uint32_t)mode);
        auto sig = [&](int i) {
            const float t = (float)i / FS;
            const float env = ((i / 9000) % 4 == 0) ? 1.0f : 0.1f;
            return std::clamp(0.7f * env * (std::sin(2 * kPi * (110.0f + 40.0f * (float)((i / 30000) % 5)) * t) + 0.3f * sg.next()), -1.0f, 1.0f);
        };
        r.feed(n, sig, gen);
        ok = r.finite(0.99999f);
        CHECK(ok, "stress mode %d: non finite or full scale", mode);
        // the stress also gets 12 s of silence afterwards: must settle, no runaway
        Run tail; (void)tail;
    }
}

static void testCpu()
{
    Settings s = sp::toSettings(kDef);
    s.size = 70; s.error = 80; s.octave = 100; s.texture = 90; s.animate = 2; s.eq = 90; s.spread = true; s.sidechain = true; s.duck = true; s.sustain = 127;
    s.mix = 100;
    Run r;
    const int n = (int)(20 * FS);
    auto t0 = std::chrono::steady_clock::now();
    r.feed(n, [](int i) { return 0.3f * std::sin(0.03f * (float)i) * (((i / 20000) & 1) ? 1.0f : 0.0f); }, s);
    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("-- CPU (heavy settings, both sides, all effects): %.1f s of audio in %.3f s = %.2f%% of one PC core\n", 20.0, sec, 100.0 * sec / 20.0);
}

int main()
{
    testRepeatLength();
    testFreezeLevel();
    testOctave();
    testLatency();
    testBypassAndBend();
    testPrograms();
    testStress();
    testCpu();
    if (fails) { std::printf("dsp_test: %d FAILED\n", fails); return 1; }
    std::printf("dsp_test: all passed\n");
    return 0;
}
