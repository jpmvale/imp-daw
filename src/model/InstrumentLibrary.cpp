#include "model/InstrumentLibrary.h"

namespace imp::InstrumentLibrary
{
namespace
{
    constexpr double sr = 44100.0;
    constexpr double twoPi = juce::MathConstants<double>::twoPi;

    double hz (int midi) { return 440.0 * std::pow (2.0, (midi - 69) / 12.0); }

    struct Rng
    {
        juce::uint32 s;
        explicit Rng (juce::uint32 seed) : s (seed * 2654435761u + 1u) {}
        float next() { s = s * 1664525u + 1013904223u; return (float) ((s >> 8) & 0xffff) / 32768.0f - 1.0f; }
    };

    /** A sine partial by rotation (fast and exact enough for a few seconds). */
    struct Partial
    {
        double c, s, x = 0, y = 1;   // (x, y) = (sin, cos) of the phase, turned by the step each sample
        Partial (double freq, double phase)
        {
            c = std::cos (twoPi * freq / sr); s = std::sin (twoPi * freq / sr);
            x = std::sin (phase); y = std::cos (phase);
        }
        double next()
        {
            const double v = x;
            const double nx = x * c + y * s, ny = y * c - x * s;
            x = nx; y = ny;
            return v;
        }
    };

    void normalise (juce::AudioBuffer<float>& b, float peak)
    {
        const float m = b.getMagnitude (0, b.getNumSamples());
        if (m > 0.0f) b.applyGain (peak / m);
    }

    void fadeOut (juce::AudioBuffer<float>& b, double seconds)
    {
        const int n = std::min (b.getNumSamples(), (int) (seconds * sr));
        b.applyGainRamp (b.getNumSamples() - n, n, 1.0f, 0.0f);
    }

    // ------------------------------------------------------------------ piano
    juce::AudioBuffer<float> piano (int midi)
    {
        const double f0 = hz (midi);
        const double baseDecay = juce::jlimit (0.7, 9.0, 7.0 * std::pow (2.0, -(midi - 36) / 16.0));
        const double seconds = std::min (6.0, baseDecay * 1.3 + 0.3);
        const int n = (int) (seconds * sr);
        const int strings = midi >= 40 ? 3 : (midi >= 28 ? 2 : 1);
        const double detune[] = { 0.0, 0.9, -0.8 };
        const double B = 0.00012 * std::pow (2.0, (midi - 60) / 14.0);   // inharmonicity: stiffer strings up high
        const int maxPartials = std::max (1, std::min (40, (int) (sr / 2.3 / f0)));

        juce::AudioBuffer<float> out (1, n);
        out.clear();
        auto* d = out.getWritePointer (0);
        Rng rng ((juce::uint32) midi);

        for (int k = 1; k <= maxPartials; ++k)
        {
            const double fk = k * f0 * std::sqrt ((1.0 + B * k * k) / (1.0 + B));   // fundamental exactly on pitch
            if (fk > sr * 0.45) break;
            // Hammer struck near 1/8 of the string; brighter in the middle of the keyboard
            const double amp = std::abs (std::sin (juce::MathConstants<double>::pi * k * 0.12)) / std::pow (k, 0.85)
                             * std::exp (-(k - 1) * 0.04 * std::pow (2.0, (midi - 60) / 24.0));
            const double tLong = baseDecay / (1.0 + 0.12 * (k - 1));
            const double tShort = tLong * 0.22;
            for (int sIdx = 0; sIdx < strings; ++sIdx)
            {
                Partial p (fk * std::pow (2.0, detune[sIdx] / 1200.0), rng.next() * 3.0);
                const double aLong = std::exp (-1.0 / (tLong * sr)), aShort = std::exp (-1.0 / (tShort * sr));
                double eLong = 0.35, eShort = 0.65;
                for (int i = 0; i < n; ++i)
                {
                    d[i] += (float) (p.next() * amp * (eLong + eShort));
                    eLong *= aLong; eShort *= aShort;
                }
            }
        }

        // Hammer knock and a 2 ms attack
        const int knock = (int) (0.012 * sr);
        float lp = 0.0f;
        const float lpCoef = (float) std::min (0.9, f0 * 8.0 / sr);
        for (int i = 0; i < knock; ++i)
        {
            lp += (rng.next() - lp) * lpCoef;
            d[i] += lp * 0.25f * (1.0f - (float) i / (float) knock);
        }
        out.applyGainRamp (0, (int) (0.002 * sr), 0.0f, 1.0f);
        normalise (out, 0.7f);
        fadeOut (out, 0.25);
        return out;
    }

