#include "model/Notation.h"
#include "model/PitchDetect.h"
#include "model/Project.h"
#include "model/Timeline.h"
#include "model/Language.h"

namespace imp::Notation
{
namespace
{
    constexpr double eps = 1.0e-6;
    constexpr int naturalPc[7] = { 0, 2, 4, 5, 7, 9, 11 };
    constexpr int sharpOrder[7] = { 3, 0, 4, 1, 5, 2, 6 };   // F C G D A E B
    constexpr int flatOrder[7]  = { 6, 2, 5, 1, 4, 0, 3 };   // B E A D G C F

    int floorDiv (int a, int b)   { return (int) std::floor ((double) a / (double) b); }
    int mod (int a, int b)        { return ((a % b) + b) % b; }

    juce::String u (const char* s)   { return juce::String::fromUTF8 (s); }
}

int Spelling::pitch() const noexcept
{
    return (octave + 1) * 12 + naturalPc[step] + alter;
}

//==============================================================================
KeySig keyFor (Scales::Scale s)
{
    if (! s.isOn())
        return {};

    // Each scale as a mode of a major key: semitones from its root to that key's tonic
    struct Mode { int toMajor; bool minor; };
    static const Mode modes[] = {
        { 0, false },                     // chromatic (unused)
        { 0, false }, { 3, true },        // major, minor
        { 0, false }, { 3, true }, { 3, true },   // pentatonics, blues
        { 10, true }, { 8, true },        // dorian, phrygian
        { 7, false }, { 5, false },       // lydian, mixolydian
        { 3, true }, { 3, true }          // harmonic, melodic minor
    };
    const auto& m = modes[juce::jlimit (0, 11, s.scale)];
    const int relMajor = mod (s.key + m.toMajor, 12);
    static const int fifthsOf[12] = { 0, -5, 2, -3, 4, -1, 6, 1, -4, 3, -2, 5 };
    KeySig k { fifthsOf[relMajor], m.minor };
    if (relMajor == 6 && m.minor) k.fifths = -6;   // E flat minor rather than D sharp minor
    return k;
}

int keyAlter (KeySig k, int step)
{
    for (int i = 0; i < std::min (7, std::abs (k.fifths)); ++i)
        if ((k.fifths > 0 ? sharpOrder[i] : flatOrder[i]) == step)
            return k.fifths > 0 ? 1 : -1;
    return 0;
}

juce::String describeKey (KeySig k)
{
    static const char* steps[] = { "Dó", "Ré", "Mi", "Fá", "Sol", "Lá", "Si" };
    // Tonic of the major (or minor) key with these fifths, walking the circle from C (or A)
    int step = k.minor ? 5 : 0, alter = 0;
    const int startPc = k.minor ? 9 : 0;
    const int pc = mod (startPc + 7 * k.fifths, 12);
    // The step: each fifth up is 4 steps up
    step = mod (step + 4 * k.fifths, 7);
    alter = pc - naturalPc[step];
    if (alter > 6) alter -= 12;
    if (alter < -6) alter += 12;
    juce::String name = Language::translate (u (steps[step]));
    if (alter == 1)  name << " sustenido"_t;
    if (alter == -1) name << " bemol"_t;
    return name + (k.minor ? " menor"_t : " maior"_t);
}

Spelling spell (int pitch, KeySig key)
{
    const int pc = mod (pitch, 12);
    auto make = [pitch] (int step, int alter)
    {
        Spelling s;
        s.step = step;
        s.alter = alter;
        s.octave = floorDiv (pitch - naturalPc[step] - alter, 12) - 1;
        return s;
    };

    // In the key
    for (int step = 0; step < 7; ++step)
    {
        const int a = keyAlter (key, step);
        if (mod (naturalPc[step] + a, 12) == pc)
            return make (step, a);
    }
    // A natural
    for (int step = 0; step < 7; ++step)
        if (naturalPc[step] == pc)
            return make (step, 0);
    // Sharp in sharp keys, flat in flat keys; in C: C#, E flat, F#, G#, B flat
    const bool sharp = key.fifths > 0 || (key.fifths == 0 && pc != 3 && pc != 10);
    for (int step = 0; step < 7; ++step)
        if (mod (naturalPc[step] + (sharp ? 1 : -1), 12) == pc)
            return make (step, sharp ? 1 : -1);
    return make (0, 0);
}

int pitchOfDiatonic (int diatonic, KeySig key)
{
    const int step = mod (diatonic, 7);
    const int octave = floorDiv (diatonic, 7);
    return (octave + 1) * 12 + naturalPc[step] + keyAlter (key, step);
}

DrumPlace drumPlace (int pitch)
{
    auto at = [] (int step, int octave) { return octave * 7 + step; };
    switch (pitch)
    {
        case 35: case 36: return { at (3, 4), false, "Bumbo"_t };
        case 38: case 40: return { at (0, 5), false, "Caixa"_t };
        case 37:          return { at (0, 5), true,  "Aro"_t };
        case 39:          return { at (1, 5), true,  "Palmas"_t };
        case 42:          return { at (4, 5), true,  "Chimbal fechado"_t };
        case 44:          return { at (1, 4), true,  "Chimbal no pedal"_t };
        case 46:          return { at (4, 5), true,  "Chimbal aberto"_t };
        case 49: case 57: case 52: case 55: return { at (5, 5), true, "Prato de ataque"_t };
        case 51: case 59: case 53: return { at (3, 5), true, "Prato de condução"_t };
        case 48: case 50: return { at (2, 5), false, "Tom agudo"_t };
        case 45: case 47: return { at (1, 5), false, "Tom médio"_t };
        case 41: case 43: return { at (5, 4), false, "Surdo"_t };
        case 54:          return { at (2, 5), true,  "Pandeirola"_t };
        case 56:          return { at (2, 5), true,  "Cowbell" };
        default:          return { at (6, 4), false, "Percussão"_t };
    }
}

//==============================================================================
double beatsOf (Value v) noexcept
{
    switch (v)
    {
        case Value::whole:        return 4.0;
        case Value::half:         return 2.0;
        case Value::quarter:      return 1.0;
        case Value::eighth:       return 0.5;
        case Value::sixteenth:    return 0.25;
        case Value::thirtySecond: return 0.125;
    }
    return 1.0;
}

int flagsOf (Value v) noexcept
{
    return v == Value::eighth ? 1 : v == Value::sixteenth ? 2 : v == Value::thirtySecond ? 3 : 0;
}

juce::String musicXmlType (Value v)
{
    switch (v)
    {
        case Value::whole:        return "whole";
        case Value::half:         return "half";
        case Value::quarter:      return "quarter";
        case Value::eighth:       return "eighth";
        case Value::sixteenth:    return "16th";
        case Value::thirtySecond: return "32nd";
    }
    return "quarter";
}

std::vector<Duration> splitDurations (double s, double length, int beatsPerMeasure)
{
    static const Duration candidates[] = {
        { Value::whole, 0 }, { Value::half, 1 }, { Value::half, 0 }, { Value::quarter, 1 }, { Value::quarter, 0 },
        { Value::eighth, 1 }, { Value::eighth, 0 }, { Value::sixteenth, 1 }, { Value::sixteenth, 0 }, { Value::thirtySecond, 0 }
    };

    auto allowed = [beatsPerMeasure] (double start, const Duration& c)
    {
        const double d = c.beats();
        const double end = start + d;
        if (d >= 1.0 - eps)
        {
            // Quarters and longer start on a beat
            if (std::abs (start - std::round (start)) > eps) return false;
            if (c.value == Value::whole && (beatsPerMeasure != 4 || start > eps)) return false;
            // 4/4: show the middle of the bar unless the note starts the bar
            if (beatsPerMeasure == 4 && start > eps && start < 2.0 - eps && end > 2.0 + eps) return false;
            return true;
        }
        // Shorter notes stay inside their beat
        return std::floor (start + eps) == std::floor (end - eps);
    };

    std::vector<Duration> out;
    double remaining = length;
    while (remaining > eps)
    {
        bool found = false;
        for (auto& c : candidates)
        {
            if (c.beats() > remaining + eps || ! allowed (s, c))
                continue;
            out.push_back (c);
            s += c.beats();
            remaining -= c.beats();
            found = true;
            break;
        }
        if (! found)   // less than a 32nd left (the grid is coarser than that)
        {
            if (remaining > 0.06)
                out.push_back ({ Value::thirtySecond, 0 });
            break;
        }
    }
    return out;
}

//==============================================================================
Clef chooseClef (const std::vector<Note>& notes)
{
    if (notes.empty())
        return Clef::treble;
    int low = 0, high = 0;
    std::vector<int> pitches;
    for (auto& n : notes)
    {
        pitches.push_back (n.pitch);
        if (n.pitch < 55) ++low;
        if (n.pitch > 64) ++high;
    }
    const int count = (int) notes.size();
    if (low * 5 >= count && high * 5 >= count)
        return Clef::piano;
    std::nth_element (pitches.begin(), pitches.begin() + count / 2, pitches.end());
    return pitches[(size_t) count / 2] >= 59 ? Clef::treble : Clef::bass;
}

namespace
{
    struct Segment { double start, end; juce::Array<int> pitches, sources; };

