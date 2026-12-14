#include "model/AudioWarp.h"
#include "model/AudioClips.h"
#include "model/AudioQuantize.h"

JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE ("-Wshadow", "-Wconversion", "-Wsign-conversion", "-Wfloat-equal", "-Wunused-parameter",
                                     "-Wimplicit-float-conversion", "-Wshorten-64-to-32", "-Wextra-semi", "-Wunused-variable",
                                     "-Wpedantic", "-Wclass-memaccess")
JUCE_BEGIN_IGNORE_WARNINGS_MSVC (4127 4244 4267 4305 4456 4458)
#include "../../libs/tracktion_engine/modules/tracktion_engine/3rd_party/signalsmith-stretch/signalsmith-stretch.h"
JUCE_END_IGNORE_WARNINGS_MSVC
JUCE_END_IGNORE_WARNINGS_GCC_LIKE

namespace imp::AudioWarp
{
namespace
{
    const juce::Identifier warpID ("IMPWARP"), originalID ("original"), renderID ("render"), bpmID ("bpm"), markersID ("markers");

    juce::ValueTree getState (te::WaveAudioClip& clip)   { return clip.state.getChildWithName (warpID); }

    juce::String toString (const Markers& m)
    {
        juce::StringArray s;
        for (auto& k : m) s.add (juce::String (k.source, 6) + ":" + juce::String (k.beat, 6));
        return s.joinIntoString (" ");
    }

    Markers fromString (const juce::String& text)
    {
        Markers m;
        for (auto& t : juce::StringArray::fromTokens (text, " ", {}))
            if (t.containsChar (':'))
                m.push_back ({ t.upToFirstOccurrenceOf (":", false, false).getDoubleValue(), t.fromFirstOccurrenceOf (":", false, false).getDoubleValue() });
        return m;
    }

    double fileSeconds (te::Engine& engine, const juce::File& f)
    {
        te::AudioFile af (engine, f);
        return af.isValid() ? af.getLength() : 0.0;
    }

    bool readFile (const juce::File& f, juce::AudioBuffer<float>& buffer, double& sampleRate)
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (f));
        if (reader == nullptr || reader->lengthInSamples <= 0)
            return false;
        buffer.setSize ((int) std::min (2u, reader->numChannels), (int) reader->lengthInSamples);
        reader->read (&buffer, 0, buffer.getNumSamples(), 0, true, buffer.getNumChannels() > 1);
        sampleRate = reader->sampleRate;
        return true;
    }

    /** Markers in order, starting at the start of the audio, each beat after the last. */
    Markers tidy (Markers m, double sourceLength)
    {
        std::sort (m.begin(), m.end(), [] (const Marker& a, const Marker& b) { return a.source < b.source; });
        Markers out;
        for (auto& k : m)
        {
            if (k.source < 0.0 || k.source > sourceLength + 1.0e-6) continue;
            if (! out.empty() && (k.source - out.back().source < 0.005 || k.beat - out.back().beat < 1.0 / 64.0)) continue;
            out.push_back (k);
        }
        if (out.empty() || out.front().source > 1.0e-9)
            out.insert (out.begin(), { 0.0, 0.0 });
        out.front() = { 0.0, std::max (0.0, out.front().beat) };
        return out;
    }

    bool isIdentity (const Markers& m, double bpm)
    {
        for (auto& k : m)
            if (std::abs (k.source * bpm / 60.0 - k.beat) > 1.0e-4)
                return false;
        return true;
    }

    /** Pointers into a buffer from a sample on, for the stretcher. */
    struct Channels
    {
        const float* const* data;
        int offset;
        const float* operator[] (int c) const   { return data[c] + offset; }
    };
    struct OutChannels
    {
        float* const* data;
        float* operator[] (int c) const         { return data[c]; }
    };
}

//==============================================================================
double beatToSource (const Markers& m, double beat)
{
    if (m.size() < 2) return m.empty() ? 0.0 : m.front().source + (beat - m.front().beat);
    size_t i = 0;
    while (i + 2 < m.size() && beat > m[i + 1].beat) ++i;
    const auto& a = m[i];
    const auto& b = m[i + 1];
    const double span = b.beat - a.beat;
    return span > 0.0 ? a.source + (beat - a.beat) * (b.source - a.source) / span : a.source;
}

