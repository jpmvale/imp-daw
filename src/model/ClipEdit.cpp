#include "model/ClipEdit.h"

namespace imp::ClipEdit
{
te::Clip* split (te::Clip& clip, te::TimePosition t)
{
    auto pos = clip.getPosition();
    if (t <= pos.getStart() + te::TimeDuration::fromSeconds (0.001) || t >= pos.getEnd() - te::TimeDuration::fromSeconds (0.001))
        return nullptr;

    auto track = dynamic_cast<te::ClipTrack*> (clip.getTrack());
    if (track == nullptr)
        return nullptr;

    auto right = track->splitClip (clip, t);
    if (auto a = dynamic_cast<te::AudioClipBase*> (&clip))
        a->setFadeOut ({});   // a cut has no fade of its own; the right part keeps the original fade-out
    if (auto b = dynamic_cast<te::AudioClipBase*> (right))
        b->setFadeIn ({});
    return right;
}

te::Clip* getNextClip (te::Clip& clip)
{
    auto track = dynamic_cast<te::ClipTrack*> (clip.getTrack());
    if (track == nullptr)
        return nullptr;

    te::Clip* best = nullptr;
    for (auto c : track->getClips())
        if (c != &clip && c->getPosition().getStart() >= clip.getPosition().getStart()
            && (best == nullptr || c->getPosition().getStart() < best->getPosition().getStart()))
            best = c;
    return best;
}

bool canJoin (const juce::Array<te::Clip*>& clips)
{
    if (clips.size() < 2)
        return false;

    auto track = clips.getFirst()->getTrack();
    const bool midi = dynamic_cast<te::MidiClip*> (clips.getFirst()) != nullptr;
    for (auto c : clips)
    {
        if (c->getTrack() != track)
            return false;
        if (midi != (dynamic_cast<te::MidiClip*> (c) != nullptr))
            return false;
        if (! midi && dynamic_cast<te::WaveAudioClip*> (c) == nullptr)
            return false;
    }
    return true;
}

namespace
{
    juce::Array<te::Clip*> sortedByStart (juce::Array<te::Clip*> clips)
    {
        std::sort (clips.begin(), clips.end(), [] (te::Clip* a, te::Clip* b) { return a->getPosition().getStart() < b->getPosition().getStart(); });
        return clips;
    }

