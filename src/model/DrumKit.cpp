#include "model/DrumKit.h"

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

juce::Array<DrumKit::Sound> DrumKit::getOrCreate (const juce::File& directory)
{
    struct Def { const char* name; const char* file; int note; std::function<juce::AudioBuffer<float>()> make; };

    const Def defs[] = {
        { "Bumbo",        "kick.wav",       36, [] { return kick(); } },
        { "Caixa",        "snare.wav",      38, [] { return snare(); } },
        { "Palmas",       "clap.wav",       39, [] { return clap(); } },
        { "Chimbal",      "hat_closed.wav", 42, [] { return hat (0.12, 45.0); } },
        { "Chimbal aberto","hat_open.wav",  46, [] { return hat (0.6, 7.0); } },
        { "Tom",          "tom.wav",        45, [] { return tom(); } },
        { "Aro",          "rim.wav",        37, [] { return rim(); } },
        { "Prato",        "crash.wav",      49, [] { return crash(); } },
    };

    directory.createDirectory();
    juce::Array<Sound> sounds;

    for (auto& d : defs)
    {
        auto f = directory.getChildFile (d.file);
        if (! f.existsAsFile())
            writeWav (f, d.make());

        sounds.add ({ d.name, f, d.note });
    }

    return sounds;
}
}
