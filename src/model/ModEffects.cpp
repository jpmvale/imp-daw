#include "model/ModEffects.h"

namespace imp
{
static float parse (const juce::String& s) { return s.getFloatValue(); }
static juce::String percent (float v)      { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; }
static juce::String db (float v)           { return juce::String (v, 1) + " dB"; }
static juce::String hz (float v)
{
    return v >= 1000.0f ? juce::String (v / 1000.0f, 1) + " kHz" : juce::String (v < 10.0f ? v : (float) juce::roundToInt (v), v < 10.0f ? 2 : 0) + " Hz";
}
static juce::String degrees (float v)      { return juce::String (juce::roundToInt (v * 360.0f)) + juce::String::fromUTF8 ("°"); }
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
static int choice (const te::AutomatableParameter::Ptr& p, int last)
{
    return juce::jlimit (0, last, juce::roundToInt (p->getCurrentValue()));
}

//==============================================================================
juce::StringArray TempoLfo::getRateNames()
{
    return { "Livre", "4 compassos", "2 compassos", "1 compasso", "1/2", "1/4", "1/8", "1/16", "1/32",
             "1/4 tercina", "1/8 tercina", "1/16 tercina", "1/4 pontuada", "1/8 pontuada", "1/16 pontuada" };
}

juce::StringArray TempoLfo::getShapeNames()
{
    return { "Seno", juce::String::fromUTF8 ("Triângulo"), juce::String::fromUTF8 ("Serra ↑"),
             juce::String::fromUTF8 ("Serra ↓"), "Quadrada", juce::String::fromUTF8 ("Aleatório") };
}

double TempoLfo::getCycleBeats (int rateIndex, int beatsPerBar)
{
    const double bar = std::max (1, beatsPerBar);
    switch (rateIndex)
    {
        case 1:  return 4.0 * bar;
        case 2:  return 2.0 * bar;
        case 3:  return bar;
        case 4:  return 2.0;
        case 5:  return 1.0;
        case 6:  return 0.5;
        case 7:  return 0.25;
        case 8:  return 0.125;
        case 9:  return 2.0 / 3.0;
        case 10: return 1.0 / 3.0;
        case 11: return 1.0 / 6.0;
        case 12: return 1.5;
        case 13: return 0.75;
        case 14: return 0.375;
        default: return 0.0;
    }
}

float TempoLfo::shapeValue (Shape shape, double phase, juce::int64 cycle)
{
    const float p = (float) (phase - std::floor (phase));
    switch (shape)
    {
        case Shape::sine:     return std::sin (juce::MathConstants<float>::twoPi * p);
        case Shape::triangle: return p < 0.25f ? 4.0f * p : p < 0.75f ? 2.0f - 4.0f * p : 4.0f * p - 4.0f;
        case Shape::sawUp:    return 2.0f * p - 1.0f;
        case Shape::sawDown:  return 1.0f - 2.0f * p;
        case Shape::square:   return p < 0.5f ? 1.0f : -1.0f;
        case Shape::random:
        {
            // The same value for the same cycle, so a render always sounds the same
            auto z = (juce::uint64) cycle + 0x9e3779b97f4a7c15ull;
            z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
            z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
            z ^= z >> 31;
            return (float) ((double) (z >> 11) / (double) (1ull << 53)) * 2.0f - 1.0f;
        }
    }
    return 0.0f;
}

void TempoLfo::initialise (te::Edit& edit, double rate)
{
    sampleRate = rate;
    tempoPosition = std::make_unique<te::tempo::Sequence::Position> (te::createPosition (edit.tempoSequence));
    reset();
}

void TempoLfo::reset()
{
    position = 0.0;
    step = 0.0;
}

void TempoLfo::startBlock (const te::PluginRenderContext& fc, int rateIndex, float freeHz)
{
    if (rateIndex <= 0 || tempoPosition == nullptr)
    {
        step = std::max (0.0f, freeHz) / sampleRate;
        return;
    }

    tempoPosition->set (fc.editTime.getStart());
    const double cycleBeats = getCycleBeats (rateIndex, tempoPosition->getTimeSignature().numerator);
    const double beatsPerSecond = std::max (20.0, tempoPosition->getTempo()) / 60.0;
    step = beatsPerSecond / cycleBeats / sampleRate;
    if (fc.isPlaying)
        position = tempoPosition->getBeats().inBeats() / cycleBeats;   // locked to the song
}

double TempoLfo::next()
{
    const double p = position;
    position += step;
    if (position > 1.0e6) position -= 1.0e6;   // keep the precision while running free
    return p;
}

//==============================================================================
const char* LoFiPlugin::xmlTypeName = "impLoFi";

LoFiPlugin::LoFiPlugin (te::PluginCreationInfo info) : te::Plugin (info)
{
    auto um = getUndoManager();
    bitsValue.referTo (state, "bits", um, 12.0f);
    rateValue.referTo (state, "rate", um, 22050.0f);
    wowValue.referTo (state, "wow", um, 0.2f);
    flutterValue.referTo (state, "flutter", um, 0.1f);
    hissValue.referTo (state, "hiss", um, 0.1f);
    crackleValue.referTo (state, "crackle", um, 0.15f);
    driveValue.referTo (state, "drive", um, 0.2f);
    toneValue.referTo (state, "tone", um, 0.6f);
    mixValue.referTo (state, "mix", um, 1.0f);
    outputValue.referTo (state, "output", um, 0.0f);

    bitsParam = addParam ("bits", "Bits", { 2.0f, 16.0f }, [] (float v)
    {
        return v >= 15.95f ? juce::String ("Desligado") : juce::String (v, 1) + " bits";
    }, parse);
    rateParam = addParam ("rate", "Taxa", { 1000.0f, 44100.0f, 0.0f, 0.4f }, [] (float v)
    {
        return v >= 44000.0f ? juce::String ("Desligado") : hz (v);
    }, parse);
    wowParam = addParam ("wow", "Wow (fita)", { 0.0f, 1.0f }, percent, parse);
    flutterParam = addParam ("flutter", "Flutter", { 0.0f, 1.0f }, percent, parse);
    hissParam = addParam ("hiss", "Chiado", { 0.0f, 1.0f }, percent, parse);
    crackleParam = addParam ("crackle", "Vinil", { 0.0f, 1.0f }, percent, parse);
    driveParam = addParam ("drive", juce::String::fromUTF8 ("Saturação"), { 0.0f, 1.0f }, percent, parse);
    toneParam = addParam ("tone", "Tom", { 0.0f, 1.0f }, [] (float v)
    {
        return v >= 0.999f ? juce::String ("Aberto") : hz (1000.0f * std::pow (20.0f, v));
    }, parse);
    mixParam = addParam ("mix", "Mistura", { 0.0f, 1.0f }, percent, parse);
    outputParam = addParam ("output", juce::String::fromUTF8 ("Saída"), { -24.0f, 12.0f }, db, parse);

    bitsParam->attachToCurrentValue (bitsValue);
    rateParam->attachToCurrentValue (rateValue);
    wowParam->attachToCurrentValue (wowValue);
    flutterParam->attachToCurrentValue (flutterValue);
    hissParam->attachToCurrentValue (hissValue);
    crackleParam->attachToCurrentValue (crackleValue);
    driveParam->attachToCurrentValue (driveValue);
    toneParam->attachToCurrentValue (toneValue);
    mixParam->attachToCurrentValue (mixValue);
    outputParam->attachToCurrentValue (outputValue);
}

LoFiPlugin::~LoFiPlugin()
{
    notifyListenersOfDeletion();
    detachAll (*this);
}

void LoFiPlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, bitsValue, rateValue, wowValue, flutterValue, hissValue,
                                      crackleValue, driveValue, toneValue, mixValue, outputValue);
    updateAll (*this);
}

