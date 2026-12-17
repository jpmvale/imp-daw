#include "model/Assistant.h"
#include "model/Project.h"
#include "model/Language.h"
#include "model/Timeline.h"
#include "model/Patterns.h"
#include "model/DrumKit.h"
#include "model/SynthPresets.h"
#include "model/InstrumentLibrary.h"
#include "model/SampleLibrary.h"
#include "model/Manual.h"
#include <map>

#if JUCE_LINUX || JUCE_MAC || JUCE_BSD
 #include <sys/stat.h>
#endif

namespace imp
{
namespace
{
    /** JSON object builder: Obj() ("name", x) ("bpm", 120) */
    struct Obj
    {
        juce::DynamicObject::Ptr o { new juce::DynamicObject() };
        Obj& operator() (const juce::Identifier& key, const juce::var& value)   { o->setProperty (key, value); return *this; }
        operator juce::var() const                                              { return juce::var (o.get()); }
    };

    juce::var array (std::initializer_list<juce::var> items)
    {
        juce::Array<juce::var> a;
        for (auto& i : items) a.add (i);
        return a;
    }

    double round2 (double v)   { return std::round (v * 100.0) / 100.0; }

    // The drum rows in step-sequencer order (DrumKit order)
    const juce::StringArray& drumRows()
    {
        static const juce::StringArray rows { "kick", "snare", "clap", "closed_hat", "open_hat", "tom", "rim", "crash" };
        return rows;
    }

    juce::String noteName (int pitch)
    {
        static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        return juce::String (names[((pitch % 12) + 12) % 12]) + juce::String (pitch / 12 - 1);
    }

    /** Matches a name the model wrote against a list (Portuguese data names, shown translated). */
    int findName (const juce::StringArray& portuguese, const juce::String& wanted)
    {
        const auto w = SampleLibrary::normalise (wanted.trim());
        if (w.isEmpty()) return -1;
        for (int i = 0; i < portuguese.size(); ++i)
            if (SampleLibrary::normalise (portuguese[i]) == w || SampleLibrary::normalise (Language::translate (portuguese[i])) == w)
                return i;
        for (int i = 0; i < portuguese.size(); ++i)
            if (SampleLibrary::normalise (portuguese[i]).contains (w) || SampleLibrary::normalise (Language::translate (portuguese[i])).contains (w))
                return i;
        return -1;
    }
}

//==============================================================================
namespace AssistantTools
{
namespace
{
    using Result = AssistantTools::Result;

    Result fail (const juce::String& message)     { return { message, true, {} }; }
    Result done (const juce::var& json, const juce::String& summary = {})
    {
        return { juce::JSON::toString (json, true), false, summary };
    }

    juce::Array<te::AudioTrack*> getTracks (Project& p)   { return te::getAudioTracks (p.getEdit()); }

    juce::String listTracks (Project& p)
    {
        juce::StringArray names;
        auto tracks = getTracks (p);
        for (int i = 0; i < tracks.size(); ++i)
            names.add (juce::String (i) + " \"" + tracks[i]->getName() + "\"");
        return names.isEmpty() ? juce::String ("The project has no tracks.") : "Tracks: " + names.joinIntoString (", ") + ".";
    }

    te::AudioTrack* findTrack (Project& p, const juce::var& v, juce::String& error)
    {
        auto tracks = getTracks (p);
        int index = -1;
        if (v.isInt() || v.isInt64() || v.isDouble())
            index = (int) v;
        else if (const auto s = v.toString().trim(); s.isNotEmpty() && s.containsOnly ("0123456789"))
            index = s.getIntValue();
        else if (s.isNotEmpty())
        {
            for (int i = 0; i < tracks.size() && index < 0; ++i)
                if (tracks[i]->getName().equalsIgnoreCase (s))
                    index = i;
            for (int i = 0; i < tracks.size() && index < 0; ++i)
                if (tracks[i]->getName().containsIgnoreCase (s))
                    index = i;
        }
        if (juce::isPositiveAndBelow (index, tracks.size()))
            return tracks[index];
        error = "No track " + juce::JSON::toString (v, true) + ". " + listTracks (p);
        return nullptr;
    }

    te::Clip* findClip (te::AudioTrack& track, const juce::var& v, juce::String& error)
    {
        const auto& clips = track.getClips();
        const int i = v.isVoid() ? -1 : (int) v;
        if (juce::isPositiveAndBelow (i, clips.size()))
            return clips[i];
        error = "No clip " + v.toString() + " on track \"" + track.getName() + "\" (it has " + juce::String (clips.size()) + " clips, numbered from 0).";
        return nullptr;
    }

    double barToBeat (te::Edit& edit, int bar)   { return Timeline::getBarStartBeat (edit, std::max (1, bar) - 1); }

    juce::var position (te::Edit& edit, double beat)
    {
        const int bar = Timeline::getBarAt (edit, beat);
        Obj o;
        o ("bar", bar + 1);
        const double offset = beat - Timeline::getBarStartBeat (edit, bar);
        if (offset > 1.0e-3)
            o ("beat_in_bar", round2 (offset));
        return o;
    }

    juce::String kindName (te::AudioTrack& t)
    {
        switch (getTrackKind (t))
        {
            case TrackKind::drums:      return "drums";
            case TrackKind::instrument: return "instrument";
            case TrackKind::audio:      return "audio";
            case TrackKind::returnBus:  return "return";
        }
        return {};
    }

    juce::String stepRow (te::StepClip::Pattern& pattern, int channel)
    {
        juce::String s;
        const auto velocities = pattern.getVelocities (channel);
        for (int i = 0; i < pattern.getNumNotes(); ++i)
        {
            if (! pattern.getNote (channel, i)) { s << '.'; continue; }
            const int v = i < velocities.size() ? velocities[i] : 127;
            s << (v >= 115 ? 'X' : v >= 80 ? 'x' : 'o');
        }
        return s;
    }

    juce::var describeClip (te::Edit& edit, te::Clip& c, int index)
    {
        Obj o;
        o ("index", index) ("name", c.getName());
        const double start = c.getStartBeat().inBeats();
        o ("start", position (edit, start)) ("length_beats", round2 (c.getEndBeat().inBeats() - start));

        if (auto midi = dynamic_cast<te::MidiClip*> (&c))
        {
            const auto& notes = midi->getSequence().getNotes();
            o ("type", "midi") ("notes", notes.size());
            if (! notes.isEmpty())
            {
                int lo = 127, hi = 0;
                for (auto n : notes) { lo = std::min (lo, n->getNoteNumber()); hi = std::max (hi, n->getNoteNumber()); }
                o ("range", noteName (lo) + "-" + noteName (hi));
            }
        }
        else if (auto step = dynamic_cast<te::StepClip*> (&c))
        {
            auto pattern = step->getPattern (0);
            Obj rows;
            for (int ch = 0; ch < std::min (drumRows().size(), step->getChannels().size()); ++ch)
            {
                const auto row = stepRow (pattern, ch);
                if (row.containsAnyOf ("xXo"))
                    rows (drumRows()[ch], row);
            }
            o ("type", "drum_pattern") ("steps", pattern.getNumNotes()) ("rows", rows);
        }
        else if (auto audio = dynamic_cast<te::WaveAudioClip*> (&c))
        {
            o ("type", "audio") ("file", audio->getOriginalFile().getFileName());
        }
        return o;
    }

