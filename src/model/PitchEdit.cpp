#include "model/PitchEdit.h"
#include "model/PitchDetect.h"
#include "model/PitchShift.h"
#include "model/AudioClips.h"
#include "model/Language.h"

namespace imp::PitchEdit
{
static const juce::Identifier pitchID ("IMPPITCH"), noteID ("NOTE"), originalID ("original"), renderID ("render"),
                              startID ("start"), endID ("end"), centreID ("centre"), shiftID ("shift"), flattenID ("flatten");

static double median (std::vector<float> v)
{
    if (v.empty()) return 0.0;
    auto mid = v.begin() + (std::ptrdiff_t) (v.size() / 2);
    std::nth_element (v.begin(), mid, v.end());
    return *mid;
}

//==============================================================================
Analysis analyse (const juce::AudioBuffer<float>& buffer, double sr, float lowestHz)
{
    Analysis a;
    a.sampleRate = sr;
    const int n = buffer.getNumSamples();
    a.length = n / sr;
    if (n == 0 || sr <= 0.0) return a;

    std::vector<float> mono ((size_t) n, 0.0f);
    const int chans = std::max (1, buffer.getNumChannels());
    for (int c = 0; c < buffer.getNumChannels(); ++c)
        juce::FloatVectorOperations::addWithMultiply (mono.data(), buffer.getReadPointer (c), 1.0f / (float) chans, n);

    float peak = 0.0f;
    for (auto s : mono) peak = std::max (peak, std::abs (s));

    const int hop = std::max (32, juce::roundToInt (sr * 0.008));
    a.frameSeconds = hop / sr;
    const int frame = (int) std::ceil (2.0 * sr / lowestHz) + 8;
    const int numFrames = n / hop + 1;
    a.pitch.assign ((size_t) numFrames, -1.0f);
    if (peak < 1.0e-4f) return a;

    std::vector<float> window ((size_t) frame), workspace ((size_t) frame);
    for (int f = 0; f < numFrames; ++f)
    {
        const int from = f * hop - frame / 2;   // frame f is centred on its time
        double e = 0.0;
        for (int k = 0; k < frame; ++k)
        {
            const int i = from + k;
            const float x = (i >= 0 && i < n) ? mono[(size_t) i] : 0.0f;
            window[(size_t) k] = x;
            e += (double) x * x;
        }
        if (std::sqrt (e / frame) < peak * 0.02f)
            continue;
        const float hz = PitchDetect::detect (window.data(), frame, sr, lowestHz, 1200.0f, 0.15f, workspace.data());
        if (hz > 0.0f)
            a.pitch[(size_t) f] = (float) PitchDetect::hzToMidi (hz);
    }

    // Octave slips: a frame an octave away from its neighbours takes their pitch
    {
        auto p = a.pitch;
        for (int f = 0; f < numFrames; ++f)
        {
            if (p[(size_t) f] < 0.0f) continue;
            std::vector<float> around;
            for (int k = std::max (0, f - 3); k <= std::min (numFrames - 1, f + 3); ++k)
                if (p[(size_t) k] >= 0.0f) around.push_back (p[(size_t) k]);
            if (around.size() >= 4)
            {
                const auto m = (float) median (around);
                if (std::abs (p[(size_t) f] - m) > 7.0f)
                    a.pitch[(size_t) f] = m;
            }
        }
    }

    // Notes: frames that stay near the same pitch (vibrato and drift included)
    const auto& p = a.pitch;
    const int minFrames = std::max (4, (int) std::ceil (0.06 / a.frameSeconds));
    const int maxGap = std::max (2, (int) std::round (0.025 / a.frameSeconds));
    int i = 0;
    while (i < numFrames)
    {
        if (p[(size_t) i] < 0.0f) { ++i; continue; }

        std::vector<float> values { p[(size_t) i] };
        int j = i + 1, lastGood = i, misses = 0;
        while (j < numFrames)
        {
            const float x = p[(size_t) j];
            if (x < 0.0f)
            {
                if (++misses > maxGap) break;
                ++j;
                continue;
            }
            const std::vector<float> recent (values.end() - (std::ptrdiff_t) std::min<size_t> (values.size(), 10), values.end());
            const double ref = median (recent);
            if (std::abs (x - ref) < 0.9)
            {
                values.push_back (x);
                lastGood = j;
                misses = 0;
            }
            else
            {
                // A new note if the pitch stays away; a glitch otherwise
                bool away = true;
                for (int k = j; k < std::min (numFrames, j + 3); ++k)
                    if (p[(size_t) k] >= 0.0f && std::abs (p[(size_t) k] - ref) < 0.9) away = false;
                if (away || ++misses > maxGap) break;
            }
            ++j;
        }

        if (lastGood - i + 1 >= minFrames)
        {
            Note note;
            note.start = std::max (0.0, (i - 0.5) * a.frameSeconds);
            note.end = std::min (a.length, (lastGood + 0.5) * a.frameSeconds);
            // The note's own pitch: the middle of it (its ends are often slides)
            const size_t cut = values.size() >= 6 ? values.size() * 15 / 100 : 0;
            note.centre = median (std::vector<float> (values.begin() + (std::ptrdiff_t) cut, values.end() - (std::ptrdiff_t) cut));
            a.notes.push_back (note);
        }
        i = lastGood + 1;
    }
    return a;
}

static const Note* noteAt (const std::vector<Note>& notes, double t)
{
    for (auto& n : notes)
        if (t >= n.start && t < n.end) return &n;
    return nullptr;
}

float getEditedPitch (const Analysis& a, const std::vector<Note>& notes, int f)
{
    if (f < 0 || f >= (int) a.pitch.size()) return -1.0f;
    const float x = a.pitch[(size_t) f];
    if (x < 0.0f) return x;
    if (auto n = noteAt (notes, f * a.frameSeconds))
        return (float) (x + n->shift + n->flatten * (n->centre - x));
    return x;
}

//==============================================================================
/** Semitones to shift at each frame: each note's shift (gliding across the gaps between notes,
    softened where notes touch) plus the flattening of its vibrato. */
static std::vector<float> semitonesPerFrame (const Analysis& a, const std::vector<Note>& notes)
{
    const int numFrames = (int) a.pitch.size();
    std::vector<float> shift ((size_t) numFrames, 0.0f), flat ((size_t) numFrames, 0.0f);
    std::vector<int> owner ((size_t) numFrames, -1);

    for (int k = 0; k < (int) notes.size(); ++k)
    {
        auto& n = notes[(size_t) k];
        for (int f = std::max (0, (int) std::ceil (n.start / a.frameSeconds)); f < numFrames && f * a.frameSeconds < n.end; ++f)
        {
            owner[(size_t) f] = k;
            shift[(size_t) f] = n.shift;
            if (a.pitch[(size_t) f] >= 0.0f)
                flat[(size_t) f] = (float) (n.flatten * (n.centre - a.pitch[(size_t) f]));
        }
    }

    // Between notes: glide from one note's shift to the next (held before the first and after the last)
    int prev = -1;
    for (int f = 0; f <= numFrames; ++f)
    {
        if (f < numFrames && owner[(size_t) f] < 0) continue;
        const float from = prev >= 0 ? shift[(size_t) prev] : (f < numFrames ? shift[(size_t) f] : 0.0f);
        const float to = f < numFrames ? shift[(size_t) f] : from;
        for (int g = prev + 1; g < f; ++g)
            shift[(size_t) g] = from + (to - from) * (float) (g - prev) / (float) (f - prev);
        prev = f;
    }

    // Soften jumps (notes that touch) and the flattening, without delay (symmetric kernels)
    auto smooth = [numFrames] (std::vector<float>& v, int radius)
    {
        if (radius < 1) return;
        auto src = v;
        for (int f = 0; f < numFrames; ++f)
        {
            double sum = 0.0, weight = 0.0;
            for (int k = -radius; k <= radius; ++k)
            {
                const int g = juce::jlimit (0, numFrames - 1, f + k);
                const double w = radius + 1 - std::abs (k);
                sum += src[(size_t) g] * w;
                weight += w;
            }
            v[(size_t) f] = (float) (sum / weight);
        }
    };
    smooth (shift, std::max (1, (int) std::round (0.02 / a.frameSeconds)));
    smooth (flat, 1);

    for (int f = 0; f < numFrames; ++f)
        shift[(size_t) f] += flat[(size_t) f];
    return shift;
}

juce::AudioBuffer<float> render (const juce::AudioBuffer<float>& source, const Analysis& a, const std::vector<Note>& notes)
{
    const int n = source.getNumSamples(), chans = source.getNumChannels();
    juce::AudioBuffer<float> out (chans, n);
    out.clear();
    if (n == 0 || chans == 0 || a.pitch.empty())
    {
        out.makeCopyOf (source);
        return out;
    }

    const auto semis = semitonesPerFrame (a, notes);
    const int numFrames = (int) semis.size();
    const double sr = a.sampleRate;

    PeriodShifter shifter;
    shifter.prepare (sr, (int) std::ceil (sr / 50.0));
    const int latency = juce::roundToInt (shifter.getLatencySamples());

    auto* inL = source.getReadPointer (0);
    auto* inR = source.getReadPointer (std::min (1, chans - 1));
    auto* outL = out.getWritePointer (0);
    auto* outR = out.getWritePointer (std::min (1, chans - 1));

    for (int i = 0; i < n + latency; ++i)
    {
        // Settings for the input moment that comes out now
        const double t = (double) (i - latency) / sr / a.frameSeconds;
        const int f0 = juce::jlimit (0, numFrames - 1, (int) std::floor (t));
        const int f1 = std::min (numFrames - 1, f0 + 1);
        const double frac = juce::jlimit (0.0, 1.0, t - f0);
        const double s = semis[(size_t) f0] + (semis[(size_t) f1] - semis[(size_t) f0]) * frac;
        const float heard = a.pitch[(size_t) (frac < 0.5 ? f0 : f1)];
        shifter.setPeriod (heard >= 0.0f ? sr / PitchDetect::midiToHz (heard) : 0.0);
        const double rate = std::abs (s) < 1.0e-4 ? 1.0 : std::pow (2.0, s / 12.0);

        const float l = i < n ? inL[i] : 0.0f, r = i < n ? inR[i] : 0.0f;
        float ol, or_;
        shifter.process (l, r, rate, ol, or_);
        if (i >= latency)
        {
            outL[i - latency] = ol;
            if (chans > 1) outR[i - latency] = or_;
        }
    }
    return out;
}

void correctToScale (std::vector<Note>& notes, int key, int scale, float amount, float flatten, const juce::Array<int>* indices)
{
    for (int k = 0; k < (int) notes.size(); ++k)
    {
        if (indices != nullptr && ! indices->contains (k)) continue;
        auto& n = notes[(size_t) k];
        const int target = PitchDetect::nearestInScale (n.centre, key, scale);
        n.shift = (float) ((target - n.centre) * amount);
        n.flatten = flatten;
    }
}

//==============================================================================
bool canEdit (te::WaveAudioClip& clip, juce::String* why)
{
    auto fail = [why] (const juce::String& text) { if (why != nullptr) *why = text; return false; };
    if (AudioClips::isFollowingTempo (clip) || std::abs (clip.getSpeedRatio() - 1.0) > 1.0e-6)
        return fail ("Este clipe acompanha o andamento ou está esticado. Desligue isso na aba Áudio para editar a afinação."_t);
    if (AudioClips::isReversed (clip))
        return fail ("Este clipe está invertido. Desinverta na aba Áudio para editar a afinação."_t);
    if (std::abs (AudioClips::getTranspose (clip)) > 0.001f)
        return fail ("Este clipe está transposto. Volte a transposição para 0 na aba Áudio para editar a afinação."_t);
    if (AudioClips::isLooping (clip))
        return fail ("Este clipe está em loop. Desligue o loop na aba Áudio para editar a afinação."_t);
    if (! clip.getSourceFileReference().getFile().existsAsFile())
        return fail ("O arquivo deste clipe não foi encontrado."_t);
    return true;
}

static juce::ValueTree validState (te::WaveAudioClip& clip)
{
    auto v = clip.state.getChildWithName (pitchID);
    if (v.isValid() && v[renderID].toString() == clip.getSourceFileReference().getFile().getFullPathName()
        && juce::File (v[originalID].toString()).existsAsFile())
        return v;
    return {};
}

juce::File getOriginalFile (te::WaveAudioClip& clip)
{
    if (auto v = validState (clip); v.isValid())
        return juce::File (v[originalID].toString());
    return clip.getSourceFileReference().getFile();
}

bool hasEdits (te::WaveAudioClip& clip)
{
    return validState (clip).isValid();
}

bool loadOriginal (te::WaveAudioClip& clip, juce::AudioBuffer<float>& dest, double& sampleRate)
{
    std::unique_ptr<juce::AudioFormatReader> r (clip.edit.engine.getAudioFileFormatManager().readFormatManager.createReaderFor (getOriginalFile (clip)));
    if (r == nullptr || r->lengthInSamples <= 0 || r->lengthInSamples > (int64_t) 48000 * 60 * 20)
        return false;
    sampleRate = r->sampleRate;
    dest.setSize ((int) std::min (2u, std::max (1u, r->numChannels)), (int) r->lengthInSamples);
    r->read (&dest, 0, dest.getNumSamples(), 0, true, dest.getNumChannels() > 1);
    return true;
}

std::vector<Note> getSavedNotes (te::WaveAudioClip& clip)
{
    std::vector<Note> notes;
    for (auto c : validState (clip))
        if (c.hasType (noteID))
        {
            Note n;
            n.start = c[startID];
            n.end = c[endID];
            n.centre = c[centreID];
            n.shift = (float) (double) c[shiftID];
            n.flatten = (float) (double) c[flattenID];
            notes.push_back (n);
        }
    return notes;
}

bool apply (te::WaveAudioClip& clip, const juce::AudioBuffer<float>& original, const Analysis& a,
            const std::vector<Note>& notes, const juce::File& audioFolder)
{
    if (std::none_of (notes.begin(), notes.end(), [] (const Note& n) { return n.isEdited(); }))
    {
        revert (clip);
        return true;
    }

    const auto originalFile = getOriginalFile (clip);
    auto rendered = render (original, a, notes);

    audioFolder.createDirectory();
    auto file = audioFolder.getChildFile (juce::File::createLegalFileName (originalFile.getFileNameWithoutExtension()) + " - afinado.wav")
                           .getNonexistentSibling (false);
    {
        std::unique_ptr<juce::OutputStream> os (file.createOutputStream());
        if (os == nullptr) return false;
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (a.sampleRate)
                                                                                .withNumChannels (rendered.getNumChannels())
                                                                                .withBitsPerSample (24));
        if (writer == nullptr) return false;
        if (! writer->writeFromAudioSampleBuffer (rendered, 0, rendered.getNumSamples()))
            return false;
    }

