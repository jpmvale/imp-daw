#include "model/AudioToMidi.h"
#include "model/AudioClips.h"
#include "model/PitchDetect.h"
#include "model/Project.h"

namespace imp::AudioToMidi
{
bool renderClip (te::WaveAudioClip& clip, juce::AudioBuffer<float>& dest, double& sampleRate, bool mono)
{
    auto& edit = clip.edit;
    auto track = dynamic_cast<te::AudioTrack*> (clip.getTrack());
    if (track == nullptr)
        return false;

    AudioClips::waitUntilPlayable (edit);
    auto file = juce::File::createTempFile (".wav");
    te::Renderer::Parameters params (edit);
    params.destFile = file;
    params.audioFormat = edit.engine.getAudioFileFormatManager().getWavFormat();
    params.bitDepth = 32;
    params.sampleRateForAudio = 44100.0;
    params.time = clip.getPosition().time;
    params.tracksToDo.setBit (te::getAllTracks (edit).indexOf (track));
    params.allowedClips.add (&clip);
    params.tracksToProcessWhileMuted.add (track->itemID);
    params.usePlugins = false;
    params.useMasterPlugins = false;
    params.canRenderInMono = mono;
    params.mustRenderInMono = mono;
    params.checkNodesForAudio = false;
    te::Renderer::renderToFile (juce::String::fromUTF8 ("Analisar o áudio"), params);

    std::unique_ptr<juce::AudioFormatReader> r (edit.engine.getAudioFileFormatManager().readFormatManager.createReaderFor (file));
    if (r == nullptr)
    {
        file.deleteFile();
        return false;
    }
    sampleRate = r->sampleRate;
    if (! mono)
    {
        dest.setSize (2, (int) r->lengthInSamples);
        dest.clear();
        r->read (&dest, 0, dest.getNumSamples(), 0, true, true);
        // A mono file renders on the left channel only (no plugins to spread it): make it dual mono
        if (r->numChannels == 1 || dest.getMagnitude (1, 0, dest.getNumSamples()) < 1.0e-7f)
            dest.copyFrom (1, 0, dest, 0, 0, dest.getNumSamples());
    }
    else
    {
        dest.setSize (1, (int) r->lengthInSamples);
        dest.clear();
        juce::AudioBuffer<float> all ((int) r->numChannels, (int) r->lengthInSamples);
        r->read (&all, 0, all.getNumSamples(), 0, true, true);
        for (int c = 0; c < all.getNumChannels(); ++c)
            dest.addFrom (0, 0, all, c, 0, all.getNumSamples(), 1.0f / (float) all.getNumChannels());
    }
    r.reset();
    file.deleteFile();
    return dest.getNumSamples() > 0;
}

te::MidiClip* convert (Project& project, te::WaveAudioClip& clip, Mode mode, juce::String* error)
{
    auto fail = [error] (const juce::String& why) -> te::MidiClip*
    {
        if (error != nullptr) *error = why;
        return nullptr;
    };

    if (! clip.getOriginalFile().existsAsFile())
        return fail (juce::String::fromUTF8 ("O arquivo de áudio deste clipe não foi encontrado."));

    juce::AudioBuffer<float> audio;
    double sr = 44100.0;
    if (! renderClip (clip, audio, sr) || audio.getMagnitude (0, audio.getNumSamples()) < 1.0e-4f)
        return fail (juce::String::fromUTF8 ("O clipe está em silêncio."));

    auto& edit = clip.edit;
    auto& ts = edit.tempoSequence;
    const auto clipStart = clip.getPosition().getStart();
    const auto startBeat = ts.toBeats (clipStart);
    const auto lengthBeats = ts.toBeats (clip.getPosition().getEnd()) - startBeat;
    auto toBeat = [&] (double seconds) { return ts.toBeats (clipStart + te::TimeDuration::fromSeconds (seconds)) - startBeat; };

    struct N { te::BeatPosition start; te::BeatDuration length; int pitch; int velocity; };
    std::vector<N> notes;

    if (mode == Mode::melody)
    {
        for (auto& n : PitchDetect::melodyToNotes (audio, sr))
        {
            const auto b = toBeat (n.start);
            notes.push_back ({ te::BeatPosition::fromBeats (b.inBeats()), toBeat (n.start + n.length) - b,
                               juce::jlimit (0, 127, n.pitch), juce::jlimit (1, 127, juce::roundToInt (n.velocity * 127.0f)) });
        }
        if (notes.empty())
            return fail (juce::String::fromUTF8 ("Não achei notas: funciona com uma nota de cada vez (voz, baixo, assobio, solo)."));
    }
    else
    {
        static const int drumNotes[] = { kickNote, snareNote, hatNote };
        for (auto& h : PitchDetect::findHits (audio, sr))
            notes.push_back ({ te::BeatPosition::fromBeats (toBeat (h.time).inBeats()), te::BeatDuration::fromBeats (0.25),
                               drumNotes[juce::jlimit (0, 2, h.kind)], juce::jlimit (1, 127, juce::roundToInt (h.strength * 127.0f)) });
        if (notes.empty())
            return fail (juce::String::fromUTF8 ("Não achei batidas no clipe."));
    }

    const auto name = clip.getName() + " (MIDI)";
    auto track = mode == Mode::melody ? project.addInstrumentTrack (name) : project.addDrumTrack (name);
    if (track == nullptr)
        return fail (juce::String::fromUTF8 ("Não deu para criar a faixa."));

    // A new drum track comes with a step pattern: the hits go in a MIDI clip instead
    for (auto c : track->getClips())
        c->removeFromParent();

    auto midi = project.addMidiClip (*track, startBeat, lengthBeats);
    if (midi == nullptr)
        return fail (juce::String::fromUTF8 ("Não deu para criar o clipe."));
    midi->setName (name);

    auto& seq = midi->getSequence();
    for (auto& n : notes)
        seq.addNote (n.pitch, n.start, std::max (n.length, te::BeatDuration::fromBeats (0.05)), n.velocity, 0, &edit.getUndoManager());
    return midi;
}
}