    // ------------------------------------------------------------------ strings (looped)
    juce::AudioBuffer<float> strings (int midi, int& loopStart, int& loopEnd)
    {
        const double f0 = hz (midi);
        const double seconds = 4.0;
        const int n = (int) (seconds * sr);
        juce::AudioBuffer<float> out (1, n);
        out.clear();
        auto* d = out.getWritePointer (0);
        Rng rng ((juce::uint32) (midi + 1000));
        const int players = 6;
        const int maxPartials = std::max (1, std::min (30, (int) (sr / 2.5 / f0)));

        // One period of a soft sawtooth (band-limited for this note), read by each player
        constexpr int tableSize = 4096;
        std::vector<float> table ((size_t) tableSize + 1, 0.0f);
        for (int k = 1; k <= maxPartials; ++k)
            for (int i = 0; i <= tableSize; ++i)
                table[(size_t) i] += (float) (std::sin (twoPi * k * i / tableSize) / std::pow (k, k > 6 ? 1.4 : 1.0));

        for (int pl = 0; pl < players; ++pl)
        {
            const double cents = rng.next() * 9.0;
            const double vibHz = 5.0 + rng.next() * 0.8, vibDepth = 0.12 + 0.05 * rng.next();
            const double vibPhase = (rng.next() + 1.0) * juce::MathConstants<double>::pi;
            double phase = (rng.next() + 1.0) * 0.5;
            for (int i = 0; i < n; ++i)
            {
                const double t = i / sr;
                const double f = f0 * std::pow (2.0, (cents + 100.0 * vibDepth * std::sin (twoPi * vibHz * t + vibPhase)) / 1200.0);
                phase += f / sr;
                phase -= std::floor (phase);
                const double pos = phase * tableSize;
                const int idx = (int) pos;
                const float frac = (float) (pos - idx);
                d[i] += table[(size_t) idx] + (table[(size_t) idx + 1] - table[(size_t) idx]) * frac;
            }
        }
        // Bow noise, softly
        for (int i = 0; i < n; ++i) d[i] += rng.next() * 0.02f * players;

        // Seamless loop: the end crossfades into what comes before the loop start
        loopStart = (int) (1.0 * sr);
        loopEnd = (int) (3.6 * sr);
        const int xf = (int) (0.35 * sr);
        for (int i = 0; i < xf; ++i)
        {
            const float w = (float) i / (float) xf;
            d[loopEnd - xf + i] = d[loopEnd - xf + i] * (1.0f - w) + d[loopStart - xf + i] * w;
        }
        normalise (out, 0.6f);
        return out;
    }

    // ------------------------------------------------------------------ plucked strings (Karplus-Strong)
    juce::AudioBuffer<float> plucked (int midi, double seconds, double brightness, double sustain, double pickPos)
    {
        const double f0 = hz (midi);
        const int n = (int) (seconds * sr);
        juce::AudioBuffer<float> out (1, n);
        auto* d = out.getWritePointer (0);
        Rng rng ((juce::uint32) (midi + 2000));

        const double delay = sr / f0 - 0.5;   // the averaging filter adds half a sample
        const int size = (int) delay + 4;
        std::vector<double> line ((size_t) size, 0.0);
        // Excitation: noise, low-passed by brightness, with a comb for the picking position
        std::vector<double> ex ((size_t) size, 0.0);
        double lp = 0.0;
        for (auto& e : ex) { lp += (rng.next() - lp) * brightness; e = lp; }
        const int comb = std::max (1, (int) (pickPos * delay));
        for (int i = size - 1; i >= comb; --i) ex[(size_t) i] -= ex[(size_t) (i - comb)];
        double mean = 0.0;
        for (auto e : ex) mean += e;
        mean /= size;
        for (int i = 0; i < size; ++i) line[(size_t) i] = ex[(size_t) i] - mean;

        // Loss per period so the note decays to -60 dB in `sustain` seconds
        const double loss = std::pow (0.001, 1.0 / (sustain * f0));
        int write = 0;
        double prev = 0.0;
        for (int i = 0; i < n; ++i)
        {
            double readPos = write - delay;
            while (readPos < 0) readPos += size;
            const int i0 = (int) readPos;
            const double frac = readPos - i0;
            const double a = line[(size_t) i0], b = line[(size_t) ((i0 + 1) % size)];
            const double y = a + (b - a) * frac;
            const double filtered = 0.5 * (y + prev) * loss;
            prev = y;
            line[(size_t) write] = filtered;
            write = (write + 1) % size;
            d[i] = (float) y;
        }
        // Body: a touch of low resonance
        double z1 = 0.0, z2 = 0.0;
        const double fr = 110.0, r = 0.995;
        const double a1 = -2.0 * r * std::cos (twoPi * fr / sr), a2 = r * r;
        for (int i = 0; i < n; ++i)
        {
            const double y = d[i] - a1 * z1 - a2 * z2;
            z2 = z1; z1 = y;
            d[i] = (float) (d[i] + 0.004 * y);
        }
        normalise (out, 0.7f);
        fadeOut (out, 0.2);
        return out;
    }

