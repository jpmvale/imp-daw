#include "model/LimiterPlugin.h"
#include "model/SamplerInstrument.h"
#include "model/MidiEffects.h"
#include "model/VocalTuner.h"
#include "model/ImpEffects.h"
#include "model/VocalEffects.h"
#include "model/Loudness.h"
#include "model/Spectrum.h"
#include "model/WavetableSynth.h"
#include "model/GranularSynth.h"
#include "model/Surround.h"
#include "model/DrumPads.h"
#include "model/MixEffects.h"
#include "model/ModEffects.h"
#include "model/ConvolutionReverb.h"
#include "model/Vocoder.h"
#include "model/PluginSandbox.h"
#include "model/Language.h"

namespace imp
{
const char* LimiterPlugin::xmlTypeName = "impLimiter";

static const juce::Identifier gainID ("gainDb"), ceilingID ("ceilingDb"), releaseID ("releaseMs");

LimiterPlugin::LimiterPlugin (te::PluginCreationInfo info) : te::Plugin (info)
{
    auto um = getUndoManager();
    gainValue.referTo (state, gainID, um, 0.0f);
    ceilingValue.referTo (state, ceilingID, um, -0.3f);
    releaseValue.referTo (state, releaseID, um, 100.0f);

    auto db = [] (float v) { return juce::String (v, 1) + " dB"; };
    auto parse = [] (const juce::String& s) { return s.getFloatValue(); };

    gainParam = addParam ("gain", "Ganho"_t, { 0.0f, 24.0f }, db, parse);
    ceilingParam = addParam ("ceiling", "Teto"_t, { -12.0f, 0.0f }, db, parse);
    releaseParam = addParam ("release", "Release", { 10.0f, 1000.0f, 0.0f, 0.4f },
                             [] (float v) { return juce::String (juce::roundToInt (v)) + " ms"; }, parse);

    gainParam->attachToCurrentValue (gainValue);
    ceilingParam->attachToCurrentValue (ceilingValue);
    releaseParam->attachToCurrentValue (releaseValue);
}

LimiterPlugin::~LimiterPlugin()
{
    notifyListenersOfDeletion();
    gainParam->detachFromCurrentValue();
    ceilingParam->detachFromCurrentValue();
    releaseParam->detachFromCurrentValue();
}

void LimiterPlugin::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
    lookahead = std::max (1, (int) std::round (lookaheadSeconds * sampleRate));
    for (auto& d : delay)
        d.assign ((size_t) lookahead, 0.0f);
    wanted.assign ((size_t) lookahead * 2, 1.0f);
    smoothing.assign ((size_t) lookahead, 1.0);
    reset();
}

void LimiterPlugin::reset()
{
    for (auto& d : delay)
        std::fill (d.begin(), d.end(), 0.0f);
    std::fill (wanted.begin(), wanted.end(), 1.0f);
    std::fill (smoothing.begin(), smoothing.end(), 1.0);
    smoothSum = (double) smoothing.size();
    delayPos = wantedPos = smoothPos = 0;
    released = 1.0f;
}

void LimiterPlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, gainValue, ceilingValue, releaseValue);
    for (auto p : getAutomatableParameters())
        p->updateFromAttachedValue();
}

void LimiterPlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr || delay[0].empty())
        return;

    SCOPED_REALTIME_CHECK

    const int numChans = std::min (maxChannels, fc.destBuffer->getNumChannels());
    if (numChans == 0)
        return;

    const float inGain = juce::Decibels::decibelsToGain (gainParam->getCurrentValue());
    const float ceiling = juce::Decibels::decibelsToGain (ceilingParam->getCurrentValue());
    const float releaseCoef = 1.0f - std::exp (-1.0f / (0.001f * releaseParam->getCurrentValue() * (float) sampleRate));
    const int windowSize = (int) wanted.size();
    const int smoothSize = (int) smoothing.size();

    float* chans[maxChannels];
    for (int c = 0; c < numChans; ++c)
        chans[c] = fc.destBuffer->getWritePointer (c, fc.bufferStartSample);

    float lowestGain = 1.0f;

    for (int i = 0; i < fc.bufferNumSamples; ++i)
    {
        // One gain for all the channels, from the loudest of them
        float peak = 0.0f;
        for (int c = 0; c < numChans; ++c)
            peak = std::max (peak, std::abs (chans[c][i] * inGain));

        // The gain this sample needs, and the lowest any sample in the hold window needs
        wanted[(size_t) wantedPos] = peak > ceiling ? ceiling / peak : 1.0f;
        wantedPos = (wantedPos + 1) % windowSize;
        float held = 1.0f;
        for (auto w : wanted)
            held = std::min (held, w);

        // Recover slowly, but never above what the window allows
        released = std::min (held, released + (1.0f - released) * releaseCoef);

        smoothSum += released - smoothing[(size_t) smoothPos];
        smoothing[(size_t) smoothPos] = released;
        smoothPos = (smoothPos + 1) % smoothSize;
        const float gain = (float) juce::jlimit (0.0, 1.0, smoothSum / smoothSize);
        lowestGain = std::min (lowestGain, gain);

        for (int c = 0; c < numChans; ++c)
        {
            const float in = chans[c][i] * inGain;
            const float delayed = delay[c][(size_t) delayPos];
            delay[c][(size_t) delayPos] = in;
            chans[c][i] = juce::jlimit (-ceiling, ceiling, delayed * gain);
        }
        delayPos = (delayPos + 1) % lookahead;
    }

    // keep the running sum from drifting
    if (smoothPos == 0)
    {
        smoothSum = 0.0;
        for (auto s : smoothing) smoothSum += s;
    }

    gainReductionDb = juce::Decibels::gainToDecibels (lowestGain, -60.0f);
}

void registerImpPlugins (te::Engine& engine)
{
    engine.getPluginManager().createBuiltInType<LimiterPlugin>();
    engine.getPluginManager().createBuiltInType<SamplerInstrument>();
    engine.getPluginManager().createBuiltInType<ArpeggiatorPlugin>();
    engine.getPluginManager().createBuiltInType<ChordPlugin>();
    engine.getPluginManager().createBuiltInType<NoteRangePlugin>();
    engine.getPluginManager().createBuiltInType<ChokePlugin>();
    engine.getGrooveTemplateManager().useParameterizedGrooves (true);   // the Imp's grooves have an amount
    engine.getPluginManager().createBuiltInType<VocalTunerPlugin>();
    engine.getPluginManager().createBuiltInType<SaturatorPlugin>();
    engine.getPluginManager().createBuiltInType<ImpReverbPlugin>();
    engine.getPluginManager().createBuiltInType<DeEsserPlugin>();
    engine.getPluginManager().createBuiltInType<GatePlugin>();
    engine.getPluginManager().createBuiltInType<LoudnessMeterPlugin>();
    engine.getPluginManager().createBuiltInType<SpectrumPlugin>();
    engine.getPluginManager().createBuiltInType<UtilityPlugin>();
    engine.getPluginManager().createBuiltInType<TransientPlugin>();
    engine.getPluginManager().createBuiltInType<MultibandPlugin>();
    engine.getPluginManager().createBuiltInType<LoFiPlugin>();
    engine.getPluginManager().createBuiltInType<AutoFilterPlugin>();
    engine.getPluginManager().createBuiltInType<AutoPanPlugin>();
    engine.getPluginManager().createBuiltInType<ConvolutionReverbPlugin>();
    engine.getPluginManager().createBuiltInType<VocoderPlugin>();
    engine.getPluginManager().createBuiltInType<WavetableSynth>();
    engine.getPluginManager().createBuiltInType<GranularSynth>();
    engine.getPluginManager().createBuiltInType<SurroundPanner>();
    engine.getPluginManager().createBuiltInType<SurroundMonitor>();
    engine.getPluginManager().createBuiltInType<SandboxedPlugin>();
}
}
