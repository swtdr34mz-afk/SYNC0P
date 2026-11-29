#include "Engine.h"

#include <cmath>
#include <map>
#include <random>
#include <thread>

namespace swtd::sync0p
{
    double nowMs() { return juce::Time::getMillisecondCounterHiRes(); }

    // =========================================================================================
    // Sender: one job at a time, every message on its millisecond.
    // =========================================================================================

    class Engine::Sender : public juce::Thread
    {
    public:
        using SendFn = std::function<void (const TimedMessage&)>;

        explicit Sender (Engine& e) : juce::Thread ("SYNC0P timing"), engine (e)
        {
            startThread (juce::Thread::Priority::highest);
        }

        ~Sender() override
        {
            cancel.store (true);
            signalThreadShouldExit();
            wake.signal();
            stopThread (2000);
        }

        void start (SendFn fn, std::vector<TimedMessage> m)
        {
            cancelAndWait();
            {
                const std::lock_guard<std::mutex> l (lock);
                send = std::move (fn);
                messages = std::move (m);
                times.assign (messages.size(), -1.0);
                hasJob = true;
            }
            engine.sentSoFar.store (0);
            engine.playing.store (true);
            wake.signal();
        }

        void cancelAndWait()
        {
            cancel.store (true);
            for (int i = 0; i < 400 && (busy.load() || hasJobPending()); ++i)
                juce::Thread::sleep (2);
            cancel.store (false);
        }

        std::vector<double> sentTimes() const
        {
            const std::lock_guard<std::mutex> l (lock);
            return times;
        }

    private:
        bool hasJobPending() const { const std::lock_guard<std::mutex> l (lock); return hasJob; }

        void run() override
        {
            while (! threadShouldExit())
            {
                wake.wait (100);
                SendFn fn;
                std::vector<TimedMessage> m;
                {
                    const std::lock_guard<std::mutex> l (lock);
                    if (! hasJob) continue;
                    fn = send;
                    m = messages;
                    hasJob = false;
                    busy.store (true);
                }

                for (size_t i = 0; i < m.size(); ++i)
                {
                    const double target = m[i].timeMs;
                    for (;;)
                    {
                        if (threadShouldExit() || cancel.load()) break;
                        const double rest = target - nowMs();
                        if (rest <= 0.0) break;
                        if (rest > 4.0) juce::Thread::sleep (juce::jmin (20, (int) (rest - 3.0)));
                        else std::this_thread::yield();
                    }
                    if (threadShouldExit() || cancel.load()) break;
                    const double t = nowMs();
                    fn (m[i]);
                    {
                        const std::lock_guard<std::mutex> l (lock);
                        if (i < times.size()) times[i] = t;
                    }
                    engine.sentSoFar.store ((int) i + 1);
                }
                busy.store (false);
                engine.playing.store (false);
            }
        }

        Engine& engine;
        mutable std::mutex lock;
        juce::WaitableEvent wake;
        SendFn send;
        std::vector<TimedMessage> messages;
        std::vector<double> times;
        bool hasJob = false;
        std::atomic<bool> busy { false }, cancel { false };
    };

    // =========================================================================================
    // Simulator (test builds only): a pretend rig with known delays, so the whole chain
    // (sending, recording, time mapping, analysis, interface) can be checked without hardware.
    // =========================================================================================

    class Simulator : public juce::Thread
    {
    public:
        struct Device
        {
            juce::String name;
            double noteLatency, noteJitter, clockLatency, clockJitter;
            bool sequencer;
            double freq;
        };

        explicit Simulator (Engine& e) : juce::Thread ("SYNC0P demo audio"), engine (e)
        {
            devices = {
                { "TR-8S",           2.6, 0.12,  3.4, 0.25, true,  55.0 },
                { "volca beats",     8.9, 1.60, 11.8, 2.40, true,  62.0 },
                { "Digitakt",        4.1, 0.20,  5.0, 0.35, true,  58.0 },
                { "Minilogue xd",    3.2, 0.15,  0.0, 0.00, false, 440.0 },
                { "MicroFreak",      6.1, 0.45,  0.0, 0.00, false, 330.0 },
            };
            startThread (juce::Thread::Priority::high);
        }