    // ------------------------------------------------------------------ marimba (modal)
    juce::AudioBuffer<float> marimba (int midi)
    {
        const double f0 = hz (midi);
        const double seconds = juce::jlimit (0.6, 2.2, 2.2 * std::pow (2.0, -(midi - 48) / 24.0));
        const int n = (int) (seconds * sr);
        juce::AudioBuffer<float> out (1, n);
        out.clear();
        auto* d = out.getWritePointer (0);
        const double ratios[] = { 1.0, 4.0, 10.0 };
        const double amps[] = { 1.0, 0.35, 0.12 };
        const double decays[] = { seconds * 0.45, seconds * 0.12, seconds * 0.05 };
        for (int k = 0; k < 3; ++k)
        {
            if (f0 * ratios[k] > sr * 0.45) continue;
            Partial p (f0 * ratios[k], 0.0);
            const double a = std::exp (-1.0 / (decays[k] * sr));
            double e = amps[k];
            for (int i = 0; i < n; ++i) { d[i] += (float) (p.next() * e); e *= a; }
        }
        Rng rng ((juce::uint32) (midi + 3000));
        const int mallet = (int) (0.004 * sr);
        for (int i = 0; i < mallet; ++i) d[i] += rng.next() * 0.15f * (1.0f - (float) i / mallet);
        out.applyGainRamp (0, 40, 0.0f, 1.0f);
        normalise (out, 0.7f);
        fadeOut (out, 0.1);
        return out;
    }

    // ------------------------------------------------------------------ helpers for the bigger library
    /** RBJ band-pass (constant 0 dB peak) for formants and resonances. */
    struct BandPass
    {
        double b0 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        BandPass (double freq, double q)
        {
            const double w = twoPi * std::min (freq, sr * 0.45) / sr, alpha = std::sin (w) / (2.0 * q), a0 = 1.0 + alpha;
            b0 = alpha / a0; b2 = -alpha / a0; a1 = -2.0 * std::cos (w) / a0; a2 = (1.0 - alpha) / a0;
        }
        double process (double x)
        {
            const double y = b0 * x + z1;
            z1 = -a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };

    struct SustainSpec
    {
        int voices = 1;
        std::vector<double> detunes;        // cents per voice; empty: random within spreadCents
        double spreadCents = 0.0;
        double vibHz = 5.0, vibSemis = 0.0, vibDelay = 0.0;
        double noise = 0.0, noiseColour = 0.1;   // breath/bow noise and how bright it is (0..1)
        double seconds = 4.0, loopStart = 1.0, loopEnd = 3.6, crossfade = 0.35;
        float peak = 0.6f;
    };

