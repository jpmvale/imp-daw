#include "model/ImpEffects.h"

namespace imp
{
static float parse (const juce::String& s) { return s.getFloatValue(); }
static juce::String percent (float v)      { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; }
static juce::String db (float v)           { return juce::String (v, 1) + " dB"; }

//==============================================================================
const char* SaturatorPlugin::xmlTypeName = "impSaturator";

juce::StringArray SaturatorPlugin::getTypeNames()
{
    return { "Fita", juce::String::fromUTF8 ("Válvula"), juce::String::fromUTF8 ("Distorção"), "Lo-fi" };
}

SaturatorPlugin::SaturatorPlugin (te::PluginCreationInfo info) : te::Plugin (info)
{
    auto um = getUndoManager();
    driveValue.referTo (state, "drive", um, 6.0f);
    typeValue.referTo (state, "type", um, 0.0f);
    toneValue.referTo (state, "tone", um, 1.0f);
    mixValue.referTo (state, "mix", um, 1.0f);
    outputValue.referTo (state, "output", um, 0.0f);

    const auto types = getTypeNames();
    driveParam = addParam ("drive", "Drive", { 0.0f, 36.0f }, db, parse);
    typeParam = addParam ("type", "Tipo", { 0.0f, 3.0f, 1.0f }, [types] (float v) { return types[juce::jlimit (0, 3, juce::roundToInt (v))]; }, parse);
    toneParam = addParam ("tone", "Tom", { 0.0f, 1.0f }, [] (float v)
    {
        const float hz = 1000.0f * std::pow (20.0f, v);
        return v >= 0.999f ? juce::String ("Aberto") : juce::String (juce::roundToInt (hz)) + " Hz";
    }, parse);
    mixParam = addParam ("mix", "Mistura", { 0.0f, 1.0f }, percent, parse);
    outputParam = addParam ("output", juce::String::fromUTF8 ("Saída"), { -24.0f, 12.0f }, db, parse);

    driveParam->attachToCurrentValue (driveValue);
    typeParam->attachToCurrentValue (typeValue);
    toneParam->attachToCurrentValue (toneValue);
    mixParam->attachToCurrentValue (mixValue);
    outputParam->attachToCurrentValue (outputValue);
}

SaturatorPlugin::~SaturatorPlugin()
{
    notifyListenersOfDeletion();
    for (auto p : getAutomatableParameters())
        p->detachFromCurrentValue();
}

void SaturatorPlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, driveValue, typeValue, toneValue, mixValue, outputValue);
    for (auto p : getAutomatableParameters())
        p->updateFromAttachedValue();
}

float SaturatorPlugin::shape (Type t, float x)
{
    switch (t)
    {
        case Type::tape:        return std::tanh (x + 0.12f) - std::tanh (0.12f);   // slightly asymmetric
        case Type::tube:        return x >= 0.0f ? 1.0f - std::exp (-x) : -(1.0f - std::exp (1.3f * x)) / 1.3f;
        case Type::distortion:  return x / std::pow (1.0f + std::pow (std::abs (x), 6.0f), 1.0f / 6.0f);
        case Type::lofi:        return std::tanh (x);
    }
    return x;
}

static constexpr int satBlock = 512;

void SaturatorPlugin::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
    oversampling = std::make_unique<juce::dsp::Oversampling<float>> (2, 1, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
    oversampling->initProcessing (satBlock);
    const int latency = (int) std::round (oversampling->getLatencyInSamples());
    dry.setSize (2, satBlock + latency + 1);
    reset();
}

void SaturatorPlugin::reset()
{
    if (oversampling != nullptr) oversampling->reset();
    dry.clear();
    toneState[0] = toneState[1] = held[0] = held[1] = 0.0f;
    holdCounter = 0;
}

double SaturatorPlugin::getLatencySeconds()
{
    return oversampling != nullptr ? std::round (oversampling->getLatencyInSamples()) / sampleRate : 0.0;
}

void SaturatorPlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr || oversampling == nullptr)
        return;
    SCOPED_REALTIME_CHECK

    const int chans = std::min (2, fc.destBuffer->getNumChannels());
    const auto type = (Type) juce::jlimit (0, 3, juce::roundToInt (typeParam->getCurrentValue()));
    const float drive = juce::Decibels::decibelsToGain (driveParam->getCurrentValue());
    const float mix = mixParam->getCurrentValue();
    const float out = juce::Decibels::decibelsToGain (outputParam->getCurrentValue());
    const float toneHz = 1000.0f * std::pow (20.0f, toneParam->getCurrentValue());
    const float toneCoef = toneHz >= 19900.0f ? 1.0f : 1.0f - std::exp (-juce::MathConstants<float>::twoPi * toneHz / (float) sampleRate);
    const int latency = (int) std::round (oversampling->getLatencyInSamples());
    const int bits = juce::jlimit (3, 12, 12 - juce::roundToInt (driveParam->getCurrentValue() / 4.0f));
    const int hold = 2 * (1 + juce::roundToInt (driveParam->getCurrentValue() / 6.0f));   // oversampled samples
    const float steps = (float) (1 << (bits - 1));
    // Keep the level about the same as the drive goes up (the shapers top out near 1)
    const float makeup = 1.0f / std::max (1.0f, std::sqrt (drive) * 0.7f);

    for (int done = 0; done < fc.bufferNumSamples; done += satBlock)
    {
        const int n = std::min (satBlock, fc.bufferNumSamples - done);
        const int start = fc.bufferStartSample + done;

        // Dry copy, delayed by the oversampling latency: dry holds [latency old samples | this block]
        for (int c = 0; c < chans; ++c)
            dry.copyFrom (c, latency, *fc.destBuffer, c, start, n);

        juce::dsp::AudioBlock<float> block (fc.destBuffer->getArrayOfWritePointers(), (size_t) chans, (size_t) start, (size_t) n);
        auto up = oversampling->processSamplesUp (block);
        for (size_t c = 0; c < up.getNumChannels(); ++c)
        {
            auto* d = up.getChannelPointer (c);
            for (size_t i = 0; i < up.getNumSamples(); ++i)
            {
                float x = d[i] * drive;
                if (type == Type::lofi)
                {
                    if ((i % (size_t) hold) == 0) held[c] = x;
                    x = std::round (held[c] * steps) / steps;
                }
                d[i] = shape (type, x) * makeup;
            }
        }
        oversampling->processSamplesDown (block);

        for (int c = 0; c < chans; ++c)
        {
            auto* w = fc.destBuffer->getWritePointer (c, start);
            const auto* dr = dry.getReadPointer (c);
            float& lp = toneState[c];
            for (int i = 0; i < n; ++i)
            {
                lp += (w[i] - lp) * toneCoef;
                w[i] = (dr[i] * (1.0f - mix) + lp * mix) * out;
            }
            // Keep the last `latency` dry samples for the next block
            if (latency > 0)
                std::memmove (dry.getWritePointer (c), dry.getReadPointer (c) + n, (size_t) latency * sizeof (float));
        }
    }
}

//==============================================================================
const char* ImpReverbPlugin::xmlTypeName = "impReverb";

static const float lineMs[] = { 43.7f, 53.1f, 61.9f, 71.3f, 79.7f, 89.3f, 97.1f, 107.9f };
static const float diffuserMs[] = { 4.7f, 3.6f, 12.7f, 9.3f };

ImpReverbPlugin::ImpReverbPlugin (te::PluginCreationInfo info) : te::Plugin (info)
{
    auto um = getUndoManager();
    sizeValue.referTo (state, "size", um, 0.6f);
    decayValue.referTo (state, "decay", um, 2.2f);
    predelayValue.referTo (state, "predelay", um, 15.0f);
    dampValue.referTo (state, "damp", um, 0.4f);
    widthValue.referTo (state, "width", um, 1.0f);
    mixValue.referTo (state, "mix", um, 0.3f);

    sizeParam = addParam ("size", "Tamanho", { 0.0f, 1.0f }, percent, parse);
    decayParam = addParam ("decay", "Decay", { 0.2f, 12.0f, 0.0f, 0.4f }, [] (float v) { return juce::String (v, 1) + " s"; }, parse);
    predelayParam = addParam ("predelay", juce::String::fromUTF8 ("Pré-delay"), { 0.0f, 200.0f }, [] (float v) { return juce::String (juce::roundToInt (v)) + " ms"; }, parse);
    dampParam = addParam ("damp", "Abafar", { 0.0f, 1.0f }, percent, parse);
    widthParam = addParam ("width", "Largura", { 0.0f, 1.0f }, percent, parse);
    mixParam = addParam ("mix", "Mistura", { 0.0f, 1.0f }, percent, parse);

    sizeParam->attachToCurrentValue (sizeValue);
    decayParam->attachToCurrentValue (decayValue);
    predelayParam->attachToCurrentValue (predelayValue);
    dampParam->attachToCurrentValue (dampValue);
    widthParam->attachToCurrentValue (widthValue);
    mixParam->attachToCurrentValue (mixValue);
}

ImpReverbPlugin::~ImpReverbPlugin()
{
    notifyListenersOfDeletion();
    for (auto p : getAutomatableParameters())
        p->detachFromCurrentValue();
}

void ImpReverbPlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, sizeValue, decayValue, predelayValue, dampValue, widthValue, mixValue);
    for (auto p : getAutomatableParameters())
        p->updateFromAttachedValue();
}

void ImpReverbPlugin::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
    for (int i = 0; i < numLines; ++i)
        lines[i].buf.assign ((size_t) (lineMs[i] * 0.001 * sampleRate + 64), 0.0f);
    for (int i = 0; i < 4; ++i)
        diffusers[i].buf.assign ((size_t) (diffuserMs[i] * 0.001 * sampleRate + 2), 0.0f);
    predelay.assign ((size_t) (0.21 * sampleRate + 2), 0.0f);
    reset();
}

