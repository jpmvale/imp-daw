#include "model/ClipEnvelopes.h"
#include "model/Automation.h"

namespace imp::ClipEnvelopes
{
namespace
{
    te::AutomationCurveModifier::Ptr findModifier (te::Clip& clip, te::AutomatableParameter& param, bool create)
    {
        auto list = clip.getAutomationCurveList (create);
        if (list == nullptr)
            return {};
        for (auto& m : list->getItems())
            if (auto p = te::getParameter (*m); p != nullptr && p.get() == &param)
                return m;
        return create ? list->addCurve (param) : nullptr;
    }

    te::BeatPosition at (double beat)   { return te::BeatPosition::fromBeats (std::max (0.0, beat)); }
    float toValue (te::AutomatableParameter& p, float n)   { return p.valueRange.convertFrom0to1 (juce::jlimit (0.0f, 1.0f, n)); }
    float toNorm (te::AutomatableParameter& p, float v)    { return p.valueRange.convertTo0to1 (juce::jlimit (p.valueRange.start, p.valueRange.end, v)); }
}

juce::Array<te::AutomatableParameter*> getTargets (te::Clip& clip)
{
    if (auto t = dynamic_cast<te::AudioTrack*> (clip.getTrack()))
        return Automation::getParameters (*t);
    return {};
}

Target Target::of (const te::AutomatableParameter& p)
{
    return { p.getOwnerID(), p.paramID };
}

te::AutomatableParameter* find (te::Clip& clip, const Target& target)
{
    if (target.paramID.isEmpty())
        return nullptr;
    for (auto p : getTargets (clip))
        if (Target::of (*p) == target)
            return p;
    return nullptr;
}

juce::Array<te::AutomatableParameter*> getUsed (te::Clip& clip)
{
    juce::Array<te::AutomatableParameter*> used;
    if (auto list = clip.getAutomationCurveList (false))
        for (auto& m : list->getItems())
            if (auto p = te::getParameter (*m); p != nullptr && m->getCurve (te::CurveModifierType::absolute).curve.getNumPoints() > 0)
                used.add (p.get());
    return used;
}

te::AutomationCurve* getCurve (te::Clip& clip, te::AutomatableParameter& param, bool create)
{
    if (auto m = findModifier (clip, param, create))
        return &m->getCurve (te::CurveModifierType::absolute).curve;
    return nullptr;
}

bool has (te::Clip& clip, te::AutomatableParameter& param)
{
    auto c = getCurve (clip, param, false);
    return c != nullptr && c->getNumPoints() > 0;
}

float getValueAt (te::Clip& clip, te::AutomatableParameter& param, double beat)
{
    const float own = toNorm (param, param.getCurrentBaseValue());
    if (auto c = getCurve (clip, param, false); c != nullptr && c->getNumPoints() > 0)
        return toNorm (param, c->getValueAt (at (beat), param.getCurrentBaseValue()));
    return own;
}

std::vector<std::pair<double, float>> getPoints (te::Clip& clip, te::AutomatableParameter& param)
{
    std::vector<std::pair<double, float>> points;
    if (auto c = getCurve (clip, param, false))
        for (int i = 0; i < c->getNumPoints(); ++i)
            points.emplace_back (te::toBeats (c->getPointPosition (i), clip.edit.tempoSequence).inBeats(), toNorm (param, c->getPointValue (i)));
    return points;
}

void drawLine (te::Clip& clip, te::AutomatableParameter& param, double b1, float v1, double b2, float v2, juce::UndoManager* um)
{
    if (b2 < b1)
    {
        std::swap (b1, b2);
        std::swap (v1, v2);
    }
    b1 = std::max (0.0, b1);
    b2 = std::max (0.0, b2);
    auto curve = getCurve (clip, param, true);
    if (curve == nullptr)
        return;

    // A new envelope starts from the parameter's own value at the clip's start
    if (curve->getNumPoints() == 0 && b1 > 1.0e-6)
        curve->addPoint (at (0.0), param.getCurrentBaseValue(), 0.0f, um);

    if (b2 - b1 > 1.0e-6)
        curve->removePoints (te::EditTimeRange (at (b1 + 1.0e-6), at (b2 - 1.0e-6)), um);

    // Replace a point right at either end, so a drag keeps one point per spot
    auto replaceAt = [&] (double beat, float value)
    {
        for (int i = curve->getNumPoints(); --i >= 0;)
            if (std::abs (te::toBeats (curve->getPointPosition (i), clip.edit.tempoSequence).inBeats() - beat) < 1.0e-6)
                curve->removePoint (i, um);
        curve->addPoint (at (beat), toValue (param, value), 0.0f, um);
    };
    replaceAt (b1, v1);
    if (b2 - b1 > 1.0e-6)
        replaceAt (b2, v2);
}

void erase (te::Clip& clip, te::AutomatableParameter& param, double from, double to, juce::UndoManager* um)
{
    auto curve = getCurve (clip, param, false);
    if (curve == nullptr)
        return;
    curve->removePoints (te::EditTimeRange (at (std::min (from, to)), at (std::max (from, to))), um);
    if (curve->getNumPoints() == 0)
        remove (clip, param);
}

void remove (te::Clip& clip, te::AutomatableParameter& param)
{
    if (auto m = findModifier (clip, param, false))
        m->remove();
}

juce::String getName (te::AutomatableParameter& param)
{
    return Automation::getDisplayName (param);
}
}