    /** Sustained voices reading one band-limited period (harmonic(k, f0) gives each partial's
        level), with vibrato and chorus, an optional post filter, and a seamless loop. */
    juce::AudioBuffer<float> sustained (int midi, const std::function<double (int, double)>& harmonic, const SustainSpec& spec,
                                        int& loopStart, int& loopEnd,
                                        const std::function<void (float*, int, double)>& post = nullptr)
    {
        const double f0 = hz (midi);
        const int n = (int) (spec.seconds * sr);
        juce::AudioBuffer<float> out (1, n);
        out.clear();
        auto* d = out.getWritePointer (0);
        Rng rng ((juce::uint32) (midi * 7 + 5000 + spec.voices));
        const int maxPartials = std::max (1, std::min (60, (int) (sr / 2.2 / f0)));

        constexpr int tableSize = 4096;
        std::vector<float> table ((size_t) tableSize + 1, 0.0f);
        for (int k = 1; k <= maxPartials; ++k)
        {
            const double a = harmonic (k, f0);
            if (a == 0.0) continue;
            for (int i = 0; i <= tableSize; ++i)
                table[(size_t) i] += (float) (a * std::sin (twoPi * k * i / tableSize));
        }

        for (int v = 0; v < spec.voices; ++v)
        {
            const double cents = v < (int) spec.detunes.size() ? spec.detunes[(size_t) v] : rng.next() * spec.spreadCents;
            const double vibHz = spec.vibHz * (1.0 + 0.08 * rng.next());
            const double vibPhase = (rng.next() + 1.0) * juce::MathConstants<double>::pi;
            double phase = (rng.next() + 1.0) * 0.5;
            for (int i = 0; i < n; ++i)
            {
                const double t = i / sr;
                const double depth = spec.vibSemis * (spec.vibDelay > 0.0 ? std::min (1.0, t / spec.vibDelay) : 1.0);
                const double f = f0 * std::pow (2.0, (cents + 100.0 * depth * std::sin (twoPi * vibHz * t + vibPhase)) / 1200.0);
                phase += f / sr;
                phase -= std::floor (phase);
                const double pos = phase * tableSize;
                const int idx = (int) pos;
                const float frac = (float) (pos - idx);
                d[i] += table[(size_t) idx] + (table[(size_t) idx + 1] - table[(size_t) idx]) * frac;
            }
        }
        if (spec.noise > 0.0)
        {
            float lp = 0.0f;
            const float c = (float) spec.noiseColour;
            for (int i = 0; i < n; ++i) { lp += (rng.next() - lp) * c; d[i] += lp * (float) (spec.noise * spec.voices); }
        }
        if (post) post (d, n, f0);

        loopStart = (int) (spec.loopStart * sr);
        loopEnd = (int) (spec.loopEnd * sr);
        const int xf = (int) (spec.crossfade * sr);
        for (int i = 0; i < xf; ++i)
        {
            const float w = (float) i / (float) xf;
            d[loopEnd - xf + i] = d[loopEnd - xf + i] * (1.0f - w) + d[loopStart - xf + i] * w;
        }
        normalise (out, spec.peak);
        return out;
    }

    /** Struck bars, tines and bells: decaying sine partials at the given ratios. */
    juce::AudioBuffer<float> modal (int midi, const std::vector<double>& ratios, const std::vector<double>& amps,
                                    const std::vector<double>& decays, double seconds, float mallet, double malletMs,
                                    double tremHz = 0.0, double tremDepth = 0.0)
    {
        const double f0 = hz (midi);
        const int n = (int) (seconds * sr);
        juce::AudioBuffer<float> out (1, n);
        out.clear();
        auto* d = out.getWritePointer (0);
        Rng rng ((juce::uint32) (midi + 6000));
        for (size_t k = 0; k < ratios.size(); ++k)
        {
            if (f0 * ratios[k] > sr * 0.45) continue;
            Partial p (f0 * ratios[k], 0.0);
            const double a = std::exp (-1.0 / (decays[k] * sr));
            double e = amps[k];
            for (int i = 0; i < n; ++i) { d[i] += (float) (p.next() * e); e *= a; }
        }
        const int m = std::max (1, (int) (malletMs * 0.001 * sr));
        float lp = 0.0f;
        for (int i = 0; i < m; ++i)
        {
            lp += (rng.next() - lp) * 0.5f;
            d[i] += lp * mallet * (1.0f - (float) i / (float) m);
        }
        if (tremDepth > 0.0)
            for (int i = 0; i < n; ++i)
                d[i] *= (float) (1.0 - tremDepth * 0.5 * (1.0 - std::cos (twoPi * tremHz * i / sr)));
        out.applyGainRamp (0, 30, 0.0f, 1.0f);
        normalise (out, 0.7f);
        fadeOut (out, std::min (0.3, seconds * 0.15));
        return out;
    }

    // ------------------------------------------------------------------ electric piano (FM tine)
    juce::AudioBuffer<float> electricPiano (int midi)
    {
        const double f0 = hz (midi);
        const double decay = juce::jlimit (0.8, 5.0, 4.0 * std::pow (2.0, -(midi - 48) / 20.0));
        const double seconds = std::min (5.0, decay * 1.2 + 0.3);
        const int n = (int) (seconds * sr);
        juce::AudioBuffer<float> out (1, n);
        auto* d = out.getWritePointer (0);
        const double tineRatio = 13.0;
        double pc = 0.0, pm = 0.0, pt = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double t = i / sr;
            const double index = 0.25 + 1.6 * std::exp (-t / 0.25);    // bark at the attack, mellow after
            pm += f0 / sr;
            pc += f0 / sr;
            pt += f0 * tineRatio / sr;
            const double body = std::sin (twoPi * pc + index * std::sin (twoPi * pm));
            const double tine = f0 * tineRatio < sr * 0.45 ? std::sin (twoPi * pt) * 0.2 * std::exp (-t / 0.05) : 0.0;
            d[i] = (float) ((body * std::exp (-t / decay) + tine));
        }
        out.applyGainRamp (0, (int) (0.002 * sr), 0.0f, 1.0f);
        normalise (out, 0.7f);
        fadeOut (out, 0.25);
        return out;
    }

