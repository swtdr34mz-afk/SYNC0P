#pragma once
// Audio in, MIDI out, one clock for both.
//
// The audio input is recorded into a long ring buffer; every audio callback also tells the
// TimeMap when it ran, so any recorded sample can be given a system time. A high-priority
// thread sends the test MIDI exactly on schedule and notes when each message really went out.

#include <juce_audio_devices/juce_audio_devices.h>

#include "AudioRing.h"
#include "Measure.h"

#include <atomic>
#include <map>
#include <memory>
#include <mutex>

namespace swtd::sync0p
{
    double nowMs();

    class Simulator;

    class Engine : private juce::AudioIODeviceCallback
    {
    public:
        Engine();
        ~Engine() override;

        // ---- Audio input ------------------------------------------------------------------
        juce::AudioDeviceManager deviceManager;
        void startAudio (const juce::XmlElement* savedState);
        std::unique_ptr<juce::XmlElement> saveAudioState() const { return deviceManager.createStateXml(); }

        juce::String inputDeviceName() const;
        juce::StringArray activeInputNames() const;    // names of the channels that are switched on
        void setInputChoice (int c) { inputChoice.store (c); }   // -1 = all active inputs summed
        int getInputChoice() const { return inputChoice.load(); }
        juce::String inputChoiceName() const;
        bool audioRunning() const;
        double sampleRate() const;
        int bufferSize() const;
        double reportedInputLatencyMs() const;

        float takePeak();                               // peak since the last call (UI meter)
        bool clipped() const { return clipTime.load() > nowMs() - 1500.0; }

        AudioRing ring;
        TimeMap timeMap;

        // Recorded audio between two system times. False if it is not (or no longer) in the buffer.
        bool capture (double fromMs, double toMs, std::vector<float>& out, double& firstSampleMs) const;
        // The last 'ms' milliseconds, for the scope.
        bool latest (double ms, std::vector<float>& out, double& firstSampleMs) const;

        // ---- MIDI outputs -----------------------------------------------------------------
        struct Output { juce::String name, identifier; bool simulated = false; };
        std::vector<Output> outputs() const;
        void refreshOutputs();

        // Sends the messages at their times to one output. Returns false (with a reason) if the
        // port cannot be opened. Only one job runs at a time; a new one replaces the old one.
        bool play (const juce::String& identifier, std::vector<TimedMessage> messages, juce::String& error);
        bool isPlaying() const { return playing.load(); }
        // Actual send times of the current/last job (same order as the messages; < 0 = not sent yet).
        std::vector<double> sentTimes() const;
        // Stops the job, then sends Stop and all notes off on all channels of that port.
        void abort();
        int sentCount() const { return sentSoFar.load(); }

        bool isDemo() const { return simulator != nullptr; }

    private:
        void audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                               int numSamples, const juce::AudioIODeviceCallbackContext&) override;
        void audioDeviceAboutToStart (juce::AudioIODevice*) override;
        void audioDeviceStopped() override;

        friend class Simulator;
        void feedAudio (const float* mono, int n, double callbackMs);   // audio thread or simulator

        std::atomic<int> inputChoice { -1 };
        std::atomic<float> peakHold { 0.0f };
        std::atomic<double> clipTime { -1.0e9 };
        std::atomic<bool> running { false };
        int64_t samplesSoFar = 0;
        std::vector<float> mixBuffer;

        class Sender;
        std::unique_ptr<Sender> sender;
        std::atomic<bool> playing { false };
        std::atomic<int> sentSoFar { 0 };

        mutable std::mutex portsLock;
        std::vector<Output> outs;
        std::map<juce::String, std::unique_ptr<juce::MidiOutput>> open;

        std::unique_ptr<Simulator> simulator;
    };
}
