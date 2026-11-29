#include "Tester.h"

namespace swtd::sync0p
{
    bool Tester::start (const Job& j, juce::String& error)
    {
        cancel();
        if (! engine.audioRunning() || ! engine.timeMap.ready())
        {
            error = "No audio input is running. Choose your audio interface under AUDIO first.";
            return false;
        }
        job = j;
        result = {};
        result.when = juce::Time::getCurrentTime();

        NoteTestSettings ns;
        ns.channel = job.setup.channel;
        ns.note = job.setup.note;
        notePlan = makeNoteTest (nowMs() + 150.0, ns, seed++);
        if (! engine.play (job.identifier, notePlan.messages, error))
            return false;
        phase = Phase::notes;
        startTimerHz (30);
        return true;
    }

    void Tester::cancel()
    {
        if (phase == Phase::idle) return;
        stopTimer();
        engine.abort();
        phase = Phase::idle;
    }

    float Tester::progress() const
    {
        const auto now = nowMs();
        auto frac = [now] (double a, double b) { return (float) juce::jlimit (0.0, 1.0, (now - a) / juce::jmax (1.0, b - a)); };
        if (phase == Phase::notes)
            return job.setup.clockTest ? 0.35f * frac (notePlan.quietFromMs, notePlan.endMs) : frac (notePlan.quietFromMs, notePlan.endMs);
        if (phase == Phase::clock) return 0.35f + 0.65f * frac (clockPlan.quietFromMs, clockPlan.endMs);
        return 0.0f;
    }

    juce::String Tester::status() const
    {
        const auto now = nowMs();
        if (phase == Phase::notes)
        {
            if (now < notePlan.quietToMs) return "Listening to the silence";
            int sent = 0, total = 0;
            for (const auto& m : notePlan.messages)
                if (m.isNoteOn()) { ++total; if (m.timeMs <= now) ++sent; }
            return "Test note " + juce::String (juce::jmax (1, sent)) + " / " + juce::String (total);
        }
        if (phase == Phase::clock)
        {
            if (now < clockPlan.startMs) return "Clock running, pattern starts soon";
            const int step = (int) ((now - clockPlan.startMs) / clockPlan.stepMs);
            const int bars = job.bars;
            return "Pattern on SYNC0P clock, bar " + juce::String (juce::jlimit (1, bars, step / 16 + 1)) + " / " + juce::String (bars);
        }
        return {};
    }

    std::vector<double> Tester::markers() const
    {
        std::vector<double> m;
        if (phase == Phase::notes)
            for (const auto& x : notePlan.messages) { if (x.isNoteOn()) m.push_back (x.timeMs); }
        else if (phase == Phase::clock)
            for (int n = 0; n < job.bars * 16; n += 4) m.push_back (clockPlan.startMs + n * clockPlan.stepMs);
        return m;
    }

    void Tester::timerCallback()
    {
        const double now = nowMs();
        if (phase == Phase::notes && now > notePlan.endMs + 120.0 && ! engine.isPlaying())
        {
            analyseNotes();
            if (job.setup.clockTest) startClock();
            else finish();
        }
        else if (phase == Phase::clock && now > clockPlan.endMs + 120.0 && ! engine.isPlaying())
        {
            analyseClock();
            finish();
        }
    }

    void Tester::startClock()
    {
        ClockTestSettings cs;
        cs.bpm = job.bpm;
        cs.bars = job.bars;
        clockPlan = makeClockTest (nowMs() + 200.0, cs);
        juce::String error;
        if (! engine.play (job.identifier, clockPlan.messages, error))
        {
            result.problem = error;
            finish();
            return;
        }
        phase = Phase::clock;
    }

    void Tester::analyseNotes()
    {
        const auto sent = engine.sentTimes();
        std::vector<double> ons;
        for (size_t i = 0; i < notePlan.messages.size() && i < sent.size(); ++i)
            if (notePlan.messages[i].isNoteOn() && sent[i] > 0) ons.push_back (sent[i]);

        std::vector<float> audio;
        double first = 0;
        result.hasNotes = true;
        if (ons.empty() || ! engine.capture (notePlan.quietFromMs, notePlan.endMs + 100.0, audio, first))
        {
            result.problem = "The recording did not come through. Is the audio interface still running?";
            result.notes = makeStats ({}, (int) ons.size());
            return;
        }
        const Signal sig { audio.data(), audio.size(), engine.timeMap.sampleRate(), first };
        const double noise = rms (sig, notePlan.quietFromMs, notePlan.quietToMs);
        const auto hits = measureNotes (sig, ons, noise);
        std::vector<double> lat;
        for (const auto& h : hits)
        {
            lat.push_back (h.latencyMs >= 0 ? h.latencyMs : std::numeric_limits<double>::quiet_NaN());
            result.level = juce::jmax (result.level, h.level);
        }
        result.notes = makeStats (lat, (int) ons.size());

        if (result.notes.hits == 0)
            result.problem = noise > 0.05 ? "The input is very noisy, the test notes were not found. Turn down other sound sources."
                           : "No sound came back. Check the cable into the interface, the MIDI channel ("
                             + juce::String (job.setup.channel) + ") and the volume of " + job.name + ".";
        else if (rate (result.notes) == Quality::unreliable)
            result.problem = "Only " + juce::String (result.notes.hits) + " of " + juce::String (result.notes.expected)
                           + " notes were heard. A short, punchy sound (no reverb, no delay) measures best.";
    }

    void Tester::analyseClock()
    {
        const auto sent = engine.sentTimes();
        // Grid from the tick that really went out right after Start.
        double gridStart = clockPlan.startMs;
        int ticks = 0;
        for (size_t i = 0; i < clockPlan.messages.size() && i < sent.size(); ++i)
            if (clockPlan.messages[i].isClock())
            {
                if (ticks == clockPlan.startTickIndex && sent[i] > 0) { gridStart = sent[i]; break; }
                ++ticks;
            }

        result.hasClock = true;
        std::vector<float> audio;
        double first = 0;
        if (! engine.capture (clockPlan.quietFromMs, clockPlan.endMs, audio, first))
        {
            result.clock = makeStats ({}, job.bars);
            return;
        }
        const Signal sig { audio.data(), audio.size(), engine.timeMap.sampleRate(), first };
        const double noise = rms (sig, clockPlan.quietFromMs, clockPlan.quietToMs);
        const auto onsets = detectOnsets (sig, gridStart - 20.0, clockPlan.endMs, noise);
        const auto offs = gridOffsets (onsets, gridStart, clockPlan.stepMs, job.bars * 16);
        result.clock = makeStats (offs, job.bars);
        result.level = juce::jmax (result.level, (float) peak (sig, gridStart, clockPlan.endMs));

        if (! result.clock.valid())
        {
            const juce::String p = "Nothing played on the clock. Does " + job.name + " have a pattern with hits on the beat, "
                                   "and is it set to follow external MIDI clock? (The note result is still used.)";
            result.problem = result.problem.isEmpty() ? p : result.problem + " " + p;
        }
    }

    void Tester::finish()
    {
        stopTimer();
        phase = Phase::idle;
        if (onFinished) onFinished (job.name, result);
    }
}