    juce::String describeSound (Project& p, te::AudioTrack& t)
    {
        if (getTrackKind (t) == TrackKind::drums)
        {
            const int i = DrumKit::getKitIds().indexOf (p.getDrumKit (t));
            return "drum kit: " + DrumKit::getKitNames()[std::max (0, i)];
        }
        for (auto plugin : p.getUserPlugins (t))
        {
            if (Project::isMidiEffect (*plugin))
                continue;
            if (auto fourOsc = dynamic_cast<te::FourOscPlugin*> (plugin))
                return "synth: " + Language::translate (fourOsc->state.getProperty ("impPreset").toString());
            if (auto sampler = Project::getSampler (t); sampler != nullptr && sampler == plugin)
                return "sampler";
            return Language::translate (plugin->getName());
        }
        return {};
    }

    //==============================================================================
    Result getProject (Context& c, const juce::var&)
    {
        auto& p = c.project;
        auto& edit = p.getEdit();
        Obj out;
        out ("name", p.getName()) ("bpm", round2 (p.getBpm()))
            ("time_signature", juce::String (Timeline::getBeatsPerBar (edit, 0.0)) + "/4");

        const auto tempos = Timeline::getTempoChanges (edit);
        if (tempos.size() > 1)
        {
            juce::Array<juce::var> list;
            for (auto& t : tempos)
                list.add (Obj() ("at", position (edit, t.beat)) ("bpm", round2 (t.bpm)));
            out ("tempo_changes", list);
        }

        auto& transport = p.getTransport();
        const auto loop = transport.getLoopRange();
        const double loopStart = edit.tempoSequence.toBeats (loop.getStart()).inBeats();
        const double loopEnd = edit.tempoSequence.toBeats (loop.getEnd()).inBeats();
        out ("loop", Obj() ("on", transport.looping.get()) ("start", position (edit, loopStart)) ("length_beats", round2 (loopEnd - loopStart)));

        juce::Array<juce::var> markers;
        for (auto& m : Timeline::getMarkers (edit))
            markers.add (Obj() ("name", m.name) ("at", position (edit, m.beat)));
        if (! markers.isEmpty())
            out ("markers", markers);

        juce::Array<juce::var> tracks;
        int numClips = 0;
        auto list = getTracks (p);
        for (int i = 0; i < list.size(); ++i)
        {
            auto& t = *list[i];
            Obj o;
            o ("index", i) ("name", t.getName()) ("kind", kindName (t));
            if (const auto sound = describeSound (p, t); sound.isNotEmpty())
                o ("sound", sound);
            if (auto vol = Project::getVolumePlugin (t))
                o ("volume_db", round2 (vol->getVolumeDb())) ("pan", round2 (vol->getPan()));
            o ("mute", t.isMuted (false)) ("solo", t.isSolo (false));

            juce::Array<juce::var> plugins;
            for (auto plugin : p.getUserPlugins (t))
                plugins.add (Language::translate (plugin->getName()));
            o ("devices", plugins);

            juce::Array<juce::var> clips;
            for (int ci = 0; ci < t.getClips().size(); ++ci)
                if (++numClips <= 300)
                    clips.add (describeClip (edit, *t.getClips()[ci], ci));
            o ("clips", clips);
            tracks.add (o);
        }
        out ("tracks", tracks);
        if (numClips > 300)
            out ("note", "Only the first 300 clips are listed.");
        return done (out);
    }

    Result getClipNotes (Context& c, const juce::var& in)
    {
        juce::String error;
        auto track = findTrack (c.project, in["track"], error);
        auto clip = track != nullptr ? findClip (*track, in["clip"], error) : nullptr;
        if (clip == nullptr)
            return fail (error);

        if (auto midi = dynamic_cast<te::MidiClip*> (clip))
        {
            juce::Array<juce::var> notes;
            const double offset = midi->getOffsetInBeats().inBeats();
            for (auto n : midi->getSequence().getNotes())
            {
                if (notes.size() >= 1000) break;
                notes.add (Obj() ("pitch", n->getNoteNumber()) ("name", noteName (n->getNoteNumber()))
                                 ("start", round2 (n->getStartBeat().inBeats() - offset))
                                 ("length", round2 (n->getLengthBeats().inBeats())) ("velocity", n->getVelocity()));
            }
            return done (Obj() ("clip", describeClip (c.project.getEdit(), *clip, track->getClips().indexOf (clip)))
                               ("note", "start and length in beats from the start of the clip")
                               ("notes", notes));
        }
        if (auto step = dynamic_cast<te::StepClip*> (clip))
        {
            auto pattern = step->getPattern (0);
            Obj rows;
            for (int ch = 0; ch < std::min (drumRows().size(), step->getChannels().size()); ++ch)
                rows (drumRows()[ch], stepRow (pattern, ch));
            return done (Obj() ("steps", pattern.getNumNotes()) ("rows", rows));
        }
        return fail ("That clip is audio: it has no notes.");
    }

    Result setTempo (Context& c, const juce::var& in)
    {
        const double bpm = in["bpm"];
        if (bpm < 20.0 || bpm > 300.0)
            return fail ("bpm must be between 20 and 300.");
        c.project.setBpm (bpm);
        return done (Obj() ("bpm", round2 (c.project.getBpm())), "Andamento: "_t + juce::String (round2 (bpm)) + " BPM");
    }

