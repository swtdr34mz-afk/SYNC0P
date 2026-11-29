// SWTD AUDIO · SYNC0P
// Measures how late every device of a DAWless rig sounds and hands the clock offsets to BR41NROD.

#include <juce_gui_basics/juce_gui_basics.h>

#include "MainComponent.h"

namespace swtd::sync0p
{
    class MainWindow : public juce::DocumentWindow
    {
    public:
        MainWindow (const juce::String& name, juce::PropertiesFile& s)
            : DocumentWindow (name, colours::background, DocumentWindow::allButtons), settings (s)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new MainComponent (settings), false);
            setResizable (true, true);
            setResizeLimits (1140, 680, 10000, 10000);
            const auto saved = settings.getValue ("windowState");
            if (saved.isEmpty() || ! restoreWindowStateFromString (saved))
                centreWithSize (1280, 820);
            setVisible (true);
        }

        ~MainWindow() override
        {
            settings.setValue ("windowState", getWindowStateAsString());
            clearContentComponent();
            settings.saveIfNeeded();
        }

        void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }

    private:
        juce::PropertiesFile& settings;
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainWindow)
    };

    class Application : public juce::JUCEApplication
    {
    public:
        const juce::String getApplicationName() override    { return JUCE_APPLICATION_NAME_STRING; }
        const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
        bool moreThanOneInstanceAllowed() override          { return false; }

        void initialise (const juce::String&) override
        {
            // Same folder as BR41NROD: that is where the two apps meet.
            juce::PropertiesFile::Options o;
            o.applicationName = "SYNC0P";
            o.folderName = "SWTD AUDIO";
            o.filenameSuffix = ".settings";
            o.osxLibrarySubFolder = "Application Support";
            o.storageFormat = juce::PropertiesFile::storeAsXML;
            properties.setStorageParameters (o);

            auto* settings = properties.getUserSettings();
            if (settings == nullptr || ! settings->isValidFile())
            {
                auto file = o.getDefaultFile();
                if (file.existsAsFile()) file.copyFileTo (file.withFileExtension (".broken"));
                file.deleteFile();
                properties.closeFiles();
                properties.setStorageParameters (o);
                settings = properties.getUserSettings();
            }
           #if SYNC0P_SELFTEST
            if (auto scale = juce::SystemStats::getEnvironmentVariable ("SYNC0P_SCALE", {}).getFloatValue(); scale > 0.5f)
                juce::Desktop::getInstance().setGlobalScaleFactor (scale);
           #endif
            window = std::make_unique<MainWindow> (getApplicationName(), *settings);
        }

        void shutdown() override
        {
            window = nullptr;
            properties.saveIfNeeded();
        }

        void systemRequestedQuit() override { quit(); }
        void anotherInstanceStarted (const juce::String&) override { if (window != nullptr) window->toFront (true); }

    private:
        juce::ApplicationProperties properties;
        std::unique_ptr<MainWindow> window;
    };
}

START_JUCE_APPLICATION (swtd::sync0p::Application)