double sourceToBeat (const Markers& m, double source)
{
    if (m.size() < 2) return m.empty() ? 0.0 : m.front().beat + (source - m.front().source);
    size_t i = 0;
    while (i + 2 < m.size() && source > m[i + 1].source) ++i;
    const auto& a = m[i];
    const auto& b = m[i + 1];
    const double span = b.source - a.source;
    return span > 0.0 ? a.beat + (source - a.source) * (b.beat - a.beat) / span : a.beat;
}

juce::AudioBuffer<float> render (const juce::AudioBuffer<float>& original, double sr, const Markers& markers, double bpm)
{
    const int channels = original.getNumChannels(), inLength = original.getNumSamples();
    const double secondsPerBeat = 60.0 / bpm;
    auto outPos = [&] (double beat) { return (int) std::llround (beat * secondsPerBeat * sr); };
    auto inPos = [&] (double source) { return (int) std::llround (source * sr); };

    // The markers, plus the end of the audio at the last stretch's speed
    Markers m = markers;
    const double sourceLength = inLength / sr;
    if (m.back().source < sourceLength - 1.0e-6)
    {
        const double slope = m.size() >= 2 ? (m.back().beat - m[m.size() - 2].beat) / std::max (1.0e-6, m.back().source - m[m.size() - 2].source)
                                           : bpm / 60.0;
        m.push_back ({ sourceLength, m.back().beat + (sourceLength - m.back().source) * slope });
    }

    const int outLength = outPos (m.back().beat);
    juce::AudioBuffer<float> out (channels, std::max (1, outLength));
    out.clear();

    constexpr int fade = 256;                         // crossfade between stretches
    const int context = (int) (0.25 * sr);            // audio around each stretch, so short ones sound right
    signalsmith::stretch::SignalsmithStretch<float> stretch;
    stretch.presetDefault (channels, (float) sr);

    // Leading silence before the first marker's beat stays silent
    for (size_t i = 0; i + 1 < m.size(); ++i)
    {
        const int in0 = inPos (m[i].source), in1 = inPos (m[i + 1].source);
        const int out0 = outPos (m[i].beat), out1 = outPos (m[i + 1].beat);
        const int inLen = in1 - in0, outLen = out1 - out0;
        if (inLen <= 0 || outLen <= 0) continue;

        const bool last = i + 2 == m.size();
        const int tail = last ? 0 : fade;
        const double rate = inLen / (double) outLen;  // > 1: faster
        juce::AudioBuffer<float> piece (channels, outLen + tail);

        if (std::abs (rate - 1.0) < 1.0e-4)
        {
            for (int c = 0; c < channels; ++c)
                for (int s = 0; s < outLen + tail; ++s)
                    piece.setSample (c, s, in0 + s < inLength ? original.getSample (c, in0 + s) : 0.0f);
        }
        else
        {
            // Stretch a window with context on both sides at this rate, keep the part we need
            const int winStart = std::max (0, in0 - context);
            const int winEnd = std::min (inLength, in1 + (int) std::ceil (tail * rate) + context);
            const int winLen = winEnd - winStart;
            const int winOut = std::max (1, (int) std::llround (winLen / rate));
            juce::AudioBuffer<float> stretched (channels, winOut);
            stretched.clear();
            Channels input { original.getArrayOfReadPointers(), winStart };
            OutChannels output { stretched.getArrayOfWritePointers() };
            if (! stretch.exact (input, winLen, output, winOut))
            {
                // Too short for the stretcher: resample (changes the pitch of a tiny bit)
                for (int c = 0; c < channels; ++c)
                    for (int s = 0; s < winOut; ++s)
                    {
                        const double x = s * rate;
                        const int i0 = (int) x;
                        const float f = (float) (x - i0);
                        const float a = winStart + i0 < inLength ? original.getSample (c, winStart + i0) : 0.0f;
                        const float b = winStart + i0 + 1 < inLength ? original.getSample (c, winStart + i0 + 1) : a;
                        stretched.setSample (c, s, a + (b - a) * f);
                    }
            }
            const int from = (int) std::llround ((in0 - winStart) / rate);
            for (int c = 0; c < channels; ++c)
                for (int s = 0; s < outLen + tail; ++s)
                    piece.setSample (c, s, from + s < winOut ? stretched.getSample (c, from + s) : 0.0f);
        }

        // Overlap-add: fade in over the previous stretch's tail, fade out our own tail
        for (int c = 0; c < channels; ++c)
            for (int s = 0; s < outLen + tail; ++s)
            {
                const int o = out0 + s;
                if (o < 0 || o >= out.getNumSamples()) continue;
                float g = 1.0f;
                if (i > 0 && s < fade) g = (float) s / fade;
                if (s >= outLen) g = 1.0f - (float) (s - outLen) / fade;
                out.addSample (c, o, piece.getSample (c, s) * g);
            }
    }
    return out;
}

