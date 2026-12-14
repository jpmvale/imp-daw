#include "model/MidiTools.h"

namespace imp::MidiTools
{
namespace
{
    Notes resolve (te::MidiClip& clip, const Notes& notes)
    {
        if (! notes.isEmpty())
            return notes;
        Notes all;
        for (auto n : clip.getSequence().getNotes())
            all.add (n);
        return all;
    }

    void sortByStart (Notes& notes)
    {
        std::stable_sort (notes.begin(), notes.end(), [] (te::MidiNote* a, te::MidiNote* b)
        {
            if (a->getStartBeat() != b->getStartBeat()) return a->getStartBeat() < b->getStartBeat();
            return a->getNoteNumber() < b->getNoteNumber();
        });
    }

    /** Notes that start together (within a small window), in time order, each group low to high. */
    std::vector<Notes> chords (Notes notes, double window = 1.0 / 32.0)
    {
        sortByStart (notes);
        std::vector<Notes> out;
        for (auto n : notes)
        {
            if (out.empty() || n->getStartBeat().inBeats() - out.back().getFirst()->getStartBeat().inBeats() > window)
                out.emplace_back();
            out.back().add (n);
        }
        for (auto& c : out)
            std::sort (c.begin(), c.end(), [] (te::MidiNote* a, te::MidiNote* b) { return a->getNoteNumber() < b->getNoteNumber(); });
        return out;
    }

    te::MidiNote* add (te::MidiClip& clip, int pitch, double start, double length, int velocity, juce::UndoManager* um)
    {
        return clip.getSequence().addNote (juce::jlimit (0, 127, pitch), te::BeatPosition::fromBeats (std::max (0.0, start)),
                                           te::BeatDuration::fromBeats (std::max (1.0 / 64.0, length)),
                                           juce::jlimit (1, 127, velocity), 0, um);
    }

    void move (te::MidiNote& n, double start, double length, juce::UndoManager* um)
    {
        n.setStartAndLength (te::BeatPosition::fromBeats (std::max (0.0, start)),
                             te::BeatDuration::fromBeats (std::max (1.0 / 64.0, length)), um);
    }

