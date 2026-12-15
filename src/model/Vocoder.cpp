#include "model/Vocoder.h"

namespace imp
{
static float parse (const juce::String& s) { return s.getFloatValue(); }
static juce::String percent (float v)      { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; }
static juce::String ms (float v)           { return juce::String (juce::roundToInt (v)) + " ms"; }
static float coefFor (double seconds, double rate)
{
    return 1.0f - (float) std::exp (-1.0 / std::max (1.0, seconds * rate));
}

//==============================================================================
void VocoderPlugin::Biquad::setBandpass (double hz, double q, double rate)
{
    const double w = juce::MathConstants<double>::twoPi * hz / rate, alpha = std::sin (w) / (2.0 * q), a0 = 1.0 + alpha;
    b0 = (float) (alpha / a0);
    b1 = 0.0f;
    b2 = (float) (-alpha / a0);
    a1 = (float) (-2.0 * std::cos (w) / a0);
    a2 = (float) ((1.0 - alpha) / a0);
}

void VocoderPlugin::Biquad::setHighpass (double hz, double q, double rate)
{
    const double w = juce::MathConstants<double>::twoPi * hz / rate, alpha = std::sin (w) / (2.0 * q), cw = std::cos (w), a0 = 1.0 + alpha;
    b0 = (float) ((1.0 + cw) * 0.5 / a0);
    b1 = (float) (-(1.0 + cw) / a0);
    b2 = b0;
    a1 = (float) (-2.0 * cw / a0);
    a2 = (float) ((1.0 - alpha) / a0);
}

//==============================================================================
const char* VocoderPlugin::xmlTypeName = "impVocoder";

juce::StringArray VocoderPlugin::getCarrierNames()
{
    return { "Faixa (sidechain)", "Serra", juce::String::fromUTF8 ("Ruído") };
}

float VocoderPlugin::getBandHz (int band)
{
    return 100.0f * std::pow (80.0f, (float) band / (float) (numBands - 1));
}

VocoderPlugin::VocoderPlugin (te::PluginCreationInfo info) : te::Plugin (info)
{
    auto um = getUndoManager();
    carrierValue.referTo (state, "carrier", um, (float) Carrier::saw);
    noteValue.referTo (state, "note", um, 48.0f);
    formantValue.referTo (state, "formant", um, 0.0f);
    attackValue.referTo (state, "attack", um, 5.0f);
    releaseValue.referTo (state, "release", um, 80.0f);
    sibilanceValue.referTo (state, "sibilance", um, 0.3f);
    mixValue.referTo (state, "mix", um, 1.0f);
    outputValue.referTo (state, "output", um, 0.0f);

    const auto carriers = getCarrierNames();
    carrierParam = addParam ("carrier", "Portadora", { 0.0f, 2.0f, 1.0f }, [carriers] (float v) { return carriers[juce::jlimit (0, 2, juce::roundToInt (v))]; }, parse);
    noteParam = addParam ("note", "Nota", { 24.0f, 72.0f, 1.0f }, [] (float v)
    {
        return juce::MidiMessage::getMidiNoteName (juce::roundToInt (v), true, true, 4);   // 48 = C3, like the piano roll
    }, parse);
    formantParam = addParam ("formant", "Formante", { -1.0f, 1.0f }, [] (float v)
    {
        const int st = juce::roundToInt (v * 12.0f);
        return (st > 0 ? "+" : "") + juce::String (st) + " semitons";
    }, parse);
    attackParam = addParam ("attack", "Ataque", { 1.0f, 100.0f, 0.0f, 0.5f }, ms, parse);
    releaseParam = addParam ("release", "Release", { 10.0f, 1000.0f, 0.0f, 0.5f }, ms, parse);
    sibilanceParam = addParam ("sibilance", juce::String::fromUTF8 ("Sibilância"), { 0.0f, 1.0f }, percent, parse);
    mixParam = addParam ("mix", "Mistura", { 0.0f, 1.0f }, percent, parse);
    outputParam = addParam ("output", juce::String::fromUTF8 ("Saída"), { -24.0f, 24.0f }, [] (float v) { return juce::String (v, 1) + " dB"; }, parse);

    carrierParam->attachToCurrentValue (carrierValue);
    noteParam->attachToCurrentValue (noteValue);
    formantParam->attachToCurrentValue (formantValue);
    attackParam->attachToCurrentValue (attackValue);
    releaseParam->attachToCurrentValue (releaseValue);
    sibilanceParam->attachToCurrentValue (sibilanceValue);
    mixParam->attachToCurrentValue (mixValue);
    outputParam->attachToCurrentValue (outputValue);
}

VocoderPlugin::~VocoderPlugin()
{
    notifyListenersOfDeletion();
    for (auto p : getAutomatableParameters())
        p->detachFromCurrentValue();
}

void VocoderPlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, carrierValue, noteValue, formantValue, attackValue, releaseValue,
                                      sibilanceValue, mixValue, outputValue);
    for (auto p : getAutomatableParameters())
        p->updateFromAttachedValue();
}

void VocoderPlugin::getChannelNames (juce::StringArray* ins, juce::StringArray* outs)
{
    te::Plugin::getChannelNames (ins, outs);
    if (ins != nullptr)
        ins->add ("Portadora (sidechain)");
}

