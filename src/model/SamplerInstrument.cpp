#include "model/SamplerInstrument.h"

namespace imp
{
const char* SamplerInstrument::xmlTypeName = "impSampler";

namespace ids
{
    static const juce::Identifier sound ("sound"), root ("rootNote"), mode ("voiceMode"), loop ("loop"),
                                  attack ("attackMs"), decay ("decayMs"), sustain ("sustain"), release ("releaseMs"),
                                  gain ("gainDb"), tune ("tune"), start ("start"), end ("end"), glide ("glideMs");
}

static juce::String ms (float v)   { return v < 1000.0f ? juce::String (juce::roundToInt (v)) + " ms" : juce::String (v / 1000.0f, 2) + " s"; }
static float parse (const juce::String& s) { return s.getFloatValue(); }

SamplerInstrument::SamplerInstrument (te::PluginCreationInfo info) : te::Plugin (info)
{
    auto um = getUndoManager();
    soundPath.referTo (state, ids::sound, um);
    rootNote.referTo (state, ids::root, um, 60);
    voiceMode.referTo (state, ids::mode, um, (int) VoiceMode::poly);
    loopOn.referTo (state, ids::loop, um, false);
    attackValue.referTo (state, ids::attack, um, 2.0f);
    decayValue.referTo (state, ids::decay, um, 300.0f);
    sustainValue.referTo (state, ids::sustain, um, 1.0f);
    releaseValue.referTo (state, ids::release, um, 150.0f);
    gainValue.referTo (state, ids::gain, um, 0.0f);
    tuneValue.referTo (state, ids::tune, um, 0.0f);
    startValue.referTo (state, ids::start, um, 0.0f);
    endValue.referTo (state, ids::end, um, 1.0f);
    glideValue.referTo (state, ids::glide, um, 0.0f);

    const juce::NormalisableRange<float> timeRange { 0.0f, 5000.0f, 0.0f, 0.3f };
    attackParam  = addParam ("attack", "Attack", timeRange, ms, parse);
    decayParam   = addParam ("decay", "Decay", timeRange, ms, parse);
    sustainParam = addParam ("sustain", "Sustain", { 0.0f, 1.0f }, [] (float v) { return juce::String (juce::roundToInt (v * 100)) + "%"; }, parse);
    releaseParam = addParam ("release", "Release", timeRange, ms, parse);
    gainParam    = addParam ("gain", "Ganho", { -40.0f, 12.0f }, [] (float v) { return juce::String (v, 1) + " dB"; }, parse);
    tuneParam    = addParam ("tune", "Afinar", { -24.0f, 24.0f }, [] (float v) { return juce::String (v, 2) + " st"; }, parse);
    startParam   = addParam ("start", juce::String::fromUTF8 ("Início"), { 0.0f, 1.0f }, [] (float v) { return juce::String (juce::roundToInt (v * 100)) + "%"; }, parse);
    endParam     = addParam ("end", "Fim", { 0.0f, 1.0f }, [] (float v) { return juce::String (juce::roundToInt (v * 100)) + "%"; }, parse);
    glideParam   = addParam ("glide", "Glide", { 0.0f, 1000.0f, 0.0f, 0.4f }, ms, parse);

    attackParam->attachToCurrentValue (attackValue);
    decayParam->attachToCurrentValue (decayValue);
    sustainParam->attachToCurrentValue (sustainValue);
    releaseParam->attachToCurrentValue (releaseValue);
    gainParam->attachToCurrentValue (gainValue);
    tuneParam->attachToCurrentValue (tuneValue);
    startParam->attachToCurrentValue (startValue);
    endParam->attachToCurrentValue (endValue);
    glideParam->attachToCurrentValue (glideValue);

    loadFromPath();
}

SamplerInstrument::~SamplerInstrument()
{
    notifyListenersOfDeletion();
    for (auto p : getAutomatableParameters())
        p->detachFromCurrentValue();
}

void SamplerInstrument::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, soundPath, rootNote, voiceMode, loopOn, attackValue, decayValue, sustainValue,
                                      releaseValue, gainValue, tuneValue, startValue, endValue, glideValue);
    for (auto p : getAutomatableParameters())
        p->updateFromAttachedValue();
    loadFromPath();
}

//==============================================================================
bool SamplerInstrument::loadSound (const juce::File& f, int root)
{
    std::unique_ptr<juce::AudioFormatReader> reader (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (f));
    if (reader == nullptr || reader->lengthInSamples <= 0)
        return false;

    auto s = std::make_shared<Sound>();
    const int n = (int) std::min<juce::int64> (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 60.0));
    s->sampleRate = reader->sampleRate;
    s->audio.setSize (2, n);
    reader->read (&s->audio, 0, n, 0, true, true);
    if (reader->numChannels == 1)
        s->audio.copyFrom (1, 0, s->audio, 0, 0, n);

    {
        const juce::ScopedLock sl (lock);
        sound = s;
        for (auto& v : voices) v.adsr.reset();
    }

    soundPath = f.getFullPathName();
    rootNote = juce::jlimit (0, 127, root);
    return true;
}