        ~Simulator() override { stopThread (2000); }

        std::vector<Engine::Output> outputs() const
        {
            std::vector<Engine::Output> o;
            for (const auto& d : devices) o.push_back ({ d.name, "sim:" + d.name, true });
            return o;
        }

        void receive (const juce::String& identifier, const TimedMessage& m, double t)
        {
            const juce::SpinLock::ScopedLockType sl (lock);
            for (size_t i = 0; i < devices.size(); ++i)
            {
                if ("sim:" + devices[i].name != identifier) continue;
                auto& d = devices[i];
                auto& st = state[i];
                if (m.isNoteOn())
                    addVoice (t + d.noteLatency + gauss (d.noteJitter), d.freq, 0.45f);
                else if (m.size == 1 && m.bytes[0] == 0xFA) { st.running = true; st.tick = 0; }
                else if (m.size == 1 && m.bytes[0] == 0xFC) st.running = false;
                else if (m.isClock() && st.running && d.sequencer)
                {
                    if (st.tick % 6 == 0)
                    {
                        const int step = st.tick / 6;
                        if (step % 4 == 0) addVoice (t + d.clockLatency + gauss (d.clockJitter), d.freq, 0.6f);
                        else if (step % 2 == 0) addVoice (t + d.clockLatency + gauss (d.clockJitter), 7000.0, 0.18f, 6.0f);
                    }
                    ++st.tick;
                }
            }
        }

    private:
        struct Voice { double start; double freq; float amp, decay; };
        struct State { bool running = false; int tick = 0; };

        double gauss (double sd) { return sd > 0 ? std::normal_distribution<double> (0.0, sd) (rng) : 0.0; }
        void addVoice (double start, double f, float a, float decay = 45.0f) { voices.push_back ({ start, f, a, decay }); }

        void run() override
        {
            const double rate = 48000.0;
            engine.timeMap.reset (rate);
            engine.ring.reset();
            engine.running.store (true);
            const double start = nowMs();
            int64_t done = 0;
            std::vector<float> block (128);
            std::normal_distribution<float> noise (0.0f, 0.0007f);
            std::exponential_distribution<double> late (1.0 / 0.8);

            while (! threadShouldExit())
            {
                juce::Thread::sleep (2);
                const auto target = (int64_t) ((nowMs() - start) * rate / 1000.0);
                while (done + 128 <= target)
                {
                    {
                        const juce::SpinLock::ScopedLockType sl (lock);
                        for (int i = 0; i < 128; ++i)
                        {
                            const double ts = start + (double) (done + i) * 1000.0 / rate;
                            float x = noise (rng);
                            for (const auto& v : voices)
                            {
                                const double dt = ts - v.start;
                                if (dt < 0.0) continue;
                                x += v.amp * (float) (std::exp (-dt / v.decay) * std::sin (6.283185307 * v.freq * dt / 1000.0));
                            }
                            block[(size_t) i] = x;
                        }
                        const double blockEnd = start + (double) (done + 128) * 1000.0 / rate;
                        voices.erase (std::remove_if (voices.begin(), voices.end(),
                                                      [blockEnd] (const Voice& v) { return blockEnd - v.start > v.decay * 8.0; }),
                                      voices.end());
                    }
                    done += 128;
                    engine.feedAudio (block.data(), 128, start + (double) done * 1000.0 / rate + 0.25 + late (rng));
                }
            }
            engine.running.store (false);
        }

        Engine& engine;
        juce::SpinLock lock;
        std::vector<Device> devices;
        State state[8];
        std::vector<Voice> voices;
        std::mt19937 rng { 11 };
    };

    // =========================================================================================

    Engine::Engine() : ring (1 << 22)
    {
        sender = std::make_unique<Sender> (*this);
       #if SYNC0P_SELFTEST
        if (juce::SystemStats::getEnvironmentVariable ("SYNC0P_DEMO", {}).isNotEmpty())
            simulator = std::make_unique<Simulator> (*this);
       #endif
        refreshOutputs();
    }

