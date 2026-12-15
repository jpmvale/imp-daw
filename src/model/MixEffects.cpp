#include "model/MixEffects.h"

namespace imp
{
static float parse (const juce::String& s) { return s.getFloatValue(); }
static juce::String percent (float v)      { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; }
static juce::String signedPercent (float v)
{
    const int p = juce::roundToInt (v * 100.0f);
    return (p > 0 ? "+" : "") + juce::String (p) + "%";
}
static juce::String db (float v)           { return juce::String (v, 1) + " dB"; }
static juce::String hz (float v)
{
    return v >= 1000.0f ? juce::String (v / 1000.0f, 1) + " kHz" : juce::String (juce::roundToInt (v)) + " Hz";
}
static float coefFor (double seconds, double rate)
{
    return 1.0f - (float) std::exp (-1.0 / std::max (1.0, seconds * rate));
}

static void detachAll (te::Plugin& p)
{
    for (auto param : p.getAutomatableParameters())
        param->detachFromCurrentValue();
}

static void updateAll (te::Plugin& p)
{
    for (auto param : p.getAutomatableParameters())
        param->updateFromAttachedValue();
}

//==============================================================================
const char* UtilityPlugin::xmlTypeName = "impUtility";

UtilityPlugin::UtilityPlugin (te::PluginCreationInfo info) : te::Plugin (info)
{
    auto um = getUndoManager();
    gainValue.referTo (state, "gain", um, 0.0f);
    balanceValue.referTo (state, "balance", um, 0.0f);
    widthValue.referTo (state, "width", um, 1.0f);
    monoBelowValue.referTo (state, "monoBelow", um, 0.0f);
    phaseValue.referTo (state, "phase", um, 0.0f);
    channelsValue.referTo (state, "channels", um, 0.0f);

    gainParam = addParam ("gain", "Ganho", { -36.0f, 24.0f }, db, parse);
    balanceParam = addParam ("balance", juce::String::fromUTF8 ("Balanço"), { -1.0f, 1.0f }, [] (float v)
    {
        const int p = juce::roundToInt (std::abs (v) * 100.0f);
        return p == 0 ? juce::String ("Centro") : (v < 0.0f ? "E " : "D ") + juce::String (p) + "%";
    }, parse);
    widthParam = addParam ("width", "Largura", { 0.0f, 2.0f }, [] (float v)
    {
        return v < 0.005f ? juce::String ("Mono") : percent (v);
    }, parse);
    monoBelowParam = addParam ("monoBelow", "Mono abaixo de", { 0.0f, 500.0f, 0.0f, 0.5f }, [] (float v)
    {
        return v < 20.0f ? juce::String ("Desligado") : hz (v);
    }, parse);
    phaseParam = addParam ("phase", "Fase", { 0.0f, 3.0f, 1.0f }, [] (float v)
    {
        static const char* names[] = { "Normal", "Inverter E", "Inverter D", "Inverter os dois" };
        return juce::String (names[juce::jlimit (0, 3, juce::roundToInt (v))]);
    }, parse);
    channelsParam = addParam ("channels", "Canais", { 0.0f, 3.0f, 1.0f }, [] (float v)
    {
        static const char* names[] = { "Estéreo", "Só esquerdo", "Só direito", "Trocar E/D" };
        return juce::String::fromUTF8 (names[juce::jlimit (0, 3, juce::roundToInt (v))]);
    }, parse);

    gainParam->attachToCurrentValue (gainValue);
    balanceParam->attachToCurrentValue (balanceValue);
    widthParam->attachToCurrentValue (widthValue);
    monoBelowParam->attachToCurrentValue (monoBelowValue);
    phaseParam->attachToCurrentValue (phaseValue);
    channelsParam->attachToCurrentValue (channelsValue);
}

UtilityPlugin::~UtilityPlugin()
{
    notifyListenersOfDeletion();
    detachAll (*this);
}

void UtilityPlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, gainValue, balanceValue, widthValue, monoBelowValue, phaseValue, channelsValue);
    updateAll (*this);
}

void UtilityPlugin::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
    sideHighPass.prepare ({ sampleRate, (juce::uint32) std::max (1, info.blockSizeSamples), 1 });
    sideHighPass.setType (juce::dsp::LinkwitzRileyFilterType::highpass);
    for (auto* s : { &gainL, &gainR, &width })
        s->reset (sampleRate, 0.02);
    reset();
}