//==============================================================================
juce::File getOriginalFile (te::WaveAudioClip& clip)
{
    auto v = getState (clip);
    if (v.isValid() && v[renderID].toString() == clip.getSourceFileReference().getFile().getFullPathName()
        && juce::File (v[originalID].toString()).existsAsFile())
        return juce::File (v[originalID].toString());
    return clip.getSourceFileReference().getFile();
}

bool isWarped (te::WaveAudioClip& clip)
{
    return getOriginalFile (clip) != clip.getSourceFileReference().getFile();
}

double getBpm (te::WaveAudioClip& clip)
{
    if (isWarped (clip))
        return (double) getState (clip)[bpmID];
    if (AudioClips::isFollowingTempo (clip) && AudioClips::getSourceBpm (clip) > 0.0)
        return AudioClips::getSourceBpm (clip);
    return clip.edit.tempoSequence.getBpmAt (clip.getPosition().getStart());
}

Markers getMarkers (te::WaveAudioClip& clip)
{
    if (isWarped (clip))
        if (auto m = fromString (getState (clip)[markersID].toString()); m.size() >= 2)
            return m;

    const double length = fileSeconds (clip.edit.engine, getOriginalFile (clip));
    const double bpm = getBpm (clip);
    return { { 0.0, 0.0 }, { length, length * bpm / 60.0 } };
}

bool apply (te::WaveAudioClip& clip, Markers markers, double bpm, const juce::File& audioFolder)
{
    if (bpm <= 0.0 || AudioClips::isReversed (clip))
        return false;

    const auto originalFile = getOriginalFile (clip);
    const double length = fileSeconds (clip.edit.engine, originalFile);
    if (length <= 0.0)
        return false;
    markers = tidy (markers, length);
    if (markers.size() < 2)
        return false;

    auto* um = &clip.edit.getUndoManager();
    const bool wasFollowing = AudioClips::isFollowingTempo (clip);

    if (isIdentity (markers, bpm))
    {
        // Nothing moved: the original plays (at the warp tempo, as before)
        revert (clip);
        if (wasFollowing || std::abs (bpm - clip.edit.tempoSequence.getBpmAt (clip.getPosition().getStart())) > 1.0e-3)
            AudioClips::setFollowTempo (clip, true, bpm);
        return true;
    }

    juce::AudioBuffer<float> original;
    double sr = 44100.0;
    if (! readFile (originalFile, original, sr))
        return false;
    auto rendered = render (original, sr, markers, bpm);

    // A name per set of markers, so undo finds the earlier render still there
    const auto key = juce::String::toHexString ((juce::int64) juce::DefaultHashFunctions::generateHash (toString (markers) + juce::String (bpm, 4) + originalFile.getFullPathName(), 0x7fffffff));
    audioFolder.createDirectory();
    auto file = audioFolder.getChildFile (juce::File::createLegalFileName (originalFile.getFileNameWithoutExtension()) + " - warp " + key + ".wav");
    if (! file.existsAsFile())
    {
        std::unique_ptr<juce::OutputStream> os (file.createOutputStream());
        if (os == nullptr) return false;
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (sr)
                                                                                .withNumChannels (rendered.getNumChannels())
                                                                                .withBitsPerSample (24));
        if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (rendered, 0, rendered.getNumSamples()))
            return false;
    }

    juce::ValueTree v (warpID);
    v.setProperty (originalID, originalFile.getFullPathName(), nullptr);
    v.setProperty (renderID, file.getFullPathName(), nullptr);
    v.setProperty (bpmID, bpm, nullptr);
    v.setProperty (markersID, toString (markers), nullptr);

    clip.getSourceFileReference().setToFile (file, te::SourceFileReference::PathStyle::chooseBest, false);
    if (auto old = getState (clip); old.isValid())
        clip.state.removeChild (old, um);
    clip.state.appendChild (v, um);

    // The render has its beats at the warp tempo: follow the project from there
    AudioClips::setFollowTempo (clip, true, bpm);
    AudioClips::setSourceBpm (clip, bpm);
    return true;
}