    Result addTrack (Context& c, const juce::var& in)
    {
        auto& p = c.project;
        const auto kind = in["kind"].toString();
        const auto name = in["name"].toString().trim();
        const auto sound = in["sound"].toString().trim();
        te::AudioTrack* track = nullptr;

        if (kind == "drums")
        {
            int kit = 0;
            if (sound.isNotEmpty() && (kit = std::max (DrumKit::getKitIds().indexOf (sound), findName (DrumKit::getKitNames(), sound))) < 0)
                return fail ("Unknown drum kit \"" + sound + "\". Kits: " + DrumKit::getKitIds().joinIntoString (", "));
            track = p.addDrumTrack (name);
            if (track != nullptr && kit > 0)
                p.setDrumKit (*track, DrumKit::getKitIds()[kit]);
        }
        else if (kind == "synth")
        {
            int preset = SynthPresets::defaultPreset;
            if (sound.isNotEmpty() && (preset = findName (SynthPresets::getNames(), sound)) < 0)
                return fail ("Unknown synth preset \"" + sound + "\". Presets: " + Language::translateAll (SynthPresets::getNames()).joinIntoString (", "));
            track = p.addInstrumentTrack (name);
            if (track != nullptr)
                if (auto synth = track->pluginList.findFirstPluginOfType<te::FourOscPlugin>())
                    SynthPresets::apply (*synth, preset);
        }
        else if (kind == "instrument")
        {
            juce::String id;
            for (auto& i : InstrumentLibrary::getInstruments())
                if (i.id == sound || SampleLibrary::normalise (Language::translate (i.name)) == SampleLibrary::normalise (sound)
                      || SampleLibrary::normalise (i.name) == SampleLibrary::normalise (sound))
                    id = i.id;
            if (id.isEmpty())
            {
                juce::StringArray ids;
                for (auto& i : InstrumentLibrary::getInstruments()) ids.add (i.id);
                return fail ("Unknown instrument \"" + sound + "\". Instruments: " + ids.joinIntoString (", "));
            }
            track = p.addLibraryInstrumentTrack (id);
            if (track != nullptr && name.isNotEmpty())
                track->setName (name);
        }
        else if (kind == "bass808")   track = p.add808Track (name);
        else if (kind == "audio")     track = p.addAudioTrack (name);
        else
            return fail ("kind must be drums, synth, instrument, bass808 or audio.");

        if (track == nullptr)
            return fail ("The track could not be created.");
        return done (Obj() ("index", getTracks (p).indexOf (track)) ("name", track->getName()) ("kind", kindName (*track))
                           ("sound", describeSound (p, *track)),
                     "Nova faixa: "_t + track->getName());
    }

    Result writeMidiClip (Context& c, const juce::var& in)
    {
        auto& p = c.project;
        auto& edit = p.getEdit();
        juce::String error;
        auto track = findTrack (p, in["track"], error);
        if (track == nullptr)
            return fail (error);
        if (! isMidiTrack (*track))
            return fail ("\"" + track->getName() + "\" is an audio track: MIDI notes go on instrument or drum tracks.");

        const auto* notes = in["notes"].getArray();
        if (notes == nullptr || notes->isEmpty())
            return fail ("notes must be a non-empty array.");
        if (notes->size() > 2000)
            return fail ("At most 2000 notes per clip.");

        struct N { int pitch; double start, length; int velocity; };
        std::vector<N> list;
        double end = 0.0;
        for (auto& n : *notes)
        {
            N note { (int) n["pitch"], (double) n["start"], (double) n["length"], n.hasProperty ("velocity") ? (int) n["velocity"] : 100 };
            if (! juce::isPositiveAndBelow (note.pitch, 128) || note.start < 0.0 || note.length <= 0.0)
                return fail ("Each note needs pitch 0-127, start >= 0 and length > 0 (beats). Got: " + juce::JSON::toString (n, true));
            note.velocity = juce::jlimit (1, 127, note.velocity);
            end = std::max (end, note.start + note.length);
            list.push_back (note);
        }

        const int bar = in.hasProperty ("bar") ? (int) in["bar"] : 1;
        const double start = barToBeat (edit, bar);
        double length = in.hasProperty ("length_beats") ? (double) in["length_beats"] : 0.0;
        if (length <= 0.0)
        {
            // Up to the end of the bar where the last note ends
            const int lastBar = Timeline::getBarAt (edit, start + end - 1.0e-3);
            length = std::max (Timeline::getBarStartBeat (edit, lastBar + 1) - start, 1.0);
        }

        const bool replace = in.hasProperty ("replace") ? (bool) in["replace"] : true;
        int removed = 0;
        if (replace)
        {
            juce::Array<te::Clip*> overlapping;
            for (auto clip : track->getClips())
                if (clip->getStartBeat().inBeats() < start + length - 1.0e-6 && clip->getEndBeat().inBeats() > start + 1.0e-6)
                    overlapping.add (clip);
            for (auto clip : overlapping)
                p.deleteClip (*clip);
            removed = overlapping.size();
        }

        auto clip = p.addMidiClip (*track, te::BeatPosition::fromBeats (start), te::BeatDuration::fromBeats (length));
        if (clip == nullptr)
            return fail ("The clip could not be created.");
        if (const auto name = in["name"].toString().trim(); name.isNotEmpty())
            clip->setName (name);
        auto& um = edit.getUndoManager();
        for (auto& n : list)
            clip->getSequence().addNote (n.pitch, te::BeatPosition::fromBeats (n.start), te::BeatDuration::fromBeats (n.length), n.velocity, 0, &um);

        Obj out;
        out ("clip", describeClip (edit, *clip, track->getClips().indexOf (clip)));
        if (removed > 0)
            out ("replaced_clips", removed);
        return done (out, juce::String (list.size()) + " notas em "_t + track->getName() + " (" + "compasso"_t + " " + juce::String (bar) + ")");
    }

