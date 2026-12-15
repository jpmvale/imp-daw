#include "model/ConvolutionReverb.h"

namespace imp
{
static float parse (const juce::String& s) { return s.getFloatValue(); }
static juce::String percent (float v)      { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; }
static juce::String hz (float v)
{
    return v >= 1000.0f ? juce::String (v / 1000.0f, 1) + " kHz" : juce::String (juce::roundToInt (v)) + " Hz";
}

static const juce::Identifier roomId ("room"), irFileId ("irFile");
static constexpr double builtInRate = 48000.0;
static constexpr int defaultRoom = 2;   // Sala

//==============================================================================
juce::StringArray ConvolutionReverbPlugin::getRoomNames()
{
    return { "Quarto", juce::String::fromUTF8 ("Estúdio"), "Sala", "Hall", "Igreja", "Placa" };
}

juce::AudioBuffer<float> ConvolutionReverbPlugin::makeRoom (int index, double rate)
{
    struct Room { double rt60, earlyMs; int taps; double highDecay, lowDecay, fadeInMs; };
    static const Room rooms[] = {
        { 0.5, 10.0,  8, 0.45, 1.00,  4.0 },   // Quarto
        { 0.9, 18.0, 10, 0.50, 1.10,  8.0 },   // Estúdio
        { 1.5, 30.0, 12, 0.55, 1.15, 12.0 },   // Sala
        { 2.6, 45.0, 14, 0.50, 1.20, 20.0 },   // Hall
        { 4.5, 70.0, 16, 0.45, 1.25, 30.0 },   // Igreja
        { 1.8,  0.0,  0, 0.85, 0.90,  1.0 },   // Placa: dense from the start, bright
    };
    const auto& room = rooms[juce::jlimit (0, (int) std::size (rooms) - 1, index)];
    const int length = (int) (std::min (room.rt60 * 1.2, 6.0) * rate);
    juce::AudioBuffer<float> ir (2, length);

    // Late tail: noise in three bands, each dying away at its own speed (the highs first)
    auto decayPerSample = [rate] (double seconds) { return (float) std::exp (-6.907755 / (seconds * rate)); };
    const float lowStep = decayPerSample (room.rt60 * room.lowDecay), midStep = decayPerSample (room.rt60),
                highStep = decayPerSample (room.rt60 * room.highDecay), fadeStep = decayPerSample (room.fadeInMs * 0.001 / 6.907755);
    const auto onePole = [rate] (double cutoff) { return (float) (1.0 - std::exp (-juce::MathConstants<double>::twoPi * cutoff / rate)); };
    const float lowCoef = onePole (400.0), highCoef = onePole (3500.0);

    for (int c = 0; c < 2; ++c)
    {
        juce::Random rnd (1000 + index * 17 + c * 7919);
        auto* h = ir.getWritePointer (c);
        float lowA = 0, lowB = 0, highA = 0, highB = 0;
        float eLow = 1, eMid = 1, eHigh = 1, fade = 1;
        for (int i = 0; i < length; ++i)
        {
            const float n = rnd.nextFloat() * 2.0f - 1.0f;
            lowA += lowCoef * (n - lowA);
            lowB += lowCoef * (lowA - lowB);
            highA += highCoef * (n - highA);
            highB += highCoef * (highA - highB);
            const float low = lowB, high = n - highB, mid = highB - lowB;
            h[i] = (low * eLow + mid * eMid + high * eHigh) * (1.0f - fade);
            eLow *= lowStep; eMid *= midStep; eHigh *= highStep; fade *= fadeStep;
        }

        // Early reflections: a few distinct echoes from the walls, different on each side
        for (int k = 0; k < room.taps; ++k)
        {
            const double ms = 1.0 + rnd.nextDouble() * (room.earlyMs - 1.0);
            const int at = (int) (ms * 0.001 * rate);
            const float g = (0.5f + 0.5f * rnd.nextFloat()) * (1.0f - 0.5f * (float) (ms / room.earlyMs)) * (rnd.nextBool() ? 3.0f : -3.0f);
            if (at + 1 < length)
            {
                h[at] += g;
                h[at + 1] += 0.5f * g;
            }
        }
    }

    // Energy 1 per channel: white noise comes out of the reverb as loud as it went in
    double energy = 0.0;
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < length; ++i)
            energy += (double) ir.getSample (c, i) * ir.getSample (c, i);
    if (energy > 0.0)
        ir.applyGain ((float) (1.0 / std::sqrt (energy / 2.0)));
    return ir;
}

static bool readIrFile (const juce::File& file, juce::AudioBuffer<float>& out, double& rate)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0)
        return false;

    const int length = (int) std::min<juce::int64> (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 15.0));
    const int chans = (int) std::min (2u, reader->numChannels);
    juce::AudioBuffer<float> raw (chans, length);
    reader->read (&raw, 0, length, 0, true, chans > 1);

    out.setSize (2, length);
    out.copyFrom (0, 0, raw, 0, 0, length);
    out.copyFrom (1, 0, raw, chans > 1 ? 1 : 0, 0, length);
    rate = reader->sampleRate;

    double energy = 0.0;
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < length; ++i)
            energy += (double) out.getSample (c, i) * out.getSample (c, i);
    if (energy <= 1.0e-12)
        return false;
    out.applyGain ((float) (1.0 / std::sqrt (energy / 2.0)));
    return true;
}

