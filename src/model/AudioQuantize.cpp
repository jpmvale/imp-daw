#include "model/AudioQuantize.h"
#include "model/ClipEdit.h"
#include "model/AudioClips.h"
#include "model/PitchDetect.h"

namespace imp::AudioQuantize
{
juce::Array<double> findOnsets (te::WaveAudioClip& clip)
{
    juce::Array<double> result;
    std::unique_ptr<juce::AudioFormatReader> r (clip.edit.engine.getAudioFileFormatManager().readFormatManager.createReaderFor (clip.getOriginalFile()));
    if (r == nullptr || r->lengthInSamples <= 0 || r->lengthInSamples > (juce::int64) r->sampleRate * 600)
        return result;

    juce::AudioBuffer<float> all ((int) r->numChannels, (int) r->lengthInSamples);
    r->read (&all, 0, all.getNumSamples(), 0, true, true);
    juce::AudioBuffer<float> mono (1, all.getNumSamples());
    mono.clear();
    for (int c = 0; c < all.getNumChannels(); ++c)
        mono.addFrom (0, 0, all, c, 0, all.getNumSamples(), 1.0f / (float) all.getNumChannels());

    // The hit finder works in 5 ms steps: look around each hit for where the attack really starts
    const double sr = r->sampleRate;
    const auto* x = mono.getReadPointer (0);
    const int n = mono.getNumSamples();
    for (auto& h : PitchDetect::findHits (mono, sr))
    {
        const double from = std::max (h.time - 0.03, result.isEmpty() ? 0.0 : result.getLast() + 0.03);
        const int a = juce::jlimit (0, n, (int) (from * sr)), b = juce::jlimit (0, n, (int) ((h.time + 0.05) * sr));
        if (b <= a) continue;
        float peak = 0.0f;
        for (int i = a; i < b; ++i) peak = std::max (peak, std::abs (x[i]));
        int first = a;
        while (first < b && std::abs (x[first]) < 0.2f * peak) ++first;
        // Step back to where the wave starts (the last near-zero sample before the attack)
        while (first > a && std::abs (x[first - 1]) > 0.02f * peak) --first;
        const double t = first / sr;
        if (result.isEmpty() || t - result.getLast() > 0.05)
            result.add (t);
    }
    return result;
}

juce::Array<te::WaveAudioClip*> quantize (te::WaveAudioClip& clip, double gridBeats, float strength)
{
    juce::Array<te::WaveAudioClip*> pieces { &clip };
    if (gridBeats <= 0.0 || clip.isLooping() || clip.getIsReversed())
        return pieces;

    auto& ts = clip.edit.tempoSequence;
    const auto pos = clip.getPosition();
    const double ratio = AudioClips::getSourceSecondsPerEditSecond (clip);
    const double from = pos.getOffset().inSeconds() * (clip.getAutoTempo() ? ratio : 1.0);   // source seconds
    strength = juce::jlimit (0.0f, 1.0f, strength);

    // Where each hit is in the song now, and where it should go
    struct Cut { te::TimePosition at, target; };
    std::vector<Cut> cuts;
    for (auto src : findOnsets (clip))
    {
        const auto at = pos.getStart() + te::TimeDuration::fromSeconds ((src - from) / ratio);
        if (at <= pos.getStart() + te::TimeDuration::fromSeconds (0.01) || at >= pos.getEnd() - te::TimeDuration::fromSeconds (0.02))
            continue;
        const double beat = ts.toBeats (at).inBeats();
        const double snapped = std::round (beat / gridBeats) * gridBeats;
        const auto target = ts.toTime (te::BeatPosition::fromBeats (beat + (snapped - beat) * strength));
        cuts.push_back ({ at, target });
    }

    // Cut right to left, so the clip on the left keeps being the one to cut
    std::vector<te::WaveAudioClip*> right;
    for (auto c = cuts.rbegin(); c != cuts.rend(); ++c)
    {
        auto piece = dynamic_cast<te::WaveAudioClip*> (ClipEdit::split (clip, c->at));
        right.insert (right.begin(), piece);
    }

    // Move the pieces left to right; a piece that moves earlier shortens the one before it
    te::WaveAudioClip* previous = &clip;
    const auto fade = te::TimeDuration::fromSeconds (0.004);
    for (size_t i = 0; i < cuts.size(); ++i)
    {
        auto piece = right[i];
        if (piece == nullptr)
            continue;
        auto target = std::max (cuts[i].target, previous->getPosition().getStart() + te::TimeDuration::fromSeconds (0.01));
        piece->setStart (target, false, true);
        if (previous->getPosition().getEnd() > target)
            previous->setEnd (target, true);
        previous->setFadeOut (std::min (fade, previous->getPosition().getLength() * 0.5));   // no click where it stops
        pieces.add (piece);
        previous = piece;
    }
    return pieces;
}
}