void LoFiPlugin::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
    latencySamples = (int) std::round (0.004 * sampleRate);
    delayLine.setSize (2, juce::nextPowerOfTwo (3 * latencySamples + 8));
    reset();
}

void LoFiPlugin::reset()
{
    delayLine.clear();
    writePos = 0;
    wowPhase = flutterPhase = 0.0;
    holdPhase = 1.0;
    for (int c = 0; c < 2; ++c)
    {
        held[c] = hissState[c] = crackle[c] = 0.0f;
        toneState[c][0] = toneState[c][1] = 0.0f;
    }
    drift = driftTarget = 0.0f;
    driftCountdown = 0;
    random.setSeed (1234);
}

void LoFiPlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr || fc.bufferNumSamples <= 0 || delayLine.getNumSamples() == 0)
        return;
    SCOPED_REALTIME_CHECK

    const int chans = std::min (2, fc.destBuffer->getNumChannels());
    if (chans <= 0)
        return;

    const float bits = bitsParam->getCurrentValue();
    const bool crush = bits < 15.95f;
    const float steps = std::pow (2.0f, bits - 1.0f);
    const float targetRate = rateParam->getCurrentValue();
    const bool decimate = targetRate < 44000.0f;
    const double holdStep = targetRate / sampleRate;
    const float wow = wowParam->getCurrentValue(), flutter = flutterParam->getCurrentValue();
    const float hiss = hissParam->getCurrentValue() * 0.03f;
    const float crackleAmount = crackleParam->getCurrentValue();
    const float crackleChance = crackleAmount * 30.0f / (float) sampleRate;   // up to 30 clicks a second
    const float driveAmount = driveParam->getCurrentValue();
    const float drive = 1.0f + 3.0f * driveAmount;
    const float tone = toneParam->getCurrentValue();
    const bool toneOn = tone < 0.999f;
    const float toneCoef = coefFor (1.0 / (juce::MathConstants<double>::twoPi * 1000.0 * std::pow (20.0, tone)), sampleRate);
    const float mix = mixParam->getCurrentValue();
    const float out = juce::Decibels::decibelsToGain (outputParam->getCurrentValue(), -24.0f);
    const float crackleFade = 1.0f - coefFor (0.0002, sampleRate);
    const float hissSmooth = coefFor (1.0 / (juce::MathConstants<double>::twoPi * 6000.0), sampleRate);

    const int size = delayLine.getNumSamples(), mask = size - 1;
    const double wowStep = 0.55 / sampleRate, flutterStep = 7.3 / sampleRate;
    const float maxWowSamples = 0.002f * (float) sampleRate, maxFlutterSamples = 0.00025f * (float) sampleRate;
    const float driftStep = 1.0f / (0.3f * (float) sampleRate);

    float* data[2] = { fc.destBuffer->getWritePointer (0, fc.bufferStartSample),
                       chans > 1 ? fc.destBuffer->getWritePointer (1, fc.bufferStartSample) : nullptr };

    for (int i = 0; i < fc.bufferNumSamples; ++i)
    {
        // Tape speed: a slow wow (with some random drift) and a fast flutter around the centre delay
        if (--driftCountdown <= 0)
        {
            driftTarget = random.nextFloat() * 2.0f - 1.0f;
            driftCountdown = (int) ((0.3 + 0.5 * random.nextDouble()) * sampleRate);
        }
        drift += juce::jlimit (-driftStep, driftStep, driftTarget - drift);
        wowPhase += wowStep;
        flutterPhase += flutterStep;
        if (wowPhase >= 1.0) wowPhase -= 1.0;
        if (flutterPhase >= 1.0) flutterPhase -= 1.0;
        const float wobble = wow * maxWowSamples * (0.7f * (float) std::sin (juce::MathConstants<double>::twoPi * wowPhase) + 0.3f * drift)
                           + flutter * maxFlutterSamples * (float) std::sin (juce::MathConstants<double>::twoPi * flutterPhase);
        const float delay = (float) latencySamples + wobble;
        const int whole = (int) std::floor (delay);
        const float frac = delay - (float) whole;

        // Sample-rate reduction: take a new sample only at the lower rate
        bool takeNew = true;
        if (decimate)
        {
            holdPhase += holdStep;
            takeNew = holdPhase >= 1.0;
            if (takeNew) holdPhase -= 1.0;
        }

        const bool click = crackleChance > 0.0f && random.nextFloat() < crackleChance;
        const float clickAmp = click ? (0.05f + 0.25f * random.nextFloat()) * crackleAmount * (random.nextBool() ? 1.0f : -1.0f) : 0.0f;
        const float clickPan = random.nextFloat();

        for (int c = 0; c < chans; ++c)
        {
            float* line = delayLine.getWritePointer (c);
            line[writePos] = data[c][i];

            // 4-point Hermite read of the wobbling tape, plus the dry signal at the centre delay
            auto at = [line, mask, this] (int back) { return line[(writePos - back) & mask]; };
            const float y0 = at (whole - 1), y1 = at (whole), y2 = at (whole + 1), y3 = at (whole + 2);
            const float c1 = 0.5f * (y2 - y0);
            const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
            const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
            float x = ((c3 * frac + c2) * frac + c1) * frac + y1;
            const float dry = at (latencySamples);

            if (driveAmount > 0.0f)
                x += driveAmount * (std::tanh (drive * x) / drive - x);

            if (takeNew) held[c] = x;
            x = held[c];
            if (crush)
                x = std::round (x * steps) / steps;

            // Hiss (white noise tilted up a little) and vinyl clicks, then the tone control
            if (hiss > 0.0f)
            {
                const float n = random.nextFloat() * 2.0f - 1.0f;
                hissState[c] += hissSmooth * (n - hissState[c]);
                x += hiss * (n - 0.5f * hissState[c]);
            }
            crackle[c] = crackle[c] * crackleFade + clickAmp * (c == 0 ? 1.0f - 0.6f * clickPan : 0.4f + 0.6f * clickPan);
            x += crackle[c];

            if (toneOn)
            {
                toneState[c][0] += toneCoef * (x - toneState[c][0]);
                toneState[c][1] += toneCoef * (toneState[c][0] - toneState[c][1]);
                x = toneState[c][1];
            }

            data[c][i] = (dry + mix * (x - dry)) * out;
        }
        writePos = (writePos + 1) & mask;
    }

    for (int c = 0; c < 2; ++c)
    {
        JUCE_UNDENORMALISE (toneState[c][0]);
        JUCE_UNDENORMALISE (toneState[c][1]);
        JUCE_UNDENORMALISE (crackle[c]);
        JUCE_UNDENORMALISE (hissState[c]);
    }
}

