#include "model/DrumPads.h"
#include <set>
#include "model/DrumKit.h"
#include "model/Grooves.h"

namespace imp
{
//==============================================================================
const char* ChokePlugin::xmlTypeName = "impChoke";

ChokePlugin::ChokePlugin (te::PluginCreationInfo info) : te::Plugin (info)
{
    padsValue.referTo (state, "pads", getUndoManager(), {});
    parse();
}

ChokePlugin::~ChokePlugin()
{
    notifyListenersOfDeletion();
}

void ChokePlugin::initialise (const te::PluginInitialisationInfo&)  { reset(); }
void ChokePlugin::reset()                                          { sounding.fill (false); }

void ChokePlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, padsValue);
    parse();
}

void ChokePlugin::valueTreePropertyChanged (juce::ValueTree& v, const juce::Identifier& id)
{
    if (v == state && id.toString() == "pads")
    {
        padsValue.forceUpdateOfCachedValue();
        parse();
    }
    te::Plugin::valueTreePropertyChanged (v, id);
}

void ChokePlugin::parse()
{
    std::array<juce::uint8, 128> g {}, gt {};
    for (auto& token : juce::StringArray::fromTokens (padsValue.get(), " ", {}))
    {
        auto parts = juce::StringArray::fromTokens (token, ":", {});
        if (parts.size() < 2) continue;
        const int note = parts[0].getIntValue(), group = parts[1].getIntValue();
        if (! juce::isPositiveAndBelow (note, 128) || group < 1 || group > maxGroups) continue;
        g[(size_t) note] = (juce::uint8) group;
        gt[(size_t) note] = parts[2] == "g" ? 1 : 0;
    }
    for (size_t i = 0; i < 128; ++i)
    {
        groups[i].store (g[i]);
        gated[i].store (gt[i]);
    }
}

void ChokePlugin::write (int note, int group, bool gate)
{
    std::map<int, std::pair<int, bool>> pads;
    for (int n = 0; n < 128; ++n)
        if (const int gr = groups[(size_t) n].load(); gr > 0)
            pads[n] = { gr, gated[(size_t) n].load() != 0 };

    if (group > 0) pads[note] = { group, gate };
    else           pads.erase (note);

    juce::StringArray tokens;
    for (auto& [n, p] : pads)
        tokens.add (juce::String (n) + ":" + juce::String (p.first) + (p.second ? ":g" : ""));
    padsValue = tokens.joinIntoString (" ");
    parse();
}

int ChokePlugin::getGroup (int note) const
{
    return juce::isPositiveAndBelow (note, 128) ? groups[(size_t) note].load() : 0;
}

bool ChokePlugin::isGated (int note) const
{
    return juce::isPositiveAndBelow (note, 128) && gated[(size_t) note].load() != 0;
}

void ChokePlugin::setGroup (int note, int group)
{
    if (juce::isPositiveAndBelow (note, 128))
        write (note, juce::jlimit (0, maxGroups, group), isGated (note));
}

void ChokePlugin::setGated (int note, bool g)
{
    if (juce::isPositiveAndBelow (note, 128) && getGroup (note) > 0)
        write (note, getGroup (note), g);
}

void ChokePlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.bufferForMidiMessages == nullptr)
        return;

    auto& midi = *fc.bufferForMidiMessages;
    if (midi.isAllNotesOff)
        reset();

    // Note-ons choke the other ringing notes of their group; held-back note-offs of one-shot
    // pads in a group are dropped (the next hit of the group stops them instead)
    struct Choked { int channel, note; double time; };
    std::array<Choked, 64> choked;
    size_t numChoked = 0;

    for (int i = 0; i < midi.size(); ++i)
    {
        auto& m = midi[i];
        if (! m.isNoteOnOrOff()) continue;

        const int note = m.getNoteNumber();
        const int group = groups[(size_t) note].load();
        if (group == 0) continue;

        if (m.isNoteOn())
        {
            for (int other = 0; other < 128; ++other)
                if (other != note && sounding[(size_t) other] && groups[(size_t) other].load() == group)
                {
                    sounding[(size_t) other] = false;
                    if (numChoked < choked.size())
                        choked[numChoked++] = { m.getChannel(), other, m.getTimeStamp() };
                }
            sounding[(size_t) note] = true;
        }
        else if (! gated[(size_t) note].load())
        {
            midi.remove (i--);
        }
        else
        {
            sounding[(size_t) note] = false;
        }
    }

    for (size_t i = 0; i < numChoked; ++i)
        midi.addMidiMessage (juce::MidiMessage::noteOff (choked[i].channel, choked[i].note), choked[i].time, te::MPESourceID {});
    midi.sortByTimestamp();
}

