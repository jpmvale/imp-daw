#include "model/Automation.h"

namespace imp
{
static te::EditPosition makePosition (te::AutomatableParameter& p, double beat)
{
    auto& curve = p.getCurve();
    if (curve.timeBase == te::AutomationCurve::TimeBase::beats)
        return te::BeatPosition::fromBeats (beat);
    return curve.edit.tempoSequence.toTime (te::BeatPosition::fromBeats (beat));
}

juce::Array<te::AutomatableParameter*> Automation::getParameters (te::AudioTrack& track)
{
    juce::Array<te::AutomatableParameter*> result;

    if (auto vol = track.getVolumePlugin())
    {
        result.add (vol->volParam.get());
        result.add (vol->panParam.get());
    }

    for (auto plugin : track.pluginList.getPlugins())
    {
        if (plugin == track.getVolumePlugin() || plugin == track.getLevelMeterPlugin())
            continue;
        for (auto p : plugin->getAutomatableParameters())
            result.add (p);
    }
    return result;
}

juce::String Automation::getID (te::AutomatableParameter& p)
{
    auto owner = p.getPlugin();
    return (owner != nullptr ? owner->itemID.toString() : juce::String()) + "/" + p.paramID;
}

te::AutomatableParameter* Automation::find (te::AudioTrack& track, const juce::String& id)
{
    for (auto p : getParameters (track))
        if (getID (*p) == id)
            return p;
    return nullptr;
}

juce::String Automation::getDisplayName (te::AutomatableParameter& p)
{
    if (auto owner = dynamic_cast<te::VolumeAndPanPlugin*> (p.getPlugin()))
        return &p == owner->volParam.get() ? juce::String ("Volume") : juce::String ("Pan");

    auto owner = p.getPlugin();
    return (owner != nullptr ? owner->getName() + ": " : juce::String()) + p.getParameterName();
}

int Automation::addPoint (te::AutomatableParameter& p, double beat, float value, juce::UndoManager* um)
{
    auto range = p.getValueRange();
    return p.getCurve().addPoint (makePosition (p, std::max (0.0, beat)), range.clipValue (value), 0.0f, um);
}

int Automation::movePoint (te::AutomatableParameter& p, int index, double beat, float value, juce::UndoManager* um)
{
    return p.getCurve().movePoint (index, makePosition (p, std::max (0.0, beat)), value, p.getValueRange(), false, um);
}

void Automation::removePoint (te::AutomatableParameter& p, int index, juce::UndoManager* um)
{
    p.getCurve().removePoint (index, um);
}

double Automation::getPointBeat (te::AutomatableParameter& p, int index)
{
    auto& curve = p.getCurve();
    return te::toBeats (curve.getPointPosition (index), curve.edit.tempoSequence).inBeats();
}

float Automation::getValueAtBeat (te::AutomatableParameter& p, double beat)
{
    return p.getCurve().getValueAt (makePosition (p, beat), p.getCurrentBaseValue());
}

void Automation::clear (te::AutomatableParameter& p, juce::UndoManager* um)
{
    p.getCurve().clear (um);
}
}
