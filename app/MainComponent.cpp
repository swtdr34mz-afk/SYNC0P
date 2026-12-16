#include "MainComponent.h"

#include <cmath>

namespace swtd::sync0p
{
    using namespace swtd::colours;

    static juce::String ms (double v, int decimals = 1)
    {
        return juce::String (v, decimals) + " ms";
    }

    static juce::String signedMs (double v)
    {
        if (std::abs (v) < 0.05) return "0.0 ms";
        return (v > 0 ? "+" : juce::String::fromUTF8 ("\xe2\x88\x92")) + juce::String (std::abs (v), 1) + " ms";
    }

    juce::Colour MainComponent::qualityColour (Quality q)
    {
        switch (q)
        {
            case Quality::good:       return good;
            case Quality::wobbly:     return warn;
            case Quality::unreliable: return danger;
            case Quality::none:
            default:                  return textOff;
        }
    }

    // =========================================================================================
    // Device row
    // =========================================================================================

    DeviceRow::DeviceRow (MainComponent& o, const juce::String& n) : name (n), owner (o)
    {
        includeButton.setClickingTogglesState (true);
        includeButton.setTooltip ("Include this device in MEASURE ALL and in the values sent to BR41NROD");
        includeButton.onClick = [this] { owner.setupFor (name).include = includeButton.getToggleState(); owner.setupChanged(); repaint(); };

        roleBox.addItem ("Synth", 1);
        roleBox.addItem ("Drum machine", 2);
        roleBox.addItem ("Groovebox / sequencer", 3);
        roleBox.onChange = [this]
        {
            auto& s = owner.setupFor (name);
            const auto r = (Role) (roleBox.getSelectedId() - 1);
            if (r == s.role) return;
            s.role = r;
            if (r != Role::synth && s.note == 60) s.note = 36;   // most drum machines: kick on C1
            if (r != Role::synth) s.clockTest = true;
            owner.setupChanged();
            refresh();
        };

        channel.onChange = [this] (int v) { owner.setupFor (name).channel = v; owner.setupChanged(); };
        channel.setTooltip ("MIDI channel the device listens on");
        note.textFromValue = [] (int v) { return noteText (v, 3) + "  " + juce::String (v); };
        note.onChange = [this] (int v) { owner.setupFor (name).note = v; owner.setupChanged(); };
        note.setTooltip ("The note that is played for the test. Drum machines: the note of a short, punchy sound such as the kick (often C1 = 36)");

        styleToggle (clockButton, "CLOCK TEST", true);
        styleBlue (clockButton, false);
        clockButton.setTooltip ("After the test notes, SYNC0P sends clock and Start. The device plays its own pattern, "
                                "and SYNC0P measures how late it plays to the clock and how much it wobbles. "
                                "Needs a pattern with hits on the beat and the device set to external clock.");
        clockButton.onClick = [this] { owner.setupFor (name).clockTest = clockButton.getToggleState(); owner.setupChanged(); };

        styleBlue (measureButton, true);
        measureButton.onClick = [this] { owner.measureOne (name); };

        for (auto* c : std::initializer_list<juce::Component*> { &includeButton, &roleBox, &channel, &note, &clockButton, &measureButton })
            addAndMakeVisible (c);
        refresh();
    }

    void DeviceRow::refresh()
    {
        const auto& s = owner.setupFor (name);
        includeButton.setToggleState (s.include, juce::dontSendNotification);
        roleBox.setSelectedId ((int) s.role + 1, juce::dontSendNotification);
        channel.setValue (s.channel);
        note.setValue (s.note);
        clockButton.setToggleState (s.clockTest, juce::dontSendNotification);
        const bool busy = owner.isMeasuring (name);
        measureButton.setButtonText (busy ? "STOP" : "MEASURE");
        measureButton.setEnabled (online && (busy || ! owner.anyMeasuring()));
        for (auto* c : std::initializer_list<juce::Component*> { &roleBox, &channel, &note, &clockButton })
            c->setEnabled (! busy);
        repaint();
    }

    void DeviceRow::resized()
    {
        auto r = getLocalBounds().reduced (14, 10);
        auto top = r.removeFromTop (40);
        includeButton.setBounds (top.removeFromLeft (18).withSizeKeepingCentre (18, 18).translated (0, -6));
        top.removeFromLeft (10);
        auto nameCol = top.removeFromLeft (juce::jmax (170, top.getWidth() - 470));
        roleBox.setBounds (nameCol.removeFromBottom (20).removeFromLeft (190));
        measureButton.setBounds (top.removeFromRight (104).withTrimmedTop (12));
        top.removeFromRight (10);
        clockButton.setBounds (top.removeFromRight (108).withTrimmedTop (12));
        top.removeFromRight (10);
        note.setBounds (top.removeFromRight (104));
        top.removeFromRight (8);
        channel.setBounds (top.removeFromRight (84));

        r.removeFromTop (10);
        resultArea = r.withTrimmedLeft (28);
        stripArea = resultArea.removeFromRight (juce::jmin (250, resultArea.getWidth() / 3));
    }

