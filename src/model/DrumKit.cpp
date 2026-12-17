#include "model/DrumKit.h"
#include "model/Language.h"

namespace imp
{
namespace
{
    constexpr double sampleRate = 44100.0;

    struct Rng
    {
        juce::uint32 state = 0x12345678;
        float next() noexcept
        {
            state ^= state << 13; state ^= state >> 17; state ^= state << 5;
            return (float) (state / 4294967295.0) * 2.0f - 1.0f;
        }
    };

    // One-pole high-pass, enough to turn white noise into hat/cymbal hiss
    struct HighPass
    {
        float a, prevIn = 0.0f, prevOut = 0.0f;
        explicit HighPass (float cutoffHz) : a (1.0f / (1.0f + juce::MathConstants<float>::twoPi * cutoffHz / (float) sampleRate)) {}
        float process (float x) noexcept { prevOut = a * (prevOut + x - prevIn); prevIn = x; return prevOut; }
    };

    juce::AudioBuffer<float> render (double seconds, std::function<float (double t, Rng&)> fn)
    {
        const int n = (int) (seconds * sampleRate);
        juce::AudioBuffer<float> buffer (1, n);
        Rng rng;

        for (int i = 0; i < n; ++i)
            buffer.setSample (0, i, fn (i / sampleRate, rng));

        // Short fade-out so nothing clicks at the end
        const int fade = std::min (n, 256);
        buffer.applyGainRamp (0, n - fade, fade, 1.0f, 0.0f);

        const float peak = buffer.getMagnitude (0, n);
        if (peak > 0.0f)
            buffer.applyGain (0.89f / peak);

        return buffer;
    }

    juce::AudioBuffer<float> kick()
    {
        double phase = 0.0;
        return render (0.6, [phase] (double t, Rng& r) mutable
        {
            const double freq = 45.0 + 110.0 * std::exp (-t * 30.0);
            phase += juce::MathConstants<double>::twoPi * freq / sampleRate;
            const double body = std::sin (phase) * std::exp (-t * 6.0);
            const double click = r.next() * std::exp (-t * 600.0) * 0.4;
            return (float) std::tanh ((body + click) * 1.6);
        });
    }

    juce::AudioBuffer<float> snare()
    {
        HighPass hp (1200.0f);
        return render (0.35, [hp] (double t, Rng& r) mutable
        {
            const double tone = std::sin (juce::MathConstants<double>::twoPi * 185.0 * t) * std::exp (-t * 25.0);
            const double noise = hp.process (r.next()) * std::exp (-t * 14.0);
            return (float) (0.5 * tone + 0.9 * noise);
        });
    }

    juce::AudioBuffer<float> hat (double seconds, double decay)
    {
        HighPass hp1 (7000.0f), hp2 (7000.0f);
        return render (seconds, [=] (double t, Rng& r) mutable
        {
            return hp2.process (hp1.process (r.next())) * (float) std::exp (-t * decay);
        });
    }

    juce::AudioBuffer<float> clap()
    {
        HighPass hp (900.0f);
        return render (0.4, [hp] (double t, Rng& r) mutable
        {
            double env = 0.0;
            for (double start : { 0.0, 0.011, 0.022 })
                if (t >= start)
                    env = std::max (env, std::exp (-(t - start) * (start < 0.02 ? 180.0 : 12.0)));
            return (float) (hp.process (r.next()) * env);
        });
    }

    juce::AudioBuffer<float> tom()
    {
        double phase = 0.0;
        return render (0.5, [phase] (double t, Rng& r) mutable
        {
            const double freq = 95.0 + 60.0 * std::exp (-t * 12.0);
            phase += juce::MathConstants<double>::twoPi * freq / sampleRate;
            return (float) (std::sin (phase) * std::exp (-t * 7.0) + r.next() * 0.05 * std::exp (-t * 40.0));
        });
    }

    juce::AudioBuffer<float> rim()
    {
        return render (0.08, [] (double t, Rng& r)
        {
            const double tone = std::sin (juce::MathConstants<double>::twoPi * 820.0 * t) + 0.5 * std::sin (juce::MathConstants<double>::twoPi * 1640.0 * t);
            return (float) ((tone + r.next() * 0.6) * std::exp (-t * 70.0));
        });
    }

    juce::AudioBuffer<float> crash()
    {
        HighPass hp1 (4000.0f), hp2 (3000.0f);
        return render (1.8, [=] (double t, Rng& r) mutable
        {
            return hp2.process (hp1.process (r.next())) * (float) std::exp (-t * 2.6);
        });
    }

    // ------------------------------------------------------------------ other kits

    juce::AudioBuffer<float> sineDrum (double seconds, double baseHz, double extraHz, double pitchDecay,
                                       double ampDecay, double click, double drive)
    {
        double phase = 0.0;
        float lp = 0.0f;
        return render (seconds, [=] (double t, Rng& r) mutable
        {
            const double freq = baseHz + extraHz * std::exp (-t * pitchDecay);
            phase += juce::MathConstants<double>::twoPi * freq / sampleRate;
            lp += (r.next() - lp) * 0.3f;   // beater: soft noise
            const double body = std::sin (phase) * std::exp (-t * ampDecay);
            return (float) std::tanh ((body + lp * click * std::exp (-t * 300.0)) * drive);
        });
    }

