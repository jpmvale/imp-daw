#include "model/MidiEffects.h"

namespace imp
{
//==============================================================================
void MidiScheduler::flush (te::MidiMessageArray& out, double blockSeconds, double offset)
{
    size_t keep = 0;
    for (size_t i = 0; i < events.size(); ++i)
    {
        auto& e = events[i];
        if (e.time < blockSeconds)
        {
            out.addMidiMessage (e.message, std::max (0.0, e.time) + offset, te::MPESourceID {});
        }
        else
        {
            e.time -= blockSeconds;
            if (keep != i) events[keep] = e;
            ++keep;
        }
    }
    events.resize (keep);
}

namespace
{
    /** Note on/off messages of a block, taken out of the buffer (fixed size, no allocation). */
    struct NoteEvents
    {
        struct E { double time; juce::MidiMessage m; };
        std::array<E, 256> items;
        int size = 0;

        void takeFrom (te::MidiMessageArray& midi, double offset)
        {
            size = 0;
            for (auto& m : midi)
                if ((m.isNoteOnOrOff()) && size < (int) items.size())
                    items[(size_t) size++] = { m.getTimeStamp() - offset, m };

            midi.removeIf ([] (const te::MidiMessageWithSource& m) { return m.isNoteOnOrOff(); });
            std::stable_sort (items.begin(), items.begin() + size, [] (const E& a, const E& b) { return a.time < b.time; });
        }
    };

    juce::String indexName (const juce::StringArray& names, float v)
    {
        return names[juce::jlimit (0, names.size() - 1, juce::roundToInt (v))];
    }

    float indexFromName (const juce::StringArray& names, const juce::String& s)
    {
        auto i = names.indexOf (s);
        return (float) (i >= 0 ? i : s.getIntValue());
    }
}

//==============================================================================
const char* ArpeggiatorPlugin::xmlTypeName = "impArp";

juce::StringArray ArpeggiatorPlugin::getRateNames()  { return { "1/4", "1/8", "1/8 tercina", "1/16", "1/16 tercina", "1/32" }; }
juce::StringArray ArpeggiatorPlugin::getModeNames()  { return { "Sobe", "Desce", "Sobe e desce", juce::String::fromUTF8 ("Aleatório"), "Ordem tocada" }; }

double ArpeggiatorPlugin::getRateBeats (int i)
{
    static const double beats[] = { 1.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 };
    return beats[juce::jlimit (0, 5, i)];
}

ArpeggiatorPlugin::ArpeggiatorPlugin (te::PluginCreationInfo info) : te::Plugin (info)
{
    auto um = getUndoManager();
    rateValue.referTo (state, "rate", um, 3.0f);
    modeValue.referTo (state, "mode", um, 0.0f);
    octavesValue.referTo (state, "octaves", um, 1.0f);
    gateValue.referTo (state, "gate", um, 80.0f);

    const auto rates = getRateNames(), modes = getModeNames();
    rateParam = addParam ("rate", "Velocidade", { 0.0f, 5.0f, 1.0f },
                          [rates] (float v) { return indexName (rates, v); }, [rates] (const juce::String& s) { return indexFromName (rates, s); });
    modeParam = addParam ("mode", "Modo", { 0.0f, (float) numModes - 1.0f, 1.0f },
                          [modes] (float v) { return indexName (modes, v); }, [modes] (const juce::String& s) { return indexFromName (modes, s); });
    octavesParam = addParam ("octaves", "Oitavas", { 1.0f, 4.0f, 1.0f },
                             [] (float v) { return juce::String (juce::roundToInt (v)); }, [] (const juce::String& s) { return s.getFloatValue(); });
    gateParam = addParam ("gate", "Gate", { 10.0f, 100.0f },
                          [] (float v) { return juce::String (juce::roundToInt (v)) + " %"; }, [] (const juce::String& s) { return s.getFloatValue(); });

    rateParam->attachToCurrentValue (rateValue);
    modeParam->attachToCurrentValue (modeValue);
    octavesParam->attachToCurrentValue (octavesValue);
    gateParam->attachToCurrentValue (gateValue);

    held.reserve (128);
    pattern.reserve (128 * 4 * 2);
}

ArpeggiatorPlugin::~ArpeggiatorPlugin()
{
    notifyListenersOfDeletion();
    for (auto p : getAutomatableParameters())
        p->detachFromCurrentValue();
}

void ArpeggiatorPlugin::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
    tempoPosition = std::make_unique<te::tempo::Sequence::Position> (te::createPosition (edit.tempoSequence));
    reset();
}

