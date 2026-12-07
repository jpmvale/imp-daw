#include "model/ImpSynth.h"

namespace imp
{
ImpSynth::ImpSynth (te::PluginCreationInfo info) : te::Plugin (info)
{
    mpe.referTo (state, te::IDs::mpe, nullptr, false);
    resetChannels();
}

void ImpSynth::resetChannels()
{
    for (int c = 0; c < 17; ++c)
    {
        chanBend[c] = 0.0;
        chanPressure[c] = 0.0f;
        chanTimbre[c] = 0.5f;
    }
}

void ImpSynth::initialise (const te::PluginInitialisationInfo& info)
{
    const juce::ScopedLock sl (lock);
    for (auto& v : voices)
    {
        v.amp.setSampleRate (info.sampleRate);
        v.amp.reset();
    }
}

void ImpSynth::reset()
{
    const juce::ScopedLock sl (lock);
    for (auto& v : voices) { v.amp.reset(); v.held = v.sustained = false; }
    heldNotes.clear();
    pedalDown = false;
    bend = 0.0;
    resetChannels();
}

int ImpSynth::getNumActiveVoices() const
{
    int n = 0;
    for (auto& v : voices) n += v.isActive() ? 1 : 0;
    return n;
}

void ImpSynth::allNotesOff()
{
    for (auto& v : voices) { v.held = v.sustained = false; v.amp.noteOff(); }
    heldNotes.clear();
    pedalDown = false;
}

void ImpSynth::releaseSustained()
{
    for (auto& v : voices)
        if (v.sustained)
        {
            v.sustained = false;
            v.amp.noteOff();
        }
}

void ImpSynth::glideTo (Voice& v, int note)
{
    // The glide takes the glide time whatever the interval
    v.target = note;
    const double samples = getGlideMs() * 0.001 * sampleRate;
    if (samples < 1.0)
        v.semis = v.target;
    v.glideStep = std::abs (v.target - v.semis) / std::max (1.0, samples);
}

void ImpSynth::startNote (int note, float velocity, int channel)
{
    if (isMono())
    {
        heldNotes.removeAllInstancesOf (note);
        heldNotes.add (note);
        auto& v = voices[0];
        const bool legato = v.isActive() && v.held;
        v.note = note;
        v.channel = channel;
        v.held = true;
        v.sustained = false;
        if (! v.isActive())
            v.semis = note;   // nothing to glide from
        glideTo (v, note);
        if (legato)
            return;   // slide without restarting the envelope
        v.velocity = velocity;
        v.amp.setParameters (getAmpEnvelope());
        v.amp.reset();
        v.amp.noteOn();
        voiceStarted (0);
        return;
    }

    // Poly: a free voice, else the same key ringing, else the oldest
    int chosen = -1;
    for (int i = 0; i < maxVoices && chosen < 0; ++i)
        if (! voices[i].isActive()) chosen = i;
    for (int i = 0; i < maxVoices && chosen < 0; ++i)
        if (voices[i].note == note && voices[i].channel == channel && ! voices[i].held) chosen = i;
    if (chosen < 0)
    {
        chosen = 0;
        for (int i = 1; i < maxVoices; ++i)
            if (voices[i].startedAt < voices[chosen].startedAt) chosen = i;
    }

    auto& v = voices[chosen];
    v.note = note;
    v.channel = channel;
    v.held = true;
    v.sustained = false;
    v.velocity = velocity;
    v.semis = v.target = note;
    v.startedAt = ++voiceCounter;
    v.amp.setParameters (getAmpEnvelope());
    v.amp.reset();
    v.amp.noteOn();
    voiceStarted (chosen);
}

void ImpSynth::stopNote (int note, int channel)
{
    // Without MPE the channel doesn't matter (keyboards on any channel play the synth)
    const bool matchChannel = mpeOn;
    if (isMono())
    {
        heldNotes.removeAllInstancesOf (note);
        auto& v = voices[0];
        if (v.note != note || ! v.held)
            return;
        if (! heldNotes.isEmpty())
        {
            v.note = heldNotes.getLast();   // back to the key still down
            glideTo (v, v.note);
            return;
        }
        v.held = false;
        if (pedalDown) v.sustained = true;
        else           v.amp.noteOff();
        return;
    }

    for (auto& v : voices)
        if (v.note == note && v.held && (! matchChannel || v.channel == channel))
        {
            v.held = false;
            if (pedalDown) v.sustained = true;
            else           v.amp.noteOff();
        }
}

void ImpSynth::render (juce::AudioBuffer<float>& out, int start, int num)
{
    if (num <= 0)
        return;
    float* l = out.getWritePointer (0, start);
    float* r = out.getNumChannels() > 1 ? out.getWritePointer (1, start) : nullptr;
    // A mono destination still gets the right channel's half
    juce::HeapBlock<float> scratch;
    if (r == nullptr)
    {
        scratch.calloc ((size_t) num);
        r = scratch.get();
    }
    for (int i = 0; i < maxVoices; ++i)
        if (voices[i].isActive())
            renderVoice (i, l, r, num);
    renderEnd (l, r, num);
    if (scratch != nullptr)
    {
        juce::FloatVectorOperations::add (l, scratch.get(), num);
        juce::FloatVectorOperations::multiply (l, 0.5f, num);
    }
}

void ImpSynth::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr)
        return;

    SCOPED_REALTIME_CHECK

    fc.destBuffer->clear (fc.bufferStartSample, fc.bufferNumSamples);
    const juce::ScopedLock sl (lock);

    mpeOn = mpe.get();
    prepareBlock();

    int pos = 0;
    if (fc.bufferForMidiMessages != nullptr)
    {
        if (fc.bufferForMidiMessages->isAllNotesOff)
        {
            allNotesOff();
            bend = 0.0;
            resetChannels();
        }

        for (auto& m : *fc.bufferForMidiMessages)
        {
            const int at = juce::jlimit (0, fc.bufferNumSamples, juce::roundToInt (m.getTimeStamp() * sampleRate));
            if (at > pos)
                render (*fc.destBuffer, fc.bufferStartSample + pos, at - pos);
            pos = std::max (pos, at);

            const int ch = juce::jlimit (1, 16, m.getChannel());
            const bool member = mpeOn && ch != 1;   // MPE lower zone: 1 is the master channel
            if (m.isNoteOn())
                startNote (m.getNoteNumber(), m.getFloatVelocity(), ch);
            else if (m.isNoteOff())
                stopNote (m.getNoteNumber(), ch);
            else if (m.isPitchWheel())
            {
                if (member) chanBend[ch] = (m.getPitchWheelValue() - 8192) / 8192.0 * mpeBendSemitones;
                else        bend = (m.getPitchWheelValue() - 8192) / 8192.0 * bendSemitones;
            }
            else if (m.isChannelPressure())
                chanPressure[ch] = (float) m.getChannelPressureValue() / 127.0f;
            else if (m.isController() && m.getControllerNumber() == 74)
                chanTimbre[ch] = (float) m.getControllerValue() / 127.0f;
            else if (m.isSustainPedalOn())
                pedalDown = true;
            else if (m.isSustainPedalOff())
            {
                pedalDown = false;
                releaseSustained();
            }
            else if (m.isAllNotesOff() || m.isAllSoundOff())
                allNotesOff();
        }
    }

    if (pos < fc.bufferNumSamples)
        render (*fc.destBuffer, fc.bufferStartSample + pos, fc.bufferNumSamples - pos);
}
}