    /** Chords and rests of one staff, one after the other, covering [0, total). */
    std::vector<Segment> segmentsOf (std::vector<Note> notes, double total)
    {
        std::sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b)
                   { return a.start != b.start ? a.start < b.start : a.pitch < b.pitch; });

        std::vector<Segment> out;
        double cursor = 0.0;
        for (size_t i = 0; i < notes.size();)
        {
            const double s = notes[i].start;
            size_t j = i;
            double end = s;
            Segment chord { s, s, {}, {} };
            for (; j < notes.size() && std::abs (notes[j].start - s) < eps; ++j)
            {
                if (! chord.pitches.contains (notes[j].pitch))
                {
                    chord.pitches.add (notes[j].pitch);
                    chord.sources.add (notes[j].source);
                }
                end = std::max (end, notes[j].start + notes[j].length);
            }
            if (j < notes.size())
                end = std::min (end, notes[j].start);
            end = std::min (end, total);
            chord.end = end;

            if (s > cursor + eps)
                out.push_back ({ cursor, s, {}, {} });
            if (end > s + eps)
            {
                out.push_back (chord);
                cursor = end;
            }
            i = j;
        }
        if (total > cursor + eps)
            out.push_back ({ cursor, total, {}, {} });
        return out;
    }

    void beam (Measure& m, std::vector<Event>& events)
    {
        // Runs of eighths or shorter inside one beat
        struct Group { int first, last, beat; bool plainEighths; };
        std::vector<Group> groups;
        for (int i = 0; i < (int) events.size(); ++i)
        {
            auto& e = events[(size_t) i];
            if (e.isRest() || flagsOf (e.duration.value) == 0)
                continue;
            const int beat = (int) std::floor (e.start - m.start + eps);
            if (! groups.empty())
            {
                auto& g = groups.back();
                if (g.last == i - 1 && g.beat == beat)
                {
                    g.last = i;
                    g.plainEighths = g.plainEighths && e.duration.value == Value::eighth && e.duration.dots == 0;
                    continue;
                }
            }
            groups.push_back ({ i, i, beat, e.duration.value == Value::eighth && e.duration.dots == 0 });
        }

        // 4/4: two beats of plain eighths in the same half bar go under one beam
        for (size_t g = 0; g + 1 < groups.size(); ++g)
        {
            auto& a = groups[g];
            auto& b = groups[g + 1];
            auto fullBeat = [&] (const Group& x) { return x.plainEighths && x.last - x.first == 1; };
            if (m.beats == 4 && a.beat % 2 == 0 && b.beat == a.beat + 1 && b.first == a.last + 1 && fullBeat (a) && fullBeat (b))
            {
                a.last = b.last;
                a.plainEighths = false;   // don't merge again
                groups.erase (groups.begin() + (long) g + 1);
            }
        }

        int id = 0;
        for (auto& g : groups)
            if (g.last > g.first)
            {
                for (int i = g.first; i <= g.last; ++i)
                    events[(size_t) i].beam = id;
                ++id;
            }
    }
}