    /** The TR-808's metal: six square waves at odd ratios, band-passed (hats, cymbals). */
    juce::AudioBuffer<float> metal (double seconds, double decay, float cutoff, double brightness = 1.0)
    {
        static const double freqs[] = { 205.3, 304.4, 369.6, 522.7, 540.0, 800.0 };
        double phases[6] = {};
        HighPass hp1 (cutoff), hp2 (cutoff);
        return render (seconds, [=] (double t, Rng& r) mutable
        {
            double v = 0.0;
            for (int k = 0; k < 6; ++k)
            {
                phases[k] += freqs[k] * brightness / sampleRate;
                phases[k] -= std::floor (phases[k]);
                v += phases[k] < 0.5 ? 1.0 : -1.0;
            }
            return hp2.process (hp1.process ((float) (v / 6.0 + r.next() * 0.15))) * (float) std::exp (-t * decay);
        });
    }

    juce::AudioBuffer<float> acousticSnare()
    {
        HighPass hp (1800.0f);
        float lp = 0.0f;
        return render (0.45, [hp, lp] (double t, Rng& r) mutable
        {
            const double head = std::sin (juce::MathConstants<double>::twoPi * 196.0 * t) * std::exp (-t * 30.0)
                              + 0.5 * std::sin (juce::MathConstants<double>::twoPi * 331.0 * t) * std::exp (-t * 40.0);
            const float n = hp.process (r.next());
            lp += (n - lp) * 0.45f;   // wires: noise, darker than an electronic snare
            return (float) (0.6 * head + 1.1 * lp * std::exp (-t * 9.0));
        });
    }

    juce::AudioBuffer<float> snare808()
    {
        HighPass hp (1800.0f);
        return render (0.3, [hp] (double t, Rng& r) mutable
        {
            const double tone = std::sin (juce::MathConstants<double>::twoPi * 180.0 * t) * std::exp (-t * 22.0)
                              + 0.6 * std::sin (juce::MathConstants<double>::twoPi * 330.0 * t) * std::exp (-t * 30.0);
            return (float) (0.7 * tone + 0.7 * hp.process (r.next()) * std::exp (-t * 18.0));
        });
    }

    juce::AudioBuffer<float> clap808()
    {
        HighPass hp (1000.0f);
        return render (0.6, [hp] (double t, Rng& r) mutable
        {
            double env = 0.0;
            for (double start : { 0.0, 0.009, 0.018, 0.027 })
                if (t >= start)
                    env = std::max (env, std::exp (-(t - start) * (start < 0.025 ? 220.0 : 8.0)));
            return (float) (hp.process (r.next()) * env);
        });
    }

    juce::AudioBuffer<float> stick()
    {
        return render (0.06, [] (double t, Rng& r)
        {
            const double tone = std::sin (juce::MathConstants<double>::twoPi * 1700.0 * t);
            return (float) ((tone * 0.7 + r.next() * 0.5) * std::exp (-t * 90.0));
        });
    }

    /** Lo-fi: dusty and soft. Low-pass, 8 bits, a third of the sample rate, a little tape drive. */
    juce::AudioBuffer<float> lofi (juce::AudioBuffer<float> b)
    {
        auto* d = b.getWritePointer (0);
        float lp1 = 0.0f, lp2 = 0.0f, held = 0.0f;
        const float a = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 3500.0f / (float) sampleRate);
        Rng r;
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            if (i % 3 == 0) held = d[i];
            float x = std::round (held * 127.0f) / 127.0f;
            x = std::tanh (x * 1.4f) + r.next() * 0.004f;
            lp1 += (x - lp1) * a;
            lp2 += (lp1 - lp2) * a;
            d[i] = lp2;
        }
        const float peak = b.getMagnitude (0, b.getNumSamples());
        if (peak > 0.0f) b.applyGain (0.85f / peak);
        return b;
    }

    bool writeWav (const juce::File& file, const juce::AudioBuffer<float>& buffer)
    {
        file.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        if (stream == nullptr)
            return false;

        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                     .withSampleRate (sampleRate)
                                                     .withNumChannels (1)
                                                     .withBitsPerSample (24));
        if (writer == nullptr)
            return false;

        return writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
    }
}

juce::File DrumKit::getOrCreate808 (const juce::File& directory)
{
    directory.createDirectory();
    auto f = directory.getChildFile ("bass808.wav");
    if (! f.existsAsFile())
    {
        double phase = 0.0;
        writeWav (f, render (2.5, [phase] (double t, Rng&) mutable
        {
            // C2 with a short drop from above for the punch, a soft saturation and a long decay
            const double freq = 65.406 * (1.0 + 0.6 * std::exp (-t * 40.0));
            phase += juce::MathConstants<double>::twoPi * freq / sampleRate;
            const double env = std::exp (-t * 1.1) * std::min (1.0, t * 400.0);
            return (float) std::tanh (std::sin (phase) * env * 1.8);
        }));
    }
    return f;
}