//==============================================================================
const char* AutoFilterPlugin::xmlTypeName = "impAutoFilter";

juce::StringArray AutoFilterPlugin::getTypeNames()
{
    return { "Passa-baixa", "Passa-alta", "Passa-banda" };
}

AutoFilterPlugin::AutoFilterPlugin (te::PluginCreationInfo info) : te::Plugin (info)
{
    auto um = getUndoManager();
    typeValue.referTo (state, "type", um, 0.0f);
    cutoffValue.referTo (state, "cutoff", um, 800.0f);
    resonanceValue.referTo (state, "resonance", um, 0.35f);
    depthValue.referTo (state, "depth", um, 0.5f);
    rateValue.referTo (state, "rate", um, 3.0f);   // 1 compasso
    hzValue.referTo (state, "hz", um, 1.0f);
    shapeValue.referTo (state, "shape", um, 0.0f);
    phaseValue.referTo (state, "phase", um, 0.0f);
    envelopeValue.referTo (state, "envelope", um, 0.0f);
    mixValue.referTo (state, "mix", um, 1.0f);

    const auto types = getTypeNames(), rates = TempoLfo::getRateNames(), shapes = TempoLfo::getShapeNames();
    typeParam = addParam ("type", "Tipo", { 0.0f, 2.0f, 1.0f }, [types] (float v) { return types[juce::jlimit (0, 2, juce::roundToInt (v))]; }, parse);
    cutoffParam = addParam ("cutoff", "Corte", { 20.0f, 20000.0f, 0.0f, 0.25f }, hz, parse);
    resonanceParam = addParam ("resonance", juce::String::fromUTF8 ("Ressonância"), { 0.0f, 1.0f }, percent, parse);
    depthParam = addParam ("depth", "Profundidade", { 0.0f, 1.0f }, percent, parse);
    rateParam = addParam ("rate", "Ritmo", { 0.0f, (float) rates.size() - 1.0f, 1.0f }, [rates] (float v) { return rates[juce::jlimit (0, rates.size() - 1, juce::roundToInt (v))]; }, parse);
    hzParam = addParam ("hz", "Velocidade livre", { 0.05f, 20.0f, 0.0f, 0.4f }, hz, parse);
    shapeParam = addParam ("shape", "Forma", { 0.0f, (float) shapes.size() - 1.0f, 1.0f }, [shapes] (float v) { return shapes[juce::jlimit (0, shapes.size() - 1, juce::roundToInt (v))]; }, parse);
    phaseParam = addParam ("phase", "Fase", { 0.0f, 1.0f }, degrees, parse);
    envelopeParam = addParam ("envelope", "Envelope", { -1.0f, 1.0f }, [] (float v)
    {
        const int p = juce::roundToInt (v * 100.0f);
        return (p > 0 ? "+" : "") + juce::String (p) + "%";
    }, parse);
    mixParam = addParam ("mix", "Mistura", { 0.0f, 1.0f }, percent, parse);

    typeParam->attachToCurrentValue (typeValue);
    cutoffParam->attachToCurrentValue (cutoffValue);
    resonanceParam->attachToCurrentValue (resonanceValue);
    depthParam->attachToCurrentValue (depthValue);
    rateParam->attachToCurrentValue (rateValue);
    hzParam->attachToCurrentValue (hzValue);
    shapeParam->attachToCurrentValue (shapeValue);
    phaseParam->attachToCurrentValue (phaseValue);
    envelopeParam->attachToCurrentValue (envelopeValue);
    mixParam->attachToCurrentValue (mixValue);
}

