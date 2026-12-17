#include "model/SamplerInstrument.h"
#include "model/ProjectFiles.h"
#include "model/InstrumentLibrary.h"
#include "model/Language.h"

namespace imp
{
const char* SamplerInstrument::xmlTypeName = "impSampler";

namespace ids
{
    static const juce::Identifier sound ("sound"), instrument ("instrument"), root ("rootNote"), mode ("voiceMode"), loop ("loop"),
                                  attack ("attackMs"), decay ("decayMs"), sustain ("sustain"), release ("releaseMs"),
                                  gain ("gainDb"), tune ("tune"), start ("start"), end ("end"), glide ("glideMs");
}

static juce::String ms (float v)   { return v < 1000.0f ? juce::String (juce::roundToInt (v)) + " ms" : juce::String (v / 1000.0f, 2) + " s"; }
static float parse (const juce::String& s) { return s.getFloatValue(); }

SamplerInstrument::SamplerInstrument (te::PluginCreationInfo info) : te::Plugin (info)
{
    auto um = getUndoManager();
    soundPath.referTo (state, ids::sound, um);
    instrumentId.referTo (state, ids::instrument, um);
    rootNote.referTo (state, ids::root, um, 60);
    voiceMode.referTo (state, ids::mode, um, (int) VoiceMode::poly);
    loopOn.referTo (state, ids::loop, um, false);
    attackValue.referTo (state, ids::attack, um, 2.0f);
    decayValue.referTo (state, ids::decay, um, 300.0f);
    sustainValue.referTo (state, ids::sustain, um, 1.0f);
    releaseValue.referTo (state, ids::release, um, 150.0f);
    gainValue.referTo (state, ids::gain, um, 0.0f);
    mpe.referTo (state, te::IDs::mpe, nullptr, false);
    resetChannels();
    tuneValue.referTo (state, ids::tune, um, 0.0f);
    startValue.referTo (state, ids::start, um, 0.0f);
    endValue.referTo (state, ids::end, um, 1.0f);
    glideValue.referTo (state, ids::glide, um, 0.0f);

    const juce::NormalisableRange<float> timeRange { 0.0f, 5000.0f, 0.0f, 0.3f };
    attackParam  = addParam ("attack", "Attack", timeRange, ms, parse);
    decayParam   = addParam ("decay", "Decay", timeRange, ms, parse);
    sustainParam = addParam ("sustain", "Sustain", { 0.0f, 1.0f }, [] (float v) { return juce::String (juce::roundToInt (v * 100)) + "%"; }, parse);
    releaseParam = addParam ("release", "Release", timeRange, ms, parse);
    gainParam    = addParam ("gain", "Ganho"_t, { -40.0f, 12.0f }, [] (float v) { return juce::String (v, 1) + " dB"; }, parse);
    tuneParam    = addParam ("tune", "Afinar"_t, { -24.0f, 24.0f }, [] (float v) { return juce::String (v, 2) + " st"; }, parse);
    startParam   = addParam ("start", "Início"_t, { 0.0f, 1.0f }, [] (float v) { return juce::String (juce::roundToInt (v * 100)) + "%"; }, parse);
    endParam     = addParam ("end", "Fim"_t, { 0.0f, 1.0f }, [] (float v) { return juce::String (juce::roundToInt (v * 100)) + "%"; }, parse);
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
    te::copyPropertiesToCachedValues (v, soundPath, instrumentId, rootNote, voiceMode, loopOn, attackValue, decayValue, sustainValue,
                                      releaseValue, gainValue, tuneValue, startValue, endValue, glideValue);
    for (auto p : getAutomatableParameters())
        p->updateFromAttachedValue();
    loadFromPath();
}

//==============================================================================
std::shared_ptr<SamplerInstrument::Sound> SamplerInstrument::readSound (const juce::File& f) const
{
    auto readZone = [this] (const juce::File& file, Zone& z)
    {
        std::unique_ptr<juce::AudioFormatReader> reader (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (file));
        if (reader == nullptr || reader->lengthInSamples <= 0)
            return false;
        const int n = (int) std::min<juce::int64> (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 60.0));
        z.sampleRate = reader->sampleRate;
        z.audio.setSize (2, n);
        reader->read (&z.audio, 0, n, 0, true, true);
        if (reader->numChannels == 1)
            z.audio.copyFrom (1, 0, z.audio, 0, 0, n);
        return true;
    };