    auto* um = &clip.edit.getUndoManager();
    juce::ValueTree v (pitchID);
    v.setProperty (originalID, originalFile.getFullPathName(), nullptr);
    v.setProperty (renderID, file.getFullPathName(), nullptr);
    for (auto& n : notes)
    {
        juce::ValueTree c (noteID);
        c.setProperty (startID, n.start, nullptr);
        c.setProperty (endID, n.end, nullptr);
        c.setProperty (centreID, n.centre, nullptr);
        c.setProperty (shiftID, n.shift, nullptr);
        c.setProperty (flattenID, n.flatten, nullptr);
        v.appendChild (c, nullptr);
    }

    clip.getSourceFileReference().setToFile (file, te::SourceFileReference::PathStyle::chooseBest, false);
    if (auto old = clip.state.getChildWithName (pitchID); old.isValid())
        clip.state.removeChild (old, um);
    clip.state.appendChild (v, um);
    return true;
}

void revert (te::WaveAudioClip& clip)
{
    auto* um = &clip.edit.getUndoManager();
    const auto original = getOriginalFile (clip);
    if (original != clip.getSourceFileReference().getFile() && original.existsAsFile())
        clip.getSourceFileReference().setToFile (original, te::SourceFileReference::PathStyle::chooseBest, false);
    if (auto old = clip.state.getChildWithName (pitchID); old.isValid())
        clip.state.removeChild (old, um);
}
}
