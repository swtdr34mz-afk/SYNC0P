#pragma once
// Hand-over to BR41NROD. SYNC0P writes "SYNC0P Offsets.json" into the shared SWTD AUDIO
// settings folder; BR41NROD picks it up (right away while it runs, or at its next start),
// sets the clock offset of every device it knows by port name, and confirms by writing
// "SYNC0P Offsets.applied.json" next to it.
//
// File format (version 1):
// {
//   "format": "swtd-sync0p-offsets", "version": 1,
//   "id": "<unique per hand-over>", "created": "<ISO 8601>", "app": "SYNC0P 1.0.0",
//   "devices": [ { "port": "TR-8S", "offsetMs": -3.1, "latencyMs": 6.4, "jitterMs": 0.3,
//                  "source": "clock" | "notes", "role": "Drum machine", "clock": true, "channel": 10 } ]
// role, clock and channel are only used when BR41NROD does not know the device yet.
// }
// The applied file: { "id": "<same id>", "applied": "<ISO 8601>", "devices": 3 }

#include <juce_core/juce_core.h>

namespace swtd::sync0p::link
{
    struct Entry
    {
        juce::String port;
        double offsetMs = 0, latencyMs = 0, jitterMs = 0;
        juce::String source;
        juce::String role;     // BR41NROD role name: Synth, Drum machine, Sequencer
        bool clock = false;    // it follows a clock (the clock test worked)
        int channel = 1;
    };

    inline juce::File offsetsFile (const juce::File& folder)  { return folder.getChildFile ("SYNC0P Offsets.json"); }
    inline juce::File appliedFile (const juce::File& folder)  { return folder.getChildFile ("SYNC0P Offsets.applied.json"); }

    // Returns the id of the hand-over, empty on failure.
    inline juce::String write (const juce::File& folder, const std::vector<Entry>& entries, const juce::String& app, juce::String& error)
    {
        auto* root = new juce::DynamicObject();
        const auto id = juce::Uuid().toString();
        root->setProperty ("format", "swtd-sync0p-offsets");
        root->setProperty ("version", 1);
        root->setProperty ("id", id);
        root->setProperty ("created", juce::Time::getCurrentTime().toISO8601 (true));
        root->setProperty ("app", app);
        juce::Array<juce::var> list;
        for (const auto& e : entries)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("port", e.port);
            o->setProperty ("offsetMs", e.offsetMs);
            o->setProperty ("latencyMs", std::round (e.latencyMs * 100.0) / 100.0);
            o->setProperty ("jitterMs", std::round (e.jitterMs * 100.0) / 100.0);
            o->setProperty ("source", e.source);
            o->setProperty ("role", e.role);
            o->setProperty ("clock", e.clock);
            o->setProperty ("channel", e.channel);
            list.add (juce::var (o));
        }
        root->setProperty ("devices", list);

        if (! folder.isDirectory() && ! folder.createDirectory())
        {
            error = "Could not create " + folder.getFullPathName();
            return {};
        }
        juce::TemporaryFile tmp (offsetsFile (folder));
        if (! tmp.getFile().replaceWithText (juce::JSON::toString (juce::var (root))) || ! tmp.overwriteTargetFileWithTemporary())
        {
            error = "Could not write " + offsetsFile (folder).getFullPathName();
            return {};
        }
        return id;
    }

    struct Applied { juce::String id; juce::Time when; int devices = 0; };

    inline Applied readApplied (const juce::File& folder)
    {
        Applied a;
        const auto f = appliedFile (folder);
        if (! f.existsAsFile()) return a;
        const auto v = juce::JSON::parse (f.loadFileAsString());
        a.id = v.getProperty ("id", {}).toString();
        a.when = juce::Time::fromISO8601 (v.getProperty ("applied", {}).toString());
        a.devices = (int) v.getProperty ("devices", 0);
        return a;
    }
}
