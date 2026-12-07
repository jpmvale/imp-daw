#include "model/Modulation.h"
#include "model/Racks.h"
#include "model/Loudness.h"

namespace imp::Modulation
{
namespace
{
    const juce::Identifier baseValueID ("impBase");

    te::AutomatableParameter::ModifierAssignment* findAssignment (te::AutomatableParameter& param, Source& source)
    {
        for (auto a : param.getAssignments())
            if (a->isForModifierSource (source))
                return a;
        return nullptr;
    }

    bool isTargetPlugin (te::Plugin& p)
    {
        return dynamic_cast<te::LevelMeterPlugin*> (&p) == nullptr && dynamic_cast<LoudnessMeterPlugin*> (&p) == nullptr
            && dynamic_cast<te::VCAPlugin*> (&p) == nullptr && dynamic_cast<te::AuxReturnPlugin*> (&p) == nullptr;
    }

    void addParametersOf (te::Plugin& p, juce::Array<te::AutomatableParameter*>& out)
    {
        if (! isTargetPlugin (p))
            return;
        for (int i = 0; i < p.getNumAutomatableParameters(); ++i)
            if (auto param = p.getAutomatableParameter (i))
                out.add (param.get());
    }
}

//==============================================================================
juce::ReferenceCountedArray<te::LFOModifier> getLfos (te::Track& track)
{
    juce::ReferenceCountedArray<te::LFOModifier> lfos;
    if (auto list = track.getModifierList())
        for (auto m : list->getModifiers())
            if (auto lfo = dynamic_cast<te::LFOModifier*> (m))
                lfos.add (lfo);
    return lfos;
}

te::LFOModifier::Ptr addLfo (te::Track& track)
{
    auto list = track.getModifierList();
    if (list == nullptr)
        return {};

    auto modifier = list->insertModifier (juce::ValueTree (te::IDs::LFO), -1, nullptr);
    te::LFOModifier::Ptr lfo (dynamic_cast<te::LFOModifier*> (modifier.get()));
    if (lfo == nullptr)
        return {};

    auto set = [] (te::AutomatableParameter::Ptr& p, float v) { p->setParameter (v, juce::sendNotification); };
    set (lfo->waveParam, (float) te::LFOModifier::waveSine);
    set (lfo->syncTypeParam, (float) te::ModifierCommon::transport);
    set (lfo->rateTypeParam, (float) te::ModifierCommon::bar);
    set (lfo->rateParam, 1.0f);
    set (lfo->depthParam, 1.0f);
    set (lfo->bipolarParam, 1.0f);
    set (lfo->phaseParam, 0.0f);
    set (lfo->offsetParam, 0.0f);
    return lfo;
}

void removeLfo (te::LFOModifier& lfo)
{
    te::LFOModifier::Ptr keep (&lfo);
    keep->remove();
}

te::Track* getTrackOf (te::LFOModifier& lfo)
{
    return te::getTrackContainingModifier (lfo.edit, &lfo);
}

juce::String getLfoName (te::Track& track, te::LFOModifier& lfo)
{
    return "LFO " + juce::String (getLfos (track).indexOf (&lfo) + 1);
}

juce::StringArray getWaveNames()
{
    return { "Seno", juce::String::fromUTF8 ("Triângulo"), "Serra subindo", "Serra descendo", "Quadrada",
             "4 degraus subindo", "4 degraus descendo", "8 degraus subindo", "8 degraus descendo",
             juce::String::fromUTF8 ("Aleatório"), juce::String::fromUTF8 ("Aleatório suave") };
}

juce::StringArray getSyncNames()
{
    return { "Livre", juce::String::fromUTF8 ("Preso à música"), "Reinicia a cada nota" };
}

juce::StringArray getRateNames()
{
    juce::StringArray names { "Hz", "4 compassos", "2 compassos", "1 compasso" };
    for (auto f : { "1/2", "1/4", "1/8", "1/16", "1/32", "1/64" })
    {
        names.add (juce::String (f) + " tercina");
        names.add (f);
        names.add (juce::String (f) + " pontuada");
    }
    return names;
}

//==============================================================================
juce::Array<Link> getLinks (te::Edit& edit, Source& source)
{
    juce::Array<Link> links;
    for (auto p : te::getAllParametersBeingModifiedBy (edit, source))
        links.add ({ p, getAmount (*p, source) });
    return links;
}

juce::Array<Source*> getSources (te::AutomatableParameter& param)
{
    return param.getModifiers();
}

bool link (te::AutomatableParameter& param, Source& source, float amount)
{
    if (dynamic_cast<te::AutomatableParameter*> (&source) == &param)
        return false;
    if (auto lfo = dynamic_cast<te::LFOModifier*> (&source))       // an LFO can't move its own knobs
        if (lfo->getAutomatableParameters().contains (&param))
            return false;

    auto assignment = param.addModifier (source, amount);
    if (assignment == nullptr)
        return false;
    assignment->value = juce::jlimit (-1.0f, 1.0f, amount);
    return true;
}

float getAmount (te::AutomatableParameter& param, Source& source)
{
    if (auto a = findAssignment (param, source))
        return a->value.get();
    return 0.0f;
}

bool isLinked (te::AutomatableParameter& param, Source& source)
{
    return findAssignment (param, source) != nullptr;
}

void unlink (te::AutomatableParameter& param, Source& source)
{
    param.removeModifier (source);
}

juce::String describe (te::Edit&, Source& source)
{
    if (auto lfo = dynamic_cast<te::LFOModifier*> (&source))
        if (auto track = getTrackOf (*lfo))
            return getLfoName (*track, *lfo);
    if (auto macro = dynamic_cast<te::MacroParameter*> (&source))
        return macro->macroName.get();
    return "Modulador";
}

//==============================================================================
juce::Array<te::AutomatableParameter*> getParameters (te::Track& track)
{
    juce::Array<te::AutomatableParameter*> params;
    for (auto p : track.pluginList.getPlugins())
    {
        if (auto type = Racks::getType (*p))
        {
            for (auto macro : type->getMacroParameters())
                params.add (macro);
            for (auto inner : type->getPlugins())
                addParametersOf (*inner, params);
            continue;   // not the rack's own input/output gains
        }
        addParametersOf (*p, params);
    }
    return params;
}

juce::String describeParameter (te::AutomatableParameter& param)
{
    if (auto macro = dynamic_cast<te::MacroParameter*> (&param))
    {
        if (auto rack = Racks::getRackOfMacro (macro->edit, *macro))
            return rack->getName() + ": " + macro->macroName.get();
        return macro->macroName.get();
    }
    if (auto plugin = param.getPlugin())
    {
        juce::String owner = plugin->isInRack() ? Racks::describePlugin (*plugin) : plugin->getName();
        if (dynamic_cast<te::VolumeAndPanPlugin*> (plugin) != nullptr && ! plugin->isInRack())
            owner = "Faixa";
        return owner + ": " + param.getParameterName();
    }
    return param.getParameterName();
}

float getModulatedPosition (te::AutomatableParameter& param)
{
    const auto& range = param.valueRange;
    return range.convertTo0to1 (juce::jlimit (range.start, range.end, param.getCurrentValue()));
}

//==============================================================================
void storeBaseValues (te::Edit& edit)
{
    edit.visitAllAutomatableParams (true, [] (te::AutomatableParameter& param)
    {
        for (auto a : param.getAssignments())
            a->state.setProperty (baseValueID, param.getCurrentExplicitValue(), nullptr);
    });
}

void restoreBaseValues (te::Edit& edit)
{
    edit.visitAllAutomatableParams (true, [] (te::AutomatableParameter& param)
    {
        for (auto a : param.getAssignments())
            if (a->state.hasProperty (baseValueID))
            {
                const float base = a->state[baseValueID];
                if (std::abs (base - param.getCurrentExplicitValue()) > 1.0e-6f)
                    param.setParameter (base, juce::dontSendNotification);
                break;
            }
    });
}
}