    Result setDrumPattern (Context& c, const juce::var& in)
    {
        auto& p = c.project;
        auto& edit = p.getEdit();
        juce::String error;
        auto track = findTrack (p, in["track"], error);
        if (track == nullptr)
            return fail (error);
        if (getTrackKind (*track) != TrackKind::drums)
            return fail ("\"" + track->getName() + "\" is not a drum track. Add one with add_track (kind drums).");

        // Check the rows before changing anything
        std::vector<std::pair<int, juce::String>> rows;
        int numSteps = 0;
        if (auto* props = in["rows"].getDynamicObject())
        {
            for (auto& prop : props->getProperties())
            {
                const int row = drumRows().indexOf (prop.name.toString());
                if (row < 0)
                    return fail ("Unknown row \"" + prop.name.toString() + "\". Rows: " + drumRows().joinIntoString (", "));
                const auto steps = prop.value.toString().removeCharacters (" |");
                if (steps.length() != 8 && steps.length() != 16 && steps.length() != 32)
                    return fail ("Row \"" + prop.name.toString() + "\" has " + juce::String (steps.length()) + " steps: use 8, 16 or 32.");
                if (numSteps != 0 && steps.length() != numSteps)
                    return fail ("All rows must have the same number of steps.");
                numSteps = steps.length();
                rows.push_back ({ row, steps });
            }
        }

        int groove = -1;
        if (const auto name = in["groove"].toString(); name.isNotEmpty())
            if ((groove = findName (Patterns::getDrumPatternNames(), name)) < 0)
                return fail ("Unknown groove \"" + name + "\". Grooves: " + Language::translateAll (Patterns::getDrumPatternNames()).joinIntoString (", "));
        if (rows.empty() && groove < 0 && ! (bool) in["clear"])
            return fail ("Give rows, a groove or clear.");

        // The pattern clip at that bar, or a new one
        const int bar = in.hasProperty ("bar") ? (int) in["bar"] : 1;
        const double start = barToBeat (edit, bar);
        te::StepClip* clip = nullptr;
        for (auto cl : track->getClips())
            if (auto s = dynamic_cast<te::StepClip*> (cl))
                if (s->getStartBeat().inBeats() <= start + 1.0e-6 && s->getEndBeat().inBeats() > start + 1.0e-6)
                    clip = s;
        if (clip == nullptr)
        {
            const int bars = in.hasProperty ("bars") ? juce::jlimit (1, 64, (int) in["bars"]) : 4;
            clip = p.addStepClip (*track, te::BeatPosition::fromBeats (start),
                                  te::BeatDuration::fromBeats (barToBeat (edit, bar + bars) - start));
            if (clip == nullptr)
                return fail ("The pattern clip could not be created.");
        }

        if (groove >= 0)
            Patterns::applyDrumPattern (*clip, groove);
        auto pattern = clip->getPattern (0);
        if ((bool) in["clear"])
            pattern.clear();
        if (numSteps > 0 && numSteps != pattern.getNumNotes())
        {
            pattern.setNumNotes (numSteps);
            pattern.setNoteLength (te::BeatDuration::fromBeats (0.25));
            clip->setLoopRangeBeats (te::BeatRange (te::BeatPosition(), te::BeatDuration::fromBeats (0.25 * numSteps)));
        }
        for (auto& [row, steps] : rows)
        {
            if (row >= clip->getChannels().size())
                return fail ("This pattern has no row " + drumRows()[row] + ".");
            juce::Array<int> velocities;
            for (int i = 0; i < steps.length(); ++i)
            {
                const auto ch = steps[i];
                const int v = ch == 'X' ? 127 : (ch == 'x' || ch == '*') ? 100 : (ch == 'o' || ch == 'g') ? 60
                            : (ch >= '1' && ch <= '9') ? (ch - '0') * 14 : 0;
                pattern.setNote (row, i, v > 0);
                velocities.add (v > 0 ? v : 127);
            }
            pattern.setVelocities (row, velocities);
        }

        return done (Obj() ("clip", describeClip (edit, *clip, track->getClips().indexOf (clip))),
                     "Padrão de bateria em "_t + track->getName() + " (" + "compasso"_t + " " + juce::String (bar) + ")");
    }

    Result addEffect (Context& c, const juce::var& in)
    {
        juce::String error;
        auto track = findTrack (c.project, in["track"], error);
        if (track == nullptr)
            return fail (error);
        const auto wanted = in["effect"].toString();
        const EffectType* type = nullptr;
        for (auto& e : getBuiltInEffects())
            if (e.xmlTypeName == wanted || SampleLibrary::normalise (e.displayName) == SampleLibrary::normalise (wanted))
                type = &e;
        if (type == nullptr)
            return fail ("Unknown effect \"" + wanted + "\". Use one of the effect types in the tool's list.");
        auto plugin = c.project.addEffect (*track, type->xmlTypeName);
        if (plugin == nullptr)
            return fail ("The effect could not be added.");
        juce::Array<juce::var> devices;
        for (auto pl : c.project.getUserPlugins (*track))
            devices.add (Language::translate (pl->getName()));
        return done (Obj() ("track", track->getName()) ("devices", devices),
                     type->displayName + " em "_t + track->getName());
    }

    Result setTrack (Context& c, const juce::var& in)
    {
        juce::String error;
        auto track = findTrack (c.project, in["track"], error);
        if (track == nullptr)
            return fail (error);
        juce::StringArray changes;
        if (const auto name = in["name"].toString().trim(); name.isNotEmpty())
        {
            track->setName (name);
            changes.add ("nome"_t);
        }
        auto vol = Project::getVolumePlugin (*track);
        if (in.hasProperty ("volume_db") && vol != nullptr)
        {
            vol->setVolumeDb ((float) juce::jlimit (-60.0, 6.0, (double) in["volume_db"]));
            changes.add ("volume"_t);
        }
        if (in.hasProperty ("pan") && vol != nullptr)
        {
            vol->setPan ((float) juce::jlimit (-1.0, 1.0, (double) in["pan"]));
            changes.add ("pan"_t);
        }
        if (in.hasProperty ("mute"))   { track->setMute ((bool) in["mute"]);  changes.add ("mudo"_t); }
        if (in.hasProperty ("solo"))   { track->setSolo ((bool) in["solo"]);  changes.add ("solo"_t); }
        if (changes.isEmpty())
            return fail ("Nothing to change: give name, volume_db, pan, mute or solo.");

        Obj out;
        out ("name", track->getName());
        if (vol != nullptr)
            out ("volume_db", round2 (vol->getVolumeDb())) ("pan", round2 (vol->getPan()));
        out ("mute", track->isMuted (false)) ("solo", track->isSolo (false));
        return done (out, track->getName() + ": " + changes.joinIntoString (", "));
    }

    Result deleteTrack (Context& c, const juce::var& in)
    {
        juce::String error;
        auto track = findTrack (c.project, in["track"], error);
        if (track == nullptr)
            return fail (error);
        const auto name = track->getName();
        c.project.deleteTrack (*track);
        return done (Obj() ("deleted", name), "Faixa apagada: "_t + name);
    }

    Result deleteClip (Context& c, const juce::var& in)
    {
        juce::String error;
        auto track = findTrack (c.project, in["track"], error);
        auto clip = track != nullptr ? findClip (*track, in["clip"], error) : nullptr;
        if (clip == nullptr)
            return fail (error);
        const auto name = clip->getName();
        c.project.deleteClip (*clip);
        return done (Obj() ("deleted", name) ("track", track->getName()), "Clipe apagado em "_t + track->getName());
    }

