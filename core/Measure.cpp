#include "Measure.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace swtd::sync0p
{
    // ---- Test plans ------------------------------------------------------------------------

    NoteTestPlan makeNoteTest (double startMs, const NoteTestSettings& s, uint32_t seed)
    {
        NoteTestPlan p;
        p.quietFromMs = startMs;
        p.quietToMs = startMs + 400.0;
        const uint8_t on = (uint8_t) (0x90 | ((std::clamp (s.channel, 1, 16) - 1) & 0x0F));
        const uint8_t off = (uint8_t) (0x80 | ((std::clamp (s.channel, 1, 16) - 1) & 0x0F));
        const auto note = (uint8_t) std::clamp (s.note, 0, 127);
        const auto vel = (uint8_t) std::clamp (s.velocity, 1, 127);

        uint32_t r = seed * 2654435761u + 12345u;
        double t = p.quietToMs + 60.0;
        for (int i = 0; i < s.count; ++i)
        {
            p.messages.push_back (TimedMessage::make (t, on, note, vel));
            p.messages.push_back (TimedMessage::make (t + s.gateMs, off, note, 0));
            r = r * 1664525u + 1013904223u;
            t += s.periodMs + s.randomMs * (double) (r >> 8) / (double) (1u << 24);
        }
        p.endMs = t + 120.0;
        std::stable_sort (p.messages.begin(), p.messages.end(), [] (const auto& a, const auto& b) { return a.timeMs < b.timeMs; });
        return p;
    }

    ClockTestPlan makeClockTest (double startMs, const ClockTestSettings& s)
    {
        ClockTestPlan p;
        const double bpm = std::clamp (s.bpm, 30.0, 300.0);
        const double tick = 60000.0 / (bpm * 24.0);
        p.stepMs = tick * 6.0;
        p.quietFromMs = startMs + 50.0;
        p.quietToMs = startMs + 450.0;

        p.messages.push_back (TimedMessage::make (startMs, 0xFC));             // Stop, in case it was running
        p.messages.push_back (TimedMessage::make (startMs + 2.0, 0xF2, 0, 0)); // Song position: the beginning

        const double firstTick = startMs + 20.0;
        const int prerollTicks = std::max (24, (int) std::ceil (s.prerollMs / tick / 24.0) * 24);
        const int playTicks = std::max (1, s.bars) * 96 + 24;   // one more beat so the last step can ring

        p.startTickIndex = prerollTicks;
        p.startMs = firstTick + prerollTicks * tick;
        for (int i = 0; i < prerollTicks + playTicks; ++i)
        {
            const double t = firstTick + i * tick;
            if (i == prerollTicks)
                p.messages.push_back (TimedMessage::make (t - 1.0, 0xFA));  // Start: the next tick is step 1
            p.messages.push_back (TimedMessage::make (t, 0xF8));
        }
        const double stopAt = firstTick + (prerollTicks + playTicks) * tick;
        p.messages.push_back (TimedMessage::make (stopAt, 0xFC));
        p.endMs = stopAt + 300.0;
        std::stable_sort (p.messages.begin(), p.messages.end(), [] (const auto& a, const auto& b) { return a.timeMs < b.timeMs; });
        return p;
    }

    // ---- Audio -----------------------------------------------------------------------------

    namespace
    {
        struct Range { long long from = 0, to = 0; bool empty() const { return to <= from; } };

        Range clampRange (const Signal& s, double fromMs, double toMs)
        {
            Range r { s.indexOf (fromMs), s.indexOf (toMs) };
            r.from = std::clamp (r.from, 0LL, (long long) s.size);
            r.to = std::clamp (r.to, 0LL, (long long) s.size);
            return r;
        }

        // First sample at or after 'from' whose level reaches thr, with linear interpolation
        // between the two samples around the crossing. -1 if none before 'to'.
        double firstCrossing (const Signal& s, long long from, long long to, double thr)
        {
            for (long long i = std::max (from, 0LL); i < to; ++i)
            {
                const double a = std::abs ((double) s.data[i]);
                if (a < thr) continue;
                if (i == 0 || i == from) return (double) i;
                const double b = std::abs ((double) s.data[i - 1]);
                const double frac = a > b ? std::clamp ((thr - b) / (a - b), 0.0, 1.0) : 1.0;
                return (double) (i - 1) + frac;
            }
            return -1.0;
        }
    }

    double rms (const Signal& s, double fromMs, double toMs)
    {
        const auto r = clampRange (s, fromMs, toMs);
        if (r.empty() || s.data == nullptr) return 0.0;
        double sum = 0.0;
        for (long long i = r.from; i < r.to; ++i) sum += (double) s.data[i] * (double) s.data[i];
        return std::sqrt (sum / (double) (r.to - r.from));
    }

    double peak (const Signal& s, double fromMs, double toMs)
    {
        const auto r = clampRange (s, fromMs, toMs);
        double p = 0.0;
        if (s.data == nullptr) return p;
        for (long long i = r.from; i < r.to; ++i) p = std::max (p, (double) std::abs (s.data[i]));
        return p;
    }

    std::vector<NoteHit> measureNotes (const Signal& s, const std::vector<double>& noteOn, double noiseRms, double maxLatencyMs)
    {
        std::vector<NoteHit> hits;
        hits.reserve (noteOn.size());
        const double floorLevel = std::max (noiseRms, 1.0e-5);

        for (size_t k = 0; k < noteOn.size(); ++k)
        {
            NoteHit h;
            h.sentMs = noteOn[k];
            double end = noteOn[k] + maxLatencyMs;
            if (k + 1 < noteOn.size()) end = std::min (end, noteOn[k + 1] - 2.0);

            const auto r = clampRange (s, noteOn[k] - 1.0, end);
            const double p = peak (s, noteOn[k] - 1.0, end);
            h.level = (float) p;
            if (! r.empty() && p >= floorLevel * 6.0 && p >= 3.0e-4)
            {
                // What is still ringing from the previous note right before this one.
                const double before = peak (s, noteOn[k] - 6.0, noteOn[k] - 0.5);
                const double thr = std::max ({ floorLevel * 5.0, p * 0.08, before * 1.25 });
                if (thr < p)
                {
                    const double idx = firstCrossing (s, r.from, r.to, thr);
                    if (idx >= 0.0) h.latencyMs = s.timeOf (idx) - noteOn[k];
                }
            }
            hits.push_back (h);
        }
        return hits;
    }

    std::vector<double> detectOnsets (const Signal& s, double fromMs, double toMs, double noiseRms, double refractoryMs)
    {
        std::vector<double> out;
        const auto r = clampRange (s, fromMs, toMs);
        if (r.empty() || s.data == nullptr) return out;

        const long long frame = std::max (8LL, (long long) std::llround (s.sampleRate / 2000.0));   // 0.5 ms
        const long long frames = (r.to - r.from) / frame;
        if (frames < 4) return out;
        std::vector<float> fp ((size_t) frames, 0.0f);
        float global = 0.0f;
        for (long long f = 0; f < frames; ++f)
        {
            float m = 0.0f;
            const long long a = r.from + f * frame;
            for (long long i = a; i < a + frame; ++i) m = std::max (m, std::abs (s.data[i]));
            fp[(size_t) f] = m;
            global = std::max (global, m);
        }

        const double floorLevel = std::max (noiseRms, 1.0e-5);
        const int history = 30;                                   // 15 ms
        const long long refractory = (long long) (refractoryMs * 2.0);
        long long last = -refractory - 1;

        for (long long f = 1; f < frames; ++f)
        {
            float prev = 0.0f;
            for (long long j = std::max (0LL, f - history); j < f; ++j) prev = std::max (prev, fp[(size_t) j]);
            const double v = fp[(size_t) f];
            if (v < floorLevel * 6.0 || v < global * 0.04 || v < prev * 2.0 || f - last <= refractory) continue;

            float local = 0.0f;
            for (long long j = f; j < std::min (frames, f + 20); ++j) local = std::max (local, fp[(size_t) j]);
            const double thr = std::max ({ floorLevel * 5.0, (double) local * 0.08, (double) prev * 1.25 });
            const long long a = r.from + (f - 1) * frame, b = r.from + (f + 1) * frame;
            const double idx = firstCrossing (s, a, b, thr);
            if (idx < 0.0) continue;
            out.push_back (s.timeOf (idx));
            last = f;
        }
        return out;
    }

    std::vector<double> gridOffsets (const std::vector<double>& onsets, double gridStart, double step, int steps,
                                     double earliest, double latest)
    {
        std::vector<double> out;
        if (step <= 0.0) return out;
        for (double o : onsets)
        {
            const double rel = o - gridStart - earliest;
            if (rel < 0.0) continue;
            const auto n = (long long) std::floor (rel / step);
            if (n < 0 || n >= steps) continue;
            const double d = o - (gridStart + (double) n * step);
            if (d >= earliest && d <= latest) out.push_back (d);
        }
        return out;
    }

    // ---- Statistics ------------------------------------------------------------------------

    namespace
    {
        double median (std::vector<double> v)
        {
            if (v.empty()) return 0.0;
            std::sort (v.begin(), v.end());
            const size_t n = v.size();
            return n % 2 ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2]);
        }
    }

    Stats makeStats (const std::vector<double>& values, int expected)
    {
        Stats st;
        st.expected = expected;
        std::vector<double> v;
        for (double x : values) if (std::isfinite (x)) v.push_back (x);
        if (v.empty()) return st;

        const double m = median (v);
        std::vector<double> dev;
        for (double x : v) dev.push_back (std::abs (x - m));
        const double tol = std::max (2.0, 5.0 * 1.4826 * median (dev));

        for (double x : v)
            if (std::abs (x - m) <= tol) st.values.push_back (x);
        st.outliers = (int) (v.size() - st.values.size());
        st.hits = (int) st.values.size();
        if (st.values.empty()) return st;

        st.latencyMs = median (st.values);
        double sum = 0.0;
        for (double x : st.values) sum += x;
        st.meanMs = sum / st.hits;
        double sq = 0.0;
        for (double x : st.values) sq += (x - st.meanMs) * (x - st.meanMs);
        st.jitterMs = st.hits > 1 ? std::sqrt (sq / (st.hits - 1)) : 0.0;
        const auto [lo, hi] = std::minmax_element (st.values.begin(), st.values.end());
        st.minMs = *lo;
        st.maxMs = *hi;
        return st;
    }

    Quality rate (const Stats& s)
    {
        if (! s.valid()) return Quality::none;
        if (s.expected > 0 && s.hits < (int) std::ceil (s.expected * 0.6)) return Quality::unreliable;
        if (s.jitterMs > 1.0) return Quality::wobbly;
        return Quality::good;
    }

    // ---- Offsets ---------------------------------------------------------------------------

    double roundTenth (double ms)
    {
        const double r = std::round (ms * 10.0) / 10.0;
        return r == 0.0 ? 0.0 : r;   // no "-0.0"
    }

    std::vector<double> clockOffsets (const std::vector<double>& lat)
    {
        double fastest = std::numeric_limits<double>::infinity();
        for (double l : lat) if (std::isfinite (l)) fastest = std::min (fastest, l);
        std::vector<double> out;
        for (double l : lat)
            out.push_back (std::isfinite (l) ? roundTenth (std::clamp (-(l - fastest), -maxOffsetMs, maxOffsetMs)) : 0.0);
        return out;
    }

    // ---- Audio time --------------------------------------------------------------------------

    void TimeMap::reset (double sr)
    {
        rate = sr > 0 ? sr : 48000.0;
        count = pos = 0;
        isReady.store (false);
    }

    void TimeMap::addBlock (double callbackMs, int64_t samplesSoFar) noexcept
    {
        values[pos] = callbackMs - (double) samplesSoFar * 1000.0 / rate;
        pos = (pos + 1) % window;
        if (count < window) ++count;
        double m = values[0];
        for (int i = 1; i < count; ++i) m = std::min (m, values[i]);
        published.store (m);
        if (count >= 8) isReady.store (true);
    }

    double TimeMap::timeOfSample (int64_t s) const noexcept
    {
        return published.load() + (double) s * 1000.0 / rate;
    }

    bool TimeMap::ready() const noexcept { return isReady.load(); }
}