    auto s = std::make_shared<Sound>();
    if (f.hasFileExtension ("xml"))
    {
        auto xml = juce::parseXML (f);
        if (xml == nullptr || ! xml->hasTagName ("IMPINSTRUMENT"))
            return nullptr;
        s->multi = true;
        s->name = xml->getStringAttribute ("name");
        s->velocityTone = xml->getBoolAttribute ("velocityTone");
        for (auto* e : xml->getChildWithTagNameIterator ("ZONE"))
        {
            Zone z;
            if (! readZone (f.getSiblingFile (e->getStringAttribute ("file")), z))
                return nullptr;
            z.root = e->getIntAttribute ("root", 60);
            z.low = e->getIntAttribute ("low", 0);
            z.high = e->getIntAttribute ("high", 127);
            z.loopStart = e->getIntAttribute ("loopStart", -1);
            z.loopEnd = e->getIntAttribute ("loopEnd", -1);
            s->zones.push_back (std::move (z));
        }
        if (s->zones.empty())
            return nullptr;
        return s;
    }

    Zone z;
    if (! readZone (f, z))
        return nullptr;
    s->name = f.getFileNameWithoutExtension();
    s->zones.push_back (std::move (z));
    return s;
}

bool SamplerInstrument::loadSound (const juce::File& f, int root)
{
    auto s = readSound (f);
    if (s == nullptr)
        return false;

    {
        const juce::ScopedLock sl (lock);
        sound = s;
        for (auto& v : voices) v.adsr.reset();
    }

    soundPath = f.getFullPathName();
    if (s->multi)
    {
        // The instrument's own envelope (a piano doesn't fade in, strings do)
        if (auto xml = juce::parseXML (f))
        {
            attackParam->setParameter ((float) xml->getDoubleAttribute ("attack", 2.0), juce::sendNotification);
            releaseParam->setParameter ((float) xml->getDoubleAttribute ("release", 150.0), juce::sendNotification);
            sustainParam->setParameter (1.0f, juce::sendNotification);
        }
        loopOn = false;
        startParam->setParameter (0.0f, juce::sendNotification);
        endParam->setParameter (1.0f, juce::sendNotification);
        // Remember which built-in instrument it is, so the project opens on another computer
        instrumentId = f.getParentDirectory().getParentDirectory() == InstrumentLibrary::getDefaultDirectory()
                         ? f.getParentDirectory().getFileName() : juce::String();
    }
    else
    {
        instrumentId = juce::String();
        rootNote = juce::jlimit (0, 127, root);
    }
    return true;
}

bool SamplerInstrument::loadInstrument (const juce::String& id)
{
    auto f = InstrumentLibrary::getOrCreate (id);
    if (! f.existsAsFile() || ! loadSound (f))
        return false;
    instrumentId = id;
    return true;
}

void SamplerInstrument::loadFromPath()
{
    if (sound != nullptr)
        return;

    juce::File f (juce::File::isAbsolutePath (soundPath.get()) ? juce::File (soundPath.get()) : juce::File());
    if (f != juce::File() && ! f.existsAsFile())
        if (auto moved = ProjectFiles::findMoved (edit, f); moved.existsAsFile())
            f = moved;   // the project was moved with its sounds
    if ((soundPath.get().isEmpty() || ! f.existsAsFile()) && instrumentId.get().isNotEmpty())
    {
        f = InstrumentLibrary::getOrCreate (instrumentId.get());   // made on this computer if needed
        if (f.existsAsFile())
            soundPath = f.getFullPathName();
    }
    if (! f.existsAsFile())
        return;

    if (auto s = readSound (f))
    {
        const juce::ScopedLock sl (lock);
        sound = s;
    }
}

juce::File SamplerInstrument::getSoundFile() const   { return soundPath.get().isNotEmpty() ? juce::File (soundPath.get()) : juce::File(); }
bool SamplerInstrument::hasSound() const               { const juce::ScopedLock sl (lock); return sound != nullptr; }
bool SamplerInstrument::isInstrument() const           { const juce::ScopedLock sl (lock); return sound != nullptr && sound->multi; }
juce::String SamplerInstrument::getInstrumentName() const { const juce::ScopedLock sl (lock); return sound != nullptr ? sound->name : juce::String(); }