    Engine::~Engine()
    {
        sender = nullptr;
        simulator = nullptr;
        deviceManager.removeAudioCallback (this);
        deviceManager.closeAudioDevice();
        const std::lock_guard<std::mutex> l (portsLock);
        open.clear();
    }

    // ---- Audio ------------------------------------------------------------------------------

    void Engine::startAudio (const juce::XmlElement* saved)
    {
        if (simulator != nullptr) return;
        auto err = deviceManager.initialise (8, 0, saved, true);
        if (err.isNotEmpty()) { DBG ("Audio: " << err); }
        deviceManager.addAudioCallback (this);
    }

    juce::String Engine::inputDeviceName() const
    {
        if (simulator != nullptr) return "Demo interface";
        if (auto* d = deviceManager.getCurrentAudioDevice()) return d->getName();
        return {};
    }

    juce::StringArray Engine::activeInputNames() const
    {
        if (simulator != nullptr) return { "In 1" };
        juce::StringArray out;
        if (auto* d = deviceManager.getCurrentAudioDevice())
        {
            const auto names = d->getInputChannelNames();
            const auto active = d->getActiveInputChannels();
            for (int i = 0; i < names.size(); ++i)
                if (active[i]) out.add (names[i].isNotEmpty() ? names[i] : "In " + juce::String (i + 1));
        }
        return out;
    }

    juce::String Engine::inputChoiceName() const
    {
        const auto names = activeInputNames();
        const int c = inputChoice.load();
        if (names.isEmpty()) return "No input";
        if (c >= 0 && c < names.size()) return names[c];
        if (names.size() == 1) return names[0];
        return names.size() == 2 ? names.joinIntoString (" + ") : "All " + juce::String (names.size()) + " inputs";
    }

    bool Engine::audioRunning() const { return running.load(); }

    double Engine::sampleRate() const
    {
        if (simulator != nullptr) return 48000.0;
        if (auto* d = deviceManager.getCurrentAudioDevice()) return d->getCurrentSampleRate();
        return 0.0;
    }

    int Engine::bufferSize() const
    {
        if (simulator != nullptr) return 128;
        if (auto* d = deviceManager.getCurrentAudioDevice()) return d->getCurrentBufferSizeSamples();
        return 0;
    }

    double Engine::reportedInputLatencyMs() const
    {
        if (simulator != nullptr) return 0.0;
        if (auto* d = deviceManager.getCurrentAudioDevice())
            if (d->getCurrentSampleRate() > 0)
                return d->getInputLatencyInSamples() * 1000.0 / d->getCurrentSampleRate();
        return 0.0;
    }

    float Engine::takePeak() { return peakHold.exchange (0.0f); }

    void Engine::audioDeviceAboutToStart (juce::AudioIODevice* d)
    {
        timeMap.reset (d->getCurrentSampleRate());
        ring.reset();
        samplesSoFar = 0;
        mixBuffer.assign (8192, 0.0f);
        running.store (true);
    }

    void Engine::audioDeviceStopped() { running.store (false); }