int addMarker (te::WaveAudioClip& clip, double beat, const juce::File& audioFolder)
{
    auto m = getMarkers (clip);
    const double source = beatToSource (m, beat);
    for (auto& k : m)
        if (std::abs (k.beat - beat) < 1.0 / 64.0)
            return -1;
    m.push_back ({ source, beat });
    std::sort (m.begin(), m.end(), [] (const Marker& a, const Marker& b) { return a.source < b.source; });
    if (! apply (clip, m, getBpm (clip), audioFolder))
        return -1;
    auto now = getMarkers (clip);
    for (size_t i = 0; i < now.size(); ++i)
        if (std::abs (now[i].source - source) < 1.0e-4)
            return (int) i;
    return -1;
}

bool moveMarker (te::WaveAudioClip& clip, int index, double beat, const juce::File& audioFolder)
{
    auto m = getMarkers (clip);
    if (! juce::isPositiveAndBelow (index, (int) m.size()) || index == 0)
        return false;
    const double low = m[(size_t) index - 1].beat + 1.0 / 32.0;
    const double high = (size_t) index + 1 < m.size() ? m[(size_t) index + 1].beat - 1.0 / 32.0 : 1.0e9;
    if (low > high)
        return false;
    m[(size_t) index].beat = juce::jlimit (low, high, beat);
    return apply (clip, m, getBpm (clip), audioFolder);
}

bool removeMarker (te::WaveAudioClip& clip, int index, const juce::File& audioFolder)
{
    auto m = getMarkers (clip);
    if (index <= 0 || index >= (int) m.size() - 1)
        return false;
    m.erase (m.begin() + index);
    return apply (clip, m, getBpm (clip), audioFolder);
}

bool warpToGrid (te::WaveAudioClip& clip, double gridBeats, float strength, const juce::File& audioFolder)
{
    // Hits are found in the file that plays now: map them back to the original
    const auto current = getMarkers (clip);
    const double bpm = getBpm (clip);
    if (isWarped (clip))
        revert (clip);
    auto onsets = AudioQuantize::findOnsets (clip);

    Markers m { current.front() };
    for (auto s : onsets)
    {
        if (s <= 0.01) continue;
        const double beat = sourceToBeat (current, s);
        const double grid = std::round (beat / gridBeats) * gridBeats;
        m.push_back ({ s, beat + (grid - beat) * juce::jlimit (0.0f, 1.0f, strength) });
    }
    m.push_back (current.back());
    return apply (clip, m, bpm, audioFolder);
}

void revert (te::WaveAudioClip& clip)
{
    auto* um = &clip.edit.getUndoManager();
    const auto original = getOriginalFile (clip);
    if (original != clip.getSourceFileReference().getFile() && original.existsAsFile())
    {
        const double bpm = (double) getState (clip)[bpmID];
        clip.getSourceFileReference().setToFile (original, te::SourceFileReference::PathStyle::chooseBest, false);
        if (bpm > 0.0)
            AudioClips::setSourceBpm (clip, bpm);
    }
    if (auto old = getState (clip); old.isValid())
        clip.state.removeChild (old, um);
}
}
