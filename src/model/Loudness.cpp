#include "model/Loudness.h"
#include "model/Surround.h"
#include "model/Language.h"

namespace imp
{
namespace Loudness
{
static float toLufs (double energy)
{
    return energy > 1.0e-12 ? (float) (-0.691 + 10.0 * std::log10 (energy)) : -100.0f;
}

void Meter::prepare (double sr)
{
    sampleRate = sr;

    // K-weighting for any sample rate (the BS.1770 filters, as derived for libebur128)
    {
        const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
        const double K = std::tan (juce::MathConstants<double>::pi * f0 / sr);
        const double Vh = std::pow (10.0, G / 20.0), Vb = std::pow (Vh, 0.4996667741545416);
        const double a0 = 1.0 + K / Q + K * K;
        shelf.b0 = (Vh + Vb * K / Q + K * K) / a0;
        shelf.b1 = 2.0 * (K * K - Vh) / a0;
        shelf.b2 = (Vh - Vb * K / Q + K * K) / a0;
        shelf.a1 = 2.0 * (K * K - 1.0) / a0;
        shelf.a2 = (1.0 - K / Q + K * K) / a0;
    }
    {
        const double f0 = 38.13547087602444, Q = 0.5003270373238773;
        const double K = std::tan (juce::MathConstants<double>::pi * f0 / sr);
        const double a0 = 1.0 + K / Q + K * K;
        highPass.b0 = 1.0; highPass.b1 = -2.0; highPass.b2 = 1.0;
        highPass.a1 = 2.0 * (K * K - 1.0) / a0;
        highPass.a2 = (1.0 - K / Q + K * K) / a0;
    }
    stepLength = std::max (1, juce::roundToInt (sr * 0.1));
    reset();
}

void Meter::reset()
{
    for (auto* f : { &shelf, &highPass })
        for (int c = 0; c < maxChannels; ++c) f->z1[c] = f->z2[c] = 0.0;
    inStep = 0;
    stepEnergy = 0.0;
    recent.fill (0.0);
    recentPos = 0;
    steps = 0;
    binEnergy.fill (0.0);
    binCount.fill (0);
    momentary = shortTerm = integrated = -100.0f;
    peak = 0.0f;
}

void Meter::process (const float* left, const float* right, int n)
{
    const float* chans[2] = { left, right };
    process (chans, right != nullptr ? 2 : 1, n, nullptr);
}

void Meter::process (const float* const* channels, int numChannels, int n, const float* weights)
{
    numChannels = std::min (numChannels, maxChannels);
    for (int i = 0; i < n; ++i)
    {
        for (int c = 0; c < numChannels; ++c)
        {
            const float x = channels[c][i];
            peak = std::max (peak, std::abs (x));
            const float w = weights != nullptr ? weights[c] : 1.0f;
            if (w <= 0.0f)
                continue;   // the LFE counts for the peak only
            const float k = highPass.process (c, shelf.process (c, x));
            stepEnergy += (double) w * k * k;
        }
        if (++inStep >= stepLength)
            endOfStep();
    }
}

void Meter::endOfStep()
{
    recent[(size_t) recentPos] = stepEnergy / stepLength;   // channels summed, each with its weight
    recentPos = (recentPos + 1) % (int) recent.size();
    stepEnergy = 0.0;
    inStep = 0;
    ++steps;

    auto average = [this] (int count)
    {
        count = (int) std::min<long> (count, steps);
        double sum = 0.0;
        for (int k = 1; k <= count; ++k)
            sum += recent[(size_t) ((recentPos - k + (int) recent.size()) % (int) recent.size())];
        return count > 0 ? sum / count : 0.0;
    };
    const double block = average (4);
    momentary = toLufs (block);
    shortTerm = toLufs (average (30));

    // Every 100 ms a 400 ms block (75 % overlap) goes into the histogram for the integrated value
    if (steps >= 4)
    {
        const float l = toLufs (block);
        if (l >= -70.0f)
        {
            const int bin = juce::jlimit (0, (int) binCount.size() - 1, (int) ((l + 70.0f) * 10.0f));
            binEnergy[(size_t) bin] += block;
            ++binCount[(size_t) bin];
            updateIntegrated();
        }
    }
}

void Meter::updateIntegrated()
{
    double e = 0.0;
    long n = 0;
    for (size_t b = 0; b < binCount.size(); ++b) { e += binEnergy[b]; n += binCount[b]; }
    if (n == 0) { integrated = -100.0f; return; }

    const float relativeGate = toLufs (e / n) - 10.0f;
    const int first = juce::jlimit (0, (int) binCount.size(), (int) std::ceil ((relativeGate + 70.0f) * 10.0f));
    e = 0.0;
    n = 0;
    for (size_t b = (size_t) std::max (0, first); b < binCount.size(); ++b) { e += binEnergy[b]; n += binCount[b]; }
    integrated = n > 0 ? toLufs (e / n) : -100.0f;
}

float measureIntegrated (const juce::AudioBuffer<float>& b, double sr)
{
    Meter m;
    m.prepare (sr);
    const int n = std::min (b.getNumChannels(), Meter::maxChannels);
    if (n == 0) return -100.0f;
    float weights[Meter::maxChannels];
    Surround::fillLoudnessWeights (n, weights);
    m.process (b.getArrayOfReadPointers(), n, b.getNumSamples(), weights);
    return m.getIntegrated();
}

float measurePeakDb (const juce::AudioBuffer<float>& b)
{
    float p = 0.0f;
    for (int c = 0; c < b.getNumChannels(); ++c)
        p = std::max (p, b.getMagnitude (c, 0, b.getNumSamples()));
    return juce::Decibels::gainToDecibels (p, -100.0f);
}

const std::vector<Target>& getTargets()
{
    static const std::vector<Target> targets {
        { juce::String::fromUTF8 ("Spotify, YouTube, Deezer (-14 LUFS)"), -14.0f, -1.0f },
        { juce::String::fromUTF8 ("Apple Music (-16 LUFS)"),              -16.0f, -1.0f },
        { "Forte: clube, SoundCloud (-9 LUFS)"_t,   -9.0f, -0.5f },
        { juce::String::fromUTF8 ("Podcast (-16 LUFS)"),                   -16.0f, -1.5f },
    };
    return targets;
}
}

//==============================================================================
const char* LoudnessMeterPlugin::xmlTypeName = "impLoudness";

LoudnessMeterPlugin::LoudnessMeterPlugin (te::PluginCreationInfo info) : te::Plugin (info) {}

LoudnessMeterPlugin::~LoudnessMeterPlugin()
{
    notifyListenersOfDeletion();
}

void LoudnessMeterPlugin::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
    meter.prepare (sampleRate);
}

void LoudnessMeterPlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr || fc.destBuffer->getNumChannels() == 0) return;
    SCOPED_REALTIME_CHECK

    // A new measurement each time playback starts, or when asked
    if (resetRequested.exchange (false) || (fc.isPlaying && ! wasPlaying))
        meter.reset();
    wasPlaying = fc.isPlaying;
    if (! fc.isPlaying)
        return;

    const int n = std::min (fc.destBuffer->getNumChannels(), Loudness::Meter::maxChannels);
    if (n != weightsFor)
    {
        Surround::fillLoudnessWeights (n, weights);
        weightsFor = n;
    }
    const float* chans[Loudness::Meter::maxChannels];
    for (int c = 0; c < n; ++c)
        chans[c] = fc.destBuffer->getReadPointer (c, fc.bufferStartSample);
    meter.process (chans, n, fc.bufferNumSamples, weights);
    momentary.store (meter.getMomentary());
    shortTerm.store (meter.getShortTerm());
    integrated.store (meter.getIntegrated());
    peakDb.store (meter.getPeakDb());
    seconds.store (meter.getSecondsMeasured());

    // Mono copy for the spectrum (the speakers averaged, without the LFE)
    int used = 0;
    for (int c = 0; c < n; ++c)
        if (weights[c] > 0.0f) ++used;
    const float scale = 1.0f / (float) std::max (1, used);
    auto mono = [&] (int i)
    {
        float sum = 0.0f;
        for (int c = 0; c < n; ++c)
            if (weights[c] > 0.0f) sum += chans[c][i];
        return sum * scale;
    };
    int start1, size1, start2, size2;
    fifo.prepareToWrite (fc.bufferNumSamples, start1, size1, start2, size2);
    for (int i = 0; i < size1; ++i) fifoData[(size_t) (start1 + i)] = mono (i);
    for (int i = 0; i < size2; ++i) fifoData[(size_t) (start2 + i)] = mono (size1 + i);
    fifo.finishedWrite (size1 + size2);
}

int LoudnessMeterPlugin::readSamples (float* dest, int maxSamples)
{
    int start1, size1, start2, size2;
    fifo.prepareToRead (maxSamples, start1, size1, start2, size2);
    for (int i = 0; i < size1; ++i) dest[i] = fifoData[(size_t) (start1 + i)];
    for (int i = 0; i < size2; ++i) dest[size1 + i] = fifoData[(size_t) (start2 + i)];
    fifo.finishedRead (size1 + size2);
    return size1 + size2;
}
}