Score build (std::vector<Note> notes, double lengthBeats, const Options& o)
{
    Score score;
    score.title = o.title;
    score.subtitle = o.subtitle;
    score.bpm = o.bpm;
    score.grid = o.grid > 0 ? o.grid : 0.25;
    score.clef = o.clef == Clef::automatic ? chooseClef (notes) : o.clef;
    score.key = score.clef == Clef::percussion ? KeySig() : o.key;

    // Quantise
    const double g = score.grid;
    double last = 0.0;
    for (auto& n : notes)
    {
        const double s = std::round (n.start / g) * g;
        double e = std::round ((n.start + n.length) / g) * g;
        if (e < s + g - eps) e = s + g;
        n.start = std::max (0.0, s);
        n.length = e - n.start;
        last = std::max (last, n.start + n.length);
    }

    // Drums: each hit lasts until the next one (up to a beat), as drum parts are written
    if (score.clef == Clef::percussion && ! notes.empty())
    {
        std::vector<double> onsets;
        for (auto& n : notes) onsets.push_back (n.start);
        std::sort (onsets.begin(), onsets.end());
        for (auto& n : notes)
        {
            auto next = std::upper_bound (onsets.begin(), onsets.end(), n.start + eps);
            const double until = next != onsets.end() ? *next : std::ceil (n.start + eps);
            n.length = std::max (n.length, std::min (until - n.start, 1.0));
        }
    }

    // Measures
    auto sigs = o.timeSigs;
    if (sigs.empty()) sigs.push_back ({ 0.0, 4 });
    std::sort (sigs.begin(), sigs.end(), [] (const TimeSig& a, const TimeSig& b) { return a.beat < b.beat; });
    auto beatsAt = [&] (double beat)
    {
        int n = sigs.front().beats;
        for (auto& s : sigs)
            if (s.beat <= beat + eps) n = s.beats;
        return std::max (1, n);
    };
    const double wanted = std::max ({ lengthBeats, last, 1.0 });
    double start = 0.0;
    int previousBeats = -1;
    while (start < wanted - eps)
    {
        Measure m;
        m.number = (int) score.measures.size() + 1;
        m.start = start;
        m.beats = beatsAt (start);
        m.showTime = m.beats != previousBeats;
        previousBeats = m.beats;
        score.measures.push_back (m);
        start += m.beats;
    }
    const double total = start;

    // Staves
    std::vector<Note> staffNotes[2];
    for (auto& n : notes)
    {
        if (n.start >= total - eps) continue;
        const int staff = score.clef == Clef::piano && n.pitch < o.splitPitch ? 1 : 0;
        staffNotes[staff].push_back (n);
    }

    for (int staff = 0; staff < score.numStaves(); ++staff)
    {
        size_t mi = 0;
        for (auto& seg : segmentsOf (staffNotes[staff], total))
        {
            // Split at the bar lines, then into note values
            std::vector<Event> pieces;
            double s = seg.start;
            while (s < seg.end - eps)
            {
                while (mi + 1 < score.measures.size() && score.measures[mi + 1].start <= s + eps) ++mi;
                while (mi > 0 && score.measures[mi].start > s + eps) --mi;
                auto& m = score.measures[mi];
                const double pieceEnd = std::min (seg.end, m.start + m.beats);
                const double inMeasure = s - m.start;

                if (seg.pitches.isEmpty() && inMeasure < eps && pieceEnd >= m.start + m.beats - eps)
                {
                    // A whole bar of silence: the whole rest, whatever the meter
                    Event e;
                    e.start = s;
                    e.duration = { Value::whole, 0 };
                    e.length = m.beats;
                    pieces.push_back (e);
                }
                else
                {
                    double t = s;
                    for (auto& d : splitDurations (inMeasure, pieceEnd - s, m.beats))
                    {
                        Event e;
                        e.start = t;
                        e.duration = d;
                        e.length = d.beats();
                        e.pitches = seg.pitches;
                        e.sources = seg.sources;
                        pieces.push_back (e);
                        t += d.beats();
                    }
                }
                s = pieceEnd;
            }
            if (! seg.pitches.isEmpty())
                for (size_t i = 0; i < pieces.size(); ++i)
                {
                    pieces[i].tieToNext = i + 1 < pieces.size();
                    pieces[i].tiedFromPrevious = i > 0;
                }
            for (auto& e : pieces)
            {
                size_t k = 0;
                while (k + 1 < score.measures.size() && score.measures[k + 1].start <= e.start + eps) ++k;
                score.measures[k].staves[staff].push_back (e);
            }
        }
    }

    for (auto& m : score.measures)
        for (int staff = 0; staff < 2; ++staff)
            beam (m, m.staves[staff]);

    return score;
}

