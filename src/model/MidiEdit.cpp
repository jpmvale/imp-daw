#include "model/MidiEdit.h"

namespace imp::MidiEdit
{
using CE = te::MidiControllerEvent;

const std::vector<Lane>& getLanes()
{
    static const std::vector<Lane> lanes
    {
        { velocityLane,       "Velocidade" },
        { CE::pitchWheelType, "Pitch bend" },
        { 1,                  juce::String::fromUTF8 ("Modulação (CC1)") },
        { 11,                 juce::String::fromUTF8 ("Expressão (CC11)") },
        { 64,                 "Sustain (CC64)" },
        { 7,                  "Volume (CC7)" },
        { 10,                 "Pan (CC10)" },
        { 74,                 "Brilho/filtro (CC74)" },
    };
    return lanes;
}

int getDefaultValue (int type)            { return CE::getControllerDefautValue (type); }

float toNormalised (int type, int value)
{
    juce::ignoreUnused (type);
    return juce::jlimit (0.0f, 1.0f, (float) value / 16383.0f);
}

int fromNormalised (int type, float v)
{
    v = juce::jlimit (0.0f, 1.0f, v);
    if (type == CE::pitchWheelType)
    {
        const int value = juce::roundToInt (v * 16383.0f);
        return std::abs (value - 8192) < 160 ? 8192 : value;   // easy to hit the centre
    }
    if (type == 64)
        return v >= 0.5f ? (127 << 7) : 0;   // sustain pedal: on or off
    return juce::roundToInt (v * 127.0f) << 7;
}

juce::String describeValue (int type, int value)
{
    if (type == CE::pitchWheelType)
    {
        const int percent = juce::roundToInt ((value - 8192) * 100.0 / 8192.0);
        return percent == 0 ? juce::String ("centro") : (percent > 0 ? "+" : "") + juce::String (percent) + "%";
    }
    if (type == 64)
        return value >= (64 << 7) ? "pedal" : "solto";
    if (type == 10)
    {
        const int p = (value >> 7) - 64;
        return p == 0 ? juce::String ("centro") : (p < 0 ? "E " + juce::String (-p) : "D " + juce::String (p));
    }
    return juce::String (value >> 7);
}

juce::Array<te::MidiControllerEvent*> getEvents (te::MidiClip& clip, int type)
{
    juce::Array<te::MidiControllerEvent*> result;
    for (auto e : clip.getSequence().getControllerEvents())
        if (e->getType() == type)
            result.add (e);
    std::stable_sort (result.begin(), result.end(), [] (auto a, auto b) { return a->getBeatPosition() < b->getBeatPosition(); });
    return result;
}

int getValueAt (te::MidiClip& clip, int type, double beat)
{
    int value = getDefaultValue (type);
    for (auto e : getEvents (clip, type))
    {
        if (e->getBeatPosition().inBeats() > beat + 1e-9)
            break;
        value = e->getControllerValue();
    }
    return value;
}

void erase (te::MidiClip& clip, int type, double from, double to, juce::UndoManager* um)
{
    if (from > to) std::swap (from, to);
    clip.getSequence().removeControllersBetween (type, te::BeatPosition::fromBeats (std::max (0.0, from - 1e-6)),
                                                 te::BeatPosition::fromBeats (to + 1e-6), um);
}

void drawLine (te::MidiClip& clip, int type, double beat1, int value1, double beat2, int value2,
               double stepBeats, juce::UndoManager* um)
{
    if (beat1 > beat2) { std::swap (beat1, beat2); std::swap (value1, value2); }
    beat1 = std::max (0.0, beat1);
    beat2 = std::max (0.0, beat2);
    stepBeats = std::max (1.0 / 128.0, stepBeats);

    erase (clip, type, beat1, beat2, um);

    auto& seq = clip.getSequence();
    const double range = beat2 - beat1;
    const int steps = std::max (0, (int) std::floor (range / stepBeats + 1e-6));
    int last = -1;
    for (int i = 0; i <= steps; ++i)
    {
        const double b = beat1 + i * stepBeats;
        const int v = range > 0.0 ? juce::roundToInt (value1 + (value2 - value1) * (b - beat1) / range) : value2;
        if (v != last)
            seq.addControllerEvent (te::BeatPosition::fromBeats (b), type, v, um);
        last = v;
    }
    if (range > 0.0 && beat1 + steps * stepBeats < beat2 - 1e-6 && last != value2)
        seq.addControllerEvent (te::BeatPosition::fromBeats (beat2), type, value2, um);
}

double swungGridPosition (double beat, double gridBeats, double swing)
{
    if (gridBeats <= 0.0)
        return beat;
    const auto index = (long long) std::llround (beat / gridBeats);
    if (index % 2 == 0)
        return (double) index * gridBeats;
    swing = juce::jlimit (0.5, 0.75, swing);
    return (double) (index - 1) * gridBeats + 2.0 * gridBeats * swing;
}

void quantise (te::MidiClip& clip, const QuantiseOptions& o, juce::UndoManager* um)
{
    const double strength = juce::jlimit (0.0, 1.0, o.strength);
    for (auto n : clip.getSequence().getNotes())
    {
        const double start = n->getStartBeat().inBeats();
        const double target = swungGridPosition (start, o.gridBeats, o.swing);
        const double newStart = std::max (0.0, start + (target - start) * strength);
        double len = n->getLengthBeats().inBeats();
        if (o.lengths && strength >= 1.0 && o.gridBeats > 0.0)
            len = std::max (o.gridBeats, std::round (len / o.gridBeats) * o.gridBeats);
        n->setStartAndLength (te::BeatPosition::fromBeats (newStart), te::BeatDuration::fromBeats (len), um);
    }
}

//==============================================================================
static double contentOrigin (te::MidiClip& c)
{
    return c.getStartBeat().inBeats() - c.getOffsetInBeats().inBeats();
}

static void addNotesOf (te::MidiClip& other, double shift, double from, double to, double limitFrom, double limitTo,
                        std::vector<GhostNote>& out)
{
    auto colour = other.getTrack() != nullptr ? other.getTrack()->getColour() : juce::Colours::grey;
    const auto trackID = other.getTrack() != nullptr ? other.getTrack()->itemID : te::EditItemID();
    for (auto n : other.getSequenceLooped().getNotes())
    {
        // Content beat of the other clip -> content beat of the edited clip
        double s = n->getStartBeat().inBeats() + shift;
        double e = n->getEndBeat().inBeats() + shift;
        // Only what the other clip actually plays (its own start and end)
        s = std::max (s, limitFrom);
        e = std::min (e, limitTo);
        if (e <= s + 1.0e-6) continue;
        if (e <= from || s >= to) continue;
        out.push_back ({ s, e - s, n->getNoteNumber(), colour, trackID });
    }
}

std::vector<GhostNote> getGhostNotes (te::MidiClip& clip, const juce::Array<te::EditItemID>& tracks, double lengthBeats)
{
    std::vector<GhostNote> out;
    auto& edit = clip.edit;
    auto wanted = [&tracks] (te::Track& t) { return tracks.isEmpty() || tracks.contains (t.itemID); };

    if (auto slot = clip.getClipSlot())
    {
        // Session: the same scene on the other tracks, each looping over its own length
        const int scene = slot->getIndex();
        for (auto t : te::getAudioTracks (edit))
        {
            if (&slot->track == t || ! wanted (*t)) continue;
            auto slots = t->getClipSlotList().getClipSlots();
            if (scene < 0 || scene >= slots.size()) continue;
            auto other = dynamic_cast<te::MidiClip*> (slots[scene]->getClip());
            if (other == nullptr) continue;
            const double loop = other->isLooping() ? other->getLoopLengthBeats().inBeats()
                                                   : other->getLengthInBeats().inBeats();
            const double loopStart = other->isLooping() ? other->getLoopStartBeats().inBeats() : 0.0;
            if (loop <= 0.0) continue;
            for (double rep = 0.0; rep < lengthBeats; rep += loop)
            {
                for (auto n : other->getSequence().getNotes())
                {
                    double s = n->getStartBeat().inBeats() - loopStart;
                    double e = n->getEndBeat().inBeats() - loopStart;
                    s = std::max (0.0, s); e = std::min (loop, e);
                    if (e <= s + 1.0e-6) continue;
                    if (s + rep >= lengthBeats) continue;
                    out.push_back ({ s + rep, std::min (e + rep, lengthBeats) - (s + rep), n->getNoteNumber(),
                                     t->getColour(), t->itemID });
                }
            }
        }
        return out;
    }

    // Arrangement: clips on other tracks overlapping this one
    const double origin = contentOrigin (clip);
    const double from = 0.0, to = lengthBeats;
    for (auto t : te::getAudioTracks (edit))
    {
        if (t == clip.getTrack() || ! wanted (*t)) continue;
        for (auto c : t->getClips())
        {
            auto other = dynamic_cast<te::MidiClip*> (c);
            if (other == nullptr) continue;
            const double otherStart = other->getStartBeat().inBeats() - origin;
            const double otherEnd = other->getEndBeat().inBeats() - origin;
            if (otherEnd <= from || otherStart >= to) continue;
            addNotesOf (*other, contentOrigin (*other) - origin, from, to, otherStart, otherEnd, out);
        }
    }
    return out;
}

juce::Array<te::AudioTrack*> getGhostSourceTracks (te::MidiClip& clip)
{
    juce::Array<te::AudioTrack*> result;
    te::Track* own = clip.getTrack();
    if (auto slot = clip.getClipSlot()) own = &slot->track;
    for (auto t : te::getAudioTracks (clip.edit))
    {
        if (t == own) continue;
        bool has = false;
        for (auto c : t->getClips())
            has = has || dynamic_cast<te::MidiClip*> (c) != nullptr;
        for (auto sl : t->getClipSlotList().getClipSlots())
            has = has || dynamic_cast<te::MidiClip*> (sl->getClip()) != nullptr;
        if (has) result.add (t);
    }
    return result;
}

//==============================================================================
NoteClipboard copyNotes (const juce::Array<te::MidiNote*>& notes)
{
    NoteClipboard cb;
    if (notes.isEmpty())
        return cb;
    double first = std::numeric_limits<double>::max(), last = 0.0;
    for (auto n : notes)
    {
        first = std::min (first, n->getStartBeat().inBeats());
        last = std::max (last, n->getEndBeat().inBeats());
    }
    for (auto n : notes)
        cb.notes.push_back (te::MidiNote::createNote (*n, te::BeatPosition::fromBeats (n->getStartBeat().inBeats() - first),
                                                      n->getLengthBeats()));
    cb.lengthBeats = last - first;
    return cb;
}

juce::Array<te::MidiNote*> pasteNotes (te::MidiClip& clip, const NoteClipboard& cb, double beat, juce::UndoManager* um)
{
    juce::Array<te::MidiNote*> added;
    beat = std::max (0.0, beat);
    for (auto& v : cb.notes)
    {
        te::MidiNote source (v);
        auto copy = te::MidiNote::createNote (source, te::BeatPosition::fromBeats (beat + (double) v[te::IDs::b]),
                                              source.getLengthBeats());
        if (auto n = clip.getSequence().addNote (te::MidiNote (copy), um))
            added.add (n);
    }
    return added;
}

juce::Array<te::MidiNote*> duplicateNotes (te::MidiClip& clip, const juce::Array<te::MidiNote*>& notes, juce::UndoManager* um)
{
    if (notes.isEmpty())
        return {};
    double first = std::numeric_limits<double>::max(), last = 0.0;
    for (auto n : notes)
    {
        first = std::min (first, n->getStartBeat().inBeats());
        last = std::max (last, n->getEndBeat().inBeats());
    }
    return pasteNotes (clip, copyNotes (notes), first + (last - first), um);
}

juce::Array<te::MidiNote*> notesInArea (te::MidiClip& clip, double fromBeat, double toBeat, int lowPitch, int highPitch)
{
    if (fromBeat > toBeat) std::swap (fromBeat, toBeat);
    if (lowPitch > highPitch) std::swap (lowPitch, highPitch);
    juce::Array<te::MidiNote*> out;
    for (auto n : clip.getSequence().getNotes())
        if (n->getNoteNumber() >= lowPitch && n->getNoteNumber() <= highPitch
            && n->getStartBeat().inBeats() < toBeat && n->getEndBeat().inBeats() > fromBeat)
            out.add (n);
    return out;
}
}