void UtilityPlugin::reset()
{
    sideHighPass.reset();
    lastMonoHz = -1.0f;
    const float g = juce::Decibels::decibelsToGain (gainParam->getCurrentValue(), -36.0f);
    const float b = balanceParam->getCurrentValue();
    gainL.setCurrentAndTargetValue (g * (b > 0.0f ? 1.0f - b : 1.0f));
    gainR.setCurrentAndTargetValue (g * (b < 0.0f ? 1.0f + b : 1.0f));
    width.setCurrentAndTargetValue (widthParam->getCurrentValue());
}

void UtilityPlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr || fc.bufferNumSamples <= 0)
        return;
    SCOPED_REALTIME_CHECK

    const int chans = std::min (2, fc.destBuffer->getNumChannels());
    if (chans <= 0)
        return;

    const float g = juce::Decibels::decibelsToGain (gainParam->getCurrentValue(), -36.0f);
    const float b = balanceParam->getCurrentValue();
    gainL.setTargetValue (g * (b > 0.0f ? 1.0f - b : 1.0f));
    gainR.setTargetValue (g * (b < 0.0f ? 1.0f + b : 1.0f));
    width.setTargetValue (widthParam->getCurrentValue());

    const auto phase = (Phase) juce::jlimit (0, 3, juce::roundToInt (phaseParam->getCurrentValue()));
    const auto mode = (Channels) juce::jlimit (0, 3, juce::roundToInt (channelsParam->getCurrentValue()));
    const float flipL = (phase == Phase::invertLeft || phase == Phase::invertBoth) ? -1.0f : 1.0f;
    const float flipR = (phase == Phase::invertRight || phase == Phase::invertBoth) ? -1.0f : 1.0f;

    const float monoHz = std::min (monoBelowParam->getCurrentValue(), (float) sampleRate * 0.45f);
    const bool monoBass = monoHz >= 20.0f;
    if (monoBass && std::abs (monoHz - lastMonoHz) > 0.5f)
    {
        if (lastMonoHz < 0.0f) sideHighPass.reset();
        sideHighPass.setCutoffFrequency (monoHz);
        lastMonoHz = monoHz;
    }
    else if (! monoBass)
    {
        lastMonoHz = -1.0f;
    }

    float* l = fc.destBuffer->getWritePointer (0, fc.bufferStartSample);
    if (chans == 1)
    {
        for (int i = 0; i < fc.bufferNumSamples; ++i)
        {
            const float gl = gainL.getNextValue(), gr = gainR.getNextValue();
            width.skip (1);
            l[i] *= flipL * 0.5f * (gl + gr);
        }
        return;
    }

    float* r = fc.destBuffer->getWritePointer (1, fc.bufferStartSample);
    for (int i = 0; i < fc.bufferNumSamples; ++i)
    {
        float a = l[i], c = r[i];
        switch (mode)
        {
            case Channels::leftOnly:  c = a; break;
            case Channels::rightOnly: a = c; break;
            case Channels::swap:      std::swap (a, c); break;
            case Channels::stereo:    break;
        }
        a *= flipL;
        c *= flipR;

        const float mid = 0.5f * (a + c);
        float side = 0.5f * (a - c);
        if (monoBass)
            side = sideHighPass.processSample (0, side);
        side *= width.getNextValue();

        l[i] = (mid + side) * gainL.getNextValue();
        r[i] = (mid - side) * gainR.getNextValue();
    }
}

//==============================================================================
const char* TransientPlugin::xmlTypeName = "impTransient";

TransientPlugin::TransientPlugin (te::PluginCreationInfo info) : te::Plugin (info)
{
    auto um = getUndoManager();
    attackValue.referTo (state, "attack", um, 0.0f);
    sustainValue.referTo (state, "sustain", um, 0.0f);
    outputValue.referTo (state, "output", um, 0.0f);

    attackParam = addParam ("attack", "Ataque", { -1.0f, 1.0f }, signedPercent, parse);
    sustainParam = addParam ("sustain", juce::String::fromUTF8 ("Sustentação"), { -1.0f, 1.0f }, signedPercent, parse);
    outputParam = addParam ("output", juce::String::fromUTF8 ("Saída"), { -24.0f, 12.0f }, db, parse);

    attackParam->attachToCurrentValue (attackValue);
    sustainParam->attachToCurrentValue (sustainValue);
    outputParam->attachToCurrentValue (outputValue);
}