void VocoderPlugin::setCarrierBands (float formant)
{
    const double shift = std::pow (2.0, (double) formant), top = sampleRate * 0.45;
    for (int b = 0; b < numBands; ++b)
        for (auto& f : bands[b].carrier)
            f.setBandpass (std::min (top, getBandHz (b) * shift), 3.0, sampleRate);
    lastFormant = formant;
}

void VocoderPlugin::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
    const double top = sampleRate * 0.45;
    for (int b = 0; b < numBands; ++b)
        for (auto& f : bands[b].voice)
            f.setBandpass (std::min (top, (double) getBandHz (b)), 3.0, sampleRate);
    setCarrierBands (formantParam->getCurrentValue());
    for (auto& f : sibilance)
        f.setHighpass (std::min (top, 5000.0), 0.707, sampleRate);
    reset();
}

void VocoderPlugin::reset()
{
    for (auto& band : bands)
    {
        for (auto& f : band.voice) f.clear();
        for (auto& f : band.carrier) f.clear();
        band.voiceEnv = band.carrierEnv = 0.0f;
    }
    for (auto& f : sibilance) f.clear();
    sawPhase = 0.0;
    noise.setSeed (77);
}

void VocoderPlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr || fc.bufferNumSamples <= 0)
        return;
    SCOPED_REALTIME_CHECK

    const int chans = std::min (2, fc.destBuffer->getNumChannels());
    if (chans <= 0)
        return;

    // Without a sidechain wired in, the "Faixa" carrier falls back to the sawtooth
    auto carrier = (Carrier) juce::jlimit (0, 2, juce::roundToInt (carrierParam->getCurrentValue()));
    const float* sidechain = fc.destBuffer->getNumChannels() > 2 ? fc.destBuffer->getReadPointer (2, fc.bufferStartSample) : nullptr;
    if (carrier == Carrier::sidechain && sidechain == nullptr)
        carrier = Carrier::saw;

    const float formant = formantParam->getCurrentValue();
    if (std::abs (formant - lastFormant) > 0.001f)
        setCarrierBands (formant);

    const float attack = coefFor (attackParam->getCurrentValue() * 0.001, sampleRate);
    const float release = coefFor (releaseParam->getCurrentValue() * 0.001, sampleRate);
    const float carrierAttack = coefFor (0.005, sampleRate), carrierRelease = coefFor (0.05, sampleRate);
    const double sawStep = juce::MidiMessage::getMidiNoteInHertz (juce::roundToInt (noteParam->getCurrentValue())) / sampleRate;
    const float sib = sibilanceParam->getCurrentValue();
    const float mix = mixParam->getCurrentValue();
    const float out = juce::Decibels::decibelsToGain (outputParam->getCurrentValue(), -24.0f);
    constexpr float makeup = 1.7f;          // about the voice's level: a tone comes out ~3 dB louder, voice-like noise ~3 dB softer
    constexpr float carrierFloor = 1.0e-4f; // a silent carrier stays silent

    float* data[2] = { fc.destBuffer->getWritePointer (0, fc.bufferStartSample),
                       chans > 1 ? fc.destBuffer->getWritePointer (1, fc.bufferStartSample) : nullptr };

    for (int i = 0; i < fc.bufferNumSamples; ++i)
    {
        const float voice = data[1] != nullptr ? 0.5f * (data[0][i] + data[1][i]) : data[0][i];

        float c = 0.0f;
        switch (carrier)
        {
            case Carrier::sidechain: c = sidechain[i]; break;
            case Carrier::noise:     c = noise.nextFloat() * 2.0f - 1.0f; break;
            case Carrier::saw:
            {
                // PolyBLEP sawtooth: no aliasing whistles on high notes
                sawPhase += sawStep;
                if (sawPhase >= 1.0) sawPhase -= 1.0;
                const float t = (float) sawPhase, dt = (float) sawStep;
                c = 2.0f * t - 1.0f;
                if (t < dt)             { const float x = t / dt;          c -= x + x - x * x - 1.0f; }
                else if (t > 1.0f - dt) { const float x = (t - 1.0f) / dt; c -= x * x + x + x + 1.0f; }
                c *= 0.5f;
                break;
            }
        }

        float wet = 0.0f;
        for (auto& band : bands)
        {
            const float v = band.voice[1].process (band.voice[0].process (voice));
            const float av = std::abs (v);
            band.voiceEnv += (av > band.voiceEnv ? attack : release) * (av - band.voiceEnv);

            const float cy = band.carrier[1].process (band.carrier[0].process (c));
            const float ac = std::abs (cy);
            band.carrierEnv += (ac > band.carrierEnv ? carrierAttack : carrierRelease) * (ac - band.carrierEnv);

            wet += cy * band.voiceEnv / std::max (band.carrierEnv, carrierFloor);
        }
        wet = wet * makeup + sib * sibilance[1].process (sibilance[0].process (voice));

        for (int ch = 0; ch < chans; ++ch)
            data[ch][i] = (data[ch][i] + mix * (wet - data[ch][i])) * out;
    }

    for (auto& band : bands)
    {
        JUCE_UNDENORMALISE (band.voiceEnv);
        JUCE_UNDENORMALISE (band.carrierEnv);
    }
}
}
