#include "model/Scales.h"
#include "model/PitchDetect.h"
#include "model/Language.h"

namespace imp::Scales
{
static const juce::Identifier keyID ("impScaleKey"), scaleID ("impScale");

Scale get (const te::Edit& edit)
{
    const auto& st = edit.state;
    const int numScales = PitchDetect::getScaleNames().size();
    return { juce::jlimit (0, 11, (int) st.getProperty (keyID, 0)),
             juce::jlimit (0, numScales - 1, (int) st.getProperty (scaleID, 0)) };
}

void set (te::Edit& edit, Scale s, juce::UndoManager* um)
{
    edit.state.setProperty (keyID, juce::jlimit (0, 11, s.key), um);
    edit.state.setProperty (scaleID, std::max (0, s.scale), um);
}

juce::StringArray getKeyNames()
{
    return { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
}

juce::String describe (Scale s)
{
    if (! s.isOn())
        return "Sem escala"_t;
    return getKeyNames()[s.key] + " " + PitchDetect::getScaleNames()[s.scale].toLowerCase();
}

static int pitchClass (Scale s, int pitch)    { return ((pitch - s.key) % 12 + 12) % 12; }

bool contains (Scale s, int pitch)
{
    if (! s.isOn()) return true;
    const auto& steps = PitchDetect::getScaleSteps (s.scale);
    return std::find (steps.begin(), steps.end(), pitchClass (s, pitch)) != steps.end();
}

bool isRoot (Scale s, int pitch)               { return s.isOn() && pitchClass (s, pitch) == 0; }

int snap (Scale s, int pitch)
{
    if (! s.isOn()) return pitch;
    return juce::jlimit (0, 127, PitchDetect::nearestInScale (pitch, s.key, s.scale));
}

int step (Scale s, int pitch, int degrees)
{
    if (! s.isOn() || degrees == 0)
        return juce::jlimit (0, 127, pitch + degrees);
    const int dir = degrees > 0 ? 1 : -1;
    int p = pitch;
    // Off the scale: the first scale note in that direction is the first step
    if (! contains (s, p))
    {
        while (p > 0 && p < 127 && ! contains (s, p)) p += dir;
        degrees -= dir;
    }
    for (int i = 0; i != degrees; i += dir)
    {
        int q = p + dir;
        while (q >= 0 && q <= 127 && ! contains (s, q)) q += dir;
        if (q < 0 || q > 127) break;
        p = q;
    }
    return juce::jlimit (0, 127, p);
}

std::vector<int> getRows (Scale s, bool onlyScale)
{
    std::vector<int> rows;
    rows.reserve (128);
    for (int p = 127; p >= 0; --p)
        if (! onlyScale || contains (s, p))
            rows.push_back (p);
    return rows;
}

int conform (te::MidiClip& clip, Scale s, juce::UndoManager* um)
{
    if (! s.isOn()) return 0;
    int moved = 0;
    for (auto n : clip.getSequence().getNotes())
    {
        const int target = snap (s, n->getNoteNumber());
        if (target != n->getNoteNumber())
        {
            n->setNoteNumber (target, um);
            ++moved;
        }
    }
    return moved;
}

Scale detect (const juce::Array<int>& pitches, const juce::Array<double>& weights)
{
    if (pitches.size() < 3)
        return {};

    double hist[12] = {};
    for (int i = 0; i < pitches.size(); ++i)
        hist[((pitches[i] % 12) + 12) % 12] += i < weights.size() ? weights[i] : 1.0;

    // Krumhansl-Kessler key profiles
    static const double major[12] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
    static const double minor[12] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };

    auto correlate = [&hist] (const double* profile, int key)
    {
        double mx = 0, my = 0;
        for (int i = 0; i < 12; ++i) { mx += hist[(i + key) % 12]; my += profile[i]; }
        mx /= 12.0; my /= 12.0;
        double sxy = 0, sxx = 0, syy = 0;
        for (int i = 0; i < 12; ++i)
        {
            const double x = hist[(i + key) % 12] - mx, y = profile[i] - my;
            sxy += x * y; sxx += x * x; syy += y * y;
        }
        return sxx > 0 && syy > 0 ? sxy / std::sqrt (sxx * syy) : -1.0;
    };

    Scale best;
    double bestR = -2.0;
    for (int key = 0; key < 12; ++key)
        for (int m = 0; m < 2; ++m)
        {
            const double r = correlate (m == 0 ? major : minor, key);
            if (r > bestR + 1.0e-9) { bestR = r; best = { key, m == 0 ? 1 : 2 }; }
        }
    return best;
}

Scale detect (const te::MidiList& list)
{
    juce::Array<int> pitches;
    juce::Array<double> weights;
    for (auto n : list.getNotes())
    {
        pitches.add (n->getNoteNumber());
        weights.add (std::max (0.125, n->getLengthBeats().inBeats()));
    }
    return detect (pitches, weights);
}
}