TransientPlugin::~TransientPlugin()
{
    notifyListenersOfDeletion();
    detachAll (*this);
}

void TransientPlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, attackValue, sustainValue, outputValue);
    updateAll (*this);
}

void TransientPlugin::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
    reset();
}

void TransientPlugin::reset()
{
    peak = attackEnv = sustainEnv = smoothedGainDb = 0.0f;
    holdLeft = 0;
    shownGainDb = 0.0f;
}

void TransientPlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr || fc.bufferNumSamples <= 0)
        return;
    SCOPED_REALTIME_CHECK

    const int chans = std::min (2, fc.destBuffer->getNumChannels());
    if (chans <= 0)
        return;

    // The peak follower: almost instant up, held 20 ms (so low notes don't ripple), then a
    // 20 ms fall. attackEnv trails it upwards by ~15 ms (the gap is the hit's start);
    // sustainEnv falls ~350 ms slower than it (the gap is the hit's tail).
    const float peakUp = coefFor (0.0003, sampleRate);
    const float peakDown = coefFor (0.020, sampleRate);
    const int hold = (int) (0.020 * sampleRate);
    const float attackUp = coefFor (0.015, sampleRate);
    const float sustainKeep = 1.0f - coefFor (0.35, sampleRate);
    const float smoothUp = coefFor (0.0005, sampleRate), smoothDown = coefFor (0.0001, sampleRate);
    constexpr float floorLevel = 1.0e-4f;   // -80 dB: below this nothing gets louder

    const float attack = attackParam->getCurrentValue();
    const float sustain = sustainParam->getCurrentValue();
    const float out = outputParam->getCurrentValue();

    float* l = fc.destBuffer->getWritePointer (0, fc.bufferStartSample);
    float* r = chans > 1 ? fc.destBuffer->getWritePointer (1, fc.bufferStartSample) : nullptr;

    for (int i = 0; i < fc.bufferNumSamples; ++i)
    {
        const float x = r != nullptr ? std::max (std::abs (l[i]), std::abs (r[i])) : std::abs (l[i]);
        if (x > peak)
        {
            peak += peakUp * (x - peak);
            holdLeft = hold;
        }
        else if (holdLeft > 0)
        {
            --holdLeft;
        }
        else
        {
            peak += peakDown * (x - peak);
        }

        attackEnv = peak > attackEnv ? attackEnv + attackUp * (peak - attackEnv) : peak;
        sustainEnv = std::max (peak, sustainEnv * sustainKeep);

        const float attackDb = 20.0f * std::log10 ((peak + floorLevel) / (attackEnv + floorLevel));
        const float sustainDb = 20.0f * std::log10 ((sustainEnv + floorLevel) / (peak + floorLevel));
        const float target = juce::jlimit (-12.0f, 12.0f, attack * 0.5f * attackDb)
                           + juce::jlimit (-24.0f, 12.0f, sustain * sustainDb);
        // Falls faster than it rises, so a boosted tail doesn't spill into the next hit's start
        smoothedGainDb += (target < smoothedGainDb ? smoothDown : smoothUp) * (target - smoothedGainDb);

        const float gain = juce::Decibels::decibelsToGain (smoothedGainDb + out, -100.0f);
        l[i] *= gain;
        if (r != nullptr) r[i] *= gain;
    }

    JUCE_UNDENORMALISE (peak);
    JUCE_UNDENORMALISE (attackEnv);
    JUCE_UNDENORMALISE (sustainEnv);
    shownGainDb = smoothedGainDb;
}

//==============================================================================
const char* MultibandPlugin::xmlTypeName = "impMultiband";

