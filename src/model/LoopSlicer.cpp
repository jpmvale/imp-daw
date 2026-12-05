#include "model/LoopSlicer.h"
#include "model/AudioToMidi.h"
#include "model/PitchDetect.h"
#include "model/Project.h"

namespace imp::LoopSlicer
{
juce::Array<double> findTransients (const juce::AudioBuffer<float>& mono, double sr, int maxCount, double minGap)
{
    auto hits = PitchDetect::findHits (mono, sr);

    // Strongest first, keep the ones far enough from those already kept
    std::sort (hits.begin(), hits.end(), [] (auto& a, auto& b) { return a.strength > b.strength; });
    juce::Array<double> kept;
    for (auto& h : hits)
    {
        if (kept.size() >= maxCount) break;
        const double t = std::max (0.0, h.time);
        bool near = false;
        for (auto k : kept)
            near = near || std::abs (k - t) < minGap;
        if (! near)
            kept.add (t);
    }
    kept.sort();

    // The first slice starts at the beginning: a hit just after it moves there, otherwise a slice is added
    if (kept.isEmpty() || kept.getFirst() >= minGap)
    {
        kept.insert (0, 0.0);
        if (kept.size() > maxCount)
            kept.removeLast();
    }
    else
        kept.set (0, 0.0);
    return kept;
}

static bool writeWav (const juce::File& f, const juce::AudioBuffer<float>& b, int start, int length, double sr)
{
    f.deleteFile();
    std::unique_ptr<juce::OutputStream> stream (f.createOutputStream().release());
    if (stream == nullptr) return false;
    juce::WavAudioFormat wav;
    auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (sr)
                                              .withNumChannels (b.getNumChannels()).withBitsPerSample (24));
    return w != nullptr && w->writeFromAudioSampleBuffer (b, start, length);
}