    // ------------------------------------------------------------------ distorted guitar
    juce::AudioBuffer<float> distorted (int midi)
    {
        auto b = plucked (midi, 3.0, 0.7, 6.0, 0.12);
        auto* d = b.getWritePointer (0);
        const int n = b.getNumSamples();
        double hp = 0.0, prevIn = 0.0;
        const double hpCoef = std::exp (-twoPi * 90.0 / sr);
        double lp1 = 0.0, lp2 = 0.0;
        const double lpCoef = 1.0 - std::exp (-twoPi * 4200.0 / sr);
        BandPass presence (2200.0, 1.2);
        for (int i = 0; i < n; ++i)
        {
            const double x = std::tanh (d[i] * 9.0) * 0.8 + std::tanh (d[i] * 2.0) * 0.2;
            hp = hpCoef * (hp + x - prevIn);
            prevIn = x;
            lp1 += (hp - lp1) * lpCoef;
            lp2 += (lp1 - lp2) * lpCoef;
            d[i] = (float) (lp2 + 0.4 * presence.process (lp2));
        }
        normalise (b, 0.6f);
        fadeOut (b, 0.2);
        return b;
    }

    bool writeWav (const juce::File& file, const juce::AudioBuffer<float>& buffer)
    {
        file.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        if (stream == nullptr) return false;
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (sr).withNumChannels (1).withBitsPerSample (16));
        return writer != nullptr && writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
    }

    struct Recipe
    {
        int lowest, highest, step;
        float attackMs, releaseMs;
        bool velocityTone;
        std::function<juce::AudioBuffer<float> (int midi, int& loopStart, int& loopEnd)> make;
    };