MultibandPlugin::MultibandPlugin (te::PluginCreationInfo info) : te::Plugin (info)
{
    auto um = getUndoManager();
    depthValue.referTo (state, "depth", um, 0.5f);
    timeValue.referTo (state, "time", um, 0.5f);
    upValue.referTo (state, "up", um, 1.0f);
    downValue.referTo (state, "down", um, 1.0f);
    inputValue.referTo (state, "input", um, 0.0f);
    outputValue.referTo (state, "output", um, 0.0f);
    lowSplitValue.referTo (state, "lowSplit", um, 120.0f);
    highSplitValue.referTo (state, "highSplit", um, 2500.0f);
    const char* bandIds[] = { "lowGain", "midGain", "highGain" };
    const char* bandNames[] = { "Graves", "Médios", "Agudos" };
    for (int b = 0; b < numBands; ++b)
        bandGainValue[b].referTo (state, bandIds[b], um, 0.0f);

    depthParam = addParam ("depth", "Profundidade", { 0.0f, 1.0f }, percent, parse);
    timeParam = addParam ("time", "Tempo", { 0.0f, 1.0f }, [] (float v)
    {
        return v < 0.3f ? juce::String::fromUTF8 ("Rápido ") + percent (v) : v > 0.7f ? "Lento " + percent (v) : percent (v);
    }, parse);
    upParam = addParam ("up", "Para cima", { 0.0f, 1.0f }, percent, parse);
    downParam = addParam ("down", "Para baixo", { 0.0f, 1.0f }, percent, parse);
    inputParam = addParam ("input", "Entrada", { -24.0f, 24.0f }, db, parse);
    outputParam = addParam ("output", juce::String::fromUTF8 ("Saída"), { -24.0f, 24.0f }, db, parse);
    lowSplitParam = addParam ("lowSplit", "Corte graves", { 40.0f, 600.0f, 0.0f, 0.5f }, hz, parse);
    highSplitParam = addParam ("highSplit", "Corte agudos", { 1000.0f, 10000.0f, 0.0f, 0.5f }, hz, parse);
    for (int b = 0; b < numBands; ++b)
        bandGainParam[b] = addParam (bandIds[b], juce::String::fromUTF8 (bandNames[b]), { -24.0f, 24.0f }, db, parse);

    depthParam->attachToCurrentValue (depthValue);
    timeParam->attachToCurrentValue (timeValue);
    upParam->attachToCurrentValue (upValue);
    downParam->attachToCurrentValue (downValue);
    inputParam->attachToCurrentValue (inputValue);
    outputParam->attachToCurrentValue (outputValue);
    lowSplitParam->attachToCurrentValue (lowSplitValue);
    highSplitParam->attachToCurrentValue (highSplitValue);
    for (int b = 0; b < numBands; ++b)
        bandGainParam[b]->attachToCurrentValue (bandGainValue[b]);
}

MultibandPlugin::~MultibandPlugin()
{
    notifyListenersOfDeletion();
    detachAll (*this);
}

void MultibandPlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, depthValue, timeValue, upValue, downValue, inputValue, outputValue,
                                      lowSplitValue, highSplitValue);
    te::copyPropertiesToCachedValues (v, bandGainValue[0], bandGainValue[1], bandGainValue[2]);
    updateAll (*this);
}

void MultibandPlugin::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
    const juce::dsp::ProcessSpec spec { sampleRate, (juce::uint32) std::max (1, info.blockSizeSamples), 2 };
    for (auto* f : { &lowSplit, &highSplit, &lowAllpass })
        f->prepare (spec);
    lowAllpass.setType (juce::dsp::LinkwitzRileyFilterType::allpass);
    reset();
}

void MultibandPlugin::reset()
{
    for (auto* f : { &lowSplit, &highSplit, &lowAllpass })
        f->reset();
    for (int b = 0; b < numBands; ++b)
    {
        bands[b] = {};
        shownGainDb[b] = 0.0f;
    }
    lastLowHz = lastHighHz = -1.0f;
}

float MultibandPlugin::compressionGainDb (float levelDb, float up, float down)
{
    // Above -24 dB: pushed down at 10:1. Under -36 dB: pulled up at 2.5:1 (at most 24 dB), but
    // not what is nearly silence (fades in between -78 and -66 dB), or the hiss would come up.
    constexpr float downThreshold = -24.0f, upThreshold = -36.0f;
    if (levelDb > downThreshold)
        return -(levelDb - downThreshold) * 0.9f * down;
    if (levelDb < upThreshold)
    {
        const float fade = juce::jlimit (0.0f, 1.0f, (levelDb + 78.0f) / 12.0f);
        return std::min ((upThreshold - levelDb) * 0.6f, 24.0f) * up * fade;
    }
    return 0.0f;
}

void MultibandPlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr || fc.bufferNumSamples <= 0)
        return;
    SCOPED_REALTIME_CHECK

    const int chans = std::min (2, fc.destBuffer->getNumChannels());
    if (chans <= 0)
        return;

    const float nyquistSafe = (float) sampleRate * 0.45f;
    const float lowHz = std::min (lowSplitParam->getCurrentValue(), nyquistSafe);
    const float highHz = std::min (std::max (highSplitParam->getCurrentValue(), lowHz * 2.0f), nyquistSafe);
    if (std::abs (lowHz - lastLowHz) > 0.01f)
    {
        lowSplit.setCutoffFrequency (lowHz);
        lastLowHz = lowHz;
    }
    if (std::abs (highHz - lastHighHz) > 0.01f)
    {
        highSplit.setCutoffFrequency (highHz);
        lowAllpass.setCutoffFrequency (highHz);
        lastHighHz = highHz;
    }

    // Attack/release per band (ms) like the classic three-band upward/downward compressors,
    // scaled by Tempo from 4x faster to 4x slower.
    static constexpr float attackMs[numBands] = { 47.8f, 22.4f, 13.5f };
    static constexpr float releaseMs[numBands] = { 282.0f, 282.0f, 132.0f };
    const float timeScale = std::pow (2.0f, (timeParam->getCurrentValue() - 0.5f) * 4.0f);
    float attackCoef[numBands], releaseCoef[numBands], bandGain[numBands];
    for (int b = 0; b < numBands; ++b)
    {
        attackCoef[b] = coefFor (attackMs[b] * timeScale * 0.001, sampleRate);
        releaseCoef[b] = coefFor (releaseMs[b] * timeScale * 0.001, sampleRate);
        bandGain[b] = juce::Decibels::decibelsToGain (bandGainParam[b]->getCurrentValue(), -24.0f);
    }

    const float depth = depthParam->getCurrentValue();
    const float up = upParam->getCurrentValue();
    const float down = downParam->getCurrentValue();
    const float in = juce::Decibels::decibelsToGain (inputParam->getCurrentValue(), -24.0f);
    const float out = juce::Decibels::decibelsToGain (outputParam->getCurrentValue(), -24.0f);

    float* data[2] = { fc.destBuffer->getWritePointer (0, fc.bufferStartSample),
                       chans > 1 ? fc.destBuffer->getWritePointer (1, fc.bufferStartSample) : nullptr };
    float mix[numBands] = { 1.0f, 1.0f, 1.0f };

    for (int i = 0; i < fc.bufferNumSamples; ++i)
    {
        float split[2][numBands] = {};
        float power[numBands] = {};
        for (int c = 0; c < chans; ++c)
        {
            float low, rest, mid, high;
            lowSplit.processSample (c, data[c][i] * in, low, rest);
            highSplit.processSample (c, rest, mid, high);
            low = lowAllpass.processSample (c, low);   // same phase as mid + high, so the bands sum flat
            split[c][0] = low; split[c][1] = mid; split[c][2] = high;
            for (int b = 0; b < numBands; ++b)
                power[b] = std::max (power[b], split[c][b] * split[c][b]);
        }

        for (int b = 0; b < numBands; ++b)
        {
            auto& band = bands[b];
            band.env += (power[b] > band.env ? attackCoef[b] : releaseCoef[b]) * (power[b] - band.env);
            const float levelDb = 10.0f * std::log10 (band.env + 1.0e-12f);
            band.gainDb = compressionGainDb (levelDb, up, down);
            mix[b] = ((1.0f - depth) + depth * juce::Decibels::decibelsToGain (band.gainDb, -100.0f)) * bandGain[b];
        }

        for (int c = 0; c < chans; ++c)
            data[c][i] = (split[c][0] * mix[0] + split[c][1] * mix[1] + split[c][2] * mix[2]) * out;
    }

    for (int b = 0; b < numBands; ++b)
    {
        JUCE_UNDENORMALISE (bands[b].env);
        shownGainDb[b] = juce::Decibels::gainToDecibels (mix[b], -48.0f);
    }
}
}