AutoFilterPlugin::~AutoFilterPlugin()
{
    notifyListenersOfDeletion();
    detachAll (*this);
}

void AutoFilterPlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, typeValue, cutoffValue, resonanceValue, depthValue, rateValue,
                                      hzValue, shapeValue, phaseValue, envelopeValue, mixValue);
    updateAll (*this);
}

void AutoFilterPlugin::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
    filter.prepare ({ sampleRate, (juce::uint32) std::max (1, info.blockSizeSamples), 2 });
    lfo.initialise (edit, sampleRate);
    reset();
}

void AutoFilterPlugin::reset()
{
    filter.reset();
    lfo.reset();
    envelope = 0.0f;
}

void AutoFilterPlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr || fc.bufferNumSamples <= 0)
        return;
    SCOPED_REALTIME_CHECK

    const int chans = std::min (2, fc.destBuffer->getNumChannels());
    if (chans <= 0)
        return;

    using FilterType = juce::dsp::StateVariableTPTFilterType;
    static constexpr FilterType types[] = { FilterType::lowpass, FilterType::highpass, FilterType::bandpass };
    const auto type = types[choice (typeParam, 2)];
    if (filter.getType() != type)
        filter.setType (type);
    filter.setResonance (0.5f * std::pow (30.0f, resonanceParam->getCurrentValue()));   // Q 0.5 .. 15

    const auto shape = (TempoLfo::Shape) choice (shapeParam, 5);
    lfo.startBlock (fc, choice (rateParam, TempoLfo::getRateNames().size() - 1), hzParam->getCurrentValue());

    const float cutoff = cutoffParam->getCurrentValue();
    const float swing = depthParam->getCurrentValue() * 3.0f;        // octaves each way
    const float envAmount = envelopeParam->getCurrentValue() * 4.0f;   // octaves at full level
    const double phase = phaseParam->getCurrentValue();
    const float mix = mixParam->getCurrentValue();
    const float envUp = coefFor (0.005, sampleRate), envDown = coefFor (0.12, sampleRate);
    const float maxHz = (float) sampleRate * 0.45f;

    float* data[2] = { fc.destBuffer->getWritePointer (0, fc.bufferStartSample),
                       chans > 1 ? fc.destBuffer->getWritePointer (1, fc.bufferStartSample) : nullptr };
    float hzNow = cutoff;

    for (int i = 0; i < fc.bufferNumSamples; ++i)
    {
        const double pos = lfo.next() + phase;
        const float x = data[1] != nullptr ? std::max (std::abs (data[0][i]), std::abs (data[1][i])) : std::abs (data[0][i]);
        envelope += (x > envelope ? envUp : envDown) * (x - envelope);

        if ((i & 15) == 0)
        {
            const float lfoValue = TempoLfo::shapeValue (shape, pos, (juce::int64) std::floor (pos));
            const float level = juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (envelope, -100.0f) + 48.0f) / 48.0f);
            hzNow = juce::jlimit (20.0f, maxHz, cutoff * std::pow (2.0f, lfoValue * swing + level * envAmount));
            filter.setCutoffFrequency (hzNow);
        }

        for (int c = 0; c < chans; ++c)
        {
            const float dry = data[c][i];
            data[c][i] = dry + mix * (filter.processSample (c, dry) - dry);
        }
    }

    JUCE_UNDENORMALISE (envelope);
    filter.snapToZero();
    shownCutoff = hzNow;
}