    Result searchSounds (Context& c, const juce::var& in)
    {
        if (c.library == nullptr)
            return fail ("The sound library isn't available.");
        if (c.library->getEntries().isEmpty())
            return fail ("The sound library is still being prepared. Try again in a few seconds.");

        SampleLibrary::Query q;
        q.text = in["query"].toString();
        if (const auto category = in["category"].toString(); category.isNotEmpty())
        {
            for (auto& cat : SampleLibrary::getCategories())
                if (cat.id == category || SampleLibrary::normalise (Language::translate (cat.label)) == SampleLibrary::normalise (category)
                      || SampleLibrary::normalise (cat.label) == SampleLibrary::normalise (category))
                    q.category = cat.id;
        }
        const auto kind = in["kind"].toString();
        q.kind = kind == "one_shot" ? (int) SampleLibrary::Kind::oneShot
               : kind == "loop"     ? (int) SampleLibrary::Kind::loop
               : kind == "midi"     ? (int) SampleLibrary::Kind::midi : -1;

        auto found = c.library->search (q);
        juce::Array<juce::var> list;
        for (int i = 0; i < std::min (15, found.size()); ++i)
        {
            const auto& e = found.getReference (i);
            int id = c.sounds.indexOf (e.file);
            if (id < 0)
            {
                c.sounds.add (e.file);
                id = c.sounds.size() - 1;
            }
            list.add (Obj() ("id", "s" + juce::String (id)) ("name", e.getName()) ("about", e.describe()));
        }
        return done (Obj() ("found", found.size()) ("sounds", list));
    }

    Result addSound (Context& c, const juce::var& in)
    {
        auto& p = c.project;
        const auto id = in["sound"].toString().trim();
        const int index = id.startsWithChar ('s') ? id.substring (1).getIntValue() : -1;
        if (! id.startsWithChar ('s') || ! juce::isPositiveAndBelow (index, c.sounds.size()))
            return fail ("Unknown sound id \"" + id + "\": use an id from search_sounds.");
        const auto file = c.sounds[index];
        if (! file.existsAsFile())
            return fail ("That sound's file is gone.");

        const int bar = in.hasProperty ("bar") ? (int) in["bar"] : 1;
        const double beat = barToBeat (p.getEdit(), bar);
        te::AudioTrack* track = nullptr;
        if (! in["track"].isVoid())
        {
            juce::String error;
            if ((track = findTrack (p, in["track"], error)) == nullptr)
                return fail (error);
        }

        const bool midi = file.hasFileExtension ("mid;midi");
        if (midi)
        {
            if (track == nullptr)
                track = p.addInstrumentTrack (file.getFileNameWithoutExtension());
            else if (! isMidiTrack (*track))
                return fail ("A MIDI file goes on an instrument track.");
            if (track == nullptr || p.importMidi (*track, file, te::BeatPosition::fromBeats (beat)) == nullptr)
                return fail ("The MIDI file could not be added.");
        }
        else if (track != nullptr && Project::getSampler (*track) != nullptr)
        {
            auto sampler = Project::getSampler (*track);
            if (! sampler->loadSound (file, sampler->rootNote.get()))
                return fail ("The sampler could not load the sound.");
            return done (Obj() ("track", track->getName()) ("loaded_into", "sampler"), "Som no sampler de "_t + track->getName());
        }
        else
        {
            if (track == nullptr)
                track = p.addAudioTrack (file.getFileNameWithoutExtension());
            else if (getTrackKind (*track) != TrackKind::audio)
                return fail ("\"" + track->getName() + "\" is not an audio or sampler track. Leave track out to make a new audio track.");
            if (track == nullptr || p.importAudio (*track, file, p.getEdit().tempoSequence.toTime (te::BeatPosition::fromBeats (beat))) == nullptr)
                return fail ("The sound could not be added.");
        }
        return done (Obj() ("track", track->getName()) ("index", getTracks (p).indexOf (track)) ("bar", bar),
                     "Som em "_t + track->getName() + " (" + "compasso"_t + " " + juce::String (bar) + ")");
    }

    juce::String chapterText (const Manual::Chapter& chapter, int fromBlock, int maxChars)
    {
        juce::String s;
        s << "# " << chapter.title << "\n";
        // Start at the sub-heading before the block that matched
        int first = std::max (0, fromBlock);
        while (first > 0 && chapter.blocks[(size_t) first].type != Manual::Block::Type::heading)
            --first;
        for (size_t i = (size_t) first; i < chapter.blocks.size() && s.length() < maxChars; ++i)
        {
            auto& b = chapter.blocks[i];
            switch (b.type)
            {
                case Manual::Block::Type::heading:     s << "## " << b.text << "\n"; break;
                case Manual::Block::Type::bullet:      s << "- " << b.text << "\n"; break;
                case Manual::Block::Type::numbered:    s << b.number << ". " << b.text << "\n"; break;
                case Manual::Block::Type::tableHeader:
                case Manual::Block::Type::tableRow:    s << b.cells.joinIntoString (" | ") << "\n"; break;
                case Manual::Block::Type::paragraph:
                default:                               s << b.text << "\n"; break;
            }
        }
        return Manual::plain (s).substring (0, maxChars);
    }

    Result searchManual (Context&, const juce::var& in)
    {
        const auto& chapters = Manual::get();
        const auto query = in["query"].toString();
        auto hits = Manual::search (chapters, query);
        if (hits.empty())
        {
            // Long questions: the chapters with the most of the words
            std::map<int, Manual::Hit> best;
            for (auto& word : juce::StringArray::fromTokens (query, " ,.?!;:", "\"'"))
                if (word.length() >= 3)
                    for (auto& h : Manual::search (chapters, word))
                    {
                        auto& b = best[h.chapter];
                        if (b.chapter < 0) b = h; else b.score += h.score;
                    }
            for (auto& [chapter, h] : best)
                hits.push_back (h);
            std::sort (hits.begin(), hits.end(), [] (auto& a, auto& b) { return a.score > b.score; });
        }

        juce::String text;
        for (size_t i = 0; i < std::min<size_t> (2, hits.size()); ++i)
            text << chapterText (chapters[(size_t) hits[i].chapter], hits[i].block, 3500) << "\n";
        if (text.isEmpty())
        {
            juce::StringArray titles;
            for (auto& ch : chapters) titles.add (ch.title);
            text = "Nothing found. Chapters: " + titles.joinIntoString (", ");
        }
        return { text, false, {} };
    }

    //==============================================================================
    juce::var prop (const juce::String& type, const juce::String& description)
    {
        return Obj() ("type", type) ("description", description);
    }

    juce::var trackProp()
    {
        return Obj() ("anyOf", array ({ Obj() ("type", "integer"), Obj() ("type", "string") }))
                     ("description", "The track: its index from get_project, or its name.");
    }

    juce::var tool (const juce::String& name, const juce::String& description, const juce::var& properties, juce::StringArray required)
    {
        juce::Array<juce::var> req;
        for (auto& r : required) req.add (r);
        return Obj() ("name", name) ("description", description)
                     ("input_schema", Obj() ("type", "object") ("properties", properties) ("required", req));
    }

