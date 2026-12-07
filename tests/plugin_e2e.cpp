// End-to-end check of the REAL plugin library, driven through the VST2 interface the way the MPC drives it.
//
//   * the plugin never calls the host (no audioMasterAutomate, no MIDI out) and starts no threads of its own,
//   * the preset toggle holds a saved slot without moving any control, a touched control takes over, LIVE releases,
//     and that state survives the project chunk; a loaded toggle position recalls nothing by itself,
//   * stress: audio on one thread while another thread suspends/resumes, writes parameters and saves/loads state
//     (the overlaps the MPC host contract allows); output must stay finite.
//   g++ -std=c++17 -O2 -I<sdk>/framework -Icommon tests/plugin_e2e.cpp -ldl -lpthread -o plugin_e2e && ./plugin_e2e <stutterz.so>
#include "mpc_vst2_abi.h"
#include "stutter_params.h"
#include <dirent.h>
#include <dlfcn.h>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <thread>
#include <vector>

using namespace sp;

static std::atomic<int> hostAutomate{ 0 }, hostMidiOut{ 0 };
static VstTimeInfo g_time = {};
static VstIntPtr host(AEffect*, VstInt32 op, VstInt32, VstIntPtr, void*, float)
{
    if (op == audioMasterGetTime)   // a playing transport at 100 BPM: SIZE then picks note values (the synced path)
    {
        g_time.tempo = 100.0; g_time.sampleRate = 44100.0; g_time.flags = kVstTransportPlaying | kVstTempoValid | kVstPpqPosValid;
        g_time.ppqPos += 0.01;
        return (VstIntPtr)&g_time;
    }
    if (op == audioMasterAutomate) ++hostAutomate;
    if (op == audioMasterProcessEvents) ++hostMidiOut;
    return op == 1 ? 2400 : 0;
}

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; std::printf("FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static int threadCount()
{
    int n = 0;
    if (DIR* d = opendir("/proc/self/task")) { while (dirent* e = readdir(d)) if (e->d_name[0] != '.') ++n; closedir(d); }
    return n;
}

struct Inst
{
    AEffect* e = nullptr;
    std::vector<float> L = std::vector<float>(128), R = std::vector<float>(128);
    explicit Inst(void* h)
    {
        e = ((AEffect * (*)(audioMasterCallback)) dlsym(h, "VSTPluginMain"))(host);
        e->dispatcher(e, effOpen, 0, 0, nullptr, 0);
        e->dispatcher(e, effSetSampleRate, 0, 0, nullptr, 44100.0f);
        e->dispatcher(e, effSetBlockSize, 0, 128, nullptr, 0);
        e->dispatcher(e, effMainsChanged, 0, 1, nullptr, 0);
        e->dispatcher(e, effStartProcess, 0, 0, nullptr, 0);
    }
    ~Inst()
    {
        e->dispatcher(e, effStopProcess, 0, 0, nullptr, 0);
        e->dispatcher(e, effMainsChanged, 0, 0, nullptr, 0);
        e->dispatcher(e, effClose, 0, 0, nullptr, 0);
    }
    bool block(int n = 1)
    {
        bool finite = true;
        for (int b = 0; b < n; ++b)
        {
            for (int i = 0; i < 128; ++i) { L[i] = 0.3f * std::sin(0.031f * (float)i); R[i] = L[i]; }
            float* io[2] = { L.data(), R.data() };
            e->processReplacing(e, io, io, 128);
            for (int i = 0; i < 128; ++i) finite = finite && std::isfinite(L[i]) && std::isfinite(R[i]) && std::fabs(L[i]) <= 1.0001f;
        }
        return finite;
    }
    void set(int i, float norm) { e->setParameter(e, i, norm); }
    float get(int i) { return e->getParameter(e, i); }
    std::vector<char> chunk()
    {
        void* data = nullptr;
        const VstIntPtr n = e->dispatcher(e, effGetChunk, 0, 0, &data, 0);
        return std::vector<char>((char*)data, (char*)data + n);
    }
    bool load(std::vector<char>& c) { return e->dispatcher(e, effSetChunk, 0, (VstIntPtr)c.size(), c.data(), 0) == 1; }
    std::string display(int i)
    {
        char buf[256] = {};
        e->dispatcher(e, effGetParamDisplay, i, 0, buf, 0);
        return buf;
    }
};

// The plugin's extra state (after the framework's parameter list): "STZ1" | n | 2 slots | held[n] | heldV[n].
struct Extra { bool ok = false; bool slotValid[2] = {}; float slot[2][kNumParams] = {}; bool held[kNumParams] = {}; float heldV[kNumParams] = {}; };
static Extra parseExtra(const std::vector<char>& c)
{
    Extra x;
    size_t pos = 0;
    auto u32 = [&](uint32_t& v) { if (pos + 4 > c.size()) return false; std::memcpy(&v, c.data() + pos, 4); pos += 4; return true; };
    uint32_t magic, ver, np;
    if (!u32(magic) || !u32(ver) || !u32(np)) return x;
    for (uint32_t i = 0; i < np; ++i) { if (pos >= c.size()) return x; pos += 1 + (unsigned char)c[pos]; pos += ver >= 2 ? 8 : 4; }
    uint32_t extraLen;
    if (!u32(extraLen) || pos + extraLen > c.size()) return x;
    const char* d = c.data() + pos;
    uint32_t m2, n2;
    std::memcpy(&m2, d, 4); std::memcpy(&n2, d + 4, 4);
    if (m2 != 0x315A5453 || n2 != (uint32_t)kNumParams) return x;
    size_t p = 8;
    for (int k = 0; k < 2; ++k) { x.slotValid[k] = d[p] != 0; p += 1; std::memcpy(x.slot[k], d + p, 4 * kNumParams); p += 4 * kNumParams; }
    for (int i = 0; i < kNumParams; ++i) x.held[i] = d[p + i] != 0;
    p += kNumParams;
    std::memcpy(x.heldV, d + p, 4 * kNumParams);
    x.ok = true;
    return x;
}
static float knob(float v) { return v / 127.0f; }
static long asKnob(float norm) { return std::lround(norm * 127.0f); }

int main(int argc, char** argv)
{
    if (argc < 2) { std::printf("usage: plugin_e2e <stutterz.so>\n"); return 2; }
    void* h = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!h) { std::printf("dlopen: %s\n", dlerror()); return 2; }

    const int threadsBefore = threadCount();
    {
        Inst a(h);
        CHECK(a.e->numParams == kNumParams, "numParams %d", a.e->numParams);
        CHECK(threadCount() == threadsBefore, "the plugin started %d thread(s)", threadCount() - threadsBefore);
        CHECK(a.e->dispatcher(a.e, effCanDo, 0, 0, (void*)"receiveVstMidiEvent", 0) != 1, "still asks for MIDI");
        CHECK(a.block(20), "non-finite output");

        // --- screen values ---
        a.set(kSize, knob(0)); CHECK(a.display(kSize) == "1/16", "size display (the mock host plays at 100 BPM, so SIZE picks a note value) '%s'", a.display(kSize).c_str());
        a.set(kLevel, knob(64)); CHECK(a.display(kLevel) == "+0.0 dB", "level display '%s'", a.display(kLevel).c_str());
        a.set(kOctave, knob(64)); CHECK(a.display(kOctave) == "Off", "octave display '%s'", a.display(kOctave).c_str());
        a.set(kEQ, knob(64)); CHECK(a.display(kEQ) == "Flat", "eq display '%s'", a.display(kEQ).c_str());
        a.set(kSustain, knob(127)); CHECK(a.display(kSustain) == "Forever", "sustain display '%s'", a.display(kSustain).c_str());

        // --- preset toggle, the pedal's way ---
        a.set(kSize, knob(20)); a.set(kSensitivity, knob(90)); a.set(kDipSpread, 1.0f); a.block(2);
        a.set(kSaveL, 1.0f - a.get(kSaveL)); a.block(2);                   // one touch of SAVE L
        a.set(kSize, knob(110)); a.set(kSensitivity, knob(5)); a.set(kDipSpread, 0.0f); a.block(2);
        a.set(kPreset, 0.0f); a.block(2);                                  // toggle to L
        Extra x = parseExtra(a.chunk());
        CHECK(x.ok && x.slotValid[0] && !x.slotValid[1], "slots after SAVE L: ok %d L %d R %d", x.ok, x.slotValid[0], x.slotValid[1]);
        CHECK(x.ok && asKnob(x.slot[0][kSize]) == 20 && asKnob(x.slot[0][kSensitivity]) == 90, "slot L holds wow %ld hiss %ld",
              asKnob(x.slot[0][kSize]), asKnob(x.slot[0][kSensitivity]));
        CHECK(x.ok && x.held[kSize] && asKnob(x.heldV[kSize]) == 20 && x.held[kDipSpread], "recall L does not hold the slot");
        CHECK(asKnob(a.get(kSize)) == 110 && asKnob(a.get(kSensitivity)) == 5, "recall moved the controls (wow %ld)", asKnob(a.get(kSize)));
        CHECK(x.ok && !x.held[kGlitch] && !x.held[kFreeze] && !x.held[kPreset], "footswitches / the toggle must not be held");
        a.set(kSensitivity, knob(40)); a.block(2);                                // touching HISS takes it over
        x = parseExtra(a.chunk());
        CHECK(x.ok && !x.held[kSensitivity] && x.held[kSize], "touched HISS still held (%d), or WOW released (%d)", x.held[kSensitivity], x.held[kSize]);

        std::vector<char> saved = a.chunk();
        {
            Inst b(h);
            CHECK(b.load(saved), "chunk not accepted");
            b.block(2);
            Extra y = parseExtra(b.chunk());
            CHECK(y.ok && y.held[kSize] && asKnob(y.heldV[kSize]) == 20 && !y.held[kSensitivity], "hold lost in the chunk");
            CHECK(asKnob(b.get(kSize)) == 110, "loading moved WOW to %ld", asKnob(b.get(kSize)));
            b.set(kPreset, 0.5f); b.block(2);                              // LIVE releases everything
            y = parseExtra(b.chunk());
            bool any = false; for (bool hb : y.held) any = any || hb;
            CHECK(y.ok && !any, "LIVE left values held");
        }
        a.set(kPreset, 1.0f); a.block(2);                                  // R: empty slot, releases L's hold
        x = parseExtra(a.chunk());
        CHECK(x.ok && !x.held[kSize], "empty R slot kept L's hold");
        a.set(kPreset, 0.5f); a.block(2);

        // every error type, fade, animate, routing, ramping on everything, both ends: finite
        bool finite = true;
        for (int ty = 0; ty < 3; ++ty)
            for (int an = 0; an < 3; ++an)
            {
                a.set(kType, ty * 0.5f); a.set(kAnimate, an * 0.5f); a.set(kFade, (float)((ty + an) % 3) * 0.5f);
                a.set(kError, 1.0f); a.set(kOctave, an == 0 ? 0.0f : 1.0f); a.set(kTexture, an == 1 ? 0.0f : 1.0f);
                a.set(kErrRoute, (float)(ty) * 0.5f); a.set(kFxRoute, (float)(an) * 0.5f);
                a.set(kDipSize, 1.0f); a.set(kDipError, 1.0f); a.set(kDipSustain, 1.0f); a.set(kDipTexture, 1.0f); a.set(kDipOctave, 1.0f);
                a.set(kDipBounce, 1.0f); a.set(kRampSpeed, 1.0f); a.set(kDipSpread, 1.0f); a.set(kDipSidechain, 1.0f);
                a.set(kRetrigG, 1.0f - a.get(kRetrigG)); a.set(kTap, 1.0f - a.get(kTap));
                finite = a.block(60) && finite;
                a.set(kGlitchLock, 1.0f); a.set(kFreezeLock, (float)(an % 2));
                finite = a.block(60) && finite;
                a.set(kGlitchLock, 0.0f); a.set(kFreezeLock, 0.0f);
            }
        CHECK(finite, "non-finite output across modes");
        a.set(kExpActive, 1.0f); a.set(kExpression, 0.3f); finite = a.block(20) && finite;
        a.set(kGlitch, 0.0f); finite = a.block(20) && finite;
        CHECK(finite, "non-finite output with expression / bypass");
    }

    // --- stress: the overlaps the MPC allows (UI thread vs audio thread) ---
    {
        Inst a(h);
        a.set(kError, 1.0f); a.set(kSize, 0.3f); a.set(kDipError, 1.0f); a.set(kDipBounce, 1.0f); a.set(kBend, 1.0f); a.set(kBLeak, 1.0f); a.set(kBSkip, 1.0f);
        std::atomic<bool> stop{ false }, bad{ false };
        std::thread audio([&] {
            while (!stop.load()) if (!a.block()) bad.store(true);
        });
        std::mt19937 rng(7);
        std::vector<char> c = a.chunk();
        auto t0 = std::chrono::steady_clock::now();
        int ops = 0;
        while (std::chrono::steady_clock::now() - t0 < std::chrono::seconds(4))
        {
            const int op = (int)(rng() % 6);
            if (op == 0) { a.e->dispatcher(a.e, effMainsChanged, 0, 0, nullptr, 0); a.e->dispatcher(a.e, effMainsChanged, 0, 1, nullptr, 0); }
            else if (op == 1) a.e->dispatcher(a.e, effSetSampleRate, 0, 0, nullptr, (rng() % 2) ? 48000.0f : 44100.0f);
            else if (op == 2) c = a.chunk();
            else if (op == 3) a.load(c);
            else if (op == 4) a.set((int)(rng() % kNumParams), (float)(rng() % 1000) / 999.0f);
            else a.set(kPreset, (float)(rng() % 3) * 0.5f);
            ++ops;
        }
        stop.store(true);
        audio.join();
        CHECK(!bad.load(), "non-finite output under the stress test");
        std::printf("  stress: %d UI-thread operations against a running audio thread, output finite\n", ops);
    }

    CHECK(hostAutomate.load() == 0, "the plugin called audioMasterAutomate %d times", hostAutomate.load());
    CHECK(hostMidiOut.load() == 0, "the plugin sent MIDI %d times", hostMidiOut.load());
    if (fails) { std::printf("plugin_e2e: %d FAILED\n", fails); return 1; }
    std::printf("plugin_e2e: all passed (no host calls, no threads, pedal-style preset hold, stress)\n");
    return 0;
}