//==============================================================================
std::vector<Note> notesOf (te::MidiClip& clip, double& lengthBeats)
{
    lengthBeats = clip.getOffsetInBeats().inBeats() + clip.getLengthInBeats().inBeats();
    std::vector<Note> out;
    int index = 0;
    for (auto n : clip.getSequence().getNotes())
    {
        const double s = n->getStartBeat().inBeats();
        if (s < lengthBeats - eps && s >= -eps)
            out.push_back ({ s, n->getLengthBeats().inBeats(), n->getNoteNumber(), n->getVelocity(), index });
        ++index;
    }
    return out;
}

std::vector<Note> notesOfTrack (te::AudioTrack& track, double& lengthBeats)
{
    std::vector<Note> out;
    lengthBeats = 0.0;
    for (auto c : track.getClips())
    {
        if (auto step = dynamic_cast<te::StepClip*> (c); step != nullptr && ! step->isMuted())
        {
            double len = 0.0;
            const double clipStart = step->getStartBeat().inBeats();
            for (auto n : notesOf (*step, len))
            {
                n.start += clipStart;
                out.push_back (n);
            }
            lengthBeats = std::max (lengthBeats, clipStart + len);
            continue;
        }
        auto clip = dynamic_cast<te::MidiClip*> (c);
        if (clip == nullptr || clip->isMuted())
            continue;
        const double clipStart = clip->getStartBeat().inBeats();
        const double clipEnd = clipStart + clip->getLengthInBeats().inBeats();
        lengthBeats = std::max (lengthBeats, clipEnd);
        // Content beats -> song beats (as the ghost notes do)
        const double origin = clipStart - clip->getOffsetInBeats().inBeats();
        for (auto n : clip->getSequenceLooped().getNotes())
        {
            const double s = origin + n->getStartBeat().inBeats();
            if (s < clipStart - eps || s >= clipEnd - eps)
                continue;
            const double e = std::min (clipEnd, s + n->getLengthBeats().inBeats());
            out.push_back ({ s, e - s, n->getNoteNumber(), n->getVelocity(), -1 });
        }
    }
    return out;
}

