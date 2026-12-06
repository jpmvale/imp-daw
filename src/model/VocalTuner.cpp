#include "model/VocalTuner.h"
#include "model/PitchDetect.h"
#include "model/MidiEffects.h"
#include "model/PitchShift.h"

namespace imp
{
const char* VocalTunerPlugin::xmlTypeName = "impTuner";

static const juce::Identifier keyID ("key"), scaleID ("scale"), speedID ("speedMs"), amountID ("amount"), minHzID ("lowestHz");

/*  How it works: YIN finds the sung pitch every few milliseconds; the nearest note of the
    scale gives the correction, which glides at the chosen speed; PeriodShifter moves the
    voice there (see PitchShift.h). */
struct VocalTunerPlugin::Impl
{
    double sampleRate = 44100.0;
    int maxPeriod = 551;                  // longest period we look for (lowest note), samples

    // Analysis: the newest samples, mono
    std::vector<float> analysis, frame, workspace;
    int analysisSize = 2048, frameSize = 1200, hop = 256;
    int writePos = 0, sinceHop = 0;
    double currentSemis = 0.0, wantedSemis = 0.0;

    PeriodShifter shifter;

    void prepare (double sr, float lowestHz)
    {
        sampleRate = sr;
        maxPeriod = (int) std::ceil (sr / 50.0);   // the lowest the parameter allows
        analysisSize = juce::nextPowerOfTwo (2 * maxPeriod + 64);
        analysis.assign ((size_t) analysisSize, 0.0f);
        frame.assign ((size_t) analysisSize, 0.0f);
        workspace.assign ((size_t) maxPeriod + 4, 0.0f);
        hop = std::max (64, (int) (sr * 0.005));
        setLowest (lowestHz);
        shifter.prepare (sr, maxPeriod, (double) frameSize * 0.5);
        reset();
    }

    void setLowest (float lowestHz)
    {
        const int longest = std::min (maxPeriod, (int) std::ceil (sampleRate / std::max (30.0f, lowestHz)));
        frameSize = std::min (analysisSize, 2 * longest + 32);
    }

    void reset()
    {
        std::fill (analysis.begin(), analysis.end(), 0.0f);
        writePos = sinceHop = 0;
        currentSemis = wantedSemis = 0.0;
        shifter.reset();
    }
};

VocalTunerPlugin::VocalTunerPlugin (te::PluginCreationInfo info) : te::Plugin (info), impl (std::make_unique<Impl>())
{
    auto um = getUndoManager();
    keyValue.referTo (state, keyID, um, 0.0f);
    scaleValue.referTo (state, scaleID, um, 0.0f);
    speedValue.referTo (state, speedID, um, 20.0f);
    amountValue.referTo (state, amountID, um, 1.0f);
    minHzValue.referTo (state, minHzID, um, 80.0f);

    auto parse = [] (const juce::String& s) { return s.getFloatValue(); };
    const auto keys = ChordPlugin::getKeyNames();
    const auto scales = PitchDetect::getScaleNames();

    keyParam = addParam ("key", "Tom", { 0.0f, 11.0f, 1.0f },
                         [keys] (float v) { return keys[juce::jlimit (0, 11, juce::roundToInt (v))]; }, parse);
    scaleParam = addParam ("scale", "Escala", { 0.0f, (float) scales.size() - 1.0f, 1.0f },
                           [scales] (float v) { return scales[juce::jlimit (0, scales.size() - 1, juce::roundToInt (v))]; }, parse);
    speedParam = addParam ("speed", "Velocidade", { 0.0f, 400.0f, 0.0f, 0.5f },
                           [] (float v) { return v < 1.0f ? juce::String::fromUTF8 ("Robô (0 ms)") : juce::String (juce::roundToInt (v)) + " ms"; }, parse);
    amountParam = addParam ("amount", juce::String::fromUTF8 ("Correção"), { 0.0f, 1.0f },
                            [] (float v) { return juce::String (juce::roundToInt (v * 100)) + "%"; }, parse);
    minHzParam = addParam ("lowest", "Voz mais grave", { 50.0f, 300.0f, 0.0f, 0.6f },
                           [] (float v) { return juce::String (juce::roundToInt (v)) + " Hz"; }, parse);

    keyParam->attachToCurrentValue (keyValue);
    scaleParam->attachToCurrentValue (scaleValue);
    speedParam->attachToCurrentValue (speedValue);
    amountParam->attachToCurrentValue (amountValue);
    minHzParam->attachToCurrentValue (minHzValue);
}

VocalTunerPlugin::~VocalTunerPlugin()
{
    notifyListenersOfDeletion();
    for (auto p : { keyParam, scaleParam, speedParam, amountParam, minHzParam })
        p->detachFromCurrentValue();
}

void VocalTunerPlugin::initialise (const te::PluginInitialisationInfo& info)
{
    impl->prepare (info.sampleRate, minHzValue.get());
}

void VocalTunerPlugin::reset()
{
    impl->reset();
}

double VocalTunerPlugin::getLatencySeconds()
{
    if (impl->analysis.empty())   // not prepared yet: work it out for the usual rate
        impl->prepare (edit.engine.getDeviceManager().getSampleRate() > 0 ? edit.engine.getDeviceManager().getSampleRate() : 44100.0,
                       minHzValue.get());
    return impl->shifter.getLatencySamples() / impl->sampleRate;
}

void VocalTunerPlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, keyValue, scaleValue, speedValue, amountValue, minHzValue);
    for (auto p : getAutomatableParameters())
        p->updateFromAttachedValue();
}

void VocalTunerPlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr || impl->analysis.empty())
        return;

    SCOPED_REALTIME_CHECK

    auto& d = *impl;
    const int numChans = std::min (2, fc.destBuffer->getNumChannels());
    if (numChans == 0) return;

    const int key = juce::roundToInt (keyParam->getCurrentValue());
    const int scale = juce::roundToInt (scaleParam->getCurrentValue());
    const float speedMs = speedParam->getCurrentValue();
    const float amount = amountParam->getCurrentValue();
    const float lowest = minHzParam->getCurrentValue();
    d.setLowest (lowest);

    auto* l = fc.destBuffer->getWritePointer (0, fc.bufferStartSample);
    auto* r = numChans > 1 ? fc.destBuffer->getWritePointer (1, fc.bufferStartSample) : nullptr;
    const double glide = speedMs < 1.0f ? 1.0 : 1.0 - std::exp (-1.0 / (0.001 * speedMs * d.sampleRate));

    for (int i = 0; i < fc.bufferNumSamples; ++i)
    {
        const float inL = l[i], inR = r != nullptr ? r[i] : inL;

        // Listen
        d.analysis[(size_t) d.writePos] = 0.5f * (inL + inR);
        d.writePos = (d.writePos + 1) & (d.analysisSize - 1);
        if (++d.sinceHop >= d.hop)
        {
            d.sinceHop = 0;
            const int start = d.writePos - d.frameSize;
            for (int k = 0; k < d.frameSize; ++k)
                d.frame[(size_t) k] = d.analysis[(size_t) ((start + k) & (d.analysisSize - 1))];
            const float hz = PitchDetect::detect (d.frame.data(), d.frameSize, d.sampleRate, lowest, 1200.0f, 0.2f, d.workspace.data());
            if (hz > 0.0f)
            {
                const double midi = PitchDetect::hzToMidi (hz);
                const int note = PitchDetect::nearestInScale (midi, key, scale);
                d.wantedSemis = (note - midi) * amount;
                d.shifter.setPeriod (d.sampleRate / hz);
                detected.store ((float) midi);
                target.store (note);
            }
            else
            {
                // Breath, consonant, silence: keep the last correction, forget the period
                d.shifter.setPeriod (0.0);
                detected.store (-1.0f);
                target.store (-1);
            }
        }

        // Glide towards the wanted correction (speed = time constant)
        d.currentSemis += (d.wantedSemis - d.currentSemis) * glide;
        const double rate = std::pow (2.0, d.currentSemis / 12.0);

        float outL, outR;
        d.shifter.process (inL, inR, rate, outL, outR);
        l[i] = outL;
        if (r != nullptr) r[i] = outR;
    }
}
}
