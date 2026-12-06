#include "model/VocalEffects.h"
#include "model/ImpEffects.h"
#include "model/Project.h"

namespace imp
{
static float parse (const juce::String& s) { return s.getFloatValue(); }
static juce::String db (float v)           { return juce::String (v, 1) + " dB"; }
static juce::String ms (float v)           { return (v < 10.0f ? juce::String (v, 1) : juce::String (juce::roundToInt (v))) + " ms"; }
static juce::String hz (float v)           { return v >= 1000.0f ? juce::String (v / 1000.0f, 1) + " kHz" : juce::String (juce::roundToInt (v)) + " Hz"; }

static float timeCoef (double sampleRate, float milliseconds)
{
    return 1.0f - std::exp (-1.0f / (float) std::max (1.0, milliseconds * 0.001 * sampleRate));
}

//==============================================================================
const char* DeEsserPlugin::xmlTypeName = "impDeEsser";

DeEsserPlugin::DeEsserPlugin (te::PluginCreationInfo info) : te::Plugin (info)
{
    auto um = getUndoManager();
    freqValue.referTo (state, "freq", um, 6500.0f);
    thresholdValue.referTo (state, "threshold", um, -30.0f);
    rangeValue.referTo (state, "range", um, 10.0f);
    listenValue.referTo (state, "listen", um, 0.0f);

    freqParam = addParam ("freq", juce::String::fromUTF8 ("Frequência"), { 3000.0f, 12000.0f, 0.0f, 0.5f }, hz, parse);
    thresholdParam = addParam ("threshold", "Limiar", { -60.0f, 0.0f }, db, parse);
    rangeParam = addParam ("range", juce::String::fromUTF8 ("Redução máx."), { 0.0f, 24.0f }, db, parse);
    listenParam = addParam ("listen", juce::String::fromUTF8 ("Ouvir o chiado"), { 0.0f, 1.0f, 1.0f },
                           [] (float v) { return v > 0.5f ? juce::String::fromUTF8 ("Sim") : juce::String::fromUTF8 ("Não"); }, parse);

    freqParam->attachToCurrentValue (freqValue);
    thresholdParam->attachToCurrentValue (thresholdValue);
    rangeParam->attachToCurrentValue (rangeValue);
    listenParam->attachToCurrentValue (listenValue);
}

DeEsserPlugin::~DeEsserPlugin()
{
    notifyListenersOfDeletion();
    for (auto p : getAutomatableParameters())
        p->detachFromCurrentValue();
}

void DeEsserPlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, freqValue, thresholdValue, rangeValue, listenValue);
    for (auto p : getAutomatableParameters())
        p->updateFromAttachedValue();
}

void DeEsserPlugin::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
    juce::dsp::ProcessSpec spec { sampleRate, (juce::uint32) std::max (1, info.blockSizeSamples), 2 };
    lowSplit.prepare (spec);
    lowSplit.setType (juce::dsp::LinkwitzRileyFilterType::lowpass);
    highSplit.prepare (spec);
    highSplit.setType (juce::dsp::LinkwitzRileyFilterType::highpass);
    lastFreq = 0.0f;
    reset();
}

void DeEsserPlugin::reset()
{
    lowSplit.reset();
    highSplit.reset();
    envelope = 0.0f;
    gainDb = 0.0f;
    reduction.store (0.0f);
}

void DeEsserPlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr) return;
    SCOPED_REALTIME_CHECK

    const int numChans = std::min (2, fc.destBuffer->getNumChannels());
    if (numChans == 0) return;

    const float freq = juce::jlimit (1000.0f, (float) (sampleRate * 0.45), freqParam->getCurrentValue());
    if (std::abs (freq - lastFreq) > 0.5f)
    {
        lowSplit.setCutoffFrequency (freq);
        highSplit.setCutoffFrequency (freq);
        lastFreq = freq;
    }
    const float threshold = thresholdParam->getCurrentValue();
    const float range = rangeParam->getCurrentValue();
    const bool listen = listenParam->getCurrentValue() > 0.5f;

    const float envAttack = timeCoef (sampleRate, 0.5f), envRelease = timeCoef (sampleRate, 60.0f);
    const float gainAttack = timeCoef (sampleRate, 1.0f), gainRelease = timeCoef (sampleRate, 40.0f);

    float* ch[2] = { fc.destBuffer->getWritePointer (0, fc.bufferStartSample),
                     numChans > 1 ? fc.destBuffer->getWritePointer (1, fc.bufferStartSample) : nullptr };
    float most = 0.0f;
    for (int i = 0; i < fc.bufferNumSamples; ++i)
    {
        float low[2] {}, high[2] {};
        float peak = 0.0f;
        for (int c = 0; c < numChans; ++c)
        {
            const float x = ch[c][i];
            low[c] = lowSplit.processSample (c, x);
            high[c] = highSplit.processSample (c, x);
            peak = std::max (peak, std::abs (high[c]));
        }

        envelope += (peak - envelope) * (peak > envelope ? envAttack : envRelease);
        const float over = juce::Decibels::gainToDecibels (envelope, -120.0f) - threshold;
        const float wanted = -juce::jlimit (0.0f, range, over * 0.75f);   // 4:1 above the threshold
        gainDb += (wanted - gainDb) * (wanted < gainDb ? gainAttack : gainRelease);
        const float g = juce::Decibels::decibelsToGain (gainDb);
        most = std::max (most, -gainDb);

        for (int c = 0; c < numChans; ++c)
            ch[c][i] = listen ? high[c] * (1.0f - g) : low[c] + high[c] * g;
    }
    reduction.store (most);
}

//==============================================================================
const char* GatePlugin::xmlTypeName = "impGate";

GatePlugin::GatePlugin (te::PluginCreationInfo info) : te::Plugin (info)
{
    auto um = getUndoManager();
    thresholdValue.referTo (state, "threshold", um, -50.0f);
    rangeValue.referTo (state, "range", um, 40.0f);
    attackValue.referTo (state, "attackMs", um, 1.0f);
    holdValue.referTo (state, "holdMs", um, 60.0f);
    releaseValue.referTo (state, "releaseMs", um, 150.0f);

    thresholdParam = addParam ("threshold", "Limiar", { -80.0f, 0.0f }, db, parse);
    rangeParam = addParam ("range", juce::String::fromUTF8 ("Redução"), { 0.0f, 80.0f }, db, parse);
    attackParam = addParam ("attack", "Ataque", { 0.1f, 50.0f, 0.0f, 0.4f }, ms, parse);
    holdParam = addParam ("hold", "Segurar", { 0.0f, 500.0f, 0.0f, 0.5f }, ms, parse);
    releaseParam = addParam ("release", "Soltar", { 5.0f, 1000.0f, 0.0f, 0.4f }, ms, parse);

    thresholdParam->attachToCurrentValue (thresholdValue);
    rangeParam->attachToCurrentValue (rangeValue);
    attackParam->attachToCurrentValue (attackValue);
    holdParam->attachToCurrentValue (holdValue);
    releaseParam->attachToCurrentValue (releaseValue);
}

GatePlugin::~GatePlugin()
{
    notifyListenersOfDeletion();
    for (auto p : getAutomatableParameters())
        p->detachFromCurrentValue();
}

void GatePlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, thresholdValue, rangeValue, attackValue, holdValue, releaseValue);
    for (auto p : getAutomatableParameters())
        p->updateFromAttachedValue();
}

void GatePlugin::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
    for (auto& f : keyFilter)
        f.setCoefficients (juce::IIRCoefficients::makeHighPass (sampleRate, 80.0));
    reset();
}

