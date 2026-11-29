#pragma once
// SYNC0P core: plain C++, no JUCE.
// Everything that turns "MIDI went out at time X" and "audio came back" into milliseconds:
// test schedules, onset detection, latency and jitter statistics, clock grid analysis,
// and the clock offsets that BR41NROD needs.
//
// All times are in milliseconds on one clock (the app uses the high-resolution system timer).

#include <atomic>
#include <cstdint>
#include <cstddef>
#include <vector>

namespace swtd::sync0p
{
    // ---- Messages --------------------------------------------------------------------------

    struct TimedMessage
    {
        double timeMs = 0.0;
        uint8_t bytes[3] {};
        int size = 0;

        static TimedMessage make (double t, uint8_t a)                       { TimedMessage m; m.timeMs = t; m.bytes[0] = a; m.size = 1; return m; }
        static TimedMessage make (double t, uint8_t a, uint8_t b, uint8_t c) { TimedMessage m; m.timeMs = t; m.bytes[0] = a; m.bytes[1] = b; m.bytes[2] = c; m.size = 3; return m; }
        bool isNoteOn() const noexcept { return size == 3 && (bytes[0] & 0xF0) == 0x90 && bytes[2] > 0; }
        bool isClock() const noexcept  { return size == 1 && bytes[0] == 0xF8; }
    };

    // ---- Test plans ------------------------------------------------------------------------

    struct NoteTestSettings
    {
        int channel = 1;          // 1..16
        int note = 60;
        int velocity = 127;
        int count = 12;
        double periodMs = 340.0;  // average distance between test notes
        double gateMs = 60.0;
        double randomMs = 40.0;   // random extra spacing so nothing locks to a pattern
    };

    struct NoteTestPlan
    {
        std::vector<TimedMessage> messages;   // note on/off, sorted by time
        double quietFromMs = 0, quietToMs = 0; // silence before the first note: noise floor
        double endMs = 0;                      // when the last sound should have died away
    };

    NoteTestPlan makeNoteTest (double startMs, const NoteTestSettings&, uint32_t seed = 1);

    struct ClockTestSettings
    {
        double bpm = 120.0;
        double prerollMs = 2000.0;  // clock only, so the device can lock on to the tempo
        int bars = 4;               // 4/4 bars that play after Start
    };

    struct ClockTestPlan
    {
        std::vector<TimedMessage> messages;   // song position 0, clock ticks, Start, Stop
        double quietFromMs = 0, quietToMs = 0;
        double startMs = 0;                   // the first tick after Start: step 1 of the pattern
        double stepMs = 0;                    // one 16th
        double endMs = 0;
        int startTickIndex = 0;               // index (among clock ticks) of the first tick after Start
    };

    ClockTestPlan makeClockTest (double startMs, const ClockTestSettings&);

    // ---- Audio -----------------------------------------------------------------------------

    // A piece of recorded audio. Sample i was captured at startMs + i * 1000 / sampleRate.
    struct Signal
    {
        const float* data = nullptr;
        size_t size = 0;
        double sampleRate = 48000.0;
        double startMs = 0.0;

        double timeOf (double sample) const noexcept { return startMs + sample * 1000.0 / sampleRate; }
        long long indexOf (double ms) const noexcept { return (long long) ((ms - startMs) * sampleRate / 1000.0); }
    };

    // RMS of the signal between two times (clamped to the signal). 0 if empty.
    double rms (const Signal&, double fromMs, double toMs);
    double peak (const Signal&, double fromMs, double toMs);

    struct NoteHit
    {
        double sentMs = 0;
        double latencyMs = -1;   // < 0: nothing heard
        float level = 0;         // peak of the hit, linear
    };

    // For each note-on time: when did the sound start? noiseRms comes from the quiet part.
    // The search window for each note ends at the next note (at most maxLatencyMs after it).
    std::vector<NoteHit> measureNotes (const Signal&, const std::vector<double>& noteOnMs, double noiseRms,
                                       double maxLatencyMs = 160.0);

    // Onsets in a continuous recording (a pattern playing). Refractory time between hits.
    std::vector<double> detectOnsets (const Signal&, double fromMs, double toMs, double noiseRms,
                                      double refractoryMs = 45.0);

    // Distance of every onset to the 16th grid that starts at gridStartMs. Onsets that are
    // not close to a step (fills, swing, noise) are dropped.
    std::vector<double> gridOffsets (const std::vector<double>& onsetsMs, double gridStartMs, double stepMs,
                                     int steps, double earliestMs = -15.0, double latestMs = 90.0);

    // ---- Statistics ------------------------------------------------------------------------

    struct Stats
    {
        int expected = 0;          // how many hits there should have been
        int hits = 0;              // values used
        int outliers = 0;          // values dropped as clearly wrong
        double latencyMs = 0;      // median: robust "how late"
        double meanMs = 0;
        double jitterMs = 0;       // standard deviation: how much it wobbles
        double minMs = 0, maxMs = 0;
        std::vector<double> values; // the values used, in the order measured

        bool valid() const noexcept { return hits >= 3; }
        double spreadMs() const noexcept { return maxMs - minMs; }
    };

    // Median, then drops values far away from it (more than max(2 ms, 5 x MAD)).
    Stats makeStats (const std::vector<double>& values, int expected);

    enum class Quality { none, good, wobbly, unreliable };
    Quality rate (const Stats&);

    // ---- Offsets for BR41NROD --------------------------------------------------------------

    // BR41NROD shifts a device's clock by its offset: negative = clock goes out earlier.
    // A device that sounds L ms later than the fastest one gets -L. NaN latency (= not measured)
    // gives 0. Values are rounded to 0.1 ms and limited to what BR41NROD accepts.
    constexpr double maxOffsetMs = 50.0;
    std::vector<double> clockOffsets (const std::vector<double>& latenciesMs);
    double roundTenth (double ms);

    // ---- Audio time --------------------------------------------------------------------------

    // Maps sample positions of an audio stream to system time. Every audio callback reports
    // when it ran and how many samples had arrived by then. Callbacks only ever run late,
    // never early, so the smallest (time - samples) over the last few seconds is the most
    // accurate mapping. Single writer (audio thread); read() is safe from any thread.
    class TimeMap
    {
    public:
        void reset (double sampleRate);
        void addBlock (double callbackMs, int64_t samplesSoFar) noexcept;   // audio thread
        // System time at which sample index s arrived at the input.
        double timeOfSample (int64_t s) const noexcept;
        double sampleRate() const noexcept { return rate; }
        bool ready() const noexcept;

    private:
        static constexpr int window = 512;
        double rate = 48000.0;
        double values[window] {};
        int count = 0, pos = 0;
        std::atomic<double> published { 0.0 };   // system time of sample 0
        std::atomic<bool> isReady { false };
    };
}