void SamplerInstrument::loadFromPath()
{
    juce::File f (soundPath.get());
    if (soundPath.get().isEmpty() || ! f.existsAsFile())
        return;

    if (sound != nullptr)
        return;

    std::unique_ptr<juce::AudioFormatReader> reader (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (f));
    if (reader == nullptr)
        return;

    auto s = std::make_shared<Sound>();
    const int n = (int) std::min<juce::int64> (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 60.0));
    s->sampleRate = reader->sampleRate;
    s->audio.setSize (2, n);
    reader->read (&s->audio, 0, n, 0, true, true);
    if (reader->numChannels == 1)
        s->audio.copyFrom (1, 0, s->audio, 0, 0, n);

    const juce::ScopedLock sl (lock);
    sound = s;
}

juce::File SamplerInstrument::getSoundFile() const   { return soundPath.get().isNotEmpty() ? juce::File (soundPath.get()) : juce::File(); }
bool SamplerInstrument::hasSound() const               { const juce::ScopedLock sl (lock); return sound != nullptr; }

juce::AudioBuffer<float> SamplerInstrument::getWaveformForDisplay (int maxPoints) const
{
    std::shared_ptr<Sound> s;
    { const juce::ScopedLock sl (lock); s = sound; }

    juce::AudioBuffer<float> result (1, std::max (1, maxPoints));
    result.clear();
    if (s == nullptr || s->audio.getNumSamples() == 0)
        return result;

    const int n = s->audio.getNumSamples();
    for (int i = 0; i < maxPoints; ++i)
    {
        const int from = (int) ((juce::int64) n * i / maxPoints);
        const int to = std::max (from + 1, (int) ((juce::int64) n * (i + 1) / maxPoints));
        result.setSample (0, i, std::max (s->audio.getMagnitude (0, from, to - from), s->audio.getMagnitude (1, from, to - from)));
    }
    return result;
}

//==============================================================================
void SamplerInstrument::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
    for (auto& v : voices)
        v.adsr.setSampleRate (sampleRate);
    reset();
}

void SamplerInstrument::reset()
{
    const juce::ScopedLock sl (lock);
    for (auto& v : voices) { v.adsr.reset(); v.note = -1; v.held = false; v.sustained = false; }
    heldNotes.clear();
    bendRatio = 1.0;
    pedalDown = false;
}

void SamplerInstrument::releaseSustained()
{
    for (auto& v : voices)
        if (v.sustained)
        {
            v.sustained = false;
            if (! v.held)
                v.adsr.noteOff();
        }
}

juce::ADSR::Parameters SamplerInstrument::getAdsr() const
{
    return { std::max (0.001f, attackParam->getCurrentValue() / 1000.0f),
             std::max (0.001f, decayParam->getCurrentValue() / 1000.0f),
             sustainParam->getCurrentValue(),
             std::max (0.005f, releaseParam->getCurrentValue() / 1000.0f) };
}

double SamplerInstrument::pitchFor (int note) const
{
    return std::pow (2.0, (note - rootNote.get() + tuneParam->getCurrentValue()) / 12.0);
}

void SamplerInstrument::startNote (int note, float velocity)
{
    const bool mono = voiceMode.get() == (int) VoiceMode::mono;

    if (mono)
    {
        heldNotes.removeAllInstancesOf (note);
        heldNotes.add (note);

        auto& v = voices[0];
        const bool legato = v.isActive() && v.held;
        v.note = note;
        v.held = true;
        v.targetPitch = pitchFor (note);

        if (legato)
        {
            if (glideParam->getCurrentValue() <= 0.0f)
                v.pitch = v.targetPitch;
            return;   // slide (or jump) without restarting the sound: 808 style
        }

        if (! v.isActive() || glideParam->getCurrentValue() <= 0.0f)
            v.pitch = v.targetPitch;
        v.velocity = velocity;
        v.position = 0;
        v.adsr.setParameters (getAdsr());
        v.adsr.reset();
        v.adsr.noteOn();
        return;
    }

    // Poly: a free voice, else the oldest one
    Voice* chosen = nullptr;
    for (auto& v : voices)
        if (! v.isActive()) { chosen = &v; break; }
    if (chosen == nullptr)
    {
        chosen = &voices[0];
        for (auto& v : voices)
            if (v.startedAt < chosen->startedAt) chosen = &v;
    }

    chosen->note = note;
    chosen->held = true;
    chosen->sustained = false;
    chosen->velocity = velocity;
    chosen->position = 0;
    chosen->pitch = chosen->targetPitch = pitchFor (note);
    chosen->startedAt = ++voiceCounter;
    chosen->adsr.setParameters (getAdsr());
    chosen->adsr.reset();
    chosen->adsr.noteOn();
}