//==============================================================================
const char* AutoPanPlugin::xmlTypeName = "impAutoPan";

AutoPanPlugin::AutoPanPlugin (te::PluginCreationInfo info) : te::Plugin (info)
{
    auto um = getUndoManager();
    modeValue.referTo (state, "mode", um, 0.0f);
    depthValue.referTo (state, "depth", um, 0.7f);
    rateValue.referTo (state, "rate", um, 5.0f);   // 1/4
    hzValue.referTo (state, "hz", um, 2.0f);
    shapeValue.referTo (state, "shape", um, 0.0f);
    phaseValue.referTo (state, "phase", um, 0.0f);

    const auto rates = TempoLfo::getRateNames(), shapes = TempoLfo::getShapeNames();
    modeParam = addParam ("mode", "Modo", { 0.0f, 1.0f, 1.0f }, [] (float v) { return v >= 0.5f ? juce::String ("Tremolo") : juce::String ("Pan"); }, parse);
    depthParam = addParam ("depth", "Profundidade", { 0.0f, 1.0f }, percent, parse);
    rateParam = addParam ("rate", "Ritmo", { 0.0f, (float) rates.size() - 1.0f, 1.0f }, [rates] (float v) { return rates[juce::jlimit (0, rates.size() - 1, juce::roundToInt (v))]; }, parse);
    hzParam = addParam ("hz", "Velocidade livre", { 0.05f, 20.0f, 0.0f, 0.4f }, hz, parse);
    shapeParam = addParam ("shape", "Forma", { 0.0f, (float) shapes.size() - 1.0f, 1.0f }, [shapes] (float v) { return shapes[juce::jlimit (0, shapes.size() - 1, juce::roundToInt (v))]; }, parse);
    phaseParam = addParam ("phase", "Fase", { 0.0f, 1.0f }, degrees, parse);

    modeParam->attachToCurrentValue (modeValue);
    depthParam->attachToCurrentValue (depthValue);
    rateParam->attachToCurrentValue (rateValue);
    hzParam->attachToCurrentValue (hzValue);
    shapeParam->attachToCurrentValue (shapeValue);
    phaseParam->attachToCurrentValue (phaseValue);
}