    void Engine::audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                                   int numSamples, const juce::AudioIODeviceCallbackContext&)
    {
        const double t = nowMs();
        for (int c = 0; c < numOut; ++c)
            if (out[c] != nullptr) juce::FloatVectorOperations::clear (out[c], numSamples);

        const int choice = inputChoice.load();
        int pos = 0;
        while (pos < numSamples)
        {
            const int n = juce::jmin (numSamples - pos, (int) mixBuffer.size());
            float* m = mixBuffer.data();
            juce::FloatVectorOperations::clear (m, n);
            for (int c = 0; c < numIn; ++c)
            {
                if (in[c] == nullptr || (choice >= 0 && choice < numIn && c != choice)) continue;
                juce::FloatVectorOperations::add (m, in[c] + pos, n);
            }
            pos += n;
            // Only the last chunk carries the callback time (all samples have arrived by then).
            feedAudio (m, n, pos == numSamples ? t : -1.0);
        }
    }

    void Engine::feedAudio (const float* mono, int n, double callbackMs)
    {
        ring.write (mono, n);
        samplesSoFar += n;
        float p = 0.0f;
        for (int i = 0; i < n; ++i) p = juce::jmax (p, std::abs (mono[i]));
        if (p > peakHold.load()) peakHold.store (p);
        if (p >= 0.99f) clipTime.store (nowMs());
        if (callbackMs > 0.0) timeMap.addBlock (callbackMs, samplesSoFar);
    }

    bool Engine::capture (double fromMs, double toMs, std::vector<float>& out, double& firstMs) const
    {
        if (! timeMap.ready() || toMs <= fromMs) return false;
        const double rate = timeMap.sampleRate();
        // The input reaches the computer a little after it hits the socket.
        const double inLatency = reportedInputLatencyMs();
        const double zero = timeMap.timeOfSample (0) - inLatency;
        const auto a = (int64_t) std::floor ((fromMs - zero) * rate / 1000.0);
        const auto b = (int64_t) std::ceil ((toMs - zero) * rate / 1000.0);
        if (a < 0 || b <= a) return false;
        out.resize ((size_t) (b - a));
        if (! ring.read (a, out.size(), out.data())) return false;
        firstMs = zero + (double) a * 1000.0 / rate;
        return true;
    }

    bool Engine::latest (double ms, std::vector<float>& out, double& firstMs) const
    {
        if (! timeMap.ready()) return false;
        const double rate = timeMap.sampleRate();
        const auto n = (int64_t) (ms * rate / 1000.0);
        const auto w = ring.written();
        const auto a = juce::jmax ((int64_t) 0, w - n);
        out.resize ((size_t) (w - a));
        if (out.empty() || ! ring.read (a, out.size(), out.data())) return false;
        firstMs = timeMap.timeOfSample (a) - reportedInputLatencyMs();
        return true;
    }

    // ---- MIDI -------------------------------------------------------------------------------

    std::vector<Engine::Output> Engine::outputs() const
    {
        const std::lock_guard<std::mutex> l (portsLock);
        return outs;
    }

    void Engine::refreshOutputs()
    {
        std::vector<Output> fresh;
        if (simulator != nullptr) fresh = simulator->outputs();
        else
            for (const auto& info : juce::MidiOutput::getAvailableDevices())
                fresh.push_back ({ info.name, info.identifier, false });

        const std::lock_guard<std::mutex> l (portsLock);
        for (auto it = open.begin(); it != open.end();)
        {
            const bool still = std::any_of (fresh.begin(), fresh.end(), [&] (const Output& o) { return o.identifier == it->first; });
            if (! still && ! playing.load()) it = open.erase (it); else ++it;
        }
        outs = std::move (fresh);
    }

    bool Engine::play (const juce::String& identifier, std::vector<TimedMessage> messages, juce::String& error)
    {
        sender->cancelAndWait();

        if (simulator != nullptr)
        {
            auto* sim = simulator.get();
            sender->start ([sim, identifier] (const TimedMessage& m) { sim->receive (identifier, m, nowMs()); }, std::move (messages));
            return true;
        }

        juce::MidiOutput* port = nullptr;
        {
            const std::lock_guard<std::mutex> l (portsLock);
            auto it = open.find (identifier);
            if (it == open.end())
            {
                auto o = juce::MidiOutput::openDevice (identifier);
                if (o == nullptr)
                {
                    error = "The MIDI port could not be opened. Another app (BR41NROD, your DAW) may be using it: close that app and try again.";
                    return false;
                }
                it = open.emplace (identifier, std::move (o)).first;
            }
            port = it->second.get();
        }

        sender->start ([port] (const TimedMessage& m)
        {
            port->sendMessageNow (m.size == 1 ? juce::MidiMessage (m.bytes[0])
                                              : juce::MidiMessage (m.bytes[0], m.bytes[1], m.bytes[2]));
        }, std::move (messages));
        return true;
    }

    std::vector<double> Engine::sentTimes() const { return sender->sentTimes(); }

    void Engine::abort()
    {
        sender->cancelAndWait();
        playing.store (false);
        const std::lock_guard<std::mutex> l (portsLock);
        for (auto& [id, port] : open)
        {
            port->sendMessageNow (juce::MidiMessage::midiStop());
            for (int ch = 1; ch <= 16; ++ch) port->sendMessageNow (juce::MidiMessage::allNotesOff (ch));
        }
    }
}