void ImpReverbPlugin::reset()
{
    for (auto& l : lines) { std::fill (l.buf.begin(), l.buf.end(), 0.0f); l.pos = 0; l.lp = 0.0f; }
    for (auto& d : diffusers) { std::fill (d.buf.begin(), d.buf.end(), 0.0f); d.pos = 0; }
    std::fill (predelay.begin(), predelay.end(), 0.0f);
    predelayPos = 0;
    lfoPhase = 0.0;
}

void ImpReverbPlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr || predelay.empty())
        return;
    SCOPED_REALTIME_CHECK

    auto& buf = *fc.destBuffer;
    const bool stereoIn = buf.getNumChannels() > 1;
    if (buf.getNumChannels() < 2)
        return;

    const float size = 0.3f + 0.7f * sizeParam->getCurrentValue();
    const float rt60 = std::max (0.1f, decayParam->getCurrentValue());
    const int pre = juce::jlimit (0, (int) predelay.size() - 1, (int) (predelayParam->getCurrentValue() * 0.001 * sampleRate));
    const float dampHz = 18000.0f * std::pow (1500.0f / 18000.0f, dampParam->getCurrentValue());
    const float dampCoef = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * dampHz / (float) sampleRate);
    const float width = widthParam->getCurrentValue();
    const float mix = mixParam->getCurrentValue();

    float delays[numLines], gains[numLines];
    for (int i = 0; i < numLines; ++i)
    {
        delays[i] = lineMs[i] * 0.001f * (float) sampleRate * size;
        gains[i] = std::pow (10.0f, -3.0f * delays[i] / (rt60 * (float) sampleRate));
    }
    const double lfoStep = juce::MathConstants<double>::twoPi * 0.6 / sampleRate;
    const float modDepth = (float) (0.0006 * sampleRate);   // 0.6 ms

    auto* L = buf.getWritePointer (0, fc.bufferStartSample);
    auto* R = buf.getWritePointer (1, fc.bufferStartSample);

    for (int s = 0; s < fc.bufferNumSamples; ++s)
    {
        const float inL = L[s], inR = stereoIn ? R[s] : L[s];

        // Pre-delay, then four allpasses to smear the attack
        predelay[(size_t) predelayPos] = 0.5f * (inL + inR);
        int readPre = predelayPos - pre;
        if (readPre < 0) readPre += (int) predelay.size();
        float x = predelay[(size_t) readPre];
        predelayPos = (predelayPos + 1) % (int) predelay.size();
        for (int d = 0; d < 4; ++d)
        {
            auto& ap = diffusers[d];
            const float g = d < 2 ? 0.7f : 0.6f;
            const float delayed = ap.buf[(size_t) ap.pos];
            const float v = x + g * delayed;
            ap.buf[(size_t) ap.pos] = v;
            x = delayed - g * v;
            ap.pos = (ap.pos + 1) % (int) ap.buf.size();
        }

        // Read the lines (two of them wobble a little, which keeps the tail from ringing)
        float outs[numLines];
        lfoPhase += lfoStep;
        if (lfoPhase > juce::MathConstants<double>::twoPi) lfoPhase -= juce::MathConstants<double>::twoPi;
        for (int i = 0; i < numLines; ++i)
        {
            auto& l = lines[i];
            float dly = delays[i];
            if (i == 0) dly += modDepth * (float) std::sin (lfoPhase);
            if (i == 5) dly += modDepth * (float) std::sin (lfoPhase * 1.37 + 1.0);
            float rp = (float) l.pos - dly;
            const int size = (int) l.buf.size();
            while (rp < 0) rp += (float) size;
            const int i0 = (int) rp;
            const float frac = rp - (float) i0;
            const float a = l.buf[(size_t) i0], b = l.buf[(size_t) ((i0 + 1) % size)];
            const float v = a + (b - a) * frac;
            l.lp += (v - l.lp) * dampCoef;
            outs[i] = l.lp * gains[i];
        }

        // Householder feedback: every line hears every other one
        float sum = 0.0f;
        for (auto o : outs) sum += o;
        sum *= 2.0f / numLines;
        for (int i = 0; i < numLines; ++i)
        {
            auto& l = lines[i];
            l.buf[(size_t) l.pos] = outs[i] - sum + ((i & 1) ? -x : x);
            l.pos = (l.pos + 1) % (int) l.buf.size();
        }

        float wetL = (outs[0] - outs[2] + outs[4] - outs[6] + outs[1] * 0.5f) * 0.45f;
        float wetR = (outs[1] - outs[3] + outs[5] - outs[7] + outs[2] * 0.5f) * 0.45f;
        const float mid = 0.5f * (wetL + wetR), side = 0.5f * (wetL - wetR) * width;
        wetL = mid + side; wetR = mid - side;

        L[s] = inL * (1.0f - mix) + wetL * mix;
        R[s] = inR * (1.0f - mix) + wetR * mix;
    }
}
}