void SamplerInstrument::stopNote (int note)
{
    if (voiceMode.get() == (int) VoiceMode::mono)
    {
        heldNotes.removeAllInstancesOf (note);
        auto& v = voices[0];
        if (v.note != note || ! v.held)
            return;

        if (! heldNotes.isEmpty())
        {
            // Back to the last key still held, gliding like a mono synth
            v.note = heldNotes.getLast();
            v.targetPitch = pitchFor (v.note);
            if (glideParam->getCurrentValue() <= 0.0f)
                v.pitch = v.targetPitch;
            return;
        }

        v.held = false;
        if (pedalDown) v.sustained = true;
        else           v.adsr.noteOff();
        return;
    }

    for (auto& v : voices)
        if (v.note == note && v.held)
        {
            v.held = false;
            if (pedalDown) v.sustained = true;
            else           v.adsr.noteOff();
        }
}

void SamplerInstrument::renderVoices (juce::AudioBuffer<float>& out, int start, int num, const Sound& s)
{
    const int len = s.audio.getNumSamples();
    if (len < 2 || num <= 0)
        return;

    const float gain = juce::Decibels::decibelsToGain (gainParam->getCurrentValue());
    const double rateRatio = s.sampleRate / sampleRate;
    const float startFrac = juce::jlimit (0.0f, 1.0f, startParam->getCurrentValue());
    const float endFrac = juce::jlimit (startFrac, 1.0f, endParam->getCurrentValue());
    const double first = startFrac * (len - 1);
    const double last = std::max (first + 1.0, (double) endFrac * (len - 1));
    const bool loop = loopOn.get();
    const float glideMs = glideParam->getCurrentValue();
    const double glideCoef = glideMs > 0.0f ? 1.0 - std::exp (-1.0 / (0.001 * glideMs * sampleRate)) : 1.0;

    const float* srcL = s.audio.getReadPointer (0);
    const float* srcR = s.audio.getReadPointer (1);
    float* dstL = out.getWritePointer (0, start);
    float* dstR = out.getNumChannels() > 1 ? out.getWritePointer (1, start) : nullptr;

    for (auto& v : voices)
    {
        if (! v.isActive())
            continue;

        if (v.position < first)
            v.position = first;

        for (int i = 0; i < num; ++i)
        {
            if (v.position >= last)
            {
                if (loop)
                    v.position = first + std::fmod (v.position - first, last - first);
                else
                {
                    v.adsr.reset();
                    break;
                }
            }

            const int idx = (int) v.position;
            const float frac = (float) (v.position - idx);
            const int next = std::min (idx + 1, len - 1);
            const float env = v.adsr.getNextSample() * v.velocity * gain;
            dstL[i] += (srcL[idx] + (srcL[next] - srcL[idx]) * frac) * env;
            if (dstR != nullptr)
                dstR[i] += (srcR[idx] + (srcR[next] - srcR[idx]) * frac) * env;

            v.pitch += (v.targetPitch - v.pitch) * glideCoef;
            v.position += v.pitch * bendRatio * rateRatio;

            if (! v.adsr.isActive())
                break;
        }
    }
}

void SamplerInstrument::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr)
        return;

    SCOPED_REALTIME_CHECK

    fc.destBuffer->clear (fc.bufferStartSample, fc.bufferNumSamples);

    const juce::ScopedLock sl (lock);
    auto s = sound;

    int pos = 0;
    if (fc.bufferForMidiMessages != nullptr)
    {
        if (fc.bufferForMidiMessages->isAllNotesOff)
        {
            for (auto& v : voices) { v.held = false; v.sustained = false; v.adsr.noteOff(); }
            heldNotes.clear();
            pedalDown = false;
            bendRatio = 1.0;
        }

        for (auto& m : *fc.bufferForMidiMessages)
        {
            const int at = juce::jlimit (0, fc.bufferNumSamples, juce::roundToInt (m.getTimeStamp() * sampleRate));
            if (s != nullptr && at > pos)
                renderVoices (*fc.destBuffer, fc.bufferStartSample + pos, at - pos, *s);
            pos = std::max (pos, at);

            if (m.isNoteOn())
                startNote (m.getNoteNumber(), m.getFloatVelocity());
            else if (m.isNoteOff())
                stopNote (m.getNoteNumber());
            else if (m.isPitchWheel())
                bendRatio = std::pow (2.0, (m.getPitchWheelValue() - 8192) / 8192.0 * bendSemitones / 12.0);
            else if (m.isSustainPedalOn())
                pedalDown = true;
            else if (m.isSustainPedalOff())
            {
                pedalDown = false;
                releaseSustained();
            }
            else if (m.isAllNotesOff() || m.isAllSoundOff())
            {
                for (auto& v : voices) { v.held = false; v.sustained = false; v.adsr.noteOff(); }
                heldNotes.clear();
                pedalDown = false;
            }
        }
    }

    if (s != nullptr && pos < fc.bufferNumSamples)
        renderVoices (*fc.destBuffer, fc.bufferStartSample + pos, fc.bufferNumSamples - pos, *s);
}
}
