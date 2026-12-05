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
}
