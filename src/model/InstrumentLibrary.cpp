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
        return { 0, 0, 1, 0, 0, false, nullptr };
    }
}

const std::vector<Info>& getInstruments()
{
    static const std::vector<Info> list {
        { "piano",   "Piano",                                   juce::String::fromUTF8 ("Piano de cauda, do grave ao agudo") },
        { "cordas",  "Cordas",                                  juce::String::fromUTF8 ("Naipe de cordas sustentado (com loop)") },
        { "violao",  juce::String::fromUTF8 ("Violão"),        juce::String::fromUTF8 ("Violão de nylon dedilhado") },
        { "baixo",   juce::String::fromUTF8 ("Baixo elétrico"), juce::String::fromUTF8 ("Baixo tocado com os dedos") },
        { "marimba", "Marimba",                                 juce::String::fromUTF8 ("Marimba de madeira") },
    };
    return list;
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