te::MidiClip* slice (Project& project, te::WaveAudioClip& clip, Mode mode, juce::String* error)
{
    auto fail = [error] (const juce::String& why) -> te::MidiClip*
    {
        if (error != nullptr) *error = why;
        return nullptr;
    };

    if (! clip.getSourceFileReference().getFile().existsAsFile())
        return fail (juce::String::fromUTF8 ("O arquivo de áudio do clipe não foi encontrado."));

    juce::AudioBuffer<float> audio;
    double sr = 44100.0;
    if (! AudioToMidi::renderClip (clip, audio, sr, false) || audio.getMagnitude (0, audio.getNumSamples()) < 1.0e-4f)
        return fail (juce::String::fromUTF8 ("O clipe está em silêncio."));

    auto& edit = clip.edit;
    auto& ts = edit.tempoSequence;
    const auto clipStart = clip.getPosition().getStart();
    const auto startBeat = ts.toBeats (clipStart);
    const auto lengthBeats = ts.toBeats (clip.getPosition().getEnd()) - startBeat;
    const double total = audio.getNumSamples() / sr;
    auto toBeat = [&] (double seconds) { return ts.toBeats (clipStart + te::TimeDuration::fromSeconds (seconds)) - startBeat; };
    auto toSeconds = [&] (double beats) { return (ts.toTime (startBeat + te::BeatDuration::fromBeats (beats)) - clipStart).inSeconds(); };

    juce::Array<double> starts;
    if (mode == Mode::transients)
    {
        juce::AudioBuffer<float> mono (1, audio.getNumSamples());
        mono.clear();
        mono.addFrom (0, 0, audio, 0, 0, audio.getNumSamples(), 0.5f);
        mono.addFrom (0, 0, audio, 1, 0, audio.getNumSamples(), 0.5f);
        starts = findTransients (mono, sr, maxSlices);
    }
    else
    {
        const double step = mode == Mode::eighths ? 0.5 : 0.25;
        for (double b = 0.0; b < lengthBeats.inBeats() - 1.0e-6 && starts.size() < maxSlices; b += step)
            starts.add (toSeconds (b));
    }
    if (starts.size() < 2)
        return fail (juce::String::fromUTF8 ("Não achei batidas para fatiar: tente fatiar a cada 1/8 ou 1/16."));

    // One file per slice, with tiny fades so the cuts don't click
    auto folder = project.getAudioFolder().getChildFile (juce::File::createLegalFileName (clip.getName()) + " - fatias");
    folder = folder.getNonexistentSibling (false);
    if (! folder.createDirectory())
        return fail (juce::String::fromUTF8 ("Não deu para criar a pasta das fatias."));

    struct Slice { juce::File file; double start, length; float peak; };
    std::vector<Slice> slices;
    for (int i = 0; i < starts.size(); ++i)
    {
        const int a = juce::jlimit (0, audio.getNumSamples(), (int) std::round (starts[i] * sr));
        const int b = i + 1 < starts.size() ? juce::jlimit (a, audio.getNumSamples(), (int) std::round (starts[i + 1] * sr)) : audio.getNumSamples();
        if (b - a < 16) continue;
        juce::AudioBuffer<float> piece (2, b - a);
        for (int c = 0; c < 2; ++c)
            piece.copyFrom (c, 0, audio, c, a, b - a);
        const int fadeIn = std::min (piece.getNumSamples() / 4, (int) (0.001 * sr));
        const int fadeOut = std::min (piece.getNumSamples() / 4, (int) (0.004 * sr));
        piece.applyGainRamp (0, fadeIn, 0.0f, 1.0f);
        piece.applyGainRamp (piece.getNumSamples() - fadeOut, fadeOut, 1.0f, 0.0f);
        auto f = folder.getChildFile ("Fatia " + juce::String (slices.size() + 1).paddedLeft ('0', 2) + ".wav");
        if (! writeWav (f, piece, 0, piece.getNumSamples(), sr))
            return fail (juce::String::fromUTF8 ("Não deu para gravar as fatias."));
        slices.push_back ({ f, starts[i], (b - a) / sr, piece.getMagnitude (0, piece.getNumSamples()) });
    }

    auto track = project.addDrumTrack (clip.getName() + juce::String::fromUTF8 (" (fatias)"));
    if (track == nullptr)
        return fail (juce::String::fromUTF8 ("Não deu para criar a faixa."));
    for (auto c : track->getClips())
        c->removeFromParent();

    auto sampler = track->pluginList.findFirstPluginOfType<te::SamplerPlugin>();
    if (sampler == nullptr)
        return fail (juce::String::fromUTF8 ("Não deu para criar o sampler."));
    while (sampler->getNumSounds() > 0)
        sampler->removeSound (0);

    // The sampler pans each pad with the pan law (-3 dB in the centre): make up for it so the
    // slices play at the loop's level
    float l = 1.0f, r = 1.0f;
    te::getGainsFromVolumeFaderPositionAndPan (te::decibelsToVolumeFaderPosition (0.0f), 0.0f, te::getDefaultPanLaw(), l, r);
    const float makeupDb = -juce::Decibels::gainToDecibels (std::max (l, 1.0e-3f));

    for (int i = 0; i < (int) slices.size(); ++i)
    {
        sampler->addSound (slices[(size_t) i].file.getFullPathName(), "Fatia " + juce::String (i + 1), 0.0, 0.0, 0.0f);
        sampler->setSoundParams (i, firstNote + i, firstNote + i, firstNote + i);
        sampler->setSoundOpenEnded (i, false);
        sampler->setSoundGains (i, makeupDb, 0.0f);
    }
    sampler->flushPendingUpdates();

    auto midi = project.addMidiClip (*track, startBeat, lengthBeats);
    if (midi == nullptr)
        return fail (juce::String::fromUTF8 ("Não deu para criar o clipe."));
    midi->setName (clip.getName() + juce::String::fromUTF8 (" (fatias)"));

    auto& seq = midi->getSequence();
    for (int i = 0; i < (int) slices.size(); ++i)
    {
        const auto& s = slices[(size_t) i];
        const auto b0 = toBeat (s.start);
        const auto b1 = toBeat (std::min (total, s.start + s.length));
        seq.addNote (firstNote + i, te::BeatPosition::fromBeats (b0.inBeats()), std::max (b1 - b0, te::BeatDuration::fromBeats (0.05)),
                     127, 0, &edit.getUndoManager());
    }

    clip.setMuted (true);   // the slices play it now
    return midi;
}
}