    Recipe recipeFor (const juce::String& id)
    {
        if (id == "piano")
            return { 21, 108, 3, 1.0f, 300.0f, true, [] (int m, int&, int&) { return piano (m); } };
        if (id == "cordas")
            return { 28, 100, 4, 220.0f, 600.0f, false, [] (int m, int& ls, int& le) { return strings (m, ls, le); } };
        if (id == "violao")
            return { 40, 88, 4, 1.0f, 180.0f, true, [] (int m, int&, int&) { return plucked (m, 3.0, 0.45, 2.6, 0.18); } };
        if (id == "baixo")
            return { 28, 64, 4, 1.0f, 120.0f, true, [] (int m, int&, int&) { return plucked (m, 3.0, 0.22, 3.5, 0.25); } };
        if (id == "marimba")
            return { 45, 96, 4, 1.0f, 250.0f, true, [] (int m, int&, int&) { return marimba (m); } };

        // Teclas
        if (id == "piano-eletrico")
            return { 28, 100, 3, 1.0f, 250.0f, true, [] (int m, int&, int&) { return electricPiano (m); } };
        if (id == "orgao")
            return { 24, 96, 4, 4.0f, 80.0f, false, [] (int m, int& ls, int& le)
            {
                SustainSpec s; s.vibHz = 6.7; s.vibSemis = 0.02; s.seconds = 3.0; s.loopStart = 0.6; s.loopEnd = 2.7; s.crossfade = 0.3;
                return sustained (m, [] (int k, double) { switch (k) { case 1: return 1.0; case 2: return 0.3; case 3: return 0.5; case 4: return 0.15; case 6: return 0.1; case 8: return 0.1; default: return 0.0; } },
                                  s, ls, le, [m] (float* d, int, double) { Rng r ((juce::uint32) m); for (int i = 0; i < 300; ++i) d[i] += r.next() * 0.4f * (1.0f - i / 300.0f); });
            } };
        if (id == "cravo")
            return { 29, 89, 4, 1.0f, 150.0f, false, [] (int m, int&, int&) { return plucked (m, 3.0, 0.75, 1.8, 0.13); } };
        if (id == "sanfona")
            return { 41, 89, 4, 25.0f, 150.0f, false, [] (int m, int& ls, int& le)
            {
                SustainSpec s; s.voices = 3; s.detunes = { 0.0, 14.0, -13.0 }; s.vibHz = 5.5; s.vibSemis = 0.0; s.noise = 0.004; s.noiseColour = 0.3;
                return sustained (m, [] (int k, double f0) { return std::abs (std::sin (juce::MathConstants<double>::pi * k * 0.28)) / k * (k * f0 > 5000.0 ? 0.3 : 1.0); }, s, ls, le);
            } };

        // Cordas
        if (id == "pizzicato")
            return { 36, 88, 4, 1.0f, 120.0f, true, [] (int m, int&, int&) { return plucked (m, 1.2, 0.3, 0.8, 0.3); } };
        if (id == "harpa")
            return { 24, 92, 4, 1.0f, 400.0f, true, [] (int m, int&, int&) { return plucked (m, 4.0, 0.35, 3.5, 0.5); } };

        // Violões e guitarras
        if (id == "guitarra")
            return { 40, 88, 4, 1.0f, 200.0f, true, [] (int m, int&, int&) { return plucked (m, 4.0, 0.6, 4.0, 0.12); } };
        if (id == "guitarra-distorcida")
            return { 40, 84, 4, 1.0f, 120.0f, false, [] (int m, int&, int&) { return distorted (m); } };
        if (id == "cavaquinho")
            return { 50, 96, 4, 1.0f, 150.0f, true, [] (int m, int&, int&) { return plucked (m, 2.0, 0.7, 1.4, 0.15); } };

        // Baixos
        if (id == "contrabaixo")
            return { 28, 61, 3, 1.0f, 150.0f, true, [] (int m, int&, int&) { return plucked (m, 3.0, 0.15, 2.2, 0.3); } };

        // Sopros e vozes
        if (id == "flauta")
            return { 60, 96, 4, 60.0f, 120.0f, false, [] (int m, int& ls, int& le)
            {
                SustainSpec s; s.vibHz = 5.2; s.vibSemis = 0.12; s.vibDelay = 0.6; s.noise = 0.05; s.noiseColour = 0.25; s.peak = 0.55f;
                return sustained (m, [] (int k, double) { switch (k) { case 1: return 1.0; case 2: return 0.25; case 3: return 0.1; case 4: return 0.04; default: return 0.0; } }, s, ls, le);
            } };
        if (id == "metais")
            return { 40, 84, 4, 35.0f, 180.0f, false, [] (int m, int& ls, int& le)
            {
                SustainSpec s; s.voices = 4; s.spreadCents = 7.0; s.vibHz = 5.0; s.vibSemis = 0.05; s.vibDelay = 0.8;
                return sustained (m, [] (int k, double) { return 1.0 / k; }, s, ls, le, [] (float* d, int n, double f0)
                {
                    double lp1 = 0.0, lp2 = 0.0;
                    for (int i = 0; i < n; ++i)
                    {
                        const double t = i / sr;
                        const double fc = std::min (9000.0, f0 * (2.0 + 6.0 * (1.0 - std::exp (-t / 0.07))) + 600.0);
                        const double c = 1.0 - std::exp (-twoPi * fc / sr);
                        lp1 += (d[i] - lp1) * c;
                        lp2 += (lp1 - lp2) * c;
                        d[i] = (float) lp2;
                    }
                });
            } };
        if (id == "sax")
            return { 44, 80, 4, 30.0f, 150.0f, false, [] (int m, int& ls, int& le)
            {
                SustainSpec s; s.vibHz = 5.3; s.vibSemis = 0.15; s.vibDelay = 0.5; s.noise = 0.03; s.noiseColour = 0.4;
                return sustained (m, [] (int k, double f0)
                {
                    const double fk = k * f0, formant = (fk - 1400.0) / 800.0;
                    return std::pow (k, -0.75) * (0.6 + 1.4 * std::exp (-formant * formant)) * (k % 2 == 0 ? 0.8 : 1.0);
                }, s, ls, le);
            } };
        if (id == "coral")
            return { 40, 84, 4, 250.0f, 500.0f, false, [] (int m, int& ls, int& le)
            {
                SustainSpec s; s.voices = 8; s.spreadCents = 12.0; s.vibHz = 5.0; s.vibSemis = 0.1; s.noise = 0.004; s.noiseColour = 0.5;
                return sustained (m, [] (int k, double) { return 1.0 / k; }, s, ls, le, [] (float* d, int n, double)
                {
                    BandPass f1 (730.0, 6.0), f2 (1090.0, 9.0), f3 (2440.0, 14.0);   // "aah"
                    for (int i = 0; i < n; ++i)
                        d[i] = (float) (f1.process (d[i]) + 0.5 * f2.process (d[i]) + 0.25 * f3.process (d[i]) + 0.08 * d[i]);
                });
            } };

        // Percussão melódica
        if (id == "vibrafone")
            return { 53, 89, 4, 1.0f, 600.0f, true, [] (int m, int&, int&)
            {
                const double t = juce::jlimit (1.5, 4.5, 4.5 * std::pow (2.0, -(m - 53) / 24.0));
                return modal (m, { 1.0, 4.0, 10.0 }, { 1.0, 0.25, 0.06 }, { t * 0.5, t * 0.08, t * 0.03 }, t, 0.12f, 3.0, 5.5, 0.35);
            } };
        if (id == "caixinha")
            return { 60, 100, 4, 1.0f, 300.0f, false, [] (int m, int&, int&)
            { return modal (m, { 1.0, 2.76, 5.40, 8.93 }, { 1.0, 0.3, 0.15, 0.08 }, { 0.9, 0.3, 0.12, 0.06 }, 2.0, 0.2f, 1.5); } };
        if (id == "kalimba")
            return { 48, 88, 4, 1.0f, 300.0f, true, [] (int m, int&, int&)
            { return modal (m, { 1.0, 5.4, 14.5 }, { 1.0, 0.2, 0.08 }, { 0.6, 0.05, 0.02 }, 2.2, 0.35f, 6.0); } };
        if (id == "glockenspiel")
            return { 72, 108, 4, 1.0f, 400.0f, false, [] (int m, int&, int&)
            { return modal (m, { 1.0, 2.71, 5.81 }, { 1.0, 0.3, 0.12 }, { 0.8, 0.25, 0.08 }, 2.5, 0.2f, 1.0); } };
        if (id == "steel-drum")
            return { 48, 84, 4, 1.0f, 300.0f, true, [] (int m, int&, int&)
            { return modal (m, { 1.0, 2.0, 2.98, 4.1 }, { 1.0, 0.5, 0.25, 0.12 }, { 0.6, 0.35, 0.15, 0.08 }, 2.0, 0.1f, 4.0); } };
        if (id == "sinos")
            return { 48, 78, 3, 1.0f, 900.0f, false, [] (int m, int&, int&)
            { return modal (m, { 1.0, 2.0, 3.0, 4.07, 5.2, 6.4 }, { 1.0, 0.45, 0.3, 0.2, 0.12, 0.08 }, { 3.0, 2.0, 1.3, 0.9, 0.6, 0.4 }, 5.0, 0.15f, 3.0); } };
        return { 0, 0, 1, 0, 0, false, nullptr };
    }
}