void ArpeggiatorPlugin::reset()
{
    held.clear();
    pattern.clear();
    sounding = -1;
    step = 0;
    lastTrigger = -1.0e9;
    pendingStart = -1.0;
    wasPlaying = false;
}

void ArpeggiatorPlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, rateValue, modeValue, octavesValue, gateValue);
    for (auto p : getAutomatableParameters())
        p->updateFromAttachedValue();
}

void ArpeggiatorPlugin::buildPattern()
{
    pattern.clear();
    if (held.empty())
        return;

    // held is kept in the order the keys were pressed
    std::array<int, 128> notes {};
    int n = 0;
    for (auto& h : held)
        notes[(size_t) n++] = h.note;

    const int mode = juce::roundToInt (modeParam->getCurrentValue());
    if (mode != asPlayed)
        std::sort (notes.begin(), notes.begin() + n);

    const int octaves = juce::jlimit (1, 4, juce::roundToInt (octavesParam->getCurrentValue()));
    for (int o = 0; o < octaves; ++o)
        for (int i = 0; i < n; ++i)
            if (notes[(size_t) i] + 12 * o < 128)
                pattern.push_back (notes[(size_t) i] + 12 * o);

    if (mode == down)
        std::reverse (pattern.begin(), pattern.end());
    else if (mode == upDown && pattern.size() > 2)
        for (int i = (int) pattern.size() - 2; i > 0; --i)
            pattern.push_back (pattern[(size_t) i]);
}

int ArpeggiatorPlugin::nextNote()
{
    if (pattern.empty())
        return -1;

    if (juce::roundToInt (modeParam->getCurrentValue()) == random)
        return pattern[(size_t) rng.nextInt ((int) pattern.size())];

    return pattern[(size_t) (step++ % (int) pattern.size())];
}

void ArpeggiatorPlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.bufferForMidiMessages == nullptr || sampleRate <= 0.0 || tempoPosition == nullptr)
        return;

    auto& midi = *fc.bufferForMidiMessages;
    const double blockSeconds = fc.bufferNumSamples / sampleRate;
    const double offset = fc.midiBufferOffset;

    tempoPosition->set (fc.editTime.getStart());
    const double secondsPerBeat = 60.0 / std::max (20.0, tempoPosition->getTempo());

    auto emit = [&] (double atBeat, const juce::MidiMessage& m, double b0)
    {
        const double t = juce::jlimit (0.0, std::max (0.0, blockSeconds - 1.0 / sampleRate), (atBeat - b0) * secondsPerBeat);
        midi.addMidiMessage (m, t + offset, te::MPESourceID {});
    };

    // Follow the song while it plays (and jump with it when it loops or seeks)
    if (fc.isPlaying)
    {
        const double songBeat = tempoPosition->getBeats().inBeats();
        if (! wasPlaying || std::abs (songBeat - beat) > 0.01)
        {
            beat = songBeat;
            lastTrigger = -1.0e9;
        }
    }
    wasPlaying = fc.isPlaying;

    const double b0 = beat;
    const double b1 = beat + blockSeconds / secondsPerBeat;
    const double rate = getRateBeats (juce::roundToInt (rateParam->getCurrentValue()));
    const double gate = juce::jlimit (0.1, 1.0, gateParam->getCurrentValue() / 100.0);

    NoteEvents input;
    input.takeFrom (midi, offset);

    if (midi.isAllNotesOff)
    {
        held.clear();
        pattern.clear();
        pendingStart = -1.0;
        if (sounding >= 0)
            emit (b0, juce::MidiMessage::noteOff (channel, sounding), b0);
        sounding = -1;
    }

    auto trigger = [&] (double at)
    {
        if (sounding >= 0)
            emit (at, juce::MidiMessage::noteOff (channel, sounding), b0);
        sounding = nextNote();
        if (sounding >= 0)
        {
            emit (at, juce::MidiMessage::noteOn (channel, sounding, velocity), b0);
            offBeat = at + rate * gate;
        }
        lastTrigger = at;
    };

    // Runs the grid (steps and note-offs) up to a point in the block
    double nextStep = std::ceil (b0 / rate - 1.0e-9) * rate;
    auto runUntil = [&] (double until)
    {
        for (;;)
        {
            const bool offDue = sounding >= 0 && offBeat < until && offBeat <= nextStep;
            const bool startDue = pendingStart >= 0.0 && pendingStart < until && pendingStart < nextStep;
            if (offDue && (! startDue || offBeat <= pendingStart))
            {
                emit (offBeat, juce::MidiMessage::noteOff (channel, sounding), b0);
                sounding = -1;
                continue;
            }
            if (startDue)
            {
                const double start = pendingStart;
                pendingStart = -1.0;
                if (! pattern.empty())
                    trigger (start);
                continue;
            }
            if (nextStep >= until)
                break;
            if (! pattern.empty() && (pendingStart >= 0.0 || nextStep - lastTrigger > rate * 0.5))
            {
                pendingStart = -1.0;   // a grid step arrived first: the chord starts on it
                trigger (nextStep);
            }
            nextStep += rate;
        }
    };

    for (int i = 0; i < input.size; ++i)
    {
        auto& e = input.items[(size_t) i];
        const double at = b0 + juce::jmax (0.0, e.time) / secondsPerBeat;
        runUntil (at);

        const int note = e.m.getNoteNumber();
        if (e.m.isNoteOn())
        {
            const bool wasEmpty = held.empty();
            channel = e.m.getChannel();
            velocity = e.m.getFloatVelocity();
            held.erase (std::remove_if (held.begin(), held.end(), [note] (const Held& h) { return h.note == note; }), held.end());
            if (held.size() < held.capacity())
                held.push_back ({ note, velocity, orderCounter++ });
            buildPattern();

            if (wasEmpty)
            {
                // Start almost right away (other keys of the chord can still join), then follow the grid
                step = 0;
                pendingStart = at + chordWindowSeconds / secondsPerBeat;
            }
        }
        else
        {
            held.erase (std::remove_if (held.begin(), held.end(), [note] (const Held& h) { return h.note == note; }), held.end());
            buildPattern();
            if (held.empty())
                pendingStart = -1.0;
            if (held.empty() && sounding >= 0)
            {
                emit (at, juce::MidiMessage::noteOff (channel, sounding), b0);
                sounding = -1;
            }
        }
    }

    runUntil (b1);
    beat = b1;
    midi.sortByTimestamp();
}