    void DeviceRow::paint (juce::Graphics& g)
    {
        const bool busy = owner.isMeasuring (name);
        auto bounds = getLocalBounds().toFloat().reduced (0.5f, 3.0f);
        drawPanel (g, bounds, 6.0f);
        if (busy)
        {
            g.setColour (blue.withAlpha (0.55f));
            g.drawRoundedRectangle (bounds.reduced (0.5f), 6.0f, 1.2f);
        }

        // name
        auto nameArea = juce::Rectangle<int> (includeButton.getRight() + 10, 10, roleBox.getWidth() + 120, 20);
        g.setColour (online ? text : textOff);
        g.setFont (fonts::ui (16.0f, true));
        g.drawText (name, nameArea, juce::Justification::centredLeft, true);
        if (! online)
        {
            const int w = (int) juce::GlyphArrangement::getStringWidth (fonts::ui (16.0f, true), name);
            drawLabel (g, "not connected", nameArea.withTrimmedLeft (w + 12), juce::Justification::centredLeft, danger.withAlpha (0.8f));
        }

        // separator
        g.setColour (border);
        g.fillRect (resultArea.getX(), resultArea.getY() - 6, getWidth() - resultArea.getX() - 14, 1);

        auto r = resultArea;
        if (busy)
        {
            drawLabel (g, "Measuring", r.removeFromTop (14), juce::Justification::centredLeft, blue);
            g.setColour (text);
            g.setFont (fonts::ui (14.0f, true));
            g.drawText (owner.measureStatus(), r.removeFromTop (22), juce::Justification::centredLeft, true);
            auto bar = r.removeFromTop (6).withWidth (juce::jmin (360, r.getWidth())).toFloat();
            g.setColour (inset);
            g.fillRoundedRectangle (bar, 3.0f);
            g.setColour (blue);
            g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * owner.measureProgress()), 3.0f);
            return;
        }

        const auto* res = owner.resultFor (name);
        if (res == nullptr || ! res->measured())
        {
            g.setColour (label);
            g.setFont (fonts::ui (12.5f));
            g.drawText (online ? "Not measured yet. Connect its audio out to your input and press MEASURE."
                               : "Not measured.", r, juce::Justification::centredLeft, true);
            return;
        }

        // value cells
        auto cell = [&] (const juce::String& title, const juce::String& big, const juce::String& small, juce::Colour c, int w)
        {
            auto a = r.removeFromLeft (w);
            drawLabel (g, title, a.removeFromTop (14));
            g.setColour (c);
            g.setFont (fonts::mono (19.0f, true));
            g.drawText (big, a.removeFromTop (24), juce::Justification::centredLeft, false);
            g.setColour (textMuted);
            g.setFont (fonts::ui (11.5f));
            g.drawText (small, a, juce::Justification::topLeft, true);
            r.removeFromLeft (8);
        };

        if (res->problem.isNotEmpty() && ! res->main().valid())
        {
            drawLabel (g, "Problem", r.removeFromTop (14), juce::Justification::centredLeft, danger);
            drawWrapped (g, res->problem, r.withRight (getWidth() - 20), fonts::ui (12.5f), dangerSoft);
            return;
        }

        const int w = juce::jmax (110, (r.getWidth() - 16) / 3);
        if (res->hasNotes)
        {
            const auto& n = res->notes;
            cell ("Notes", n.valid() ? ms (n.latencyMs) : "--",
                  n.valid() ? juce::String::fromUTF8 ("\xc2\xb1") + juce::String (n.jitterMs, 2) + " ms  " + juce::String (n.hits) + "/" + juce::String (n.expected) + " heard" : "nothing heard",
                  MainComponent::qualityColour (rate (n)), w);
        }
        if (res->hasClock)
        {
            const auto& c = res->clock;
            cell ("Clock", c.valid() ? ms (c.latencyMs) : "--",
                  c.valid() ? juce::String::fromUTF8 ("wobble \xc2\xb1") + juce::String (c.jitterMs, 2) + " ms" : "no pattern heard",
                  MainComponent::qualityColour (rate (c)), w);
        }
        else
        {
            r.removeFromLeft (w + 8);
        }

        const double off = owner.offsetFor (name);
        cell ("Clock offset", std::isfinite (off) ? signedMs (off) : "--",
              owner.isFastest (name) ? "fastest: the reference" : (res->clockUsable() ? "from the clock test" : "from the notes"),
              std::isfinite (off) ? blue : textOff, w);

        if (res->problem.isNotEmpty())
        {
            g.setColour (warn);
            g.setFont (fonts::ui (11.0f));
            g.drawText (res->problem, resultArea.withY (getHeight() - 22).withHeight (14), juce::Justification::centredLeft, true);
        }

        MainComponent::drawStrip (g, stripArea.toFloat().withTrimmedTop (6).withTrimmedBottom (4), *res, owner.mapRangeMs(), true);
    }

    // =========================================================================================
    // Main component
    // =========================================================================================

    MainComponent::MainComponent (juce::PropertiesFile& s) : settings (s)
    {
        setLookAndFeel (&lnf);
        load();

        tester.onFinished = [this] (const juce::String& n, const DeviceResult& r) { finished (n, r); };

        auto audioState = settings.getXmlValue ("audio");
        engine.startAudio (audioState.get());
        engine.setInputChoice (settings.getIntValue ("inputChoice", -1));

        listView.setViewedComponent (&listContent, false);
        listView.setScrollBarsShown (true, false);
        listView.setScrollBarThickness (10);
        addAndMakeVisible (listView);

        audioButton.getProperties().set ("caps", true);
        audioButton.setTooltip ("Audio interface, sample rate, buffer size and inputs");
        audioButton.onClick = [this] { showAudioSettings(); };

        measureAllButton.getProperties().set ("caps", true);
        measureAllButton.setTooltip ("Measure every ticked device, one after the other");
        measureAllButton.onClick = [this] { if (queueRunning) stopQueue(); else measureAll(); };

        sendButton.getProperties().set ("caps", true);
        stylePrimary (sendButton);
        sendButton.setTooltip ("Sets the clock offset of every measured device in BR41NROD. Works while BR41NROD runs, or at its next start.");
        sendButton.onClick = [this] { sendToBrainrod(); };

        styleToggle (mixerButton, "ALL ON ONE MIXER", true);
        styleBlue (mixerButton, false);
        mixerButton.setTooltip ("Off: SYNC0P stops before each device so you can plug its cable into the input.\n"
                                "On: all devices reach the input through a mixer, MEASURE ALL runs straight through.");
        mixerButton.setToggleState (settings.getBoolValue ("mixer", false), juce::dontSendNotification);
        mixerButton.onClick = [this] { settings.setValue ("mixer", mixerButton.getToggleState()); };

        bpm.setValue (settings.getIntValue ("bpm", 120));
        bpm.textFromValue = [] (int v) { return juce::String (v) + " BPM"; };
        bpm.onChange = [this] (int v) { settings.setValue ("bpm", v); };
        bpm.setTooltip ("Tempo of the clock test. Use the tempo you usually play at.");

        stylePrimary (goButton);
        goButton.getProperties().set ("caps", true);
        goButton.onClick = [this] { auto n = waitingFor; waitingFor.clear(); startMeasure (n); };
        skipButton.getProperties().set ("caps", true);
        skipButton.onClick = [this] { waitingFor.clear(); if (! queue.empty()) queue.erase (queue.begin()); nextInQueue(); };
        styleDanger (stopButton);
        stopButton.onClick = [this] { stopQueue(); };

        for (auto* c : std::initializer_list<juce::Component*> { &audioButton, &measureAllButton, &sendButton, &mixerButton, &bpm, &kofi })
            addAndMakeVisible (c);
        for (auto* c : std::initializer_list<juce::Component*> { &goButton, &skipButton, &stopButton })
            addChildComponent (c);

       #if SYNC0P_SELFTEST
        demoScene = juce::SystemStats::getEnvironmentVariable ("SYNC0P_SCENE", {});
       #endif
        rebuildRows();
        applied = link::readApplied (settings.getFile().getParentDirectory());
        setupRemote();
        setSize (1280, 820);
        startTimerHz (30);
    }

    void MainComponent::setupRemote()
    {
        using K = swtd::remote::Kind;
        remote.addAction ("go", "GO", "MEASURE", [this] { if (waitingFor.isNotEmpty()) goButton.triggerClick(); }, K::pad);
        remote.addAction ("skip", "SKIP", "MEASURE", [this] { if (waitingFor.isNotEmpty()) skipButton.triggerClick(); }, K::pad);
        remote.addAction ("all", "MEASURE ALL / STOP", "MEASURE", [this] { measureAllButton.triggerClick(); }, K::pad);
        remote.addAction ("send", "SEND TO BR41NROD", "MEASURE", [this] { if (! queueRunning && ! tester.busy()) sendButton.triggerClick(); }, K::pad);
        remote.setLitGetter ("go", [this] { return waitingFor.isNotEmpty(); });
        remote.setLitGetter ("all", [this] { return queueRunning; });
        remote.setStatusGetter ([this]
        {
            if (waitingFor.isNotEmpty()) return "Plug in " + waitingFor + ", then GO";
            if (tester.busy()) return "Measuring " + tester.deviceName() + " ...";
            return juce::String (queueRunning ? "Measuring ..." : "Ready");
        });
        phoneButton = remote.makeButton (swtd::colours::text, swtd::colours::key);
        addAndMakeVisible (*phoneButton);
        remote.start();
    }

    MainComponent::~MainComponent()
    {
        stopTimer();
        tester.cancel();
        save();
        if (auto st = engine.saveAudioState()) settings.setValue ("audio", st.get());
        settings.saveIfNeeded();
        listView.setViewedComponent (nullptr, false);
        rows.clear();
        setLookAndFeel (nullptr);
    }

    // ---- Data -------------------------------------------------------------------------------

    DeviceSetup& MainComponent::setupFor (const juce::String& name)
    {
        auto it = setups.find (name);
        if (it == setups.end()) it = setups.emplace (name, DeviceSetup::guess (name)).first;
        return it->second;
    }

    const DeviceResult* MainComponent::resultFor (const juce::String& name) const
    {
        auto it = results.find (name);
        return it == results.end() ? nullptr : &it->second;
    }

    double MainComponent::offsetFor (const juce::String& name) const
    {
        std::vector<juce::String> names;
        std::vector<double> lat;
        for (const auto& [n, r] : results)
        {
            auto s = setups.find (n);
            if (s != setups.end() && ! s->second.include) continue;
            names.push_back (n);
            lat.push_back (r.latency());
        }
        const auto off = clockOffsets (lat);
        for (size_t i = 0; i < names.size(); ++i)
            if (names[i] == name) return std::isfinite (lat[i]) ? off[i] : std::numeric_limits<double>::quiet_NaN();
        return std::numeric_limits<double>::quiet_NaN();
    }

    bool MainComponent::isFastest (const juce::String& name) const
    {
        const double o = offsetFor (name);
        return std::isfinite (o) && std::abs (o) < 0.05;
    }

    double MainComponent::mapRangeMs() const
    {
        double hi = 0.0;
        for (const auto& [n, r] : results)
        {
            if (r.hasNotes && r.notes.valid()) hi = std::max (hi, r.notes.maxMs);
            if (r.clockUsable()) hi = std::max (hi, r.clock.maxMs);
        }
        for (double step : { 10.0, 15.0, 20.0, 30.0, 40.0, 60.0, 80.0, 100.0, 150.0 })
            if (hi + 1.0 <= step) return step;
        return 200.0;
    }

    void MainComponent::load()
    {
        const auto d = juce::JSON::parse (settings.getValue ("devices"));
        if (auto* a = d.getArray())
            for (const auto& v : *a)
            {
                auto s = DeviceSetup::fromVar (v);
                if (s.name.isNotEmpty()) setups[s.name] = s;
            }
        const auto r = juce::JSON::parse (settings.getValue ("results"));
        if (auto* o = r.getDynamicObject())
            for (const auto& p : o->getProperties())
                results[p.name.toString()] = DeviceResult::fromVar (p.value);
        lastSendId = settings.getValue ("lastSendId");
    }

    void MainComponent::save()
    {
        juce::Array<juce::var> d;
        for (const auto& [n, s] : setups) d.add (s.toVar());
        settings.setValue ("devices", juce::JSON::toString (juce::var (d), true));
        auto* o = new juce::DynamicObject();
        for (const auto& [n, r] : results) o->setProperty (n, r.toVar());
        settings.setValue ("results", juce::JSON::toString (juce::var (o), true));
        settings.setValue ("lastSendId", lastSendId);
        settings.setValue ("inputChoice", engine.getInputChoice());
        settings.saveIfNeeded();
    }

    // ---- Rows -------------------------------------------------------------------------------

    void MainComponent::rebuildRows()
    {
        juce::StringArray online, names;
        for (const auto& o : engine.outputs()) online.addIfNotAlreadyThere (o.name);
        names = online;
        for (const auto& [n, r] : results) names.addIfNotAlreadyThere (n);   // measured devices stay visible

        bool same = names.size() == rows.size();
        for (int i = 0; same && i < rows.size(); ++i) same = rows[i]->name == names[i] && rows[i]->online == online.contains (names[i]);
        if (same) return;

        rows.clear();
        for (const auto& n : names)
        {
            auto* row = rows.add (new DeviceRow (*this, n));
            row->online = online.contains (n);
            row->refresh();
            listContent.addAndMakeVisible (row);
        }
        layoutRows();
    }

    void MainComponent::layoutRows()
    {
        const int rowH = 128;
        const int w = listView.getWidth() - (rows.size() * rowH > listView.getHeight() ? listView.getScrollBarThickness() + 4 : 0);
        listContent.setSize (juce::jmax (100, w), juce::jmax (1, rows.size() * rowH));
        for (int i = 0; i < rows.size(); ++i)
            rows[i]->setBounds (0, i * rowH, listContent.getWidth(), rowH);
    }

    // ---- Measuring --------------------------------------------------------------------------

    void MainComponent::measureOne (const juce::String& name)
    {
        if (isMeasuring (name)) { stopQueue(); tester.cancel(); notify ("Stopped."); for (auto* r : rows) r->refresh(); return; }
        stopQueue();
        startMeasure (name);
    }

    void MainComponent::startMeasure (const juce::String& name)
    {
        juce::String identifier;
        for (const auto& o : engine.outputs()) if (o.name == name) identifier = o.identifier;
        if (identifier.isEmpty())
        {
            notify (name + " is not connected.", true);
            if (queueRunning) { if (! queue.empty()) queue.erase (queue.begin()); nextInQueue(); }
            return;
        }
        Tester::Job job;
        job.name = name;
        job.identifier = identifier;
        job.setup = setupFor (name);
        job.bpm = bpm.getValue();
        juce::String error;
        if (! tester.start (job, error))
        {
            notify (error, true);
            stopQueue();
        }
        for (auto* r : rows)
        {
            r->refresh();
            if (r->name == name) listView.setViewPosition (0, juce::jmax (0, r->getY() - 20 > listContent.getHeight() - listView.getHeight() ? listContent.getHeight() - listView.getHeight() : r->getY() - 20));
        }
    }

    void MainComponent::finished (const juce::String& name, const DeviceResult& r)
    {
        results[name] = r;
        saveSoon();
        if (r.main().valid())
            notify (name + ": " + ms (r.latency()) + (r.problem.isNotEmpty() ? "  (" + r.problem + ")" : juce::String()), r.problem.isNotEmpty());
        else
            notify (name + ": " + (r.problem.isNotEmpty() ? r.problem : juce::String ("nothing measured")), true);

        rebuildRows();
        if (queueRunning)
        {
            if (! queue.empty() && queue.front() == name) queue.erase (queue.begin());
            nextInQueue();
        }
        for (auto* row : rows) row->refresh();
        repaint();
    }

    void MainComponent::measureAll()
    {
        queue.clear();
        juce::StringArray online;
        for (const auto& o : engine.outputs()) online.add (o.name);
        for (auto* r : rows)
            if (r->online && setupFor (r->name).include) queue.push_back (r->name);
        if (queue.empty()) { notify ("Tick at least one connected device first.", true); return; }
        queueRunning = true;
        nextInQueue();
    }

    void MainComponent::nextInQueue()
    {
        if (queue.empty())
        {
            if (queueRunning) notify ("All devices measured. Now SEND TO BR41NROD.");
            stopQueue();
            return;
        }
        if (mixerButton.getToggleState()) { waitingFor.clear(); startMeasure (queue.front()); }
        else waitingFor = queue.front();
        resized();
        repaint();
    }

    void MainComponent::stopQueue()
    {
        queue.clear();
        queueRunning = false;
        waitingFor.clear();
        resized();
        repaint();
    }

    // ---- BR41NROD ---------------------------------------------------------------------------

    void MainComponent::sendToBrainrod()
    {
        std::vector<link::Entry> entries;
        for (const auto& [n, r] : results)
        {
            const double off = offsetFor (n);
            if (! std::isfinite (off)) continue;
            link::Entry e;
            e.port = n;
            e.offsetMs = off;
            e.latencyMs = r.latency();
            e.jitterMs = r.main().jitterMs;
            e.source = r.clockUsable() ? "clock" : "notes";
            const auto role = setupFor (n).role;
            e.role = role == Role::drums ? "Drum machine" : (role == Role::sequencer ? "Sequencer" : "Synth");
            e.clock = r.clockUsable();
            e.channel = setupFor (n).channel;
            entries.push_back (e);
        }
        if (entries.empty()) { notify ("Measure at least one device first.", true); return; }

        juce::String error;
        const auto id = link::write (settings.getFile().getParentDirectory(), entries,
                                     juce::String ("SYNC0P ") + JUCE_APPLICATION_VERSION_STRING, error);
        if (id.isEmpty()) { notify (error, true); return; }
        lastSendId = id;
        saveSoon();
        notify ("Sent " + juce::String ((int) entries.size()) + (entries.size() == 1 ? " offset" : " offsets")
                + ". BR41NROD takes them over right away, or the next time it starts.");
        repaint (linkCell);
    }

    void MainComponent::checkApplied()
    {
        const auto a = link::readApplied (settings.getFile().getParentDirectory());
        if (a.id != applied.id)
        {
            applied = a;
            if (a.id.isNotEmpty() && a.id == lastSendId)
                notify ("BR41NROD took over " + juce::String (a.devices) + (a.devices == 1 ? " clock offset." : " clock offsets."));
            repaint (linkCell);
        }
    }

    // ---- Audio ------------------------------------------------------------------------------

    void MainComponent::showAudioSettings()
    {
        if (engine.isDemo()) { notify ("Demo mode: the audio interface is simulated."); return; }
        auto* sel = new juce::AudioDeviceSelectorComponent (engine.deviceManager, 1, 8, 0, 0, false, false, false, false);
        sel->setSize (560, 420);
        juce::DialogWindow::LaunchOptions o;
        o.content.setOwned (sel);
        o.dialogTitle = "SYNC0P audio input";
        o.dialogBackgroundColour = panel;
        o.escapeKeyTriggersCloseButton = true;
        o.useNativeTitleBar = true;
        o.resizable = false;
        o.launchAsync();
    }

    void MainComponent::showInputMenu()
    {
        juce::PopupMenu m;
        const auto names = engine.activeInputNames();
        m.addSectionHeader ("Listen to");
        if (names.size() > 1)
            m.addItem ("All active inputs together", true, engine.getInputChoice() < 0, [this] { engine.setInputChoice (-1); saveSoon(); });
        for (int i = 0; i < names.size(); ++i)
            m.addItem (names[i], true, engine.getInputChoice() == i || (names.size() == 1), [this, i] { engine.setInputChoice (i); saveSoon(); });
        m.addSeparator();
        m.addItem ("Audio settings...", [this] { showAudioSettings(); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (inputCell)));
    }

    void MainComponent::mouseUp (const juce::MouseEvent& e)
    {
        if (inputCell.contains (e.getPosition())) showInputMenu();
    }

    void MainComponent::notify (const juce::String& m, bool problem)
    {
        notice = m;
        noticeIsProblem = problem;
        noticeUntil = nowMs() + 9000.0;
        repaint (guideArea);
    }

    // ---- Timer ------------------------------------------------------------------------------

   #if SYNC0P_SELFTEST
    // Test builds only: scripted runs for checks and screenshots.
    void MainComponent::runDemo()
    {
        if (demoScene.isEmpty()) return;
        if (demoStep == 0 && ticks > 20)
        {
            demoStep = 1;
            if (demoScene.contains ("prompt")) { mixerButton.setToggleState (false, juce::dontSendNotification); measureAll(); }
            else if (demoScene.contains ("one")) measureOne ("volca beats");
            else { mixerButton.setToggleState (true, juce::dontSendNotification); measureAll(); }
        }
        if (demoStep == 1 && demoScene.contains ("send") && ! queueRunning && ! tester.busy())
        {
            demoStep = 2;
            sendToBrainrod();
        }
    }
   #endif

    void MainComponent::timerCallback()
    {
        ++ticks;
       #if SYNC0P_SELFTEST
        runDemo();
       #endif
        meter = juce::jmax (engine.takePeak(), meter * 0.82f);
        if (ticks % 45 == 0)
        {
            engine.refreshOutputs();
            rebuildRows();
            checkApplied();
        }
        if (saveCountdown > 0 && --saveCountdown == 0) save();
        if (noticeUntil > 0 && nowMs() > noticeUntil) { notice.clear(); noticeUntil = 0; repaint (guideArea); }

        measureAllButton.setButtonText (queueRunning ? "STOP ALL" : "MEASURE ALL");
        sendButton.setEnabled (! tester.busy());
        if (tester.busy())
            for (auto* r : rows) if (isMeasuring (r->name)) r->repaint();

        repaint (headerArea);
        repaint (scopeArea);
        if (tester.busy() || waitingFor.isNotEmpty()) repaint (guideArea);
    }

    // ---- Layout -----------------------------------------------------------------------------

    void MainComponent::resized()
    {
        auto r = getLocalBounds();
        headerArea = r.removeFromTop (72);

        auto h = headerArea.reduced (16, 17);
        sendButton.setBounds (h.removeFromRight (176));
        h.removeFromRight (8);
        measureAllButton.setBounds (h.removeFromRight (128));
        h.removeFromRight (8);
        audioButton.setBounds (h.removeFromRight (78));
        h.removeFromRight (8);
        if (phoneButton != nullptr) phoneButton->setBounds (h.removeFromRight (92).reduced (0, 2));
        h.removeFromRight (8);
        kofi.setBounds (h.removeFromRight (26).withSizeKeepingCentre (26, 26));   // Ko-fi: in front of PHONE

        auto cells = headerArea.withTrimmedLeft (236).withRight (kofi.getX() - 12);
        inputCell = cells.removeFromLeft (juce::jlimit (200, 320, cells.getWidth() - 330));
        tempoCell = cells.removeFromLeft (150);
        linkCell = cells;
        bpm.setBounds (tempoCell.reduced (18, 0).withTrimmedTop (31).withHeight (26));

        r.reduce (16, 14);
        auto right = r.removeFromRight (juce::jlimit (380, 480, r.getWidth() * 38 / 100));
        r.removeFromRight (14);
        listArea = r;
        listHeader = listArea.removeFromTop (34);
        mixerButton.setBounds (listHeader.removeFromRight (168).withSizeKeepingCentre (168, 26));
        listView.setBounds (listArea);
        layoutRows();

        mapArea = right.removeFromTop (juce::jmax (240, right.getHeight() * 41 / 100));
        right.removeFromTop (12);
        scopeArea = right.removeFromTop (140);
        right.removeFromTop (12);
        guideArea = right;

        const bool prompt = waitingFor.isNotEmpty();
        goButton.setVisible (prompt);
        skipButton.setVisible (prompt);
        stopButton.setVisible (prompt);
        if (prompt)
        {
            auto b = guideArea.reduced (18, 16).removeFromBottom (34);
            stopButton.setBounds (b.removeFromRight (80));
            b.removeFromRight (8);
            skipButton.setBounds (b.removeFromRight (80));
            b.removeFromRight (8);
            goButton.setBounds (b.removeFromRight (110));
        }
    }

    // ---- Painting ---------------------------------------------------------------------------

    void MainComponent::paint (juce::Graphics& g)
    {
        swtd::drawBackground (g, getLocalBounds().toFloat());
        paintHeader (g);

        drawLabel (g, "Devices", listHeader.withTrimmedLeft (2), juce::Justification::centredLeft, label);
        {
            g.setColour (textOff);
            g.setFont (fonts::ui (11.5f));
            int online = 0, measured = 0;
            for (auto* row : rows) { online += row->online ? 1 : 0; if (auto* res = resultFor (row->name); res != nullptr && res->main().valid()) ++measured; }
            g.drawText (juce::String (online) + " connected  /  " + juce::String (measured) + " measured",
                        listHeader.withTrimmedLeft (80).withRight (mixerButton.getX() - 10), juce::Justification::centredLeft, true);
        }
        if (rows.isEmpty())
        {
            auto e = listArea.toFloat();
            drawPanel (g, e.withHeight (120));
            g.setColour (textMuted);
            g.setFont (fonts::ui (13.5f));
            g.drawFittedText ("No MIDI outputs found. Connect your devices by USB or through a MIDI interface;\nthey show up here by themselves.",
                              listArea.withHeight (120).reduced (20), juce::Justification::centredLeft, 3);
        }

        paintTimingMap (g, mapArea);
        paintScope (g, scopeArea);
        paintGuide (g, guideArea);
    }

    void MainComponent::paintHeader (juce::Graphics& g)
    {
        g.setColour (chrome);
        g.fillRect (headerArea);
        g.setColour (border);
        g.fillRect (headerArea.withTop (headerArea.getBottom() - 1));
        for (auto b : { inputCell, tempoCell, linkCell })
            g.fillRect (b.getX(), headerArea.getY() + 12, 1, headerArea.getHeight() - 24);

        // brand: two pulses, the second one late
        auto brand = headerArea.reduced (20, 0).removeFromLeft (210);
        auto logo = brand.removeFromLeft (32).withSizeKeepingCentre (32, 32).toFloat();
        g.setColour (inset);
        g.fillRoundedRectangle (logo, 5.0f);
        g.setColour (borderHi);
        g.drawRoundedRectangle (logo.reduced (0.5f), 5.0f, 1.0f);
        const auto lx = logo.getX(), ly = logo.getY();
        juce::Path a, b;
        a.startNewSubPath (lx + 5, ly + 14); a.lineTo (lx + 11, ly + 14); a.lineTo (lx + 11, ly + 8); a.lineTo (lx + 15, ly + 8); a.lineTo (lx + 15, ly + 14); a.lineTo (lx + 27, ly + 14);
        b.startNewSubPath (lx + 5, ly + 24); b.lineTo (lx + 15, ly + 24); b.lineTo (lx + 15, ly + 18); b.lineTo (lx + 19, ly + 18); b.lineTo (lx + 19, ly + 24); b.lineTo (lx + 27, ly + 24);
        g.setColour (textMuted);
        g.strokePath (a, juce::PathStrokeType (1.5f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
        g.setColour (blue);
        g.strokePath (b, juce::PathStrokeType (1.7f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
        brand.removeFromLeft (12);
        auto topLine = brand.removeFromTop (brand.getHeight() / 2).withTrimmedTop (8);
        drawLabel (g, "SWTD AUDIO", topLine, juce::Justification::bottomLeft, swtd::colours::brand);
        g.setColour (text);
        g.setFont (fonts::ui (19.0f, true).withExtraKerningFactor (0.14f));
        swtd::drawName (g, "SYNC0P", brand.withTrimmedBottom (6));

        // input
        {
            auto c = inputCell.reduced (18, 13);
            const bool ok = engine.audioRunning();
            drawLabel (g, "Input  " + juce::String::fromUTF8 ("\xc2\xb7") + "  " + (ok ? engine.inputDeviceName() : juce::String ("no audio device")),
                       c.removeFromTop (14), juce::Justification::centredLeft, ok ? label : danger);
            auto line = c.removeFromTop (22);
            g.setColour (ok ? text : textOff);
            g.setFont (fonts::ui (15.0f, true));
            g.drawText (ok ? engine.inputChoiceName() : juce::String ("Click to choose"), line.withTrimmedRight (112), juce::Justification::centredLeft, true);
            // meter
            auto m = line.removeFromRight (104).withSizeKeepingCentre (104, 8).toFloat();
            g.setColour (inset);
            g.fillRoundedRectangle (m, 2.0f);
            const float db = juce::Decibels::gainToDecibels (meter, -60.0f);
            const float fill = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
            g.setColour (engine.clipped() ? danger : (db > -6.0f ? warn : good));
            g.fillRoundedRectangle (m.withWidth (m.getWidth() * fill), 2.0f);
            g.setColour (label);
            g.setFont (fonts::ui (11.0f));
            const double sr = engine.sampleRate();
            g.drawText (ok ? (juce::String (sr / 1000.0, std::abs (sr - 44100.0) < 1.0 ? 1 : 0) + " kHz  " + juce::String::fromUTF8 ("\xc2\xb7") + "  "
                              + juce::String (engine.bufferSize()) + " samples" + (engine.clipped() ? "  " + juce::String::fromUTF8 ("\xc2\xb7") + "  CLIPPING, turn down" : juce::String()))
                           : juce::String ("AUDIO: choose your interface"),
                        c, juce::Justification::centredLeft, true);
        }

        // tempo
        drawLabel (g, "Test tempo", tempoCell.reduced (18, 13).removeFromTop (14));

        // link
        {
            auto c = linkCell.reduced (18, 13);
            drawLabel (g, "BR41NROD", c.removeFromTop (14));
            const bool sent = lastSendId.isNotEmpty();
            const bool took = sent && applied.id == lastSendId;
            g.setColour (took ? goodSoft : (sent ? warn : textMuted));
            g.setFont (fonts::ui (13.5f, true));
            g.drawText (took ? "Offsets applied" : (sent ? "Waiting for BR41NROD" : "Nothing sent yet"), c.removeFromTop (22), juce::Justification::centredLeft, true);
            g.setColour (label);
            g.setFont (fonts::ui (11.0f));
            g.drawText (took ? juce::String (applied.devices) + " devices, " + applied.when.formatted ("%H:%M")
                             : (sent ? "starts when BR41NROD runs" : "measure, then send"),
                        c, juce::Justification::centredLeft, true);
        }
    }

    void MainComponent::drawStrip (juce::Graphics& g, juce::Rectangle<float> r, const DeviceResult& res, double range, bool compact)
    {
        g.setColour (inset);
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (border);
        g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, 1.0f);
        auto inner = r.reduced (6.0f, 4.0f);
        auto xOf = [&] (double v) { return inner.getX() + (float) juce::jlimit (0.0, 1.0, v / range) * inner.getWidth(); };

        // grid every 5 ms (10 for long ranges)
        const double step = range > 60 ? 20.0 : (range > 30 ? 10.0 : 5.0);
        for (double v = 0; v <= range + 0.01; v += step)
        {
            g.setColour (v < 0.01 ? borderHi : border.withAlpha (0.8f));
            g.fillRect (juce::Rectangle<float> (xOf (v), inner.getY(), 1.0f, inner.getHeight()));
        }

        auto lane = [&] (const Stats& s, juce::Rectangle<float> l, juce::Colour c)
        {
            if (! s.valid()) return;
            const float x0 = xOf (s.meanMs - s.jitterMs), x1 = xOf (s.meanMs + s.jitterMs);
            g.setColour (c.withAlpha (0.13f));
            g.fillRect (juce::Rectangle<float> (x0, l.getY(), juce::jmax (1.0f, x1 - x0), l.getHeight()));
            g.setColour (c.withAlpha (0.65f));
            const float d = compact ? 3.0f : 4.0f;
            int i = 0;
            for (double v : s.values)
            {
                // spread the dots a little vertically so they do not hide each other
                const float y = l.getY() + l.getHeight() * (0.25f + 0.5f * (float) ((i++ * 7) % 11) / 10.0f);
                g.fillEllipse (xOf (v) - d / 2, y - d / 2, d, d);
            }
            g.setColour (c);
            g.fillRect (juce::Rectangle<float> (xOf (s.latencyMs) - 1.0f, l.getY() - 1.0f, 2.0f, l.getHeight() + 2.0f));
        };

        const bool two = res.hasNotes && res.notes.valid() && res.clockUsable();
        if (two)
        {
            auto top = inner.removeFromTop (inner.getHeight() / 2);
            lane (res.notes, top.reduced (0, 1.5f), textMuted);
            lane (res.clock, inner.reduced (0, 1.5f), blue);
        }
        else if (res.clockUsable()) lane (res.clock, inner, blue);
        else lane (res.notes, inner, blue);
    }

    void MainComponent::paintTimingMap (juce::Graphics& g, juce::Rectangle<int> area)
    {
        drawPanel (g, area.toFloat());
        auto r = area.reduced (18, 14);
        auto head = r.removeFromTop (16);
        drawLabel (g, "Timing map", head);
        g.setColour (textOff);
        g.setFont (fonts::ui (11.0f));
        g.drawText ("how late each device sounds after the MIDI goes out", head.withTrimmedLeft (100), juce::Justification::centredLeft, true);
        r.removeFromTop (10);

        struct Lane { juce::String name; const DeviceResult* res; double off; };
        std::vector<Lane> lanes;
        for (const auto& [n, res] : results)
        {
            auto s = setups.find (n);
            if (res.main().valid() && (s == setups.end() || s->second.include)) lanes.push_back ({ n, &res, offsetFor (n) });
        }
        std::sort (lanes.begin(), lanes.end(), [] (const Lane& a, const Lane& b) { return a.res->latency() < b.res->latency(); });

        if (lanes.empty())
        {
            drawWrapped (g, "Measure your devices and they line up here: the fastest at the top, the latest at the bottom. "
                            "Dots are single hits, the bar is the typical delay, the shaded band shows how much it wobbles.",
                         r, fonts::ui (13.0f), textMuted);
            return;
        }

        const double range = mapRangeMs();
        const int nameW = 118, valueW = 96;
        auto axis = r.removeFromBottom (16);
        const int laneH = juce::jlimit (22, 46, r.getHeight() / juce::jmax (1, (int) lanes.size()));
        for (const auto& l : lanes)
        {
            auto row = r.removeFromTop (laneH);
            g.setColour (text);
            g.setFont (fonts::ui (12.5f, true));
            g.drawText (l.name, row.removeFromLeft (nameW), juce::Justification::centredLeft, true);
            auto val = row.removeFromRight (valueW);
            g.setColour (qualityColour (rate (l.res->main())));
            g.setFont (fonts::mono (13.0f, true));
            g.drawText (ms (l.res->latency()), val.removeFromTop (val.getHeight() / 2 + 2), juce::Justification::bottomRight);
            const bool ref = std::abs (l.off) < 0.05;
            g.setColour (ref ? goodSoft : blue);
            g.setFont (fonts::mono (11.0f));
            g.drawText (ref ? "REF" : signedMs (l.off), val, juce::Justification::topRight);
            drawStrip (g, row.toFloat().reduced (6.0f, 3.0f), *l.res, range, false);
        }

        // axis labels under the strips
        auto ax = axis.withTrimmedLeft (nameW + 12).withTrimmedRight (valueW + 12).toFloat();
        const double step = range > 60 ? 20.0 : (range > 30 ? 10.0 : 5.0);
        g.setFont (fonts::mono (10.0f));
        g.setColour (label);
        for (double v = 0; v <= range + 0.01; v += step)
        {
            const float x = ax.getX() + (float) (v / range) * ax.getWidth();
            g.drawText (juce::String ((int) v) + (v + step > range + 0.01 ? " ms" : ""), juce::Rectangle<float> (x - 30, ax.getY(), 60, ax.getHeight()),
                        juce::Justification::centred);
        }
    }

    void MainComponent::paintScope (juce::Graphics& g, juce::Rectangle<int> area)
    {
        drawPanel (g, area.toFloat());
        auto r = area.reduced (18, 12);
        auto head = r.removeFromTop (16);
        drawLabel (g, "Input", head);
        const bool signal = meter > 0.003f;
        drawLed (g, { (float) head.getRight() - 6.0f, (float) head.getCentreY() }, 7.0f, engine.clipped() ? danger : good, signal);
        g.setColour (label);
        g.setFont (fonts::mono (10.5f));
        g.drawText (meter > 0.00001f ? juce::String (juce::Decibels::gainToDecibels (meter), 1) + " dBFS" : "-- dBFS",
                    head.withTrimmedRight (16), juce::Justification::centredRight);
        r.removeFromTop (8);

        auto scope = r.toFloat();
        g.setColour (inset);
        g.fillRoundedRectangle (scope, 4.0f);
        g.setColour (border);
        g.drawRoundedRectangle (scope.reduced (0.5f), 4.0f, 1.0f);
        g.setColour (border.withAlpha (0.7f));
        g.fillRect (juce::Rectangle<float> (scope.getX() + 4, scope.getCentreY(), scope.getWidth() - 8, 1.0f));

        const double spanMs = 2000.0;
        double first = 0;
        if (! engine.latest (spanMs, scopeBuffer, first) || scopeBuffer.empty()) return;
        const double last = first + scopeBuffer.size() * 1000.0 / engine.timeMap.sampleRate();
        auto inner = scope.reduced (6.0f, 6.0f);
        const int w = (int) inner.getWidth();
        const double startMs = last - spanMs;

        // markers of the running test
        for (double t : tester.markers())
            if (t >= startMs && t <= last)
            {
                const float x = inner.getX() + (float) ((t - startMs) / spanMs) * inner.getWidth();
                g.setColour (blue.withAlpha (0.28f));
                g.fillRect (juce::Rectangle<float> (x, inner.getY(), 1.0f, inner.getHeight()));
            }

        // min/max per pixel column; quiet signals are shown bigger so you can see the noise
        float pk = 0.0f;
        for (float v : scopeBuffer) pk = juce::jmax (pk, std::abs (v));
        const float gain = 1.0f / juce::jlimit (0.02f, 1.0f, pk * 1.15f);
        const double perPx = spanMs / w;
        const double rate = engine.timeMap.sampleRate();
        juce::Path p;
        for (int x = 0; x < w; ++x)
        {
            const double t0 = startMs + x * perPx;
            auto a = (long long) ((t0 - first) * rate / 1000.0);
            auto b = (long long) ((t0 + perPx - first) * rate / 1000.0);
            a = juce::jlimit (0LL, (long long) scopeBuffer.size(), a);
            b = juce::jlimit (0LL, (long long) scopeBuffer.size(), b);
            if (b <= a) continue;
            float lo = 1.0f, hi = -1.0f;
            for (auto i = a; i < b; ++i) { lo = juce::jmin (lo, scopeBuffer[(size_t) i]); hi = juce::jmax (hi, scopeBuffer[(size_t) i]); }
            const float cy = inner.getCentreY(), hh = inner.getHeight() * 0.5f;
            const float y0 = cy - juce::jlimit (-1.0f, 1.0f, hi * gain) * hh, y1 = cy - juce::jlimit (-1.0f, 1.0f, lo * gain) * hh;
            p.addRectangle (inner.getX() + (float) x, y0, 1.0f, juce::jmax (1.0f, y1 - y0));
        }
        g.setColour (blue.withAlpha (0.25f));
        g.fillPath (p, juce::AffineTransform::translation (0.0f, 0.0f));
        g.setColour (blue.withAlpha (0.9f));
        g.fillPath (p);
        g.setColour (textOff);
        g.setFont (fonts::mono (9.5f));
        g.drawText ("2 s", scope.reduced (8, 4), juce::Justification::bottomLeft);
        g.drawText ("x" + juce::String (gain, gain < 10 ? 1 : 0), scope.reduced (8, 4), juce::Justification::topRight);
    }

    void MainComponent::paintGuide (juce::Graphics& g, juce::Rectangle<int> area)
    {
        drawPanel (g, area.toFloat());
        auto r = area.reduced (18, 14);

        auto footer = r.removeFromBottom (notice.isNotEmpty() ? 38 : 0);
        if (notice.isNotEmpty())
        {
            g.setColour (noticeIsProblem ? warnWell : goodWell.withAlpha (0.6f));
            g.fillRoundedRectangle (footer.toFloat(), 4.0f);
            g.setColour (noticeIsProblem ? warn : goodSoft);
            g.setFont (fonts::ui (12.0f));
            g.drawFittedText (notice, footer.reduced (10, 2), juce::Justification::centredLeft, 2);
            r.removeFromBottom (10);
        }

        if (waitingFor.isNotEmpty())
        {
            drawLabel (g, "Next device", r.removeFromTop (14), juce::Justification::centredLeft, blue);
            g.setColour (text);
            g.setFont (fonts::ui (20.0f, true));
            g.drawText (waitingFor, r.removeFromTop (30), juce::Justification::centredLeft, true);
            r.removeFromTop (4);
            drawWrapped (g, "Plug the audio out of " + waitingFor + " into " + engine.inputChoiceName() + ", then press GO.\n\n"
                            "Every device already reaches the input through a mixer? Switch on ALL ON ONE MIXER and it runs straight through.",
                         r.withTrimmedBottom (44), fonts::ui (13.0f), textMuted);
            return;
        }

        if (tester.busy())
        {
            drawLabel (g, "Measuring", r.removeFromTop (14), juce::Justification::centredLeft, blue);
            g.setColour (text);
            g.setFont (fonts::ui (20.0f, true));
            g.drawText (tester.deviceName(), r.removeFromTop (30), juce::Justification::centredLeft, true);
            g.setColour (textMuted);
            g.setFont (fonts::ui (13.0f));
            g.drawText (tester.status(), r.removeFromTop (22), juce::Justification::centredLeft, true);
            r.removeFromTop (6);
            auto bar = r.removeFromTop (8).toFloat();
            g.setColour (inset);
            g.fillRoundedRectangle (bar, 4.0f);
            g.setColour (blue);
            g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * tester.progress()), 4.0f);
            r.removeFromTop (12);
            drawWrapped (g, tester.getPhase() == Tester::Phase::clock
                                ? "The device plays its own pattern to SYNC0P's clock. Every hit is compared with the beat."
                                : "Keep it quiet for a moment. Each test note is timed from the moment it leaves the computer until it is heard.",
                         r, fonts::ui (12.5f), label);
            return;
        }

        drawLabel (g, "How it works", r.removeFromTop (14));
        r.removeFromTop (8);
        const juce::String steps[] = {
            "Choose your audio interface (AUDIO) and the input the cable goes into.",
            "Connect the audio out of a device to that input. Reverb and delay off, a short punchy sound on the test note.",
            "MEASURE plays 12 test notes. With CLOCK TEST the device then plays its own pattern to SYNC0P's clock (a kick on every beat is perfect).",
            "SEND TO BR41NROD sets the clock offset of each device. The fastest stays at 0, the others get their clock earlier.",
        };
        for (int i = 0; i < 4 && r.getHeight() > 20; ++i)
        {
            auto num = r.withWidth (26);
            g.setColour (blue);
            g.setFont (fonts::mono (13.0f, true));
            g.drawText (juce::String (i + 1), num.removeFromTop (17), juce::Justification::centredLeft);
            const int used = drawWrapped (g, steps[i], r.withTrimmedLeft (26), fonts::ui (12.5f), textMuted);
            r.removeFromTop (used + 10);
        }
    }
}
