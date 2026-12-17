#include "model/Timeline.h"
#include "model/Language.h"

namespace imp::Timeline
{
using namespace te::literals;

static te::TempoSequence& seq (te::Edit& e)     { return e.tempoSequence; }

double getBarStartBeat (te::Edit& edit, int bar)
{
    return seq (edit).toBeats (te::tempo::BarsAndBeats { std::max (0, bar), {} }).inBeats();
}

int getBarAt (te::Edit& edit, double beat)
{
    auto& ts = seq (edit);
    return ts.toBarsAndBeats (ts.toTime (te::BeatPosition::fromBeats (std::max (0.0, beat) + 1.0e-6))).bars;
}

int getBeatsPerBar (te::Edit& edit, double beat)
{
    return seq (edit).getTimeSigAt (te::BeatPosition::fromBeats (std::max (0.0, beat))).numerator;
}

double snapToBar (te::Edit& edit, double beat)
{
    const int bar = getBarAt (edit, beat);
    const double a = getBarStartBeat (edit, bar), b = getBarStartBeat (edit, bar + 1);
    return beat - a < b - beat ? a : b;
}

Position getPosition (te::Edit& edit, double beat)
{
    beat = std::max (0.0, beat);
    Position p;
    p.bar = getBarAt (edit, beat);
    const double inBar = beat - getBarStartBeat (edit, p.bar);
    p.beat = (int) std::floor (inBar + 1.0e-6);
    p.sixteenth = juce::jlimit (0, 3, (int) std::floor ((inBar - p.beat) * 4.0 + 1.0e-6));
    return p;
}

//==============================================================================
std::vector<TempoChange> getTempoChanges (te::Edit& edit)
{
    std::vector<TempoChange> result;
    for (auto t : seq (edit).getTempos())
        result.push_back ({ t->getStartBeat().inBeats(), t->getBpm(), t->getCurve() == 0.0f });
    return result;
}

void setTempoChange (te::Edit& edit, double beat, double bpm, bool ramp)
{
    auto& ts = seq (edit);
    bpm = juce::jlimit (20.0, 300.0, bpm);
    beat = std::max (0.0, std::round (beat * 4.0) / 4.0);
    for (auto t : ts.getTempos())
        if (std::abs (t->getStartBeat().inBeats() - beat) < 1.0e-6)
        {
            t->setBpm (bpm);
            t->setCurve (ramp ? 0.0f : 1.0f);
            return;
        }
    ts.insertTempo (te::BeatPosition::fromBeats (beat), bpm, ramp ? 0.0f : 1.0f);
}

void removeTempoChange (te::Edit& edit, int index)
{
    if (index > 0 && index < seq (edit).getNumTempos())
        seq (edit).removeTempo (index, false);
}

double getBpmAt (te::Edit& edit, double beat)
{
    auto& ts = seq (edit);
    return ts.getBpmAt (ts.toTime (te::BeatPosition::fromBeats (std::max (0.0, beat))));
}

std::vector<TimeSigChange> getTimeSigChanges (te::Edit& edit)
{
    std::vector<TimeSigChange> result;
    for (auto t : seq (edit).getTimeSigs())
        result.push_back ({ getBarAt (edit, t->getStartBeat().inBeats()), t->numerator.get() });
    return result;
}

juce::Array<int> getAllowedNumerators()     { return { 2, 3, 4, 5, 6, 7 }; }

void setTimeSig (te::Edit& edit, int bar, int numerator)
{
    auto& ts = seq (edit);
    bar = std::max (0, bar);
    numerator = juce::jlimit (1, 16, numerator);
    const double beat = getBarStartBeat (edit, bar);

    for (auto t : ts.getTimeSigs())
        if (std::abs (t->getStartBeat().inBeats() - beat) < 1.0e-6)
        {
            t->setStringTimeSig (juce::String (numerator) + "/4");
            return;
        }

    if (auto t = ts.insertTimeSig (te::BeatPosition::fromBeats (beat)))
        t->setStringTimeSig (juce::String (numerator) + "/4");
}

void removeTimeSig (te::Edit& edit, int index)
{
    if (index > 0 && index < seq (edit).getNumTimeSigs())
        seq (edit).removeTimeSig (index);
}

//==============================================================================
static const juce::Identifier markersID ("IMPMARKERS"), markerID ("MARKER"), beatID ("beat"), nameID ("name");

static juce::ValueTree markersTree (te::Edit& edit, bool create)
{
    auto t = edit.state.getChildWithName (markersID);
    if (! t.isValid() && create)
    {
        t = juce::ValueTree (markersID);
        edit.state.addChild (t, -1, &edit.getUndoManager());
    }
    return t;
}

std::vector<Marker> getMarkers (te::Edit& edit)
{
    std::vector<Marker> result;
    for (auto m : markersTree (edit, false))
        if (m.hasType (markerID))
            result.push_back ({ (double) m[beatID], m[nameID].toString(), m });
    std::stable_sort (result.begin(), result.end(), [] (auto& a, auto& b) { return a.beat < b.beat; });
    return result;
}

juce::ValueTree addMarker (te::Edit& edit, double beat, const juce::String& name)
{
    juce::ValueTree m (markerID);
    m.setProperty (beatID, std::max (0.0, beat), nullptr);
    m.setProperty (nameID, name, nullptr);
    markersTree (edit, true).addChild (m, -1, &edit.getUndoManager());
    return m;
}

void renameMarker (te::Edit& edit, juce::ValueTree m, const juce::String& name)
{
    if (m.isValid()) m.setProperty (nameID, name, &edit.getUndoManager());
}

void moveMarker (te::Edit& edit, juce::ValueTree m, double beat)
{
    if (m.isValid()) m.setProperty (beatID, std::max (0.0, beat), &edit.getUndoManager());
}

void removeMarker (te::Edit& edit, juce::ValueTree m)
{
    if (m.isValid() && m.getParent().isValid())
        m.getParent().removeChild (m, &edit.getUndoManager());
}

juce::String suggestMarkerName (te::Edit& edit)
{
    static const char* names[] = { "Intro", "Verso", "Pré-refrão", "Refrão", "Verso 2", "Refrão 2", "Ponte", "Refrão final", "Final" };
    const auto existing = getMarkers (edit);
    for (auto n : names)
    {
        const auto name = juce::String::fromUTF8 (n);
        bool used = false;
        for (auto& m : existing) used = used || m.name == name;
        if (! used) return name;
    }
    return "Seção "_t + juce::String ((int) existing.size() + 1);
}

double getNextMarkerBeat (te::Edit& edit, double beat)
{
    for (auto& m : getMarkers (edit))
        if (m.beat > beat + 1.0e-6)
            return m.beat;
    return -1.0;
}

double getPreviousMarkerBeat (te::Edit& edit, double beat)
{
    double best = -1.0;
    for (auto& m : getMarkers (edit))
        if (m.beat < beat - 1.0e-6)
            best = m.beat;
    return best;
}

juce::Range<double> getSectionAt (te::Edit& edit, double beat, double songEndBeat)
{
    const auto markers = getMarkers (edit);
    for (size_t i = 0; i < markers.size(); ++i)
    {
        const double start = markers[i].beat;
        const double end = i + 1 < markers.size() ? markers[i + 1].beat : std::max (songEndBeat, start + 4.0);
        if (beat >= start - 1.0e-6 && beat < end)
            return { start, end };
    }
    return {};
}
}
