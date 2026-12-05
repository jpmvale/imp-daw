#include "model/VocalTuner.h"
#include "model/PitchDetect.h"
#include "model/MidiEffects.h"

namespace imp
{
const char* VocalTunerPlugin::xmlTypeName = "impTuner";

static const juce::Identifier keyID ("key"), scaleID ("scale"), speedID ("speedMs"), amountID ("amount"), minHzID ("lowestHz");

/*  How it works: the voice goes into a short delay line and is read back a little faster or
    slower than it was written, which raises or lowers the pitch by an exact amount. When the
    reading head drifts too far, it jumps by whole periods of the sung note (so the waveform
    lines up) with a short crossfade. This is the classic way pitch correctors work: exact
    pitch, low latency, no smearing of the voice. */
struct VocalTunerPlugin::Impl
{
    double sampleRate = 44100.0;
    int maxPeriod = 551;                  // longest period we look for (lowest note), samples

    // Analysis: the newest samples, mono
    std::vector<float> analysis, frame, workspace;
    int analysisSize = 2048, frameSize = 1200, hop = 256;
    int writePos = 0, sinceHop = 0;
    double currentSemis = 0.0, wantedSemis = 0.0;
    double period = 0.0;                  // of the voice now, samples (0 = no clear pitch)

    // Delay line and reading heads
    std::vector<float> lineL, lineR;
    int lineMask = 0, linePos = 0;
    double delay = 0.0, oldDelay = 0.0;   // reading head (and the one fading out after a jump)
    int fadeLeft = 0, fadeLength = 256;
    double minDelay = 0.0, centreDelay = 0.0, maxDelay = 0.0;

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

        fadeLength = std::max (32, (int) (sr * 0.006));
        minDelay = 8.0 + fadeLength * 0.3;       // room for the fading head when reading fast
        centreDelay = std::max (minDelay + maxPeriod, (double) frameSize * 0.5);
        maxDelay = centreDelay + maxPeriod + fadeLength * 0.3;
        const int lineSize = juce::nextPowerOfTwo ((int) (maxDelay + 3 * maxPeriod + 8));
        lineL.assign ((size_t) lineSize, 0.0f);
        lineR.assign ((size_t) lineSize, 0.0f);
        lineMask = lineSize - 1;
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
        std::fill (lineL.begin(), lineL.end(), 0.0f);
        std::fill (lineR.begin(), lineR.end(), 0.0f);
        writePos = sinceHop = linePos = 0;
        currentSemis = wantedSemis = 0.0;
        period = 0.0;
        delay = oldDelay = centreDelay;
        fadeLeft = 0;
    }

    static float hermite (const std::vector<float>& line, int mask, double pos)
    {
        const int i = (int) std::floor (pos);
        const float t = (float) (pos - i);
        const float xm1 = line[(size_t) ((i - 1) & mask)], x0 = line[(size_t) (i & mask)];
        const float x1 = line[(size_t) ((i + 1) & mask)], x2 = line[(size_t) ((i + 2) & mask)];
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * t + c2) * t + c1) * t + x0;
    }

    void read (double d, float& l, float& r) const
    {
        const double pos = linePos - d;
        l = hermite (lineL, lineMask, pos);
        r = hermite (lineR, lineMask, pos);
    }

    /** Move the head by whole periods back towards the middle of the line, crossfading. */
    void jump()
    {
        const double p = period > 0.0 ? period : sampleRate * 0.01;   // no pitch: any short splice
        double target = delay;
        if (delay < centreDelay)
            while (target < centreDelay - p * 0.5) target += p;
        else
            while (target > centreDelay + p * 0.5) target -= p;
        if (std::abs (target - delay) < 1.0)
            return;
        oldDelay = delay;
        delay = juce::jlimit (minDelay, maxDelay, target);
        fadeLeft = fadeLength;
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
    return impl->centreDelay / impl->sampleRate;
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
                d.period = d.sampleRate / hz;
                detected.store ((float) midi);
                target.store (note);
            }
            else
            {
                // Breath, consonant, silence: keep the last correction, forget the period
                d.period = 0.0;
                detected.store (-1.0f);
                target.store (-1);
            }
        }

        // Glide towards the wanted correction (speed = time constant)
        d.currentSemis += (d.wantedSemis - d.currentSemis) * glide;
        const double rate = std::pow (2.0, d.currentSemis / 12.0);

        // Write, then read the head(s)
        d.lineL[(size_t) d.linePos] = inL;
        d.lineR[(size_t) d.linePos] = inR;

        float outL, outR;
        d.read (d.delay, outL, outR);
        if (d.fadeLeft > 0)
        {
            float oldL, oldR;
            d.read (d.oldDelay, oldL, oldR);
            const float g = (float) d.fadeLeft / (float) d.fadeLength;   // 1 -> 0
            const float gOld = std::sin (g * juce::MathConstants<float>::halfPi);
            const float gNew = std::cos (g * juce::MathConstants<float>::halfPi);
            outL = outL * gNew + oldL * gOld;
            outR = outR * gNew + oldR * gOld;
            d.oldDelay = juce::jlimit (1.0, (double) d.lineMask - 4.0, d.oldDelay + 1.0 - rate);
            --d.fadeLeft;
        }

        l[i] = outL;
        if (r != nullptr) r[i] = outR;

        d.linePos = (d.linePos + 1) & d.lineMask;
        d.delay += 1.0 - rate;   // reading faster than writing = higher pitch
        if (d.fadeLeft == 0)
        {
            // Stay within about one period of the middle, so the timing barely moves
            const double reach = d.period > 0.0 ? d.period : d.sampleRate * 0.01;
            if (std::abs (d.delay - d.centreDelay) > reach || d.delay < d.minDelay || d.delay > d.maxDelay)
                d.jump();
        }
        d.delay = juce::jlimit (1.0, (double) d.lineMask - 4.0, d.delay);
    }
}
}