//==============================================================================
const char* ChordPlugin::xmlTypeName = "impChord";

juce::StringArray ChordPlugin::getTypeNames()
{
    return { juce::String::fromUTF8 ("Na escala (tríade)"), juce::String::fromUTF8 ("Na escala (com 7ª)"), "Maior", "Menor",
             juce::String::fromUTF8 ("Com 7ª (dominante)"), juce::String::fromUTF8 ("Maior com 7ª"), juce::String::fromUTF8 ("Menor com 7ª"),
             "Sus2", "Sus4", juce::String::fromUTF8 ("Power (5ª)") };
}

juce::StringArray ChordPlugin::getKeyNames()
{
    return { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
}

int ChordPlugin::fillChord (int note, int type, int key, bool minorScale, int* out)
{
    int count = 0;
    auto add = [&] (int n) { if (juce::isPositiveAndBelow (n, 128) && count < maxChordNotes) out[count++] = n; };

    if (type == inKeyTriad || type == inKeySeventh)
    {
        static const int majorScale[] = { 0, 2, 4, 5, 7, 9, 11 };
        static const int minorScaleNotes[] = { 0, 2, 3, 5, 7, 8, 10 };
        auto scale = minorScale ? minorScaleNotes : majorScale;

        const int rel = ((note - key) % 12 + 12) % 12;
        int degree = 0;
        for (int d = 0; d < 7; ++d)
            if (scale[d] <= rel) degree = d;

        // Out-of-key notes snap down to the scale; the chord stacks thirds of the scale
        const int tonicBase = note - rel;
        for (int k = 0; k < (type == inKeySeventh ? 4 : 3); ++k)
        {
            const int d = degree + 2 * k;
            add (tonicBase + scale[d % 7] + 12 * (d / 7));
        }
        return count;
    }

    static const int shapes[numTypes][4] = { { 0, -1, -1, -1 }, { 0, -1, -1, -1 }, { 0, 4, 7, -1 }, { 0, 3, 7, -1 }, { 0, 4, 7, 10 },
                                             { 0, 4, 7, 11 }, { 0, 3, 7, 10 }, { 0, 2, 7, -1 }, { 0, 5, 7, -1 }, { 0, 7, 12, -1 } };
    for (auto iv : shapes[juce::jlimit (0, numTypes - 1, type)])
        if (iv >= 0)
            add (note + iv);
    return count;
}

juce::Array<int> ChordPlugin::getChordNotes (int note, int type, int key, bool minorScale)
{
    int notes[maxChordNotes] {};
    const int n = fillChord (note, type, key, minorScale, notes);
    return juce::Array<int> (notes, n);
}

ChordPlugin::ChordPlugin (te::PluginCreationInfo info) : te::Plugin (info)
{
    auto um = getUndoManager();
    typeValue.referTo (state, "chordType", um, 0.0f);
    keyValue.referTo (state, "key", um, 0.0f);
    scaleValue.referTo (state, "scale", um, 0.0f);
    strumValue.referTo (state, "strum", um, 0.0f);

    const auto types = getTypeNames(), keys = getKeyNames();
    const juce::StringArray scales { "Maior", "Menor" };
    typeParam = addParam ("type", "Acorde", { 0.0f, (float) numTypes - 1.0f, 1.0f },
                          [types] (float v) { return indexName (types, v); }, [types] (const juce::String& s) { return indexFromName (types, s); });
    keyParam = addParam ("key", "Tom", { 0.0f, 11.0f, 1.0f },
                         [keys] (float v) { return indexName (keys, v); }, [keys] (const juce::String& s) { return indexFromName (keys, s); });
    scaleParam = addParam ("scale", "Escala", { 0.0f, 1.0f, 1.0f },
                           [scales] (float v) { return indexName (scales, v); }, [scales] (const juce::String& s) { return indexFromName (scales, s); });
    strumParam = addParam ("strum", "Dedilhado", { 0.0f, 80.0f },
                           [] (float v) { return juce::String (juce::roundToInt (v)) + " ms"; }, [] (const juce::String& s) { return s.getFloatValue(); });

    typeParam->attachToCurrentValue (typeValue);
    keyParam->attachToCurrentValue (keyValue);
    scaleParam->attachToCurrentValue (scaleValue);
    strumParam->attachToCurrentValue (strumValue);
}

ChordPlugin::~ChordPlugin()
{
    notifyListenersOfDeletion();
    for (auto p : getAutomatableParameters())
        p->detachFromCurrentValue();
}

void ChordPlugin::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
    reset();
}