void GatePlugin::reset()
{
    for (auto& f : keyFilter) f.reset();
    envelope = 0.0f;
    gateOpen = false;
    holdLeft = 0;
    gainDb = -rangeValue.get();
    open.store (false);
}

void GatePlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr) return;
    SCOPED_REALTIME_CHECK

    const int numChans = std::min (2, fc.destBuffer->getNumChannels());
    if (numChans == 0) return;

    const float threshold = thresholdParam->getCurrentValue();
    const float range = rangeParam->getCurrentValue();
    const float attack = timeCoef (sampleRate, attackParam->getCurrentValue());
    const float release = timeCoef (sampleRate, releaseParam->getCurrentValue());
    const int hold = (int) (holdParam->getCurrentValue() * 0.001 * sampleRate);
    const float envRelease = timeCoef (sampleRate, 10.0f);

    float* ch[2] = { fc.destBuffer->getWritePointer (0, fc.bufferStartSample),
                     numChans > 1 ? fc.destBuffer->getWritePointer (1, fc.bufferStartSample) : nullptr };
    for (int i = 0; i < fc.bufferNumSamples; ++i)
    {
        float peak = 0.0f;
        for (int c = 0; c < numChans; ++c)
            peak = std::max (peak, std::abs (keyFilter[c].processSingleSampleRaw (ch[c][i])));
        envelope = peak > envelope ? peak : envelope + (peak - envelope) * envRelease;
        const float levelDb = juce::Decibels::gainToDecibels (envelope, -120.0f);

        if (levelDb > threshold)
        {
            gateOpen = true;
            holdLeft = hold;
        }
        else if (gateOpen && levelDb < threshold - 4.0f)   // a little below, so it doesn't chatter
        {
            if (holdLeft > 0) --holdLeft;
            else gateOpen = false;
        }

        const float wanted = gateOpen ? 0.0f : -range;
        gainDb += (wanted - gainDb) * (wanted > gainDb ? attack : release);
        const float g = juce::Decibels::decibelsToGain (gainDb, -120.0f);
        for (int c = 0; c < numChans; ++c)
            ch[c][i] *= g;
    }
    open.store (gateOpen);
}