//==============================================================================
namespace DrumPads
{
static const juce::Identifier oneShotId ("impOneShot"), padsMarkId ("impPads");

te::SamplerPlugin* getSampler (te::AudioTrack& t)
{
    return t.pluginList.findFirstPluginOfType<te::SamplerPlugin>();
}

ChokePlugin* getChoke (te::AudioTrack& t, bool create)
{
    if (auto c = t.pluginList.findFirstPluginOfType<ChokePlugin>())
        return c;
    if (! create)
        return nullptr;

    auto sampler = getSampler (t);
    const int index = sampler != nullptr ? t.pluginList.indexOf (sampler) : 0;
    if (auto p = t.edit.getPluginCache().createNewPlugin (ChokePlugin::xmlTypeName, {}))
    {
        t.pluginList.insertPlugin (p, std::max (0, index), nullptr);
        return dynamic_cast<ChokePlugin*> (p.get());
    }
    return nullptr;
}

int findSound (te::SamplerPlugin& s, int note)
{
    for (int i = 0; i < s.getNumSounds(); ++i)
        if (s.getMinKey (i) <= note && s.getMaxKey (i) >= note)
            return i;
    return -1;
}

/** The sampler's SOUND tree of a sound (Tracktion keeps its own getter private). */
static juce::ValueTree soundTree (te::SamplerPlugin& s, int soundIndex)
{
    int index = 0;
    for (auto v : s.state)
        if (v.hasType (te::IDs::SOUND))
            if (index++ == soundIndex)
                return v;
    return {};
}

static bool readOneShot (te::SamplerPlugin& s, int index)
{
    auto v = soundTree (s, index);
    return v.hasProperty (oneShotId) ? (bool) v[oneShotId] : s.isSoundOpenEnded (index);
}

/** The sampler plays a note to its end only when it's one-shot and no group may stop it. */
static void updateOpenEnded (te::AudioTrack& t, int note)
{
    auto s = getSampler (t);
    if (s == nullptr) return;
    const int i = findSound (*s, note);
    if (i < 0) return;
    auto choke = getChoke (t, false);
    const int group = choke != nullptr ? choke->getGroup (note) : 0;
    const bool oneShot = readOneShot (*s, i);
    s->setSoundOpenEnded (i, oneShot && group == 0);
    if (choke != nullptr && group > 0)
        choke->setGated (note, ! oneShot);
}

Pad getPad (te::AudioTrack& t, int note)
{
    Pad p;
    p.note = note;
    auto s = getSampler (t);
    if (s == nullptr) return p;
    const int i = findSound (*s, note);
    if (i < 0) return p;
    p.soundIndex = i;
    p.name = s->getSoundName (i);
    p.file = juce::File (s->getSoundMedia (i));
    p.gainDb = s->getSoundGainDb (i);
    p.pan = s->getSoundPan (i);
    p.tuneSemitones = note - s->getKeyNote (i);
    p.oneShot = readOneShot (*s, i);
    if (auto c = getChoke (t, false))
        p.chokeGroup = c->getGroup (note);
    return p;
}

juce::Array<Pad> getPads (te::AudioTrack& t)
{
    juce::Array<Pad> pads;
    if (auto s = getSampler (t))
        for (int i = 0; i < s->getNumSounds(); ++i)
            pads.add (getPad (t, s->getMinKey (i)));
    return pads;
}

static void renameRows (te::AudioTrack& t, int note, const juce::String& name)
{
    for (auto c : t.getClips())
        if (auto sc = dynamic_cast<te::StepClip*> (c))
            for (auto ch : sc->getChannels())
                if (ch->noteNumber.get() == note)
                    ch->name = name;
}

bool isAudioFile (const juce::File& f)
{
    return f.existsAsFile() && f.hasFileExtension ("wav;aif;aiff;flac;ogg;mp3");
}

bool setSample (te::AudioTrack& t, int note, const juce::File& f)
{
    auto s = getSampler (t);
    if (s == nullptr || ! isAudioFile (f))
        return false;

    const auto name = f.getFileNameWithoutExtension();
    const int i = findSound (*s, note);
    if (i >= 0)
    {
        s->setSoundMedia (i, f.getFullPathName());
        soundTree (*s, i).setProperty (te::IDs::name, name, s->getUndoManager());
    }
    else
    {
        s->addSound (f.getFullPathName(), name, 0.0, 0.0, 0.0f);
        const int n = s->getNumSounds() - 1;
        s->setSoundParams (n, note, note, note);
        soundTree (*s, n).setProperty (oneShotId, true, s->getUndoManager());
        s->setSoundOpenEnded (n, true);
    }
    s->flushPendingUpdates();
    renameRows (t, note, name);
    return true;
}

int addPad (te::AudioTrack& t, const juce::File& f)
{
    auto s = getSampler (t);
    if (s == nullptr || ! isAudioFile (f))
        return -1;

    // Next note no sound or row uses, from C1 up
    std::array<bool, 128> used {};
    for (int i = 0; i < s->getNumSounds(); ++i)
        for (int n = s->getMinKey (i); n <= s->getMaxKey (i); ++n)
            used[(size_t) n] = true;
    for (auto c : t.getClips())
        if (auto sc = dynamic_cast<te::StepClip*> (c))
            for (auto ch : sc->getChannels())
                used[(size_t) juce::jlimit (0, 127, ch->noteNumber.get())] = true;

    int note = -1;
    for (int n = 36; n < 128 && note < 0; ++n)
        if (! used[(size_t) n]) note = n;
    for (int n = 35; n >= 0 && note < 0; --n)
        if (! used[(size_t) n]) note = n;
    if (note < 0)
        return -1;

    for (auto c : t.getClips())
        if (auto sc = dynamic_cast<te::StepClip*> (c))
        {
            const int index = sc->getChannels().size();
            sc->insertNewChannel (index);
            if (auto ch = sc->getChannels()[index])
                ch->noteNumber = note;
            if (auto groove = Grooves::getClipGroove (*sc); groove.isNotEmpty())
                Grooves::setClipGroove (*sc, groove);   // the new row swings like the others
        }

    if (! setSample (t, note, f))
        return -1;
    return note;
}

bool removePad (te::AudioTrack& t, int note)
{
    bool removed = false;
    for (auto c : t.getClips())
        if (auto sc = dynamic_cast<te::StepClip*> (c))
            for (int i = sc->getChannels().size(); --i >= 0;)
                if (sc->getChannels()[i]->noteNumber.get() == note)
                {
                    sc->removeChannel (i);
                    removed = true;
                }

    if (auto s = getSampler (t))
        if (const int i = findSound (*s, note); i >= 0)
        {
            s->removeSound (i);
            removed = true;
        }

    if (auto choke = getChoke (t, false))
        choke->setGroup (note, 0);
    return removed;
}

void setGain (te::AudioTrack& t, int note, float gainDb, float pan)
{
    if (auto s = getSampler (t))
        if (const int i = findSound (*s, note); i >= 0)
            s->setSoundGains (i, gainDb, pan);
}

void setTune (te::AudioTrack& t, int note, int semitones)
{
    if (auto s = getSampler (t))
        if (const int i = findSound (*s, note); i >= 0)
            s->setSoundParams (i, juce::jlimit (0, 127, note - juce::jlimit (-24, 24, semitones)), note, note);
}

void setChokeGroup (te::AudioTrack& t, int note, int group)
{
    if (auto choke = getChoke (t, group > 0))
        choke->setGroup (note, group);
    updateOpenEnded (t, note);
}

void setOneShot (te::AudioTrack& t, int note, bool oneShot)
{
    if (auto s = getSampler (t))
        if (const int i = findSound (*s, note); i >= 0)
        {
            soundTree (*s, i).setProperty (oneShotId, oneShot, s->getUndoManager());
            updateOpenEnded (t, note);
        }
}

void applyLitePads (te::AudioTrack& t, const juce::ValueTree& pads, const juce::File& songFile)
{
    auto s = getSampler (t);
    if (s == nullptr || ! pads.isValid())
        return;
    s->flushPendingUpdates();

    // Sounds the web took out of the kit
    std::set<int> notes;
    for (auto pad : pads)
        notes.insert (juce::jlimit (0, 127, (int) pad.getProperty ("note", 36)));
    for (int i = s->getNumSounds(); --i >= 0;)
        if (notes.count (s->getMinKey (i)) == 0)
        {
            if (auto choke = getChoke (t, false))
                choke->setGroup (s->getMinKey (i), 0);
            s->removeSound (i);
        }

    for (auto pad : pads)
    {
        const int note = juce::jlimit (0, 127, (int) pad.getProperty ("note", 36));
        const auto sample = pad["sample"].toString();
        juce::File file;
        if (sample.startsWith ("impkit:"))
        {
            const auto rest = sample.fromFirstOccurrenceOf ("impkit:", false, false);
            const auto kit = rest.upToFirstOccurrenceOf ("/", false, false), name = rest.fromFirstOccurrenceOf ("/", false, false);
            if (DrumKit::getKitIds().contains (kit))
                for (auto& snd : DrumKit::getOrCreate (DrumKit::getDefaultDirectory(), kit))
                    if (snd.file.getFileName() == name)
                        file = snd.file;
        }
        else if (sample.isNotEmpty())
        {
            file = juce::File::isAbsolutePath (sample) ? juce::File (sample) : songFile.getSiblingFile (sample);
        }

        int i = findSound (*s, note);
        if (file != juce::File())
        {
            // A file that isn't there stays named, so the song keeps it (the missing-files dialog finds it)
            if (i >= 0)
                s->setSoundMedia (i, file.getFullPathName());
            else
            {
                s->addSound (file.getFullPathName(), {}, 0.0, 0.0, 0.0f);
                i = s->getNumSounds() - 1;
            }
        }
        if (i < 0)
            continue;   // a kit note the kit has no sound for

        auto v = soundTree (*s, i);
        if (pad.hasProperty ("name"))
            v.setProperty (te::IDs::name, pad["name"].toString(), nullptr);
        s->setSoundGains (i, (float) pad.getProperty ("gain", 0.0), (float) pad.getProperty ("pan", 0.0));
        s->setSoundParams (i, note - juce::jlimit (-24, 24, (int) pad.getProperty ("tune", 0)), note, note);
        v.setProperty (oneShotId, ! (bool) pad.getProperty ("gated", false), nullptr);
        const int group = juce::jlimit (0, ChokePlugin::maxGroups, (int) pad.getProperty ("choke", 0));
        if (auto choke = getChoke (t, group > 0))
            choke->setGroup (note, group);
        updateOpenEnded (t, note);
    }
    s->flushPendingUpdates();
    t.state.setProperty (padsMarkId, true, nullptr);
}

void applyDefaults (te::AudioTrack& t)
{
    auto s = getSampler (t);
    if (s == nullptr || t.state.getProperty (padsMarkId))
        return;

    // The kit's own sounds become one-shots (they used to stop at the end of each step);
    // samples the user or the loop slicer put there keep how they played
    s->flushPendingUpdates();
    const auto kitDir = DrumKit::getDefaultDirectory();
    for (int i = 0; i < s->getNumSounds(); ++i)
        if (! soundTree (*s, i).hasProperty (oneShotId))
        {
            const juce::File f (s->getSoundMedia (i));
            const bool kitSound = f.isAChildOf (kitDir);
            soundTree (*s, i).setProperty (oneShotId, kitSound || s->isSoundOpenEnded (i), nullptr);
        }

    for (int i = 0; i < s->getNumSounds(); ++i)
    {
        const int note = s->getMinKey (i);
        if (note == 42 || note == 44 || note == 46)
        {
            if (auto choke = getChoke (t, true))
                choke->setGroup (note, 1);
        }
        updateOpenEnded (t, note);
    }
    t.state.setProperty (padsMarkId, true, nullptr);
}
}
}
