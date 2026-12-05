#include "model/PitchDetect.h"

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
             juce::String::fromUTF8 ("Pentatônica maior"), juce::String::fromUTF8 ("Pentatônica menor"), "Blues" };
}

static const std::vector<int>& scaleSteps (int scale)
{
    static const std::vector<std::vector<int>> steps
    {
        { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 },
        { 0, 2, 4, 5, 7, 9, 11 },
        { 0, 2, 3, 5, 7, 8, 10 },
        { 0, 2, 4, 7, 9 },
        { 0, 3, 5, 7, 10 },
        { 0, 3, 5, 6, 7, 10 },
    };
    return steps[(size_t) juce::jlimit (0, (int) steps.size() - 1, scale)];
}

int nearestInScale (double midi, int key, int scale)
{
    const auto& steps = scaleSteps (scale);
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
    if ((int) mono.size() < hop * 4) return hits;

    // Energy envelope and a rough "how bright" measure (zero crossings) per hop
    std::vector<float> env, bright;
    for (int pos = 0; pos + hop <= (int) mono.size(); pos += hop)
    {
        double e = 0.0; int zc = 0;
        for (int k = 0; k < hop; ++k)
        {
            const float s = mono[(size_t) (pos + k)];
            e += (double) s * s;
            if (k > 0 && (s < 0.0f) != (mono[(size_t) (pos + k - 1)] < 0.0f)) ++zc;
        }
        env.push_back ((float) std::sqrt (e / hop));
        bright.push_back ((float) zc / hop);
    }
    float peak = 0.0f;
    for (auto e : env) peak = std::max (peak, e);
    if (peak <= 0.0f) return hits;

    const int refractory = (int) std::ceil (0.06 * sr / hop);   // one hit per 60 ms at most
    int last = -refractory;
    for (size_t i = 1; i < env.size(); ++i)
    {
        const float prev = env[i - 1], now = env[i];
        const float rise = now - prev;
        if (rise > peak * 0.12f && now > prev * 1.8f && (int) i - last >= refractory)
        {
            // Strength and colour from the next ~30 ms
            float top = now, zc = 0.0f;
            const size_t end = std::min (env.size(), i + (size_t) std::max (1, (int) (0.03 * sr / hop)));
            for (size_t k = i; k < end; ++k) { top = std::max (top, env[k]); zc += bright[k]; }
            zc /= (float) (end - i);
            const double hz = zc * sr / 2.0;   // zero-crossing rate as a frequency
            const int kind = hz < 250.0 ? 0 : (hz < 2500.0 ? 1 : 2);
            hits.push_back ({ (double) (i - 1) * hop / sr, juce::jlimit (0.1f, 1.0f, top / peak), kind });
            last = (int) i;
        }
    }
    return hits;
}
}