std::vector<Note> notesOf (te::StepClip& clip, double& lengthBeats)
{
    const double clipStart = clip.getStartBeat().inBeats();
    lengthBeats = clip.getLengthInBeats().inBeats();
    juce::MidiMessageSequence seq;
    clip.generateMidiSequence (seq, false);   // song beats
    std::vector<Note> out;
    for (auto* e : seq)
        if (e->message.isNoteOn() && e->noteOffObject != nullptr)
        {
            const double s = e->message.getTimeStamp() - clipStart;
            const double len = e->noteOffObject->message.getTimeStamp() - e->message.getTimeStamp();
            if (s >= -eps && s < lengthBeats - eps)
                out.push_back ({ std::max (0.0, s), std::max (0.05, len), e->message.getNoteNumber(), e->message.getVelocity(), -1 });
        }
    return out;
}

bool isDrumTrack (te::AudioTrack& t)
{
    return getTrackKind (t) == TrackKind::drums;
}

Options optionsFor (te::Edit& edit, const std::vector<Note>& notes, bool wholeSong, double clipStartBeat)
{
    Options o;
    o.bpm = Timeline::getBpmAt (edit, wholeSong ? 0.0 : clipStartBeat);

    auto scale = Scales::get (edit);
    if (! scale.isOn() && ! notes.empty())
    {
        juce::Array<int> pitches;
        juce::Array<double> weights;
        for (auto& n : notes) { pitches.add (n.pitch); weights.add (n.length); }
        scale = Scales::detect (pitches, weights);
    }
    o.key = keyFor (scale);

    o.timeSigs.clear();
    if (wholeSong)
    {
        for (auto& c : Timeline::getTimeSigChanges (edit))
            o.timeSigs.push_back ({ Timeline::getBarStartBeat (edit, c.bar), c.numerator });
    }
    else
    {
        o.timeSigs.push_back ({ 0.0, Timeline::getBeatsPerBar (edit, clipStartBeat) });
    }
    if (o.timeSigs.empty())
        o.timeSigs.push_back ({ 0.0, 4 });
    return o;
}
}
