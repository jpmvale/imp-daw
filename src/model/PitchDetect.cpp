#include "model/PitchDetect.h"
#include <array>

namespace imp::PitchDetect
{
double hzToMidi (double hz)    { return 69.0 + 12.0 * std::log2 (hz / 440.0); }
double midiToHz (double midi)  { return 440.0 * std::pow (2.0, (midi - 69.0) / 12.0); }

float detect (const float* x, int n, double sr, float minHz, float maxHz, float threshold, float* workspace)
{
    const int maxTau = std::min (n / 2, (int) std::ceil (sr / minHz));
    const int minTau = std::max (2, (int) std::floor (sr / maxHz));
    const int w = n - maxTau;
    if (maxTau <= minTau + 2 || w < 32)
        return 0.0f;

    // Silence has no pitch
    double energy = 0.0;
    for (int i = 0; i < n; ++i) energy += (double) x[i] * x[i];
    if (energy / n < 1.0e-6)
        return 0.0f;

    // Cumulative mean normalised difference
    std::vector<float> local;
    if (workspace == nullptr)
    {
        local.resize ((size_t) maxTau + 2);
        workspace = local.data();
    }
    float* d = workspace;
    d[0] = 1.0f;
    double running = 0.0;
    for (int tau = 1; tau <= maxTau; ++tau)
    {
        double sum = 0.0;
        for (int i = 0; i < w; ++i)
        {
            const float diff = x[i] - x[i + tau];
            sum += (double) diff * diff;
        }
        running += sum;
        d[tau] = running > 0.0 ? (float) (sum * tau / running) : 1.0f;
    }

    int best = -1;
    for (int tau = minTau; tau < maxTau; ++tau)
        if (d[tau] < threshold)
        {
            while (tau + 1 < maxTau && d[tau + 1] < d[tau]) ++tau;
            best = tau;
            break;
        }
    if (best < 0)
        return 0.0f;

    // Parabolic interpolation around the dip
    double t = best;
    if (best > 1 && best < maxTau)
    {
        const double a = d[best - 1], b = d[best], c = d[best + 1];
        const double denom = a - 2.0 * b + c;
        if (std::abs (denom) > 1.0e-12)
            t += 0.5 * (a - c) / denom;
    }
    return (float) (sr / t);
}

juce::StringArray getScaleNames()
{
    return { juce::String::fromUTF8 ("Cromática (todas as notas)"), "Maior", "Menor",
             juce::String::fromUTF8 ("Pentatônica maior"), juce::String::fromUTF8 ("Pentatônica menor"), "Blues",
             juce::String::fromUTF8 ("Dórica"), juce::String::fromUTF8 ("Frígia"), juce::String::fromUTF8 ("Lídia"),
             juce::String::fromUTF8 ("Mixolídia"), juce::String::fromUTF8 ("Menor harmônica"), juce::String::fromUTF8 ("Menor melódica") };
}

const std::vector<int>& getScaleSteps (int scale)
{
    static const std::vector<std::vector<int>> steps
    {
        { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 },
        { 0, 2, 4, 5, 7, 9, 11 },
        { 0, 2, 3, 5, 7, 8, 10 },
        { 0, 2, 4, 7, 9 },
        { 0, 3, 5, 7, 10 },
        { 0, 3, 5, 6, 7, 10 },
        { 0, 2, 3, 5, 7, 9, 10 },
        { 0, 1, 3, 5, 7, 8, 10 },
        { 0, 2, 4, 6, 7, 9, 11 },
        { 0, 2, 4, 5, 7, 9, 10 },
        { 0, 2, 3, 5, 7, 8, 11 },
        { 0, 2, 3, 5, 7, 9, 11 },
    };
    return steps[(size_t) juce::jlimit (0, (int) steps.size() - 1, scale)];
}

int nearestInScale (double midi, int key, int scale)
{
    const auto& steps = getScaleSteps (scale);
    int best = juce::roundToInt (midi);
    double bestDist = 1.0e9;
    const int centre = juce::roundToInt (midi);
    for (int note = centre - 6; note <= centre + 6; ++note)
    {
        const int pc = ((note - key) % 12 + 12) % 12;
        if (std::find (steps.begin(), steps.end(), pc) == steps.end()) continue;
        const double dist = std::abs (note - midi);
        if (dist < bestDist - 1.0e-9) { bestDist = dist; best = note; }
    }
    return best;
}

static std::vector<float> toMono (const juce::AudioBuffer<float>& b)
{
    std::vector<float> m ((size_t) b.getNumSamples(), 0.0f);
    const int chans = std::max (1, b.getNumChannels());
    for (int c = 0; c < b.getNumChannels(); ++c)
    {
        auto* src = b.getReadPointer (c);
        for (int i = 0; i < b.getNumSamples(); ++i)
            m[(size_t) i] += src[i] / (float) chans;
    }
    return m;
}

std::vector<Note> melodyToNotes (const juce::AudioBuffer<float>& buffer, double sr)
{
    const auto mono = toMono (buffer);
    const int frame = (int) std::ceil (2.0 * sr / 60.0);   // down to ~60 Hz
    const int hop = std::max (64, (int) (sr * 0.01));       // 10 ms
    std::vector<Note> notes;
    if ((int) mono.size() < frame) return notes;

    float peak = 0.0f;
    for (auto s : mono) peak = std::max (peak, std::abs (s));
    if (peak <= 0.0f) return notes;

    // Pitch and level per frame
    struct F { double midi; float rms; };
    std::vector<F> frames;
    for (int pos = 0; pos + frame <= (int) mono.size(); pos += hop)
    {
        double e = 0.0;
        for (int i = 0; i < frame; ++i) e += (double) mono[(size_t) (pos + i)] * mono[(size_t) (pos + i)];
        const float rms = (float) std::sqrt (e / frame);
        const float hz = rms > peak * 0.03f ? detect (mono.data() + pos, frame, sr, 60.0f, 1500.0f, 0.15f) : 0.0f;
        frames.push_back ({ hz > 0.0f ? hzToMidi (hz) : -1.0, rms });
    }

    // Group frames that stay on the same note; short blips are ignored
    const double frameSeconds = hop / sr;
    const double offsetSeconds = frame * 0.5 / sr;   // a frame's pitch belongs to its middle
    const int minFrames = std::max (3, (int) std::round (0.05 / frameSeconds));
    size_t i = 0;
    while (i < frames.size())
    {
        if (frames[i].midi < 0.0) { ++i; continue; }
        const int pitch = juce::roundToInt (frames[i].midi);
        size_t j = i;
        float loudest = 0.0f;
        int misses = 0;
        size_t lastGood = i;
        while (j < frames.size())
        {
            const bool same = frames[j].midi >= 0.0 && std::abs (frames[j].midi - pitch) < 0.6;
            if (same) { misses = 0; lastGood = j; loudest = std::max (loudest, frames[j].rms); }
            else if (++misses > 2) break;   // tolerate a couple of glitchy frames
            ++j;
        }
        const int count = (int) (lastGood - i + 1);
        if (count >= minFrames)
        {
            const double start = std::max (0.0, i * frameSeconds + offsetSeconds - frame * 0.5 / sr);
            notes.push_back ({ start, count * frameSeconds, pitch, juce::jlimit (0.2f, 1.0f, 0.3f + 0.7f * loudest / peak * 1.4f) });
        }
        i = lastGood + 1;
    }
    return notes;
}

std::vector<Hit> findHits (const juce::AudioBuffer<float>& buffer, double sr)
{
    const auto mono = toMono (buffer);
    std::vector<Hit> hits;
    const int hop = std::max (32, (int) (sr * 0.005));   // 5 ms
    const int span = 4;                                   // 20 ms before / after
    const int numHops = (int) mono.size() / hop;
    if (numHops < span * 3) return hits;

    // Energy per hop in three bands: low (kick), middle (snare body, voice), high (hi-hat, noise)
    juce::IIRFilter low1, low2, mid1, mid2, high1, high2;
    low1.setCoefficients (juce::IIRCoefficients::makeLowPass (sr, 150.0));
    low2.setCoefficients (juce::IIRCoefficients::makeLowPass (sr, 150.0));
    mid1.setCoefficients (juce::IIRCoefficients::makeHighPass (sr, 150.0));
    mid2.setCoefficients (juce::IIRCoefficients::makeLowPass (sr, 5000.0));
    high1.setCoefficients (juce::IIRCoefficients::makeHighPass (sr, 5000.0));
    high2.setCoefficients (juce::IIRCoefficients::makeHighPass (sr, 5000.0));
    std::vector<std::array<double, 3>> e ((size_t) numHops);
    for (int h = 0; h < numHops; ++h)
    {
        std::array<double, 3> sum { 0.0, 0.0, 0.0 };
        for (int k = 0; k < hop; ++k)
        {
            const float x = mono[(size_t) (h * hop + k)];
            const float l = low2.processSingleSampleRaw (low1.processSingleSampleRaw (x));
            const float m = mid2.processSingleSampleRaw (mid1.processSingleSampleRaw (x));
            const float hi = high2.processSingleSampleRaw (high1.processSingleSampleRaw (x));
            sum[0] += (double) l * l; sum[1] += (double) m * m; sum[2] += (double) hi * hi;
        }
        e[(size_t) h] = sum;
    }

    // How much each band grows from the 20 ms before to the 20 ms after each hop
    auto window = [&] (int from, int band)
    {
        double s = 0.0;
        for (int h = std::max (0, from); h < std::min (numHops, from + span); ++h) s += e[(size_t) h][(size_t) band];
        return s;
    };
    std::vector<std::array<double, 3>> rise ((size_t) numHops);
    std::array<double, 3> maxAfter { 1.0e-12, 1.0e-12, 1.0e-12 };
    double maxTotal = 1.0e-12;
    for (int h = 0; h < numHops; ++h)
    {
        double total = 0.0;
        for (int b = 0; b < 3; ++b)
        {
            const double after = window (h, b), before = window (h - span, b);
            rise[(size_t) h][(size_t) b] = std::max (0.0, after - 1.5 * before);
            maxAfter[(size_t) b] = std::max (maxAfter[(size_t) b], after);
            total += after;
        }
        maxTotal = std::max (maxTotal, total);
    }

    // Onset strength: the growth of each band, relative to how loud that band gets in the clip
    std::vector<double> d ((size_t) numHops, 0.0);
    for (int h = 0; h < numHops; ++h)
        for (int b = 0; b < 3; ++b)
            d[(size_t) h] += rise[(size_t) h][(size_t) b] / maxAfter[(size_t) b];

    const int near = (int) std::ceil (0.03 * sr / hop);   // peaks closer than 30 ms are one hit
    for (int h = 0; h < numHops; ++h)
    {
        if (d[(size_t) h] < 0.12) continue;
        bool isPeak = true;
        for (int k = std::max (0, h - near); k <= std::min (numHops - 1, h + near) && isPeak; ++k)
            if (d[(size_t) k] > d[(size_t) h] || (d[(size_t) k] == d[(size_t) h] && k < h)) isPeak = false;
        if (! isPeak) continue;

        // The onset is where the growth starts: step back while it is still rising
        int start = h;
        while (start > 0 && h - start < near && d[(size_t) start - 1] > d[(size_t) h] * 0.5) --start;

        const auto& r = rise[(size_t) h];
        const double sum = r[0] + r[1] + r[2] + 1.0e-12;
        const double lowShare = r[0] / sum, highShare = r[2] / sum;
        const int kind = lowShare > 0.4 ? 0 : (highShare > 0.7 ? 2 : 1);
        const double loud = window (h, 0) + window (h, 1) + window (h, 2);
        hits.push_back ({ (double) start * hop / sr, juce::jlimit (0.1f, 1.0f, (float) std::sqrt (loud / maxTotal)), kind });
    }
    return hits;
}
}