//==============================================================================
const char* ConvolutionReverbPlugin::xmlTypeName = "impConvolution";

ConvolutionReverbPlugin::ConvolutionReverbPlugin (te::PluginCreationInfo info) : te::Plugin (info)
{
    auto um = getUndoManager();
    predelayValue.referTo (state, "predelay", um, 10.0f);
    lowCutValue.referTo (state, "lowCut", um, 120.0f);
    highCutValue.referTo (state, "highCut", um, 12000.0f);
    widthValue.referTo (state, "width", um, 1.0f);
    mixValue.referTo (state, "mix", um, 0.3f);

    predelayParam = addParam ("predelay", juce::String::fromUTF8 ("Pré-delay"), { 0.0f, 200.0f }, [] (float v) { return juce::String (juce::roundToInt (v)) + " ms"; }, parse);
    lowCutParam = addParam ("lowCut", "Corte graves", { 20.0f, 1000.0f, 0.0f, 0.4f }, [] (float v) { return v <= 20.5f ? juce::String ("Desligado") : hz (v); }, parse);
    highCutParam = addParam ("highCut", "Corte agudos", { 1000.0f, 20000.0f, 0.0f, 0.4f }, [] (float v) { return v >= 19900.0f ? juce::String ("Desligado") : hz (v); }, parse);
    widthParam = addParam ("width", "Largura", { 0.0f, 2.0f }, percent, parse);
    mixParam = addParam ("mix", "Mistura", { 0.0f, 1.0f }, percent, parse);

    predelayParam->attachToCurrentValue (predelayValue);
    lowCutParam->attachToCurrentValue (lowCutValue);
    highCutParam->attachToCurrentValue (highCutValue);
    widthParam->attachToCurrentValue (widthValue);
    mixParam->attachToCurrentValue (mixValue);

    rebuildIr();
}

ConvolutionReverbPlugin::~ConvolutionReverbPlugin()
{
    notifyListenersOfDeletion();
    for (auto p : getAutomatableParameters())
        p->detachFromCurrentValue();
}

void ConvolutionReverbPlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, predelayValue, lowCutValue, highCutValue, widthValue, mixValue);
    for (auto id : { roomId, irFileId })
    {
        if (v.hasProperty (id)) state.setProperty (id, v[id], nullptr);
        else                    state.removeProperty (id, nullptr);
    }
    for (auto p : getAutomatableParameters())
        p->updateFromAttachedValue();
}

int ConvolutionReverbPlugin::getRoom() const
{
    return juce::jlimit (-1, getRoomNames().size() - 1, (int) state.getProperty (roomId, defaultRoom));
}

void ConvolutionReverbPlugin::setRoom (int index)
{
    auto um = getUndoManager();
    state.removeProperty (irFileId, um);
    state.setProperty (roomId, juce::jlimit (0, getRoomNames().size() - 1, index), um);
}

bool ConvolutionReverbPlugin::setIrFile (const juce::File& file)
{
    juce::AudioBuffer<float> test;
    double rate = 0.0;
    if (! readIrFile (file, test, rate))
        return false;
    auto um = getUndoManager();
    state.setProperty (irFileId, file.getFullPathName(), um);
    state.setProperty (roomId, -1, um);
    return true;
}

juce::File ConvolutionReverbPlugin::getIrFile() const
{
    const auto path = state[irFileId].toString();
    return juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
}

double ConvolutionReverbPlugin::getIrSeconds() const
{
    const juce::SpinLock::ScopedLockType lock (irLock);
    return currentIrRate > 0.0 ? currentIr.getNumSamples() / currentIrRate : 0.0;
}

void ConvolutionReverbPlugin::valueTreePropertyChanged (juce::ValueTree& v, const juce::Identifier& id)
{
    if (v == state && (id == roomId || id == irFileId))
        rebuildIr();
    te::Plugin::valueTreePropertyChanged (v, id);
}

void ConvolutionReverbPlugin::rebuildIr()
{
    // A room and its file are set one after the other: build once both are in
    const int room = getRoom();
    const auto file = getIrFile();
    fileMissing = false;
    if (room < 0 && file != juce::File())
    {
        juce::AudioBuffer<float> ir;
        double rate = 0.0;
        if (readIrFile (file, ir, rate))
        {
            install (std::move (ir), rate);
            return;
        }
        fileMissing = true;
    }
    install (makeRoom (room < 0 ? defaultRoom : room, builtInRate), builtInRate);
}

void ConvolutionReverbPlugin::install (juce::AudioBuffer<float>&& ir, double rate)
{
    juce::AudioBuffer<float> copy (ir);
    const juce::SpinLock::ScopedLockType lock (irLock);
    currentIr = std::move (copy);
    currentIrRate = rate;
    pendingIr = std::move (ir);   // the old pending one (if never picked up) is freed here, off the audio thread
    pendingIrRate = rate;
    hasPendingIr = true;
}