    /** Pieces of one file, one right after the other, played the same way (as a split leaves them). */
    bool arePiecesOfOneFile (const juce::Array<te::Clip*>& clips)
    {
        auto first = dynamic_cast<te::WaveAudioClip*> (clips.getFirst());
        if (first == nullptr)
            return false;

        for (int i = 1; i < clips.size(); ++i)
        {
            auto prev = dynamic_cast<te::WaveAudioClip*> (clips[i - 1]);
            auto c = dynamic_cast<te::WaveAudioClip*> (clips[i]);
            if (c == nullptr || c->getOriginalFile() != first->getOriginalFile())
                return false;
            if (c->getAutoTempo() != first->getAutoTempo()
                || std::abs (c->getSpeedRatio() - first->getSpeedRatio()) > 1.0e-6
                || std::abs (c->getPitchChange() - first->getPitchChange()) > 1.0e-6
                || c->getIsReversed() || first->getIsReversed() || c->isLooping() || prev->isLooping()
                || std::abs (c->getGainDB() - first->getGainDB()) > 0.01f)
                return false;

            const auto pp = prev->getPosition(), cp = c->getPosition();
            if (std::abs ((cp.getStart() - pp.getEnd()).inSeconds()) > 0.001)
                return false;
            // The audio must continue where the previous piece stopped
            const double ratio = prev->getAutoTempo() ? 1.0 : prev->getSpeedRatio();   // warped offsets are in edit time
            const double expectedOffset = (pp.getOffset() + pp.getLength() * ratio).inSeconds();
            if (std::abs (cp.getOffset().inSeconds() - expectedOffset) > 0.001)
                return false;
        }
        return true;
    }
}

te::Clip* join (const juce::Array<te::Clip*>& toJoin, const juce::File& folder)
{
    if (! canJoin (toJoin))
        return nullptr;

    auto clips = sortedByStart (toJoin);
    auto& edit = clips.getFirst()->edit;

    if (auto firstMidi = dynamic_cast<te::MidiClip*> (clips.getFirst()))
    {
        juce::Array<te::MidiClip*> midi;
        for (auto c : clips) midi.add (dynamic_cast<te::MidiClip*> (c));
        const auto start = firstMidi->getPosition().getStart();
        auto track = dynamic_cast<te::ClipTrack*> (firstMidi->getTrack());
        if (te::mergeMidiClips (midi).failed() || track == nullptr)
            return nullptr;
        for (auto c : track->getClips())
            if (c->getPosition().getStart() == start && dynamic_cast<te::MidiClip*> (c) != nullptr)
                return c;
        return nullptr;
    }

    if (arePiecesOfOneFile (clips))
    {
        auto first = clips.getFirst();
        auto lastEnd = clips.getLast()->getPosition().getEnd();
        auto fadeOut = dynamic_cast<te::AudioClipBase*> (clips.getLast())->getFadeOut();
        for (int i = 1; i < clips.size(); ++i)
            clips[i]->removeFromParent();
        first->setEnd (lastEnd, false);
        dynamic_cast<te::AudioClipBase*> (first)->setFadeOut (fadeOut);
        return first;
    }

    // Different material: render the clips (no track effects) into one file
    auto track = dynamic_cast<te::AudioTrack*> (clips.getFirst()->getTrack());
    if (track == nullptr)
        return nullptr;

    te::TimeRange range (clips.getFirst()->getPosition().getStart(), clips.getFirst()->getPosition().getEnd());
    for (auto c : clips)
        range = range.getUnionWith (c->getPosition().time);

    folder.createDirectory();
    auto file = folder.getNonexistentChildFile (track->getName() + " - junto", ".wav", false);

    te::Renderer::Parameters params (edit);
    params.destFile = file;
    params.audioFormat = edit.engine.getAudioFileFormatManager().getWavFormat();
    params.bitDepth = 24;
    params.sampleRateForAudio = 44100.0;
    params.time = range;
    params.tracksToDo.setBit (te::getAllTracks (edit).indexOf (track));
    params.allowedClips = clips;
    params.tracksToProcessWhileMuted.add (track->itemID);
    params.usePlugins = false;
    params.useMasterPlugins = false;
    params.canRenderInMono = false;
    params.checkNodesForAudio = false;
    te::Renderer::renderToFile ("Juntar clipes", params);
    if (! file.existsAsFile())
        return nullptr;

    const auto name = clips.getFirst()->getName();
    for (auto c : clips)
        c->removeFromParent();

    auto newClip = track->insertWaveClip (name, file, te::ClipPosition { range, {} }, false);
    if (newClip != nullptr)
        enableAutoCrossfade (*newClip);
    return newClip.get();
}

float getSourcePeak (te::WaveAudioClip& clip)
{
    auto f = clip.getOriginalFile();
    std::unique_ptr<juce::AudioFormatReader> r (clip.edit.engine.getAudioFileFormatManager().readFormatManager.createReaderFor (f));
    if (r == nullptr)
        return 0.0f;

    const auto pos = clip.getPosition();
    const double ratio = clip.getAutoTempo() ? 1.0 : clip.getSpeedRatio();
    auto startSample = (juce::int64) (pos.getOffset().inSeconds() * r->sampleRate);
    auto numSamples = (juce::int64) (pos.getLength().inSeconds() * ratio * r->sampleRate);
    if (clip.getAutoTempo() || clip.isLooping())
    {
        startSample = 0;
        numSamples = r->lengthInSamples;   // whole file: safe upper bound
    }
    startSample = juce::jlimit ((juce::int64) 0, r->lengthInSamples, startSample);
    numSamples = juce::jlimit ((juce::int64) 0, r->lengthInSamples - startSample, numSamples);

    float peak = 0.0f;
    juce::Range<float> ranges[2];
    const int chans = std::min (2, (int) r->numChannels);
    r->readMaxLevels (startSample, numSamples, ranges, chans);
    for (int c = 0; c < chans; ++c)
        peak = std::max ({ peak, std::abs (ranges[c].getStart()), std::abs (ranges[c].getEnd()) });
    return peak;
}

float normalise (te::WaveAudioClip& clip, float targetDb)
{
    const float peak = getSourcePeak (clip);
    if (peak <= 0.0f)
        return clip.getGainDB();
    const float db = juce::jlimit (-60.0f, 24.0f, targetDb - juce::Decibels::gainToDecibels (peak));
    clip.setGainDB (db);
    return clip.getGainDB();
}

void enableAutoCrossfade (te::AudioClipBase& clip)
{
    clip.setAutoCrossfade (true);
    clip.updateAutoCrossfadesAsync (true);
}
}