AutoPanPlugin::~AutoPanPlugin()
{
    notifyListenersOfDeletion();
    detachAll (*this);
}

void AutoPanPlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, modeValue, depthValue, rateValue, hzValue, shapeValue, phaseValue);
    updateAll (*this);
}

void AutoPanPlugin::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
    lfo.initialise (edit, sampleRate);
    reset();
}

void AutoPanPlugin::reset()
{
    lfo.reset();
    gains[0] = gains[1] = 1.0f;
}

void AutoPanPlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr || fc.bufferNumSamples <= 0)
        return;
    SCOPED_REALTIME_CHECK

    const int chans = std::min (2, fc.destBuffer->getNumChannels());
    if (chans <= 0)
        return;

    const bool tremolo = choice (modeParam, 1) == 1 || chans == 1;
    const auto shape = (TempoLfo::Shape) choice (shapeParam, 5);
    lfo.startBlock (fc, choice (rateParam, TempoLfo::getRateNames().size() - 1), hzParam->getCurrentValue());
    const float depth = depthParam->getCurrentValue();
    const double phase = phaseParam->getCurrentValue();
    const float smooth = coefFor (0.001, sampleRate);   // no clicks on square and random shapes

    for (int i = 0; i < fc.bufferNumSamples; ++i)
    {
        const double pos = lfo.next() + phase;
        for (int c = 0; c < chans; ++c)
        {
            // Pan: the right side runs half a cycle behind, so one side is loud while the other dips
            const double p = c == 1 && ! tremolo ? pos + 0.5 : pos;
            const float u = 0.5f + 0.5f * TempoLfo::shapeValue (shape, p, (juce::int64) std::floor (p));
            gains[c] += smooth * ((1.0f - depth * u) - gains[c]);
            fc.destBuffer->getWritePointer (c, fc.bufferStartSample)[i] *= gains[c];
        }
    }
}
}