static juce::String u8s (const char* t) { return juce::String::fromUTF8 (t); }

const std::vector<Info>& getInstruments()
{
    static const std::vector<Info> list {
        { "piano",               "Piano",                          u8s ("Piano de cauda, do grave ao agudo"),                "Teclas" },
        { "piano-eletrico",      u8s ("Piano elétrico"),          u8s ("Piano elétrico de palhetas, macio e com brilho"),   "Teclas" },
        { "orgao",               u8s ("Órgão"),                   u8s ("Órgão de drawbars, com clique de tecla"),          "Teclas" },
        { "cravo",               "Cravo",                          u8s ("Cravo barroco, dedilhado e brilhante"),             "Teclas" },
        { "sanfona",             "Sanfona",                        u8s ("Acordeão com palhetas abertas (musette)"),          "Teclas" },
        { "cordas",              "Cordas",                         u8s ("Naipe de cordas sustentado (com loop)"),            "Cordas" },
        { "pizzicato",           "Cordas pizzicato",               u8s ("Cordas beliscadas, curtas e leves"),                "Cordas" },
        { "harpa",               "Harpa",                          u8s ("Harpa de concerto, notas longas"),                  "Cordas" },
        { "violao",              u8s ("Violão"),                  u8s ("Violão de nylon dedilhado"),                        u8s ("Violões e guitarras") },
        { "guitarra",            "Guitarra limpa",                 u8s ("Guitarra elétrica sem distorção"),                  u8s ("Violões e guitarras") },
        { "guitarra-distorcida", "Guitarra distorcida",            u8s ("Guitarra com drive, para riffs e power chords"),    u8s ("Violões e guitarras") },
        { "cavaquinho",          "Cavaquinho",                     u8s ("Cavaquinho brilhante, para samba e choro"),         u8s ("Violões e guitarras") },
        { "baixo",               u8s ("Baixo elétrico"),          u8s ("Baixo tocado com os dedos"),                        "Baixos" },
        { "contrabaixo",         "Contrabaixo",                    u8s ("Contrabaixo acústico, para jazz e bossa"),          "Baixos" },
        { "flauta",              "Flauta",                         u8s ("Flauta transversal com sopro e vibrato"),           "Sopros e vozes" },
        { "metais",              "Metais",                         u8s ("Naipe de metais que abre o brilho no ataque"),      "Sopros e vozes" },
        { "sax",                 "Saxofone",                       u8s ("Sax tenor com sopro e vibrato"),                    "Sopros e vozes" },
        { "coral",               "Coral",                          u8s ("Vozes cantando \"aah\" (com loop)"),                "Sopros e vozes" },
        { "marimba",             "Marimba",                        u8s ("Marimba de madeira"),                               u8s ("Percussão melódica") },
        { "vibrafone",           "Vibrafone",                      u8s ("Vibrafone com tremolo do motor"),                   u8s ("Percussão melódica") },
        { "caixinha",            u8s ("Caixinha de música"),      u8s ("Caixinha de música delicada"),                      u8s ("Percussão melódica") },
        { "kalimba",             "Kalimba",                        u8s ("Kalimba de lâminas, tocada com o polegar"),         u8s ("Percussão melódica") },
        { "glockenspiel",        "Glockenspiel",                   u8s ("Lâminas de metal, agudo e cristalino"),             u8s ("Percussão melódica") },
        { "steel-drum",          "Steel drum",                     u8s ("Tambor de aço caribenho"),                          u8s ("Percussão melódica") },
        { "sinos",               "Sinos",                          u8s ("Sinos tubulares, longos"),                          u8s ("Percussão melódica") },
    };
    return list;
}

