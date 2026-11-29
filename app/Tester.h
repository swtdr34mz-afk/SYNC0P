#pragma once
// Runs the measurement of one device: test notes, then (optionally) its pattern on our clock.
// Lives on the message thread; the timing itself happens in the Engine.

#include <juce_events/juce_events.h>

#include "Engine.h"
#include "Model.h"

namespace swtd::sync0p
{
    class Tester : private juce::Timer
    {
    public:
        explicit Tester (Engine& e) : engine (e) {}
        ~Tester() override { stopTimer(); }

        enum class Phase { idle, notes, clock };

        struct Job
        {
            juce::String name, identifier;
            DeviceSetup setup;
            double bpm = 120.0;
            int bars = 4;
        };

        bool start (const Job&, juce::String& error);
        void cancel();

        bool busy() const { return phase != Phase::idle; }
        Phase getPhase() const { return phase; }
        const juce::String& deviceName() const { return job.name; }
        float progress() const;
        juce::String status() const;

        // Note-on and clock-step times of the running test, for the scope markers.
        std::vector<double> markers() const;

        std::function<void (const juce::String& name, const DeviceResult&)> onFinished;
        std::function<void (const juce::String& message)> onProblem;

    private:
        void timerCallback() override;
        void startClock();
        void analyseNotes();
        void analyseClock();
        void finish();

        Engine& engine;
        Job job;
        Phase phase = Phase::idle;
        NoteTestPlan notePlan;
        ClockTestPlan clockPlan;
        DeviceResult result;
        uint32_t seed = 1;
    };
}