juce::File DrumKit::getDefaultDirectory()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
             .getChildFile ("Imp").getChildFile ("DrumKit");
}

const juce::StringArray& DrumKit::getKitIds()
{
    static const juce::StringArray ids { "eletronico", "acustico", "808", "lofi" };
    return ids;
}

juce::StringArray DrumKit::getKitNames()
{
    return { "Eletrônico"_t, "Acústico"_t, "808", "Lo-fi" };
}

juce::Array<DrumKit::Sound> DrumKit::getOrCreate (const juce::File& directory, const juce::String& kit)
{
    struct Def { juce::String name; const char* file; int note; std::function<juce::AudioBuffer<float>()> make; };
    std::vector<Def> defs;

    if (kit == "acustico")
        defs = {
            { "Bumbo"_t,          "kick.wav",       36, [] { return sineDrum (0.7, 55.0, 70.0, 25.0, 9.0, 0.6, 1.1); } },
            { "Caixa"_t,          "snare.wav",      38, [] { return acousticSnare(); } },
            { "Palmas"_t,         "clap.wav",       39, [] { return clap(); } },
            { "Chimbal"_t,        "hat_closed.wav", 42, [] { return metal (0.15, 38.0, 6500.0f, 1.9); } },
            { "Chimbal aberto"_t, "hat_open.wav",   46, [] { return metal (0.9, 4.5, 6000.0f, 1.9); } },
            { "Tom",            "tom.wav",        45, [] { return sineDrum (0.8, 110.0, 40.0, 10.0, 5.0, 0.3, 1.0); } },
            { "Aro"_t,            "rim.wav",        37, [] { return stick(); } },
            { "Prato"_t,          "crash.wav",      49, [] { return metal (3.0, 1.3, 4000.0f, 2.3); } },
        };
    else if (kit == "808")
        defs = {
            { "Bumbo"_t,          "kick.wav",       36, [] { return sineDrum (1.6, 48.0, 70.0, 22.0, 2.2, 0.0, 1.3); } },
            { "Caixa"_t,          "snare.wav",      38, [] { return snare808(); } },
            { "Palmas"_t,         "clap.wav",       39, [] { return clap808(); } },
            { "Chimbal"_t,        "hat_closed.wav", 42, [] { return metal (0.1, 55.0, 7000.0f); } },
            { "Chimbal aberto"_t, "hat_open.wav",   46, [] { return metal (0.6, 6.0, 7000.0f); } },
            { "Tom",            "tom.wav",        45, [] { return sineDrum (0.6, 120.0, 30.0, 8.0, 6.0, 0.0, 1.0); } },
            { "Aro"_t,            "rim.wav",        37, [] { return stick(); } },
            { "Prato"_t,          "crash.wav",      49, [] { return metal (1.8, 2.2, 5000.0f, 1.3); } },
        };
    else if (kit == "lofi")
        defs = {
            { "Bumbo"_t,          "kick.wav",       36, [] { return lofi (sineDrum (0.5, 50.0, 80.0, 28.0, 8.0, 0.4, 1.4)); } },
            { "Caixa"_t,          "snare.wav",      38, [] { return lofi (acousticSnare()); } },
            { "Palmas"_t,         "clap.wav",       39, [] { return lofi (clap()); } },
            { "Chimbal"_t,        "hat_closed.wav", 42, [] { return lofi (metal (0.12, 40.0, 5000.0f, 1.6)); } },
            { "Chimbal aberto"_t, "hat_open.wav",   46, [] { return lofi (metal (0.5, 7.0, 5000.0f, 1.6)); } },
            { "Tom",            "tom.wav",        45, [] { return lofi (tom()); } },
            { "Aro"_t,            "rim.wav",        37, [] { return lofi (rim()); } },
            { "Prato"_t,          "crash.wav",      49, [] { return lofi (crash()); } },
        };
    else
        defs = {
            { "Bumbo"_t,          "kick.wav",       36, [] { return kick(); } },
            { "Caixa"_t,          "snare.wav",      38, [] { return snare(); } },
            { "Palmas"_t,         "clap.wav",       39, [] { return clap(); } },
            { "Chimbal"_t,        "hat_closed.wav", 42, [] { return hat (0.12, 45.0); } },
            { "Chimbal aberto"_t, "hat_open.wav",   46, [] { return hat (0.6, 7.0); } },
            { "Tom",            "tom.wav",        45, [] { return tom(); } },
            { "Aro"_t,            "rim.wav",        37, [] { return rim(); } },
            { "Prato"_t,          "crash.wav",      49, [] { return crash(); } },
        };

    // The electronic kit stays where earlier versions put it; the others get a folder each
    const auto folder = kit.isEmpty() || kit == "eletronico" ? directory : directory.getChildFile (kit);
    folder.createDirectory();
    juce::Array<Sound> sounds;

    for (auto& d : defs)
    {
        auto f = folder.getChildFile (d.file);
        if (! f.existsAsFile())
            writeWav (f, d.make());

        sounds.add ({ d.name, f, d.note });
    }

    return sounds;
}
}