juce::StringArray getCategories()
{
    juce::StringArray c;
    for (auto& i : getInstruments())
        c.addIfNotAlreadyThere (i.category);
    return c;
}

juce::File getDefaultDirectory()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Imp").getChildFile ("Instrumentos");
}

juce::String getNameFor (const juce::File& xmlFile)
{
    if (auto xml = juce::parseXML (xmlFile); xml != nullptr && xml->hasTagName ("IMPINSTRUMENT"))
        return xml->getStringAttribute ("name");
    return {};
}

juce::File getOrCreate (const juce::String& id, const juce::File& directory)
{
    const Info* info = nullptr;
    for (auto& i : getInstruments())
        if (i.id == id) info = &i;
    if (info == nullptr)
        return {};

    auto folder = directory.getChildFile (id);
    auto xmlFile = folder.getChildFile ("instrument.xml");
    if (auto existing = juce::parseXML (xmlFile); existing != nullptr && existing->getIntAttribute ("version") == version)
        return xmlFile;

    auto recipe = recipeFor (id);
    folder.createDirectory();
    juce::XmlElement root ("IMPINSTRUMENT");
    root.setAttribute ("name", info->name);
    root.setAttribute ("version", version);
    root.setAttribute ("attack", recipe.attackMs);
    root.setAttribute ("release", recipe.releaseMs);
    root.setAttribute ("velocityTone", recipe.velocityTone ? 1 : 0);

    for (int note = recipe.lowest; note <= recipe.highest; note += recipe.step)
    {
        int loopStart = -1, loopEnd = -1;
        auto audio = recipe.make (note, loopStart, loopEnd);
        auto file = folder.getChildFile (id + "_" + juce::String (note).paddedLeft ('0', 3) + ".wav");
        if (! writeWav (file, audio))
            return {};
        auto* z = root.createNewChildElement ("ZONE");
        z->setAttribute ("file", file.getFileName());
        z->setAttribute ("root", note);
        z->setAttribute ("low", note == recipe.lowest ? 0 : note - recipe.step / 2);
        z->setAttribute ("high", 127);   // set below
        if (loopStart >= 0) { z->setAttribute ("loopStart", loopStart); z->setAttribute ("loopEnd", loopEnd); }
    }
    // Zones cover the keyboard with no gaps: each one up to the note before the next zone's low
    auto* z = root.getFirstChildElement();
    while (z != nullptr)
    {
        auto* next = z->getNextElement();
        z->setAttribute ("high", next != nullptr ? next->getIntAttribute ("low") - 1 : 127);
        z = next;
    }
    if (! root.writeTo (xmlFile))
        return {};
    return xmlFile;
}
}