juce::AudioBuffer<float> SamplerInstrument::getWaveformForDisplay (int maxPoints) const
{
    std::shared_ptr<Sound> s;
    { const juce::ScopedLock sl (lock); s = sound; }

    juce::AudioBuffer<float> result (1, std::max (1, maxPoints));
    result.clear();
    if (s == nullptr || s->zones.empty())
        return result;

    const auto& audio = s->zones[(size_t) zoneFor (*s, 60)].audio;
    const int n = audio.getNumSamples();
    if (n == 0)
        return result;
    for (int i = 0; i < maxPoints; ++i)
    {
        const int from = (int) ((juce::int64) n * i / maxPoints);
        const int to = std::max (from + 1, (int) ((juce::int64) n * (i + 1) / maxPoints));
        result.setSample (0, i, std::max (audio.getMagnitude (0, from, to - from), audio.getMagnitude (1, from, to - from)));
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
    resetChannels();
}

void SamplerInstrument::resetChannels()
{
    for (int c = 0; c < 17; ++c) { chanBendRatio[c] = 1.0; chanPressure[c] = 0.0f; }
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

int SamplerInstrument::zoneFor (const Sound& s, int note) const
{
    if (! s.multi)
        return 0;
    int best = 0, bestDist = 1000;
    for (size_t i = 0; i < s.zones.size(); ++i)
    {
        const auto& z = s.zones[i];
        if (note >= z.low && note <= z.high)
            return (int) i;
        const int dist = std::abs (note - z.root);
        if (dist < bestDist) { bestDist = dist; best = (int) i; }
    }
    return best;
}

double SamplerInstrument::pitchFor (int note, int zone) const
{
    int root = rootNote.get();
    if (sound != nullptr && sound->multi && zone < (int) sound->zones.size())
        root = sound->zones[(size_t) zone].root;
    return std::pow (2.0, (note - root + tuneParam->getCurrentValue()) / 12.0);
}

void SamplerInstrument::startNote (int note, float velocity, int channel)
{
    const bool mono = voiceMode.get() == (int) VoiceMode::mono;
    const int zone = sound != nullptr ? zoneFor (*sound, note) : 0;
    float toneCoef = 1.0f;
    if (sound != nullptr && sound->velocityTone)
    {
        const double cutoff = 1200.0 * std::pow (2.0, velocity * 4.0);
        toneCoef = cutoff >= 16000.0 ? 1.0f : (float) (1.0 - std::exp (-juce::MathConstants<double>::twoPi * cutoff / sampleRate));
    }

    if (mono)
    {
        heldNotes.removeAllInstancesOf (note);
        heldNotes.add (note);

        auto& v = voices[0];
        const bool legato = v.isActive() && v.held;
        v.note = note;
        v.channel = channel;
        v.held = true;
        if (! legato)
            v.zone = zone;
        v.targetPitch = pitchFor (note, v.zone);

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
        v.toneCoef = toneCoef;
        v.lpL = v.lpR = 0.0f;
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
    chosen->channel = channel;
    chosen->held = true;
    chosen->sustained = false;
    chosen->velocity = velocity;
    chosen->position = 0;
    chosen->zone = zone;
    chosen->toneCoef = toneCoef;
    chosen->lpL = chosen->lpR = 0.0f;
    chosen->pitch = chosen->targetPitch = pitchFor (note, zone);
    chosen->startedAt = ++voiceCounter;
    chosen->adsr.setParameters (getAdsr());
    chosen->adsr.reset();
    chosen->adsr.noteOn();
}

void SamplerInstrument::stopNote (int note, int channel)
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
            v.targetPitch = pitchFor (v.note, v.zone);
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
        if (v.note == note && v.held && (! mpeOn || v.channel == channel))
        {
            v.held = false;
            if (pedalDown) v.sustained = true;
            else           v.adsr.noteOff();
        }
}

void SamplerInstrument::renderVoices (juce::AudioBuffer<float>& out, int start, int num, const Sound& s)
{
    if (num <= 0 || s.zones.empty())
        return;

    const float gain = juce::Decibels::decibelsToGain (gainParam->getCurrentValue());
    const float startFrac = juce::jlimit (0.0f, 1.0f, startParam->getCurrentValue());
    const float endFrac = juce::jlimit (startFrac, 1.0f, endParam->getCurrentValue());
    const float glideMs = glideParam->getCurrentValue();
    const double glideCoef = glideMs > 0.0f ? 1.0 - std::exp (-1.0 / (0.001 * glideMs * sampleRate)) : 1.0;

    float* dstL = out.getWritePointer (0, start);
    float* dstR = out.getNumChannels() > 1 ? out.getWritePointer (1, start) : nullptr;

    for (auto& v : voices)
    {
        if (! v.isActive())
            continue;

        const auto& z = s.zones[(size_t) juce::jlimit (0, (int) s.zones.size() - 1, v.zone)];
        const int len = z.audio.getNumSamples();
        if (len < 2) { v.adsr.reset(); continue; }

        // A plain sound uses the start/end/loop knobs; an instrument zone its own loop
        double first = 0.0, last = len - 1.0;
        bool loop = false;
        if (s.multi)
        {
            if (z.loopStart >= 0 && z.loopEnd > z.loopStart + 1 && z.loopEnd < len)
            {
                loop = true;
                last = z.loopEnd;
            }
        }
        else
        {
            first = startFrac * (len - 1);
            last = std::max (first + 1.0, (double) endFrac * (len - 1));
            loop = loopOn.get();
        }
        const double loopFrom = s.multi ? (double) z.loopStart : first;
        const double rateRatio = z.sampleRate / sampleRate * (mpeOn ? chanBendRatio[v.channel] : 1.0);
        const float pressGain = mpeOn ? 1.0f + 0.35f * chanPressure[v.channel] : 1.0f;

        const float* srcL = z.audio.getReadPointer (0);
        const float* srcR = z.audio.getReadPointer (1);

        if (v.position < first)
            v.position = first;

        for (int i = 0; i < num; ++i)
        {
            if (v.position >= last)
            {
                if (loop)
                    v.position = loopFrom + std::fmod (v.position - loopFrom, last - loopFrom);
                else
                {
                    v.adsr.reset();
                    break;
                }
            }

            const int idx = (int) v.position;
            const float frac = (float) (v.position - idx);
            const int next = std::min (idx + 1, len - 1);
            const float env = v.adsr.getNextSample() * v.velocity * gain * pressGain;
            float l = srcL[idx] + (srcL[next] - srcL[idx]) * frac;
            float r = srcR[idx] + (srcR[next] - srcR[idx]) * frac;
            if (v.toneCoef < 1.0f)
            {
                v.lpL += (l - v.lpL) * v.toneCoef; l = v.lpL;
                v.lpR += (r - v.lpR) * v.toneCoef; r = v.lpR;
            }
            dstL[i] += l * env;
            if (dstR != nullptr)
                dstR[i] += r * env;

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
    mpeOn = mpe.get();

    int pos = 0;
    if (fc.bufferForMidiMessages != nullptr)
    {
        if (fc.bufferForMidiMessages->isAllNotesOff)
        {
            for (auto& v : voices) { v.held = false; v.sustained = false; v.adsr.noteOff(); }
            heldNotes.clear();
            pedalDown = false;
            bendRatio = 1.0;
            resetChannels();
        }

        for (auto& m : *fc.bufferForMidiMessages)
        {
            const int at = juce::jlimit (0, fc.bufferNumSamples, juce::roundToInt (m.getTimeStamp() * sampleRate));
            if (s != nullptr && at > pos)
                renderVoices (*fc.destBuffer, fc.bufferStartSample + pos, at - pos, *s);
            pos = std::max (pos, at);

            const int ch = juce::jlimit (1, 16, m.getChannel());
            if (m.isNoteOn())
                startNote (m.getNoteNumber(), m.getFloatVelocity(), ch);
            else if (m.isNoteOff())
                stopNote (m.getNoteNumber(), ch);
            else if (m.isPitchWheel() && mpeOn && ch != 1)
                chanBendRatio[ch] = std::pow (2.0, (m.getPitchWheelValue() - 8192) / 8192.0 * 48.0 / 12.0);
            else if (m.isPitchWheel())
                bendRatio = std::pow (2.0, (m.getPitchWheelValue() - 8192) / 8192.0 * bendSemitones / 12.0);
            else if (m.isChannelPressure())
                chanPressure[ch] = (float) m.getChannelPressureValue() / 127.0f;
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
