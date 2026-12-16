#pragma once
// SYNC0P main window: header (brand, input, clock-test tempo, BR41NROD link, actions),
// device list on the left, timing map, input scope and guide on the right.

#include <juce_audio_utils/juce_audio_utils.h>

#include "Br41nrodLink.h"
#include "Engine.h"
#include "SwtdKofi.h"   /* (a copy of swtd-common's) */
#include "Look.h"
#include "Model.h"
#include "SwtdTheme.h"
#include "Tester.h"
#include "Widgets.h"

#include <map>
#include "SwtdRemote.h"

namespace swtd::sync0p
{
    class MainComponent;

    class DeviceRow : public juce::Component
    {
    public:
        DeviceRow (MainComponent& owner, const juce::String& deviceName);
        void refresh();
        void paint (juce::Graphics&) override;
        void resized() override;

        const juce::String name;
        bool online = true;

    private:
        MainComponent& owner;
        LedToggle includeButton;
        juce::TextButton clockButton, measureButton { "MEASURE" };
        juce::ComboBox roleBox;
        Stepper channel { "Channel", 1, 16, 1 }, note { "Test note", 0, 127, 60 };
        juce::Rectangle<int> resultArea, stripArea;
    };

    class MainComponent : public juce::Component, private juce::Timer
    {
    public:
        explicit MainComponent (juce::PropertiesFile& settings);
        ~MainComponent() override;

        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseUp (const juce::MouseEvent&) override;

        // ---- used by the rows ---------------------------------------------------------------
        DeviceSetup& setupFor (const juce::String& name);
        const DeviceResult* resultFor (const juce::String& name) const;
        double offsetFor (const juce::String& name) const;     // NaN if not measured
        bool isFastest (const juce::String& name) const;
        double mapRangeMs() const;                              // x range of all timing strips
        void setupChanged() { saveSoon(); }
        void measureOne (const juce::String& name);
        bool isMeasuring (const juce::String& name) const { return tester.busy() && tester.deviceName() == name; }
        float measureProgress() const { return tester.progress(); }
        juce::String measureStatus() const { return tester.status(); }
        bool anyMeasuring() const { return tester.busy(); }

        static void drawStrip (juce::Graphics&, juce::Rectangle<float>, const DeviceResult&, double rangeMs, bool compact);
        static juce::Colour qualityColour (Quality);

    private:
        void timerCallback() override;
        void rebuildRows();
        void layoutRows();
        void startMeasure (const juce::String& name);
        void measureAll();
        void nextInQueue();
        void stopQueue();
        void finished (const juce::String& name, const DeviceResult&);
        void sendToBrainrod();
        void checkApplied();
        void showAudioSettings();
        void showInputMenu();
        void notify (const juce::String& message, bool problem = false);
        void saveSoon() { saveCountdown = 15; }
        void save();
        void load();

        void paintHeader (juce::Graphics&);
        void paintTimingMap (juce::Graphics&, juce::Rectangle<int>);
        void paintScope (juce::Graphics&, juce::Rectangle<int>);
        void paintGuide (juce::Graphics&, juce::Rectangle<int>);

        juce::PropertiesFile& settings;
        Look lnf;
        Engine engine;
        Tester tester { engine };

        std::map<juce::String, DeviceSetup> setups;
        std::map<juce::String, DeviceResult> results;
        juce::OwnedArray<DeviceRow> rows;
        juce::Viewport listView;
        juce::Component listContent;

        swtd::KofiButton kofi;
        juce::TextButton audioButton { "AUDIO" }, measureAllButton { "MEASURE ALL" }, sendButton { "SEND TO BR41NROD" };
        juce::TextButton mixerButton, goButton { "GO" }, skipButton { "SKIP" }, stopButton { "STOP" };

        // Phone remote: walk from device to device with the cable and press GO on the phone.
        swtd::remote::Remote remote { "SYNC0P", swtd::colours::blue };
        std::unique_ptr<juce::Component> phoneButton;
        void setupRemote();
        Stepper bpm { "", 60, 200, 120 };

        std::vector<juce::String> queue;
        juce::String waitingFor;      // device whose cable has to be plugged in
        bool queueRunning = false;

        juce::String notice;
        bool noticeIsProblem = false;
        double noticeUntil = 0;

        juce::String lastSendId;
        link::Applied applied;
        int ticks = 0, saveCountdown = -1;
        float meter = 0.0f;

        std::vector<float> scopeBuffer;
        juce::Rectangle<int> headerArea, inputCell, tempoCell, linkCell, listArea, listHeader, mapArea, scopeArea, guideArea;
        std::unique_ptr<juce::Component> audioDialogContent;
       #if SYNC0P_SELFTEST
        juce::String demoScene;
        int demoStep = 0;
        void runDemo();
       #endif
    };
}