    double nextGaussianish (juce::Random& r)   // -1..1, more often near 0
    {
        return (r.nextDouble() + r.nextDouble() + r.nextDouble()) / 1.5 - 1.0;
    }
}

//==============================================================================
void humanise (te::MidiClip& clip, const Notes& which, const Humanise& h, juce::UndoManager* um)
{
    juce::Random r (h.seed);
    for (auto n : resolve (clip, which))
    {
        const double shift = nextGaussianish (r) * h.timingBeats;
        const double len = n->getLengthBeats().inBeats() * (1.0 + nextGaussianish (r) * h.length);
        move (*n, n->getStartBeat().inBeats() + shift, len, um);
        n->setVelocity (juce::jlimit (1, 127, n->getVelocity() + juce::roundToInt (nextGaussianish (r) * h.velocity)), um);
    }
}

void randomiseVelocity (te::MidiClip& clip, const Notes& which, int low, int high, juce::int64 seed, juce::UndoManager* um)
{
    juce::Random r (seed);
    low = juce::jlimit (1, 127, low);
    high = juce::jlimit (low, 127, high);
    for (auto n : resolve (clip, which))
        n->setVelocity (low + r.nextInt (high - low + 1), um);
}

//==============================================================================
void strum (te::MidiClip& clip, const Notes& which, double stepBeats, bool down, juce::UndoManager* um)
{
    for (auto& chord : chords (resolve (clip, which)))
    {
        if (chord.size() < 2) continue;
        if (down) std::reverse (chord.begin(), chord.end());
        const double start = chord.getFirst()->getStartBeat().inBeats();
        for (int i = 0; i < chord.size(); ++i)
        {
            auto n = chord[i];
            const double end = n->getEndBeat().inBeats();
            const double s = std::min (start + i * stepBeats, end - 1.0 / 32.0);
            move (*n, s, end - s, um);
        }
    }
}

Notes flam (te::MidiClip& clip, const Notes& which, double beforeBeats, juce::UndoManager* um)
{
    Notes added;
    for (auto n : resolve (clip, which))
    {
        const double s = n->getStartBeat().inBeats() - beforeBeats;
        if (s < 0.0) continue;
        if (auto g = add (clip, n->getNoteNumber(), s, std::min (beforeBeats, n->getLengthBeats().inBeats()),
                          juce::roundToInt (n->getVelocity() * 0.6), um))
            added.add (g);
    }
    return added;
}

Notes chop (te::MidiClip& clip, const Notes& which, int pieces, juce::UndoManager* um)
{
    Notes out;
    pieces = juce::jlimit (2, 16, pieces);
    for (auto n : resolve (clip, which))
    {
        const double start = n->getStartBeat().inBeats(), piece = n->getLengthBeats().inBeats() / pieces;
        const int pitch = n->getNoteNumber(), vel = n->getVelocity();
        move (*n, start, piece, um);
        out.add (n);
        for (int i = 1; i < pieces; ++i)
            if (auto p = add (clip, pitch, start + i * piece, piece, vel, um))
                out.add (p);
    }
    return out;
}

Notes arpeggiate (te::MidiClip& clip, const Notes& which, double rate, ArpOrder order, juce::UndoManager* um)
{
    Notes out;
    rate = std::max (1.0 / 32.0, rate);
    for (auto& chord : chords (resolve (clip, which)))
    {
        if (chord.size() < 2)
        {
            out.addArray (chord);
            continue;
        }
        std::vector<int> pitches;
        int vel = 0;
        double start = chord.getFirst()->getStartBeat().inBeats(), end = start;
        for (auto n : chord)
        {
            pitches.push_back (n->getNoteNumber());
            vel = std::max (vel, n->getVelocity());
            end = std::max (end, n->getEndBeat().inBeats());
        }
        std::vector<int> pattern = pitches;
        if (order == ArpOrder::down)
            std::reverse (pattern.begin(), pattern.end());
        else if (order == ArpOrder::upDown)
            for (int i = (int) pitches.size() - 2; i > 0; --i)
                pattern.push_back (pitches[(size_t) i]);

        for (auto n : chord)
            clip.getSequence().removeNote (*n, um);
        int i = 0;
        for (double t = start; t < end - 1.0e-6; t += rate, ++i)
            if (auto a = add (clip, pattern[(size_t) i % pattern.size()], t, std::min (rate, end - t), vel, um))
                out.add (a);
    }
    return out;
}

void reverse (te::MidiClip& clip, const Notes& which, juce::UndoManager* um)
{
    auto notes = resolve (clip, which);
    if (notes.isEmpty()) return;
    double from = 1.0e9, to = 0.0;
    for (auto n : notes)
    {
        from = std::min (from, n->getStartBeat().inBeats());
        to = std::max (to, n->getEndBeat().inBeats());
    }
    for (auto n : notes)
    {
        const double len = n->getLengthBeats().inBeats();
        move (*n, from + (to - n->getEndBeat().inBeats()), len, um);
    }
}

void mirror (te::MidiClip& clip, const Notes& which, Scales::Scale scale, juce::UndoManager* um)
{
    auto notes = resolve (clip, which);
    if (notes.isEmpty()) return;
    int lo = 127, hi = 0;
    for (auto n : notes)
    {
        lo = std::min (lo, n->getNoteNumber());
        hi = std::max (hi, n->getNoteNumber());
    }
    for (auto n : notes)
    {
        int p = lo + hi - n->getNoteNumber();
        if (scale.isOn()) p = Scales::snap (scale, p);
        n->setNoteNumber (juce::jlimit (0, 127, p), um);
    }
}

void legato (te::MidiClip& clip, const Notes& which, juce::UndoManager* um)
{
    auto groups = chords (resolve (clip, which));
    for (size_t i = 0; i + 1 < groups.size(); ++i)
    {
        const double next = groups[i + 1].getFirst()->getStartBeat().inBeats();
        for (auto n : groups[i])
            move (*n, n->getStartBeat().inBeats(), next - n->getStartBeat().inBeats(), um);
    }
}

//==============================================================================
std::vector<bool> euclid (int pulses, int steps, int rotation)
{
    steps = juce::jlimit (1, 64, steps);
    pulses = juce::jlimit (0, steps, pulses);
    std::vector<bool> out ((size_t) steps, false);
    // Bresenham: a hit wherever the running total of pulses/steps crosses a whole number
    for (int i = 0; i < steps; ++i)
        out[(size_t) i] = ((i * pulses) % steps) < pulses;
    rotation = ((rotation % steps) + steps) % steps;
    std::rotate (out.begin(), out.begin() + (out.size() - (size_t) rotation) % out.size(), out.end());
    return out;
}

Notes generateEuclid (te::MidiClip& clip, int pitch, int pulses, int steps, int rotation, double stepBeats,
                      double lengthBeats, int velocity, juce::UndoManager* um)
{
    // Replace the notes of that pitch in the span
    for (auto n : Notes (resolve (clip, {})))
        if (n->getNoteNumber() == pitch && n->getStartBeat().inBeats() < lengthBeats)
            clip.getSequence().removeNote (*n, um);

    Notes out;
    const auto pattern = euclid (pulses, steps, rotation);
    int i = 0;
    for (double t = 0.0; t < lengthBeats - 1.0e-6; t += stepBeats, ++i)
        if (pattern[(size_t) i % pattern.size()])
            // the first hit of each cycle a little louder
            if (auto n = add (clip, pitch, t, stepBeats * 0.9, i % (int) pattern.size() == 0 ? velocity : juce::roundToInt (velocity * 0.85), um))
                out.add (n);
    return out;
}

Notes generateMelody (te::MidiClip& clip, const MelodyOptions& o, juce::UndoManager* um)
{
    juce::Random r (o.seed);
    const auto scale = o.scale.isOn() ? o.scale : Scales::Scale { o.scale.key, 1 };
    const int low = std::min (o.low, o.high), high = std::max (o.low, o.high);

    for (auto n : Notes (resolve (clip, {})))
        if (n->getStartBeat().inBeats() < o.lengthBeats)
            clip.getSequence().removeNote (*n, um);

    std::vector<int> pitches;
    for (int p = low; p <= high; ++p)
        if (Scales::contains (scale, p)) pitches.push_back (p);
    if (pitches.empty()) return {};

    // Start on the root or the fifth nearest the middle of the range
    int index = (int) pitches.size() / 2;
    for (int k = 0; k < (int) pitches.size(); ++k)
        if (Scales::isRoot (scale, pitches[(size_t) k]) && std::abs (k - (int) pitches.size() / 2) < std::abs (index - (int) pitches.size() / 2))
            index = k;

    Notes out;
    const int numSteps = std::max (1, (int) std::round (o.lengthBeats / o.stepBeats));
    const int stepsPerBeat = std::max (1, (int) std::round (1.0 / o.stepBeats));
    std::vector<int> starts;
    for (int s = 0; s < numSteps; ++s)
    {
        // Strong beats more likely; the very first step always plays
        const bool onBeat = s % stepsPerBeat == 0;
        const double chance = s == 0 ? 1.0 : juce::jlimit (0.0, 1.0, o.density * (onBeat ? 1.4 : 0.8));
        if (r.nextDouble() < chance)
            starts.push_back (s);
    }

    for (size_t k = 0; k < starts.size(); ++k)
    {
        const int s = starts[k];
        const int nextStart = k + 1 < starts.size() ? starts[k + 1] : numSteps;
        const double len = (nextStart - s) * o.stepBeats * (r.nextDouble() < 0.25 ? 0.5 : 0.95);

        // Mostly steps of one or two degrees, sometimes a leap, pulled back to the middle
        const double pick = r.nextDouble();
        int move = pick < 0.35 ? 1 : pick < 0.6 ? 2 : pick < 0.8 ? 0 : 3 + r.nextInt (2);
        bool up = r.nextBool();
        if (index < (int) pitches.size() / 4) up = true;
        if (index > (int) pitches.size() * 3 / 4) up = false;
        index = juce::jlimit (0, (int) pitches.size() - 1, index + (up ? move : -move));

        const bool onBeat = s % stepsPerBeat == 0;
        const int vel = (onBeat ? 100 : 82) + r.nextInt (12);
        if (auto n = add (clip, pitches[(size_t) index], s * o.stepBeats, len, vel, um))
            out.add (n);
    }
    return out;
}

void vary (te::MidiClip& clip, const Notes& which, Scales::Scale scale, double amount, double grid, juce::int64 seed, juce::UndoManager* um)
{
    juce::Random r (seed);
    amount = juce::jlimit (0.0, 1.0, amount);
    auto notes = resolve (clip, which);
    const bool keepOne = notes.size() <= 2;
    for (auto n : notes)
    {
        const double roll = r.nextDouble();
        if (roll < amount * 0.35)
        {
            // Up or down a degree of the scale
            n->setNoteNumber (juce::jlimit (0, 127, Scales::step (scale, n->getNoteNumber(), r.nextBool() ? 1 : -1)), um);
        }
        else if (roll < amount * 0.55)
        {
            // A step earlier or later
            const double s = n->getStartBeat().inBeats() + (r.nextBool() ? grid : -grid);
            if (s >= 0.0)
                move (*n, s, n->getLengthBeats().inBeats(), um);
        }
        else if (roll < amount * 0.65 && ! keepOne)
        {
            clip.getSequence().removeNote (*n, um);
        }
    }
}
}