void ChordPlugin::reset()
{
    scheduler.clear();
    for (auto& p : playing) p.count = 0;
}

void ChordPlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, typeValue, keyValue, scaleValue, strumValue);
    for (auto p : getAutomatableParameters())
        p->updateFromAttachedValue();
}

void ChordPlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.bufferForMidiMessages == nullptr || sampleRate <= 0.0)
        return;

    auto& midi = *fc.bufferForMidiMessages;
    const double blockSeconds = fc.bufferNumSamples / sampleRate;

    NoteEvents input;
    input.takeFrom (midi, fc.midiBufferOffset);

    if (midi.isAllNotesOff)
    {
        scheduler.clear();
        for (int n = 0; n < 128; ++n)
        {
            for (int i = 0; i < playing[(size_t) n].count; ++i)
                midi.addMidiMessage (juce::MidiMessage::noteOff (channel, playing[(size_t) n].notes[i]), fc.midiBufferOffset, te::MPESourceID {});
            playing[(size_t) n].count = 0;
        }
    }

    const int type = juce::roundToInt (typeParam->getCurrentValue());
    const int key = juce::roundToInt (keyParam->getCurrentValue());
    const bool minorKey = scaleParam->getCurrentValue() > 0.5f;
    const double strum = strumParam->getCurrentValue() / 1000.0;

    for (int i = 0; i < input.size; ++i)
    {
        auto& e = input.items[(size_t) i];
        const int note = e.m.getNoteNumber();
        auto& sent = playing[(size_t) note];
        channel = e.m.getChannel();

        if (e.m.isNoteOn())
        {
            // Retriggering a held note: end the old chord first
            for (int k = 0; k < sent.count; ++k)
                scheduler.add (e.time, juce::MidiMessage::noteOff (channel, sent.notes[k]));

            int notes[maxChordNotes] {};
            const int count = fillChord (note, type, key, minorKey, notes);

            sent.count = count;
            for (int k = 0; k < count; ++k)
            {
                sent.notes[k] = notes[k];
                scheduler.add (e.time + k * strum, juce::MidiMessage::noteOn (channel, notes[k], e.m.getFloatVelocity()));
            }
        }
        else
        {
            for (int k = 0; k < sent.count; ++k)
                scheduler.add (e.time + k * strum, juce::MidiMessage::noteOff (channel, sent.notes[k]));
            sent.count = 0;
        }
    }

    scheduler.flush (midi, blockSeconds, fc.midiBufferOffset);
    midi.sortByTimestamp();
}
//==============================================================================
const char* NoteRangePlugin::xmlTypeName = "impNoteRange";

