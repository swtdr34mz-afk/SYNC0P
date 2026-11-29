#pragma once
// What the user sets up per device, and what came out of measuring it.

#include <juce_core/juce_core.h>

#include "Measure.h"

#include <cmath>
#include <limits>

namespace swtd::sync0p
{
    enum class Role { synth = 0, drums = 1, sequencer = 2 };

    inline juce::String roleName (Role r)
    {
        switch (r)
        {
            case Role::drums:     return "Drum machine";
            case Role::sequencer: return "Groovebox / sequencer";
            case Role::synth:
            default:              return "Synth";
        }
    }

    struct DeviceSetup
    {
        juce::String name;
        bool include = true;
        Role role = Role::synth;
        int channel = 1;
        int note = 60;
        bool clockTest = false;   // plays its own pattern to our clock

        juce::var toVar() const
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("name", name);
            o->setProperty ("include", include);
            o->setProperty ("role", (int) role);
            o->setProperty ("channel", channel);
            o->setProperty ("note", note);
            o->setProperty ("clockTest", clockTest);
            return juce::var (o);
        }

        static DeviceSetup fromVar (const juce::var& v)
        {
            DeviceSetup d;
            d.name = v.getProperty ("name", {}).toString();
            d.include = (bool) v.getProperty ("include", true);
            d.role = (Role) juce::jlimit (0, 2, (int) v.getProperty ("role", 0));
            d.channel = juce::jlimit (1, 16, (int) v.getProperty ("channel", 1));
            d.note = juce::jlimit (0, 127, (int) v.getProperty ("note", 60));
            d.clockTest = (bool) v.getProperty ("clockTest", false);
            return d;
        }

        // Sensible first values for a device we have not seen before.
        static DeviceSetup guess (const juce::String& portName)
        {
            DeviceSetup d;
            d.name = portName;
            const auto n = portName.toLowerCase();
            for (auto* k : { "tr-", "tr8", "rd-", "drum", "beats", "kick", "rhythm", "lxr", "erebus", "tanzb", "rytm", "machinedrum", "dfam" })
                if (n.contains (k)) { d.role = Role::drums; break; }
            for (auto* k : { "digitakt", "digitone", "octatrack", "mpc", "circuit", "sp-404", "model:", "deluge", "op-1", "op-z", "mc-", "polyend", "syntakt", "volca sample" })
                if (n.contains (k)) { d.role = Role::sequencer; break; }
            if (d.role != Role::synth) { d.note = 36; d.clockTest = true; }
            if (d.role == Role::drums) d.channel = 10;   // the usual drum channel (TR-8S, volca beats, ...)
            if (n.contains ("volca") && d.role == Role::synth) d.clockTest = false;
            return d;
        }
    };

    struct DeviceResult
    {
        Stats notes, clock;
        bool hasNotes = false, hasClock = false;
        float level = 0.0f;          // loudest hit, linear
        juce::String problem;        // shown when something did not work
        juce::Time when;

        bool measured() const { return hasNotes || hasClock; }
        bool clockUsable() const { return hasClock && clock.valid(); }

        // The delay that matters for the clock offset: the pattern measurement when there is one,
        // otherwise the note measurement.
        double latency() const
        {
            if (clockUsable()) return clock.latencyMs;
            if (hasNotes && notes.valid()) return notes.latencyMs;
            return std::numeric_limits<double>::quiet_NaN();
        }

        const Stats& main() const { return clockUsable() ? clock : notes; }

        static juce::var statsVar (const Stats& s)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("expected", s.expected);
            juce::Array<juce::var> vals;
            for (double v : s.values) vals.add (std::round (v * 1000.0) / 1000.0);
            o->setProperty ("values", vals);
            return juce::var (o);
        }

        static Stats statsFrom (const juce::var& v)
        {
            std::vector<double> vals;
            if (auto* a = v.getProperty ("values", {}).getArray())
                for (const auto& x : *a) vals.push_back ((double) x);
            return makeStats (vals, (int) v.getProperty ("expected", 0));
        }

        juce::var toVar() const
        {
            auto* o = new juce::DynamicObject();
            if (hasNotes) o->setProperty ("notes", statsVar (notes));
            if (hasClock) o->setProperty ("clock", statsVar (clock));
            o->setProperty ("level", level);
            o->setProperty ("problem", problem);
            o->setProperty ("when", when.toISO8601 (true));
            return juce::var (o);
        }

        static DeviceResult fromVar (const juce::var& v)
        {
            DeviceResult r;
            if (v.hasProperty ("notes")) { r.hasNotes = true; r.notes = statsFrom (v["notes"]); }
            if (v.hasProperty ("clock")) { r.hasClock = true; r.clock = statsFrom (v["clock"]); }
            r.level = (float) (double) v.getProperty ("level", 0.0);
            r.problem = v.getProperty ("problem", {}).toString();
            r.when = juce::Time::fromISO8601 (v.getProperty ("when", {}).toString());
            return r;
        }
    };
}