void ConvolutionReverbPlugin::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
    maxBlock = std::max (32, info.blockSizeSamples);
    work.setSize (2, maxBlock);
    predelayLine.setSize (1, juce::nextPowerOfTwo ((int) (0.25 * sampleRate) + 1));

    // The IR given before prepare() is ready for the first block (no fade from silence)
    juce::AudioBuffer<float> ir;
    double rate = builtInRate;
    {
        const juce::SpinLock::ScopedLockType lock (irLock);
        ir = currentIr;
        rate = currentIrRate;
        hasPendingIr = false;
        pendingIr.setSize (0, 0);
    }
    if (ir.getNumSamples() > 0)
        convolution.loadImpulseResponse (std::move (ir), rate, juce::dsp::Convolution::Stereo::yes,
                                         juce::dsp::Convolution::Trim::no, juce::dsp::Convolution::Normalise::no);
    const juce::dsp::ProcessSpec spec { sampleRate, (juce::uint32) maxBlock, 2 };
    convolution.prepare (spec);
    lowCut.prepare (spec);
    highCut.prepare (spec);
    lowCut.setType (juce::dsp::StateVariableTPTFilterType::highpass);
    highCut.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
    prepared = true;
    reset();
}

void ConvolutionReverbPlugin::reset()
{
    if (! prepared)
        return;
    convolution.reset();
    lowCut.reset();
    highCut.reset();
    predelayLine.clear();
    predelayPos = 0;
}

void ConvolutionReverbPlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (! prepared || fc.destBuffer == nullptr || fc.bufferNumSamples <= 0)
        return;
    SCOPED_REALTIME_CHECK

    const int chans = std::min (2, fc.destBuffer->getNumChannels());
    if (chans <= 0)
        return;

    // A new space from the message thread: hand it to the convolution (wait-free; JUCE builds
    // the engine on its own thread and crossfades to it)
    if (hasPendingIr.load())
    {
        const juce::SpinLock::ScopedTryLockType lock (irLock);
        if (lock.isLocked() && pendingIr.getNumSamples() > 0)
        {
            convolution.loadImpulseResponse (std::move (pendingIr), pendingIrRate, juce::dsp::Convolution::Stereo::yes,
                                             juce::dsp::Convolution::Trim::no, juce::dsp::Convolution::Normalise::no);
            hasPendingIr = false;
        }
    }

    const float maxHz = (float) sampleRate * 0.45f;
    const float lowHz = std::min (lowCutParam->getCurrentValue(), maxHz), highHz = std::min (highCutParam->getCurrentValue(), maxHz);
    const bool useLowCut = lowHz > 20.5f, useHighCut = highHz < 19900.0f && highHz < maxHz;
    lowCut.setCutoffFrequency (std::max (20.0f, lowHz));
    highCut.setCutoffFrequency (highHz);
    const float width = widthParam->getCurrentValue();
    const float mix = mixParam->getCurrentValue();
    const int mask = predelayLine.getNumSamples() - 1;
    const int predelay = juce::jlimit (0, mask, (int) std::round (predelayParam->getCurrentValue() * 0.001 * sampleRate));
    auto* line = predelayLine.getWritePointer (0);

    for (int done = 0; done < fc.bufferNumSamples; done += maxBlock)
    {
        const int n = std::min (maxBlock, fc.bufferNumSamples - done);
        float* l = fc.destBuffer->getWritePointer (0, fc.bufferStartSample + done);
        float* r = chans > 1 ? fc.destBuffer->getWritePointer (1, fc.bufferStartSample + done) : nullptr;
        float* wl = work.getWritePointer (0);
        float* wr = work.getWritePointer (1);

        for (int i = 0; i < n; ++i)
        {
            line[predelayPos] = r != nullptr ? 0.5f * (l[i] + r[i]) : l[i];
            wl[i] = wr[i] = line[(predelayPos - predelay) & mask];
            predelayPos = (predelayPos + 1) & mask;
        }

        juce::dsp::AudioBlock<float> block (work.getArrayOfWritePointers(), 2, 0, (size_t) n);
        convolution.process (juce::dsp::ProcessContextReplacing<float> (block));

        for (int i = 0; i < n; ++i)
        {
            float a = wl[i], b = wr[i];
            if (useLowCut)  { a = lowCut.processSample (0, a);  b = lowCut.processSample (1, b); }
            if (useHighCut) { a = highCut.processSample (0, a); b = highCut.processSample (1, b); }
            const float mid = 0.5f * (a + b), side = 0.5f * (a - b) * width;
            if (r != nullptr)
            {
                l[i] += mix * (mid + side - l[i]);
                r[i] += mix * (mid - side - r[i]);
            }
            else
            {
                l[i] += mix * (mid - l[i]);
            }
        }
    }
    lowCut.snapToZero();
    highCut.snapToZero();
}
}
