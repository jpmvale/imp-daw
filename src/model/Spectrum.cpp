#include "model/Spectrum.h"

namespace imp
{
const char* SpectrumPlugin::xmlTypeName = "impSpectrum";

SpectrumPlugin::SpectrumPlugin (te::PluginCreationInfo info) : te::Plugin (info)
{
    compareTrack.referTo (state, "impCompare", getUndoManager());
}

SpectrumPlugin::~SpectrumPlugin()
{
    notifyListenersOfDeletion();
}

void SpectrumPlugin::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
}

void SpectrumPlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr || fc.destBuffer->getNumChannels() == 0 || fc.bufferNumSamples <= 0)
        return;
    SCOPED_REALTIME_CHECK

    const int numChans = fc.destBuffer->getNumChannels();
    const float scale = 1.0f / (float) numChans;
    auto count = written.load (std::memory_order_relaxed);
    for (int i = 0; i < fc.bufferNumSamples; ++i)
    {
        float sum = 0.0f;
        for (int c = 0; c < numChans; ++c)
            sum += fc.destBuffer->getSample (c, fc.bufferStartSample + i);
        history[(size_t) ((count + (juce::uint64) i) % (juce::uint64) historySize)] = sum * scale;
    }
    historyRate.store (sampleRate, std::memory_order_relaxed);
    written.store (count + (juce::uint64) fc.bufferNumSamples, std::memory_order_release);
}

juce::uint64 SpectrumPlugin::copyLatest (float* dest, int numSamples) const
{
    numSamples = std::min (numSamples, historySize);
    const auto count = written.load (std::memory_order_acquire);
    for (int i = 0; i < numSamples; ++i)
    {
        const auto age = (juce::uint64) (numSamples - i);
        dest[i] = age <= count ? history[(size_t) ((count - age) % (juce::uint64) historySize)] : 0.0f;
    }
    return count;
}

namespace Spectrum
{
void Analyser::push (const float* samples, int numSamples, double sr)
{
    if (numSamples <= 0)
        return;
    sampleRate = sr > 0.0 ? sr : sampleRate;
    for (int i = std::max (0, numSamples - fftSize); i < numSamples; ++i)
    {
        ring[(size_t) ringPos] = samples[i];
        ringPos = (ringPos + 1) % fftSize;
    }
    analyse();
}

bool Analyser::pull (const SpectrumPlugin& plugin)
{
    const auto count = plugin.getWriteCount();
    if (count == lastCount)
        return false;
    lastCount = plugin.copyLatest (ring.data(), fftSize);
    ringPos = 0;
    if (plugin.getSampleRate() > 0.0)
        sampleRate = plugin.getSampleRate();
    analyse();
    return true;
}

void Analyser::analyse()
{
    for (int i = 0; i < fftSize; ++i)
        fftData[(size_t) i] = ring[(size_t) ((ringPos + i) % fftSize)];
    std::fill (fftData.begin() + fftSize, fftData.end(), 0.0f);
    window.multiplyWithWindowingTable (fftData.data(), (size_t) fftSize);
    fft.performFrequencyOnlyForwardTransform (fftData.data());

    // A sine at full scale reads 0 dB; tilted by 3 dB per octave around 1 kHz so a balanced mix looks flat
    const float scale = 4.0f / (float) fftSize;
    for (int k = 1; k < fftSize / 2; ++k)
    {
        const float hz = (float) (k * sampleRate / fftSize);
        const float level = juce::Decibels::gainToDecibels (fftData[(size_t) k] * scale, -120.0f)
                          + 3.0f * std::log2 (std::max (hz, 1.0f) / 1000.0f);
        auto& s = db[(size_t) k];
        s = level > s ? level : s + (level - s) * 0.25f;
    }
}

void Analyser::decay (float amount)
{
    for (auto& s : db)
        s = std::max (-120.0f, s - amount);
}

void Analyser::clear()
{
    std::fill (ring.begin(), ring.end(), 0.0f);
    std::fill (db.begin(), db.end(), -120.0f);
    ringPos = 0;
}

float Analyser::levelAt (float hz) const
{
    const int bins = fftSize / 2;
    int k0 = (int) std::floor (hz * 0.944f * fftSize / sampleRate), k1 = (int) std::ceil (hz * 1.059f * fftSize / sampleRate);
    k0 = juce::jlimit (1, bins - 1, k0);
    k1 = juce::jlimit (k0, bins - 1, k1);
    double power = 0.0;
    for (int k = k0; k <= k1; ++k)
        power += std::pow (10.0, db[(size_t) k] / 10.0);
    return (float) (10.0 * std::log10 (std::max (1.0e-12, power / (k1 - k0 + 1))));
}

bool Analyser::isSilent() const
{
    for (auto s : db)
        if (s > -100.0f)
            return false;
    return true;
}

SpectrumPlugin* getAfter (te::Plugin& p)
{
    auto list = p.getOwnerList();
    if (list == nullptr)
        return nullptr;
    auto plugins = list->getPlugins();
    const int index = plugins.indexOf (&p);
    return index >= 0 ? dynamic_cast<SpectrumPlugin*> (plugins[index + 1].get()) : nullptr;
}

SpectrumPlugin* addAfter (te::Plugin& p)
{
    if (auto existing = getAfter (p))
        return existing;
    auto list = p.getOwnerList();
    if (list == nullptr)
        return nullptr;
    const int index = list->getPlugins().indexOf (&p);
    auto created = p.edit.getPluginCache().createNewPlugin (SpectrumPlugin::xmlTypeName, {});
    if (created == nullptr || index < 0)
        return nullptr;
    list->insertPlugin (created, index + 1, nullptr);
    return dynamic_cast<SpectrumPlugin*> (created.get());
}

SpectrumPlugin* getOnTrack (te::Track& track)
{
    return track.pluginList.findFirstPluginOfType<SpectrumPlugin>();
}

juce::Array<te::Track*> getTracksWithAnalyser (te::Edit& edit, const te::Track* except)
{
    juce::Array<te::Track*> result;
    for (auto t : te::getAllTracks (edit))
        if (t != except && getOnTrack (*t) != nullptr)
            result.add (t);
    return result;
}
}
}
