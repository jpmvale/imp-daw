#include "model/AudioClips.h"
#include <tracktion_engine/timestretch/tracktion_TempoDetect.h>

namespace imp::AudioClips
{
//==============================================================================
static double foldBpm (double bpm)
{
    if (bpm <= 0.0 || ! std::isfinite (bpm))
        return 0.0;

    while (bpm < 70.0)  bpm *= 2.0;
    while (bpm > 180.0) bpm /= 2.0;
    return bpm;
}

static double bpmFromName (const juce::String& name)
{
    // "92bpm", "92 BPM", "92_bpm", "bpm92", "BPM 92"
    auto lower = name.toLowerCase();
    auto idx = lower.indexOf ("bpm");
    while (idx >= 0)
    {
        auto before = lower.substring (0, idx).trimEnd().trimCharactersAtEnd ("_- ");
        int start = before.length();
        while (start > 0 && juce::CharacterFunctions::isDigit (before[start - 1])) --start;
        auto num = before.substring (start).getIntValue();
        if (num >= 50 && num <= 250)
            return num;

        auto after = lower.substring (idx + 3).trimStart().trimCharactersAtStart ("_- ");
        num = after.initialSectionContainingOnly ("0123456789").getIntValue();
        if (num >= 50 && num <= 250)
            return num;

        idx = lower.indexOf (idx + 3, "bpm");
    }
    return 0.0;
}

static double getFileSeconds (te::Engine& engine, const juce::File& f)
{
    te::AudioFile af (engine, f);
    return af.isValid() ? af.getLength() : 0.0;
}

double detectBpm (te::Engine& engine, const juce::File& file)
{
    if (auto fromName = bpmFromName (file.getFileNameWithoutExtension()); fromName > 0.0)
        return fromName;

    std::unique_ptr<juce::AudioFormatReader> reader (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples <= 0)
        return 0.0;

    te::TempoDetect detector ((int) reader->numChannels, reader->sampleRate);
    return foldBpm (detector.processReader (*reader));
}

double guessLoopBpm (te::Engine& engine, const juce::File& file)
{
    const double seconds = getFileSeconds (engine, file);
    if (seconds <= 0.0)
        return 0.0;

    if (auto fromName = bpmFromName (file.getFileNameWithoutExtension()); fromName > 0.0)
        return fromName;

    auto bpm = detectBpm (engine, file);

    if (bpm > 0.0)
    {
        const double beats = seconds * bpm / 60.0;
        const double bars = std::round (beats / 4.0) * 4.0;
        const double whole = std::round (beats);

        if (bars > 0.0 && std::abs (bars / beats - 1.0) < 0.03)
            return bars * 60.0 / seconds;

        if (whole > 0.0 && std::abs (whole / beats - 1.0) < 0.03)
            return whole * 60.0 / seconds;

        return bpm;
    }

    // Analysis failed (very short loops): assume 1, 2, 4 or 8 bars and pick the tempo closest to 120
    double best = 0.0;
    for (double beatsInLoop : { 4.0, 8.0, 16.0, 32.0 })
    {
        const double candidate = beatsInLoop * 60.0 / seconds;
        if (candidate >= 70.0 && candidate <= 180.0 && (best == 0.0 || std::abs (candidate - 120.0) < std::abs (best - 120.0)))
            best = candidate;
    }
    return best;
}

bool prepareImported (te::WaveAudioClip& clip)
{
    const double seconds = getSourceSeconds (clip);
    if (seconds < 1.0 || seconds > 30.0)
        return false;

    // Only things that look rhythmic (or say they are loops): a sustained note shouldn't be stretched
    auto& engine = clip.edit.engine;
    const auto file = clip.getOriginalFile();
    const auto name = file.getFileNameWithoutExtension().toLowerCase();
    const bool namedLikeLoop = name.contains ("loop") || name.contains ("bpm") || name.contains ("beat") || name.contains ("groove");
    if (! namedLikeLoop && detectBpm (engine, file) <= 0.0)
        return false;

    const double bpm = guessLoopBpm (engine, file);
    if (bpm <= 0.0)
        return false;

    setFollowTempo (clip, true, bpm);
    return true;
}

//==============================================================================
static void ensureStretchMode (te::WaveAudioClip& clip)
{
    if (clip.getTimeStretchMode() == te::TimeStretcher::disabled)
        clip.setTimeStretchMode (te::TimeStretcher::checkModeIsAvailable (te::TimeStretcher::signalsmithDefault));

    // Stretch in real time: pre-rendered proxies of Signalsmith-stretched audio come out
    // ~100 ms late (checked in the tests), which throws loops off the beat.
    clip.setUsesProxy (false);
}

double getSourceSeconds (te::WaveAudioClip& clip)
{
    return clip.getSourceLength().inSeconds();
}

bool isFollowingTempo (te::WaveAudioClip& clip)
{
    return clip.getAutoTempo();
}

double getSourceBpm (te::WaveAudioClip& clip)
{
    return clip.getLoopInfo().getBpm (clip.getAudioFile().getInfo());
}

static void fitLengthToBeats (te::WaveAudioClip& clip)
{
    if (clip.isLooping())
        return;

    auto& ts = clip.edit.tempoSequence;
    const auto numBeats = clip.getLoopInfo().getNumBeats();
    if (numBeats <= 0.0)
        return;

    const auto pos = clip.getPosition();
    const auto startBeat = ts.toBeats (pos.getStart());
    const auto offsetBeats = ts.toBeats (pos.getStart() + pos.getOffset()) - startBeat;
    const auto lengthBeats = std::max (0.25, numBeats - offsetBeats.inBeats());

    clip.setLength (ts.toTime (startBeat + te::BeatDuration::fromBeats (lengthBeats)) - pos.getStart(), true);
}

void setSourceBpm (te::WaveAudioClip& clip, double bpm)
{
    if (bpm <= 0.0)
        return;

    clip.getLoopInfo().setBpm (bpm, clip.getAudioFile().getInfo());

    if (clip.getAutoTempo())
    {
        if (clip.isLooping())   // the loop is the whole file: keep it so in beats
            clip.setLoopRangeBeats ({ te::BeatPosition(), te::BeatDuration::fromBeats (clip.getLoopInfo().getNumBeats()) });
        else
            fitLengthToBeats (clip);
    }

    clip.changed();
}

void setFollowTempo (te::WaveAudioClip& clip, bool shouldFollow, double sourceBpm)
{
    if (shouldFollow)
    {
        if (sourceBpm <= 0.0)
            sourceBpm = getSourceBpm (clip) > 0.0 ? getSourceBpm (clip) : guessLoopBpm (clip.edit.engine, clip.getOriginalFile());

        if (sourceBpm <= 0.0)
            return;

        clip.getLoopInfo().setBpm (sourceBpm, clip.getAudioFile().getInfo());
        ensureStretchMode (clip);
        clip.setAutoPitch (false);
        clip.setAutoTempo (true);
        fitLengthToBeats (clip);
    }
    else if (clip.getAutoTempo())
    {
        clip.setAutoTempo (false);

        if (! clip.isLooping())
        {
            const auto pos = clip.getPosition();
            const double remaining = std::max (0.05, getSourceSeconds (clip) - pos.getOffset().inSeconds());
            clip.setLength (te::TimeDuration::fromSeconds (remaining / std::max (0.01, clip.getSpeedRatio())), true);
        }
    }
}

float getTranspose (te::WaveAudioClip& clip)        { return clip.getPitchChange(); }

void setTranspose (te::WaveAudioClip& clip, float semitones)
{
    semitones = juce::jlimit (-24.0f, 24.0f, semitones);
    if (std::abs (semitones) > 0.001f)
        ensureStretchMode (clip);

    clip.setAutoPitch (false);
    clip.setPitchChange (semitones);
}

bool isReversed (te::WaveAudioClip& clip)           { return clip.getIsReversed(); }
void setReversed (te::WaveAudioClip& clip, bool r)  { clip.setIsReversed (r); }

float getGainDb (te::WaveAudioClip& clip)           { return clip.getGainDB(); }
void setGainDb (te::WaveAudioClip& clip, float db)  { clip.setGainDB (juce::jlimit (-60.0f, 12.0f, db)); }

double getFadeIn (te::WaveAudioClip& clip)          { return clip.getFadeIn().inSeconds(); }
double getFadeOut (te::WaveAudioClip& clip)         { return clip.getFadeOut().inSeconds(); }
void setFadeIn (te::WaveAudioClip& clip, double s)  { clip.setFadeIn (te::TimeDuration::fromSeconds (std::max (0.0, s))); }
void setFadeOut (te::WaveAudioClip& clip, double s) { clip.setFadeOut (te::TimeDuration::fromSeconds (std::max (0.0, s))); }

bool isLooping (te::WaveAudioClip& clip)            { return clip.isLooping(); }

void setLooping (te::WaveAudioClip& clip, bool shouldLoop)
{
    if (shouldLoop == clip.isLooping())
        return;

    if (! shouldLoop)
    {
        clip.disableLooping();
        return;
    }

    if (clip.getAutoTempo())
        clip.setLoopRangeBeats ({ te::BeatPosition(), te::BeatDuration::fromBeats (clip.getLoopInfo().getNumBeats()) });
    else
        clip.setLoopRange ({ te::TimePosition(), te::TimeDuration::fromSeconds (getSourceSeconds (clip)) });
}

Quality getQuality (te::WaveAudioClip& clip)
{
    const auto mode = clip.getTimeStretchMode();
    return mode == te::TimeStretcher::soundtouchNormal || mode == te::TimeStretcher::soundtouchBetter ? Quality::light : Quality::high;
}

void setQuality (te::WaveAudioClip& clip, Quality q)
{
    clip.setUsesProxy (false);
    clip.setTimeStretchMode (te::TimeStretcher::checkModeIsAvailable (q == Quality::high ? te::TimeStretcher::signalsmithDefault
                                                                                         : te::TimeStretcher::soundtouchNormal));
}

double getSourceSecondsPerEditSecond (te::WaveAudioClip& clip)
{
    if (clip.getAutoTempo())
    {
        const double src = getSourceBpm (clip);
        const double editBpm = clip.edit.tempoSequence.getBpmAt (clip.getPosition().getStart());
        return src > 0.0 ? editBpm / src : 1.0;
    }

    return clip.getSpeedRatio();
}

bool stretchTo (te::WaveAudioClip& clip, te::TimeDuration newLength)
{
    const auto pos = clip.getPosition();
    if (clip.isLooping() || newLength.inSeconds() < 0.02 || pos.getLength().inSeconds() < 0.001)
        return false;

    const double k = newLength.inSeconds() / pos.getLength().inSeconds();
    if (clip.getAutoTempo())
    {
        // More source beats for the same audio: the offset (in edit time) scales too
        const double bpm = getSourceBpm (clip);
        if (bpm <= 0.0) return false;
        clip.getLoopInfo().setBpm (bpm * k, clip.getAudioFile().getInfo());
        clip.setOffset (pos.getOffset() * k);
        clip.setLength (newLength, true);
        clip.changed();
        return true;
    }

    // Plain clip: turn on following the tempo with the BPM that makes it this long
    const double ratio = std::max (0.01, clip.getSpeedRatio());
    const double sourceStart = pos.getOffset().inSeconds();               // source seconds
    const double sourcePlayed = pos.getLength().inSeconds() * ratio;
    const double editBpm = clip.edit.tempoSequence.getBpmAt (pos.getStart());
    const double sourceBpm = editBpm * newLength.inSeconds() / sourcePlayed;
    clip.setSpeedRatio (1.0);
    setFollowTempo (clip, true, sourceBpm);
    if (! clip.getAutoTempo()) return false;
    clip.setOffset (te::TimeDuration::fromSeconds (sourceStart * editBpm / sourceBpm));   // now in edit time
    clip.setLength (newLength, true);
    return true;
}

bool waitUntilPlayable (te::Edit& edit, int timeoutMs)
{
    const auto deadline = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
    for (;;)
    {
        bool pending = false;
        for (auto t : te::getAudioTracks (edit))
            for (auto c : t->getClips())
                if (auto a = dynamic_cast<te::AudioClipBase*> (c); a != nullptr && ! a->disabled.get())
                {
                    a->beginRenderingNewProxyIfNeeded();
                    if (a->isGeneratingPlaybackFile() && ! a->getPlaybackFile().getFile().existsAsFile())
                        pending = true;
                }
        if (! pending)
            return true;
        if (juce::Time::getMillisecondCounter() > deadline)
            return false;
        if (juce::MessageManager::existsAndIsCurrentThread())
            juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
        else
            juce::Thread::sleep (20);
    }
}
}