    juce::String listFor (const juce::StringArray& portuguese)
    {
        return Language::translateAll (portuguese).joinIntoString (", ");
    }
}

juce::var getDefinitions()
{
    juce::Array<juce::var> tools;

    tools.add (tool ("get_project",
        "Reads the open project: tempo, time signature, loop, markers and every track (index, name, kind, sound, "
        "volume, pan, mute, solo, devices) with its clips (position, length, notes summary, drum rows). "
        "Call it before changing the project.",
        Obj(), {}));

    tools.add (tool ("get_clip_notes",
        "Reads every note of a MIDI clip (pitch, start and length in beats from the clip's start, velocity), "
        "or every row of a drum pattern clip.",
        Obj() ("track", trackProp()) ("clip", prop ("integer", "The clip's index on the track, from get_project.")),
        { "track", "clip" }));

    tools.add (tool ("set_tempo", "Sets the project's tempo.",
        Obj() ("bpm", prop ("number", "Beats per minute, 20-300.")), { "bpm" }));

    juce::StringArray instruments;
    for (auto& i : InstrumentLibrary::getInstruments())
        instruments.add (i.id + " (" + Language::translate (i.name) + ")");
    tools.add (tool ("add_track",
        "Adds a track at the end of the project. Kinds: drums (a drum kit with an empty 4-bar pattern), "
        "synth (the Imp's synthesizer), instrument (a sampled instrument), bass808 (808 bass), audio (for sounds and loops).",
        Obj() ("kind", Obj() ("type", "string") ("enum", array ({ "drums", "synth", "instrument", "bass808", "audio" })))
              ("name", prop ("string", "Optional track name."))
              ("sound", prop ("string",
                  "Optional. For drums, the kit: " + DrumKit::getKitIds().joinIntoString (", ")
                  + ". For synth, the preset: " + listFor (SynthPresets::getNames())
                  + ". For instrument (required), the instrument id: " + instruments.joinIntoString (", ") + ".")),
        { "kind" }));

    tools.add (tool ("write_midi_clip",
        "Writes a new MIDI clip with these notes on an instrument or drum track (melodies, chords, bass lines). "
        "By default the clips already there in that range are removed first.",
        Obj() ("track", trackProp())
              ("bar", prop ("integer", "Bar where the clip starts, from 1. Default 1."))
              ("length_beats", prop ("number", "Clip length in beats. Default: up to the end of the bar where the last note ends."))
              ("name", prop ("string", "Optional clip name."))
              ("replace", prop ("boolean", "Remove the clips that overlap the new one (default true)."))
              ("notes", Obj() ("type", "array") ("description", "The notes, start and length in beats from the clip's start.")
                              ("items", Obj() ("type", "object")
                                              ("properties", Obj() ("pitch", prop ("integer", "MIDI note number, 60 = middle C."))
                                                                   ("start", prop ("number", "Beats from the clip's start."))
                                                                   ("length", prop ("number", "Length in beats."))
                                                                   ("velocity", prop ("integer", "1-127, default 100.")))
                                              ("required", array ({ "pitch", "start", "length" })))),
        { "track", "notes" }));

    tools.add (tool ("set_drum_pattern",
        "Programs the drum pattern clip of a drum track at a bar (it repeats over the clip). Without a clip there, "
        "a new one is made. Each row is a string with one character per sixteenth-note step (16 per bar; 8 or 32 also work): "
        "'.' off, 'x' hit, 'X' accent, 'o' soft (ghost note). Rows not given stay as they are unless clear is true. "
        "Rows: " + drumRows().joinIntoString (", ") + ".",
        Obj() ("track", trackProp())
              ("bar", prop ("integer", "A bar inside the pattern clip, from 1. Default 1."))
              ("bars", prop ("integer", "Length in bars of a new pattern clip. Default 4."))
              ("groove", prop ("string", "Optional ready-made groove to start from: " + listFor (Patterns::getDrumPatternNames()) + "."))
              ("clear", prop ("boolean", "Clear every row first."))
              ("rows", Obj() ("type", "object") ("description", "Row name to steps, e.g. {\"kick\": \"x...x...x...x...\"}.")
                             ("additionalProperties", Obj() ("type", "string"))),
        { "track" }));

    juce::StringArray effects;
    juce::Array<juce::var> effectTypes;
    for (auto& e : getBuiltInEffects())
    {
        effects.add (e.xmlTypeName + " (" + e.displayName + ")");
        effectTypes.add (e.xmlTypeName);
    }
    tools.add (tool ("add_effect",
        "Adds one of the Imp's effects at the end of a track's effects (before its volume). Effects: " + effects.joinIntoString (", ") + ".",
        Obj() ("track", trackProp()) ("effect", Obj() ("type", "string") ("enum", effectTypes)),
        { "track", "effect" }));

    tools.add (tool ("set_track",
        "Changes a track's name, volume, pan, mute or solo. Give only what changes.",
        Obj() ("track", trackProp())
              ("name", prop ("string", "New name."))
              ("volume_db", prop ("number", "Volume in dB, -60 to +6 (0 = unchanged level)."))
              ("pan", prop ("number", "Pan, -1 (left) to 1 (right), 0 = centre."))
              ("mute", prop ("boolean", "Mute."))
              ("solo", prop ("boolean", "Solo.")),
        { "track" }));

    tools.add (tool ("delete_track", "Deletes a track with its clips. Only when the user asks for it.",
        Obj() ("track", trackProp()), { "track" }));

    tools.add (tool ("delete_clip", "Deletes one clip. Only when the user asks for it.",
        Obj() ("track", trackProp()) ("clip", prop ("integer", "The clip's index on the track, from get_project.")),
        { "track", "clip" }));

    juce::StringArray categories;
    for (auto& cat : SampleLibrary::getCategories())
        categories.add (cat.id);
    tools.add (tool ("search_sounds",
        "Searches the sound library (the Imp's own sounds and the user's folders) by words in the name, category, "
        "tempo (\"90 bpm\") and key (\"am\", \"c#\"). Returns up to 15 sounds with ids for add_sound.",
        Obj() ("query", prop ("string", "Words to search for; can be empty with a category."))
              ("category", prop ("string", "Optional category: " + categories.joinIntoString (", ") + "."))
              ("kind", Obj() ("type", "string") ("enum", array ({ "one_shot", "loop", "midi" })) ("description", "Optional.")),
        { "query" }));

    tools.add (tool ("add_sound",
        "Puts a sound from search_sounds into the project at a bar: on a new audio track (no track given), on an audio "
        "track, or into a sampler track's sampler. Loops follow the project's tempo. MIDI files go on instrument tracks.",
        Obj() ("sound", prop ("string", "The sound's id from search_sounds, like \"s3\"."))
              ("track", trackProp())
              ("bar", prop ("integer", "Bar from 1. Default 1.")),
        { "sound" }));

    tools.add (tool ("search_manual",
        "Searches the Imp's manual (in the interface's language) and returns the best chapters' text. "
        "Use it to answer how to do something in the Imp.",
        Obj() ("query", prop ("string", "A few words, like \"export mp3\" or \"sidechain\".")),
        { "query" }));

    return tools;
}

Result run (Context& c, const juce::String& name, const juce::var& input)
{
    using Fn = Result (*) (Context&, const juce::var&);
    static const std::map<juce::String, Fn> tools {
        { "get_project", getProject },        { "get_clip_notes", getClipNotes },
        { "set_tempo", setTempo },            { "add_track", addTrack },
        { "write_midi_clip", writeMidiClip }, { "set_drum_pattern", setDrumPattern },
        { "add_effect", addEffect },          { "set_track", setTrack },
        { "delete_track", deleteTrack },      { "delete_clip", deleteClip },
        { "search_sounds", searchSounds },    { "add_sound", addSound },
        { "search_manual", searchManual },
    };
    auto it = tools.find (name);
    if (it == tools.end())
        return fail ("Unknown tool " + name + ".");
    return it->second (c, input.isObject() ? input : juce::var (new juce::DynamicObject()));
}
}

//==============================================================================
static juce::File assistantSettingsFile;

juce::File Assistant::Settings::getFile()
{
    if (assistantSettingsFile != juce::File())
        return assistantSettingsFile;
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Imp").getChildFile ("assistente.xml");
}

void Assistant::Settings::setFile (const juce::File& f)   { assistantSettingsFile = f; }

bool Assistant::Settings::hasSavedKey()
{
    if (auto xml = juce::parseXML (getFile()))
        return xml->getStringAttribute ("apiKey").isNotEmpty();
    return false;
}

juce::String Assistant::Settings::getApiKey()
{
    if (auto xml = juce::parseXML (getFile()))
        if (auto key = xml->getStringAttribute ("apiKey").trim(); key.isNotEmpty())
            return key;
    return juce::SystemStats::getEnvironmentVariable ("ANTHROPIC_API_KEY", {}).trim();
}

void Assistant::Settings::setApiKey (const juce::String& key)
{
    auto file = getFile();
    if (key.trim().isEmpty())
    {
        file.deleteFile();
        return;
    }
    file.getParentDirectory().createDirectory();
    juce::XmlElement xml ("ASSISTANT");
    xml.setAttribute ("apiKey", key.trim());
    xml.writeTo (file);
   #if JUCE_LINUX || JUCE_MAC || JUCE_BSD
    ::chmod (file.getFullPathName().toRawUTF8(), 0600);   // only this user can read the key
   #endif
}

//==============================================================================
struct Assistant::Worker : public juce::Thread
{
    Worker (Transport t, Request r, juce::WeakReference<Assistant> o, int g)
        : juce::Thread ("Imp assistant"), transport (std::move (t)), request (std::move (r)), owner (o), generation (g) {}