NoteRangePlugin::NoteRangePlugin (te::PluginCreationInfo info) : te::Plugin (info)
{
    auto um = getUndoManager();
    lowValue.referTo (state, "low", um, 0.0f);
    highValue.referTo (state, "high", um, 127.0f);
    lowVelocityValue.referTo (state, "lowVelocity", um, 1.0f);
    highVelocityValue.referTo (state, "highVelocity", um, 127.0f);
    transposeValue.referTo (state, "transpose", um, 0.0f);

    auto noteName = [] (float v) { return juce::MidiMessage::getMidiNoteName (juce::roundToInt (v), true, true, 4); };
    auto noteFromName = [] (const juce::String& s)
    {
        for (int n = 0; n < 128; ++n)
            if (juce::MidiMessage::getMidiNoteName (n, true, true, 4).equalsIgnoreCase (s.trim()))
                return (float) n;
        return s.getFloatValue();
    };
    auto number = [] (float v) { return juce::String (juce::roundToInt (v)); };
    auto fromNumber = [] (const juce::String& s) { return s.getFloatValue(); };

    lowParam = addParam ("low", "Nota mais grave", { 0.0f, 127.0f, 1.0f }, noteName, noteFromName);
    highParam = addParam ("high", "Nota mais aguda", { 0.0f, 127.0f, 1.0f }, noteName, noteFromName);
    lowVelocityParam = addParam ("lowVelocity", juce::String::fromUTF8 ("Velocity mínima"), { 1.0f, 127.0f, 1.0f }, number, fromNumber);
    highVelocityParam = addParam ("highVelocity", juce::String::fromUTF8 ("Velocity máxima"), { 1.0f, 127.0f, 1.0f }, number, fromNumber);
    transposeParam = addParam ("transpose", "Transpor", { -48.0f, 48.0f, 1.0f },
                               [] (float v) { auto i = juce::roundToInt (v); return (i > 0 ? "+" : "") + juce::String (i) + " st"; },
                               fromNumber);

    lowParam->attachToCurrentValue (lowValue);
    highParam->attachToCurrentValue (highValue);
    lowVelocityParam->attachToCurrentValue (lowVelocityValue);
    highVelocityParam->attachToCurrentValue (highVelocityValue);
    transposeParam->attachToCurrentValue (transposeValue);
}

NoteRangePlugin::~NoteRangePlugin()
{
    notifyListenersOfDeletion();
    for (auto p : getAutomatableParameters())
        p->detachFromCurrentValue();
}

void NoteRangePlugin::initialise (const te::PluginInitialisationInfo&)  { reset(); }

void NoteRangePlugin::reset()
{
    for (auto& channel : sent) channel.fill (0);
}

void NoteRangePlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, lowValue, highValue, lowVelocityValue, highVelocityValue, transposeValue);
    for (auto p : getAutomatableParameters())
        p->updateFromAttachedValue();
}

bool NoteRangePlugin::passes (int note, int velocity) const
{
    const int low = juce::roundToInt (lowParam->getCurrentValue()), high = juce::roundToInt (highParam->getCurrentValue());
    const int lowVel = juce::roundToInt (lowVelocityParam->getCurrentValue()), highVel = juce::roundToInt (highVelocityParam->getCurrentValue());
    return note >= std::min (low, high) && note <= std::max (low, high)
        && velocity >= std::min (lowVel, highVel) && velocity <= std::max (lowVel, highVel);
}

void NoteRangePlugin::setRange (int lowNote, int highNote)
{
    lowParam->setParameter ((float) juce::jlimit (0, 127, lowNote), juce::sendNotification);
    highParam->setParameter ((float) juce::jlimit (0, 127, highNote), juce::sendNotification);
}

void NoteRangePlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.bufferForMidiMessages == nullptr)
        return;

    auto& midi = *fc.bufferForMidiMessages;
    if (midi.isAllNotesOff)
        reset();

    const int transpose = juce::roundToInt (transposeParam->getCurrentValue());

    // Notes outside the range go; a note-off always follows its note-on, even if the range
    // changed while the key was held, so nothing hangs
    for (int i = 0; i < midi.size();)
    {
        auto& m = midi[i];
        bool keep = true;

        if (m.isNoteOnOrOff())
        {
            const int channel = juce::jlimit (1, 16, m.getChannel()) - 1;
            const int note = m.getNoteNumber();
            auto& held = sent[(size_t) channel][(size_t) note];

            if (m.isNoteOn())
            {
                const int target = note + transpose;
                keep = passes (note, m.getVelocity()) && juce::isPositiveAndBelow (target, 128);
                if (keep)
                {
                    held = (juce::uint8) (target + 1);
                    m.setNoteNumber (target);
                }
            }
            else
            {
                keep = held > 0;
                if (keep)
                {
                    m.setNoteNumber (held - 1);
                    held = 0;
                }
            }
        }

        if (keep) ++i;
        else midi.remove (i);
    }
}
}
