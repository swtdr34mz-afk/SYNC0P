// SYNC0P core tests: synthetic devices with known latency and jitter must be measured back
// within a fraction of a millisecond.

#include "AudioRing.h"
#include "Measure.h"

#include <cmath>
#include <cstdio>
#include <random>

using namespace swtd::sync0p;

static int failures = 0;
#define CHECK(cond) do { if (! (cond)) { ++failures; std::printf ("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define NEAR(a, b, tol) do { const double _a = (a), _b = (b); if (! (std::abs (_a - _b) <= (tol))) { ++failures; \
    std::printf ("FAIL %s:%d  %s = %.4f, expected %.4f +- %.4f\n", __FILE__, __LINE__, #a, _a, _b, (double) (tol)); } } while (0)

constexpr double kPi = 3.14159265358979323846;

struct Synth
{
    double rate = 48000.0, startMs = 0.0;
    std::vector<float> data;
    std::mt19937 rng { 7 };

    Synth (double lengthMs, double noise)
    {
        data.resize ((size_t) (lengthMs * rate / 1000.0));
        std::normal_distribution<float> n (0.0f, (float) noise);
        for (auto& x : data) x = n (rng);
    }

    // A hit: sine with a fast decay (and optionally a long tail), starting exactly at t.
    void hit (double t, double freq, double amp, double decayMs, double tailMs = 0, double tailAmp = 0)
    {
        const double s0 = (t - startMs) * rate / 1000.0;
        const auto first = (size_t) std::ceil (s0);
        for (size_t i = first; i < data.size(); ++i)
        {
            const double dt = ((double) i - s0) / rate * 1000.0;   // ms since the onset
            if (dt > 6.0 * std::max (decayMs, tailMs)) break;
            double env = amp * std::exp (-dt / decayMs);
            if (tailMs > 0) env += tailAmp * std::exp (-dt / tailMs);
            data[i] += (float) (env * std::sin (2.0 * kPi * freq * dt / 1000.0));
        }
    }

    Signal signal() const { return { data.data(), data.size(), rate, startMs }; }
};

static void noteTest()
{
    NoteTestSettings ns;
    auto plan = makeNoteTest (0.0, ns, 3);
    std::vector<double> ons;
    for (auto& m : plan.messages) if (m.isNoteOn()) ons.push_back (m.timeMs);
    CHECK ((int) ons.size() == ns.count);
    CHECK (plan.endMs > ons.back());

    const double latency = 6.4, jitter = 0.5;
    Synth s (plan.endMs + 200, 0.001);
    std::normal_distribution<double> j (0.0, jitter);
    std::vector<double> truth;
    for (double t : ons) { const double d = latency + j (s.rng); truth.push_back (d); s.hit (t + d, 900.0, 0.5, 25.0); }

    const double noise = rms (s.signal(), plan.quietFromMs, plan.quietToMs);
    NEAR (noise, 0.001, 0.0003);
    auto hits = measureNotes (s.signal(), ons, noise);
    CHECK (hits.size() == ons.size());
    std::vector<double> lat;
    double worst = 0;
    for (size_t i = 0; i < hits.size(); ++i)
    {
        CHECK (hits[i].latencyMs >= 0);
        lat.push_back (hits[i].latencyMs);
        worst = std::max (worst, std::abs (hits[i].latencyMs - truth[i]));
    }
    CHECK (worst < 0.1);   // every single hit within 0.1 ms
    auto st = makeStats (lat, (int) ons.size());
    CHECK (st.valid());
    NEAR (st.latencyMs, latency, 0.35);
    NEAR (st.jitterMs, jitter, 0.3);
    CHECK (rate (st) == Quality::good);
}

static void kickAndTail()
{
    // A 50 Hz kick with a long ringing tail from the previous hit: still within ~1 ms.
    NoteTestSettings ns;
    ns.count = 10;
    auto plan = makeNoteTest (0.0, ns, 9);
    std::vector<double> ons;
    for (auto& m : plan.messages) if (m.isNoteOn()) ons.push_back (m.timeMs);
    Synth s (plan.endMs + 400, 0.0005);
    for (double t : ons) s.hit (t + 12.0, 50.0, 0.8, 60.0, 700.0, 0.12);
    auto hits = measureNotes (s.signal(), ons, rms (s.signal(), plan.quietFromMs, plan.quietToMs));
    std::vector<double> lat;
    for (auto& h : hits) lat.push_back (h.latencyMs);
    auto st = makeStats (lat, (int) ons.size());
    CHECK (st.hits >= 9);
    NEAR (st.latencyMs, 12.0, 1.0);
    CHECK (st.jitterMs < 0.3);
}

static void silence()
{
    NoteTestSettings ns;
    auto plan = makeNoteTest (0.0, ns);
    std::vector<double> ons;
    for (auto& m : plan.messages) if (m.isNoteOn()) ons.push_back (m.timeMs);
    Synth s (plan.endMs + 100, 0.002);
    auto hits = measureNotes (s.signal(), ons, rms (s.signal(), plan.quietFromMs, plan.quietToMs));
    int heard = 0;
    for (auto& h : hits) heard += h.latencyMs >= 0 ? 1 : 0;
    CHECK (heard == 0);
    std::vector<double> lat;
    for (auto& h : hits) lat.push_back (h.latencyMs >= 0 ? h.latencyMs : NAN);
    CHECK (rate (makeStats (lat, (int) hits.size())) == Quality::none);
}

static void clockTest()
{
    ClockTestSettings cs;
    cs.bpm = 120.0;
    auto plan = makeClockTest (0.0, cs);
    NEAR (plan.stepMs, 125.0, 1e-9);
    int ticks = 0, starts = 0;
    double firstAfterStart = -1;
    bool started = false;
    for (auto& m : plan.messages)
    {
        if (m.isClock()) { ++ticks; if (started && firstAfterStart < 0) firstAfterStart = m.timeMs; }
        if (m.size == 1 && m.bytes[0] == 0xFA) { ++starts; started = true; }
    }
    CHECK (starts == 1);
    NEAR (firstAfterStart, plan.startMs, 1e-9);
    CHECK (ticks == plan.startTickIndex + cs.bars * 96 + 24);

    // Kick on every quarter, hat on every 8th, 7 ms late, 1 ms wobble.
    Synth s (plan.endMs + 200, 0.001);
    std::normal_distribution<double> j (0.0, 1.0);
    const int steps = cs.bars * 16;
    for (int n = 0; n < steps; n += 2)
    {
        const double t = plan.startMs + n * plan.stepMs + 7.0 + j (s.rng);
        if (n % 4 == 0) s.hit (t, 55.0, 0.8, 50.0);
        else s.hit (t, 6000.0, 0.3, 8.0);
    }
    const double noise = rms (s.signal(), plan.quietFromMs, plan.quietToMs);
    auto onsets = detectOnsets (s.signal(), plan.startMs - 30.0, plan.endMs, noise);
    CHECK ((int) onsets.size() >= steps / 2 - 2);
    auto offs = gridOffsets (onsets, plan.startMs, plan.stepMs, steps);
    auto st = makeStats (offs, steps / 2);
    CHECK (st.valid());
    NEAR (st.latencyMs, 7.3, 0.8);   // the 55 Hz kick adds a few tenths
    NEAR (st.jitterMs, 1.0, 0.45);
    CHECK (rate (st) != Quality::none);
}

static void offsets()
{
    auto o = clockOffsets ({ 3.0, 11.27, NAN, 3.0, 80.0 });
    NEAR (o[0], 0.0, 1e-12);
    NEAR (o[1], -8.3, 1e-12);
    NEAR (o[2], 0.0, 1e-12);
    NEAR (o[3], 0.0, 1e-12);
    NEAR (o[4], -50.0, 1e-12);   // limited to what BR41NROD accepts
    CHECK (! std::signbit (o[0]));
}

static void timeMap()
{
    TimeMap tm;
    tm.reset (48000.0);
    std::mt19937 rng (5);
    std::exponential_distribution<double> late (1.0 / 1.5);   // callbacks run up to a few ms late
    const double t0 = 1000.0;
    int64_t samples = 0;
    for (int b = 0; b < 2000; ++b)
    {
        samples += 256;
        const double ideal = t0 + samples * 1000.0 / 48000.0;
        tm.addBlock (ideal + 0.2 + late (rng), samples);
    }
    CHECK (tm.ready());
    NEAR (tm.timeOfSample (0), t0 + 0.2, 0.05);
}

static void ring()
{
    AudioRing r (2048);
    std::vector<float> block (500);
    for (int b = 0; b < 3; ++b)
    {
        for (int i = 0; i < 500; ++i) block[(size_t) i] = (float) (b * 500 + i);
        r.write (block.data(), 500);
    }
    std::vector<float> out (300);
    CHECK (r.read (1000, 300, out.data()));
    CHECK (out[0] == 1000.0f && out[299] == 1299.0f);
    CHECK (! r.read (1400, 200, out.data()));   // not recorded yet
    for (int b = 3; b < 8; ++b) r.write (block.data(), 500);
    CHECK (! r.read (0, 10, out.data()));       // overwritten
}

int main()
{
    noteTest();
    kickAndTail();
    silence();
    clockTest();
    offsets();
    timeMap();
    ring();
    if (failures == 0) std::printf ("All SYNC0P core tests passed\n");
    return failures == 0 ? 0 : 1;
}