    ~Worker() override
    {
        cancel();
        stopThread (4000);
    }

    void run() override
    {
        auto response = transport ? transport (request) : http();
        if (threadShouldExit())
            return;
        juce::MessageManager::callAsync ([o = owner, g = generation, response]
        {
            if (auto a = o.get())
                a->handleResponse (g, response);
        });
    }

    Response http()
    {
        juce::URL url = juce::URL (request.url).withPOSTData (request.body);
        auto stream = std::make_unique<juce::WebInputStream> (url, true);
        stream->withExtraHeaders (request.headers);
        stream->withConnectionTimeout (240000);   // the answer can take a minute or two
        {
            const juce::ScopedLock sl (lock);
            current = stream.get();
        }
        Response r;
        if (! threadShouldExit() && stream->connect (nullptr))
        {
            r.status = stream->getStatusCode();
            r.body = stream->readEntireStreamAsString();
        }
        {
            const juce::ScopedLock sl (lock);
            current = nullptr;
        }
        r.networkError = r.status == 0;
        return r;
    }

    void cancel()
    {
        signalThreadShouldExit();
        const juce::ScopedLock sl (lock);
        if (current != nullptr)
            current->cancel();
    }

    Transport transport;
    Request request;
    juce::WeakReference<Assistant> owner;
    int generation;
    juce::CriticalSection lock;
    juce::WebInputStream* current = nullptr;
};

//==============================================================================
Assistant::Assistant (Project& p, std::function<SampleLibrary::Library*()> lib)
    : project (p), getLibrary (std::move (lib)), context { p, nullptr, {} }
{
}

Assistant::~Assistant()
{
    ++generation;
    worker = nullptr;
}

void Assistant::setTransport (Transport t)   { transport = std::move (t); }

juce::String Assistant::getSystemPrompt()
{
    const auto language = Language::getCurrent() == "pt" ? juce::String ("Brazilian Portuguese")
                                                         : Language::getDisplayName (Language::getCurrent());
    return
        "You are the production assistant inside Imp, a free music production app (DAW). You work on the project "
        "that is open in the app right now: your tools read it and change it.\n\n"
        "How to work:\n"
        "- Answer in the language the user writes in. The app's interface is in " + language + ": when you name "
        "buttons, menus, effects or sounds, use the names the interface shows (tool results and the manual use them).\n"
        "- Read the project with get_project before changing it, unless you just did. Call tracks by their names.\n"
        "- When the user asks for a change, make it with your tools rather than explaining how to do it by hand. "
        "Small changes don't need confirmation. Everything you change in one answer becomes one step the user can "
        "undo with Ctrl+Z (Cmd+Z on a Mac). Delete tracks or clips only when the user asks.\n"
        "- For questions about how to do something in Imp, search the manual with search_manual and base the answer "
        "on it. Don't invent buttons, menus or features.\n"
        "- Positions: bars count from 1, as in the app. Beats are quarter notes. Drum patterns have 16 steps per bar "
        "(sixteenth notes). Pitches are MIDI note numbers (60 = middle C).\n"
        "- You can't hear the music: base suggestions on the notes, tempo, sounds and mix settings you can read.\n"
        "- Keep answers short, in plain text (no headings or tables; **bold** is fine). After changing something, "
        "say in a sentence or two what you did.";
}

Assistant::Request Assistant::buildRequest (const juce::String& apiKey) const
{
    Obj body;
    body ("model", model)
         ("max_tokens", 16000)
         ("system", getSystemPrompt())
         ("tools", AssistantTools::getDefinitions())
         ("messages", juce::var (messages))
         ("output_config", Obj() ("effort", "medium"))
         // A request the model declines goes to another model by itself
         ("fallbacks", "default")
         // Caches the conversation so far: each tool round only pays for what's new
         ("cache_control", Obj() ("type", "ephemeral"));

    Request r;
    r.url = apiUrl;
    r.headers = "Content-Type: application/json\r\n"
                "x-api-key: " + apiKey + "\r\n"
                "anthropic-version: 2026-10-21\r\n"
                "anthropic-beta: server-side-fallback-2026-07-01\r\n";
    r.body = juce::JSON::toString (body, true);
    return r;
}

void Assistant::send (const juce::String& text)
{
    if (busy || text.trim().isEmpty())
        return;

    add (Entry::Type::user, text.trim());
    auto block = Obj() ("type", "text") ("text", text.trim());

    // After an error or a stop the last message is still the user's: add to it
    if (! messages.isEmpty() && messages.getLast()["role"].toString() == "user")
    {
        if (auto* content = messages.getLast()["content"].getArray())
            content->add (block);
    }
    else
    {
        messages.add (Obj() ("role", "user") ("content", array ({ block })));
    }

    steps = 0;
    transactionStarted = false;
    sendRequest();
}

bool Assistant::canRetry() const
{
    return ! busy && lastFailed && ! messages.isEmpty() && messages.getLast()["role"].toString() == "user";
}

void Assistant::retry()
{
    if (canRetry())
        sendRequest();
}

void Assistant::sendRequest()
{
    const auto key = Settings::getApiKey();
    if (key.isEmpty() && ! transport)
    {
        add (Entry::Type::error, "Falta a chave da API da Anthropic: clique em \"Chave da API\"."_t);
        lastFailed = true;
        finish();
        return;
    }

    busy = true;
    lastFailed = false;
    ++numRequests;
    worker = std::make_unique<Worker> (transport, buildRequest (key), this, ++generation);
    worker->startThread();
    changed();
}

void Assistant::stop()
{
    if (! busy)
        return;
    ++generation;
    worker = nullptr;
    add (Entry::Type::notice, "Resposta interrompida."_t);
    lastFailed = true;
    finish();
}

void Assistant::reset()
{
    ++generation;
    worker = nullptr;
    busy = false;
    lastFailed = false;
    messages.clear();
    entries.clear();
    context.sounds.clear();
    changed();
}

void Assistant::handleResponse (int requestGeneration, const Response& r)
{
    if (requestGeneration != generation)
        return;
    worker = nullptr;

    if (r.networkError)
    {
        add (Entry::Type::error, "Sem conexão com a Anthropic. Confira a internet e tente de novo."_t);
        lastFailed = true;
        finish();
        return;
    }

    const auto json = juce::JSON::parse (r.body);
    if (r.status != 200)
    {
        const auto message = json["error"]["message"].toString();
        juce::String text;
        if (r.status == 401)
            text = "A chave da API não foi aceita. Confira em \"Chave da API\"."_t;
        else if (r.status == 429)
            text = "Muitos pedidos seguidos para a sua conta. Espere um pouco e tente de novo."_t;
        else if (r.status == 529 || r.status >= 500)
            text = "Os servidores da Anthropic estão ocupados. Tente de novo em alguns instantes."_t;
        else if (message.containsIgnoreCase ("credit"))
            text = "Sua conta da Anthropic está sem créditos."_t;
        else
            text = "A Anthropic recusou o pedido"_t + " (" + juce::String (r.status) + ").";
        if (message.isNotEmpty())
            text << "\n" << message;
        add (Entry::Type::error, text);
        lastFailed = true;
        finish();
        return;
    }

    const auto content = json["content"];
    const auto stopReason = json["stop_reason"].toString();
    if (! content.isArray())
    {
        add (Entry::Type::error, "Resposta inesperada da Anthropic."_t);
        lastFailed = true;
        finish();
        return;
    }

    // The whole answer goes back unchanged on the next request (thinking blocks included)
    messages.add (Obj() ("role", "assistant") ("content", content));

    juce::String text;
    for (auto& block : *content.getArray())
        if (block["type"].toString() == "text")
            text << block["text"].toString();
    if (text.trim().isNotEmpty())
        add (Entry::Type::assistant, text.trim());

    if (stopReason == "tool_use")
    {
        context.library = getLibrary ? getLibrary() : nullptr;
        juce::Array<juce::var> results;
        for (auto& block : *content.getArray())
        {
            if (block["type"].toString() != "tool_use")
                continue;
            const auto name = block["name"].toString();
            const bool changes = ! (name.startsWith ("get_") || name.startsWith ("search_"));
            // One undo step for everything the assistant changes while answering a message
            if (changes && ! transactionStarted)
            {
                project.getUndoManager().beginNewTransaction ("Assistente"_t);
                transactionStarted = true;
            }
            const auto result = AssistantTools::run (context, name, block["input"]);
            Obj out;
            out ("type", "tool_result") ("tool_use_id", block["id"]) ("content", result.content);
            if (result.error)
                out ("is_error", true);
            results.add (out);
            if (result.summary.isNotEmpty())
                add (Entry::Type::action, result.summary);
        }
        messages.add (Obj() ("role", "user") ("content", results));

        if (++steps >= maxSteps)
        {
            add (Entry::Type::notice, "O assistente parou depois de muitos passos. Peça para continuar, se quiser."_t);
            finish();
            return;
        }
        sendRequest();
        return;
    }

    if (stopReason == "max_tokens")
    {
        answerUnrunTools (content, "Not run: the answer was cut off (max_tokens).");
        add (Entry::Type::notice, "A resposta ficou longa demais e foi cortada."_t);
    }
    else if (stopReason == "refusal")
    {
        answerUnrunTools (content, "Not run: the request was declined.");
        add (Entry::Type::notice, "O Claude não pode ajudar com esse pedido."_t);
    }
    finish();
}

void Assistant::answerUnrunTools (const juce::var& content, const juce::String& why)
{
    juce::Array<juce::var> results;
    for (auto& block : *content.getArray())
        if (block["type"].toString() == "tool_use")
            results.add (Obj() ("type", "tool_result") ("tool_use_id", block["id"]) ("content", why) ("is_error", true));
    if (! results.isEmpty())
        messages.add (Obj() ("role", "user") ("content", results));
}

void Assistant::add (Entry::Type type, const juce::String& text)
{
    entries.push_back ({ type, text });
}

void Assistant::finish()
{
    busy = false;
    changed();
}

void Assistant::changed()
{
    if (onChange)
        onChange();
}
}