//==============================================================================
namespace VocalChains
{
static const juce::Identifier chainID ("impVocalChain");

juce::StringArray getNames()
{
    return { "Voz pop", "Voz rap", "Podcast / fala" };
}

juce::String getDescription (Style s)
{
    switch (s)
    {
        case Style::pop:     return juce::String::fromUTF8 ("Brilho e presença, compressão suave, de-esser e um pouco de reverb");
        case Style::rap:     return juce::String::fromUTF8 ("Na cara: compressão firme, saturação de fita, de-esser e reverb bem curto");
        case Style::podcast: return juce::String::fromUTF8 ("Fala clara e constante: gate para o ruído da sala, sem reverb");
    }
    return {};
}

bool isChainPlugin (te::Plugin& p)
{
    return p.state.hasProperty (chainID);
}

void remove (Project&, te::AudioTrack& track)
{
    for (auto p : track.pluginList.getPlugins())
        if (isChainPlugin (*p))
            p->deleteFromParent();
}

static void set (te::AutomatableParameter::Ptr p, float v)
{
    if (p != nullptr) p->setParameter (v, juce::sendNotification);
}

static te::AudioTrack* findOrMakeReverbReturn (Project& project)
{
    for (auto r : project.getReturnTracks())
        if (r->pluginList.findFirstPluginOfType<ImpReverbPlugin>() != nullptr)
            return r;
    return project.addReturnTrack (ImpReverbPlugin::xmlTypeName, "Reverb");
}

juce::Array<te::Plugin*> apply (Project& project, te::AudioTrack& track, Style style)
{
    remove (project, track);
    juce::Array<te::Plugin*> added;
    const auto name = getNames()[(int) style];
    auto add = [&] (const juce::String& type) -> te::Plugin*
    {
        auto p = project.addEffect (track, type);
        if (p != nullptr)
        {
            p->state.setProperty (chainID, name, p->getUndoManager());
            added.add (p);
        }
        return p;
    };

    struct Settings
    {
        float gateThreshold, gateRange;
        float lowCutGain, lowFreq, mudGain, mudFreq, presenceGain, presenceFreq, airGain, airFreq;
        float compThreshold, compRatio, compAttack, compRelease, compGain;
        float deessFreq, deessThreshold, deessRange;
        float reverbSendDb;   // -100 = no reverb
    };
    const Settings s = style == Style::pop     ? Settings { -55.0f, 18.0f,  -9.0f, 100.0f, -2.0f, 300.0f, 3.0f, 3500.0f, 3.0f, 11000.0f,  -20.0f, 4.0f, 5.0f,  80.0f, 4.0f,  6500.0f, -30.0f, 10.0f,  -14.0f }
                     : style == Style::rap     ? Settings { -50.0f, 30.0f, -10.0f,  90.0f, -3.0f, 250.0f, 4.0f, 4000.0f, 2.0f, 10000.0f,  -24.0f, 6.0f, 3.0f,  60.0f, 6.0f,  7000.0f, -28.0f, 12.0f,  -22.0f }
                                               : Settings { -48.0f, 40.0f, -12.0f,  90.0f, -3.0f, 350.0f, 2.0f, 3000.0f, 1.0f, 12000.0f,  -22.0f, 3.0f, 10.0f, 120.0f, 5.0f, 6000.0f, -32.0f,  8.0f, Project::sendOffDb };

    if (auto gate = dynamic_cast<GatePlugin*> (add (GatePlugin::xmlTypeName)))
    {
        set (gate->thresholdParam, s.gateThreshold);
        set (gate->rangeParam, s.gateRange);
    }
    if (auto eq = dynamic_cast<te::EqualiserPlugin*> (add (te::EqualiserPlugin::xmlTypeName)))
    {
        eq->setLowFreq (s.lowFreq);       eq->setLowGain (s.lowCutGain);
        eq->setMidFreq1 (s.mudFreq);      eq->setMidGain1 (s.mudGain);
        eq->setMidFreq2 (s.presenceFreq); eq->setMidGain2 (s.presenceGain);
        eq->setHighFreq (s.airFreq);      eq->setHighGain (s.airGain);
    }
    if (auto comp = dynamic_cast<te::CompressorPlugin*> (add (te::CompressorPlugin::xmlTypeName)))
    {
        comp->thresholdGain.setParameter (juce::Decibels::decibelsToGain (s.compThreshold), juce::sendNotification);
        comp->ratio.setParameter (1.0f / s.compRatio, juce::sendNotification);   // stored as 1/ratio
        comp->attackMs.setParameter (s.compAttack, juce::sendNotification);
        comp->releaseMs.setParameter (s.compRelease, juce::sendNotification);
        comp->outputDb.setParameter (s.compGain, juce::sendNotification);
    }
    if (style == Style::rap)
        if (auto sat = dynamic_cast<SaturatorPlugin*> (add (SaturatorPlugin::xmlTypeName)))
        {
            set (sat->typeParam, 0.0f);   // tape
            set (sat->driveParam, 5.0f);
            set (sat->mixParam, 0.35f);
        }
    if (auto deess = dynamic_cast<DeEsserPlugin*> (add (DeEsserPlugin::xmlTypeName)))
    {
        set (deess->freqParam, s.deessFreq);
        set (deess->thresholdParam, s.deessThreshold);
        set (deess->rangeParam, s.deessRange);
    }

    if (s.reverbSendDb > Project::sendOffDb)
        if (auto ret = findOrMakeReverbReturn (project))
            if (ret != &track)
            {
                const int bus = project.getReturnBus (*ret);
                if (bus >= 0)
                    project.setSendDb (track, bus, s.reverbSendDb);
            }
    return added;
}
}
}
