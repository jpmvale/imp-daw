#include "model/SampleLibrary.h"
#include "model/Language.h"
#include "model/Patterns.h"
#include "model/DrumKit.h"
#include "../../libs/tracktion_engine/modules/tracktion_engine/3rd_party/signalsmith-stretch/signalsmith-stretch.h"

namespace imp::SampleLibrary
{
//==============================================================================
const std::vector<Category>& getCategories()
{
    // Specific words first: "kick loop" is a kick; a folder called "drums" only says drums
    static const std::vector<Category> list {
        { "kick",   "Bumbo",              { "kick", "kik", "kck", "bd", "bumbo", "bombo" } },
        { "snare",  "Caixa",              { "snare", "snr", "sd", "caixa" } },
        { "clap",   "Palmas",             { "clap", "claps", "clp", "palmas", "palma", "snap", "snaps" } },
        { "hat",    "Chimbal",            { "hat", "hats", "hihat", "hihats", "hh", "chimbal", "chimbau" } },
        { "cymbal", "Prato",              { "crash", "ride", "cymbal", "cymbals", "cym", "prato", "pratos", "splash", "china" } },
        { "tom",    "bateria@@Tom",       { "tom", "toms" } },
        { "perc",   juce::String::fromUTF8 ("Percussão"),          { "perc", "percs", "percussion", "percussao", "shaker", "conga", "congas", "bongo", "bongos",
                                            "cowbell", "tamb", "tambourine", "pandeiro", "pandeirola", "rim", "rimshot", "aro", "clave",
                                            "woodblock", "block", "agogo", "triangle", "triangulo", "cabasa", "guiro", "timbal" } },
        { "808",    "808",                { "808", "808s" } },
        { "bass",   "Baixo",              { "bass", "basses", "baixo", "baixos", "sub", "reese", "wobble" } },
        { "chords", "Acordes",            { "chord", "chords", "acorde", "acordes", "progression", "progressao", "progressoes" } },
        { "synth",  "Sintetizador",       { "synth", "synths", "stab", "stabs", "pluck", "plucks", "lead", "leads", "pad", "pads", "keys",
                                            "piano", "teclas", "teclado", "bell", "bells", "sino", "sinos", "arp", "organ", "orgao" } },
        { "fx",     "FX",                 { "fx", "sfx", "riser", "risers", "uplifter", "downlifter", "sweep", "sweeps", "impact", "impacts",
                                            "impacto", "noise", "ruido", "whoosh", "transition", "transicao", "efeito", "efeitos", "laser",
                                            "zap", "reverse", "texture", "textura", "vinyl", "vinil" } },
        { "vocal",  "Voz",                { "vocal", "vocals", "vox", "voice", "voz", "vozes", "acapella", "chant", "chants" } },
        { "drums",  "Bateria",            { "drum", "drums", "drumloop", "drumloops", "bateria", "beat", "beats", "break", "breaks", "breakbeat", "kit" } },
    };
    return list;
}

const Category* findCategory (const juce::String& id)
{
    for (auto& c : getCategories())
        if (c.id == id)
            return &c;
    return nullptr;
}

juce::String getCategoryName (const juce::String& id)
{
    if (auto c = findCategory (id))
        return Language::translate (c->label);
    return {};
}

juce::String normalise (const juce::String& text)
{
    static const juce::String from = juce::String::fromUTF8 ("áàâãäéèêëíìîïóòôõöúùûüçñÁÀÂÃÄÉÈÊËÍÌÎÏÓÒÔÕÖÚÙÛÜÇÑ");
    static const juce::String to   = "aaaaaeeeeiiiiooooouuuucnaaaaaeeeeiiiiooooouuuucn";
    return text.toLowerCase().replaceCharacters (from, to.toLowerCase());
}

/** Words of a text: runs of letters or of digits ("Kick01_hard" -> kick, 01, hard). */
static juce::StringArray words (const juce::String& text)
{
    juce::StringArray out;
    juce::String current;
    int type = 0;   // 1 letters, 2 digits
    for (auto c : text)
    {
        const int t = juce::CharacterFunctions::isLetter (c) ? 1 : juce::CharacterFunctions::isDigit (c) ? 2 : 0;
        if (t != type && current.isNotEmpty())
        {
            out.add (current);
            current.clear();
        }
        type = t;
        if (t != 0)
            current += c;
    }
    if (current.isNotEmpty())
        out.add (current);
    return out;
}

static const char* const keyNames[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

juce::String describeKey (int key, bool minor)
{
    if (! juce::isPositiveAndBelow (key, 12))
        return {};
    return juce::String (keyNames[key]) + (minor ? "m" : "");
}

/** "C#m", "Bb", "Amin", "F#maj" -> key; plain letters only after "key", "in", "em" or "tom". */
static bool parseKey (const juce::String& token, bool plainLetterOk, int& key, bool& minor)
{
    if (token.isEmpty() || token.length() > 6)
        return false;
    const auto letter = token[0];
    static const int naturals[] = { 9, 11, 0, 2, 4, 5, 7 };   // A B C D E F G
    if (letter < 'A' || letter > 'G')
        return false;
    int pc = naturals[letter - 'A'];
    auto rest = token.substring (1);
    bool accidental = false;
    if (rest.startsWithChar ('#') || rest.startsWith (juce::String::fromUTF8 ("♯")))  { pc += 1; accidental = true; rest = rest.substring (1); }
    else if (rest.startsWithChar ('b') || rest.startsWith (juce::String::fromUTF8 ("♭"))) { pc += 11; accidental = true; rest = rest.substring (1); }
    const auto mode = rest.toLowerCase();
    bool isMinor = false, hasMode = false;
    if (mode == "m" || mode == "min" || mode == "minor")   { isMinor = true; hasMode = true; }
    else if (mode == "maj" || mode == "major")             { hasMode = true; }
    else if (mode.isNotEmpty())                            return false;
    if (! accidental && ! hasMode && ! plainLetterOk)
        return false;
    key = pc % 12;
    minor = isMinor;
    return true;
}

Guess guessFromPath (const juce::String& path)
{
    Guess g;
    const auto file = juce::File::createFileWithoutCheckingPath (path);
    const auto name = file.getFileNameWithoutExtension();

    // Category: the file's own name first, then its folders from the nearest up
    juce::Array<juce::StringArray> levels;
    levels.add (words (normalise (name)));
    auto dir = file.getParentDirectory();
    for (int i = 0; i < 4 && dir.getParentDirectory() != dir; ++i, dir = dir.getParentDirectory())
        levels.add (words (normalise (dir.getFileName())));
    auto categoryOf = [] (const juce::StringArray& level) -> juce::String
    {
        for (auto& c : getCategories())
            for (auto& w : level)
                if (c.words.contains (w))
                    return c.id;
        return {};
    };
    for (auto& level : levels)
        if (g.category = categoryOf (level); g.category.isNotEmpty())
            break;
    for (auto& level : levels)
        g.loopWord = g.loopWord || level.contains ("loop") || level.contains ("loops");

    // Tempo: a number next to "bpm"
    const auto nameWords = words (normalise (name));
    for (int i = 0; i < nameWords.size(); ++i)
        if (nameWords[i] == "bpm")
            for (auto j : { i - 1, i + 1 })
                if (juce::isPositiveAndBelow (j, nameWords.size()) && nameWords[j].containsOnly ("0123456789"))
                    if (const int bpm = nameWords[j].getIntValue(); bpm >= 40 && bpm <= 250)
                    {
                        g.bpm = bpm;
                        break;
                    }

    // Key: a token like Am, C#m, Bb, Fmaj, or a plain letter after "key", "in", "em" or "tom"
    auto tokens = juce::StringArray::fromTokens (name, " _-.,()[]", {});
    tokens.removeEmptyStrings();
    for (int i = 0; i < tokens.size(); ++i)
    {
        const auto before = i > 0 ? normalise (tokens[i - 1]) : juce::String();
        const bool afterKeyWord = before == "key" || before == "in" || before == "em" || before == "tom" || before == "tonalidade";
        int key = -1; bool minor = false;
        if (parseKey (tokens[i], afterKeyWord, key, minor))
        {
            // "A minor", "C major" written out
            if (i + 1 < tokens.size())
            {
                const auto next = normalise (tokens[i + 1]);
                if (next == "minor" || next == "menor" || next == "min") minor = true;
            }
            g.key = key;
            g.minor = minor;
        }
    }
    return g;
}

//==============================================================================
juce::String Entry::getName() const
{
    auto name = builtIn ? Language::translate (label) : label;
    return suffix.isEmpty() ? name : name + " " + suffix;
}

juce::String Entry::describe() const
{
    juce::StringArray parts;
    if (category.isNotEmpty())
        parts.add (getCategoryName (category));
    parts.add (kind == Kind::loop ? "Loop" : kind == Kind::midi ? juce::String ("MIDI") : juce::String ("One-shot"));
    if (bpm > 0.0)
        parts.add (juce::String (juce::roundToInt (bpm)) + " BPM");
    if (key >= 0)
        parts.add (describeKey (key, minor));
    if (seconds > 0.0 && kind != Kind::midi)
        parts.add (seconds < 10.0 ? juce::String (seconds, 1) + " s" : juce::String (juce::roundToInt (seconds)) + " s");
    return parts.joinIntoString (juce::String::fromUTF8 (" · "));
}

bool describe (const juce::File& file, juce::AudioFormatManager& formats, Entry& e)
{
    const bool midi = file.hasFileExtension ("mid;midi");
    if (! midi && ! file.hasFileExtension ("wav;aif;aiff;flac;ogg;mp3"))
        return false;

    const auto guess = guessFromPath (file.getFullPathName());
    e.file = file;
    e.label = file.getFileNameWithoutExtension();
    e.suffix = {};
    e.category = guess.category;
    e.bpm = guess.bpm;
    e.key = guess.key;
    e.minor = guess.minor;
    e.builtIn = false;
    e.size = file.getSize();
    e.modified = file.getLastModificationTime().toMilliseconds();

    if (midi)
    {
        e.kind = Kind::midi;
        e.seconds = 0.0;
        return true;
    }
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->sampleRate <= 0.0)
        return false;
    e.seconds = (double) reader->lengthInSamples / reader->sampleRate;
    e.kind = guess.loopWord || guess.bpm > 0.0 ? Kind::loop : Kind::oneShot;
    return true;
}

//==============================================================================
// The Imp's own sounds
namespace
{
    constexpr double rate = 44100.0;
    constexpr double twoPi = juce::MathConstants<double>::twoPi;

    struct Rng
    {
        juce::uint32 state;
        explicit Rng (juce::uint32 seed) : state (seed * 2654435761u + 12345u) {}
        float next() noexcept   // -1..1
        {
            state ^= state << 13; state ^= state >> 17; state ^= state << 5;
            return (float) (state / 4294967295.0) * 2.0f - 1.0f;
        }
    };

    struct OnePole   // low-pass, or high-pass as input - low-pass
    {
        float a = 0.0f, z = 0.0f;
        void setCutoff (double hz)            { a = (float) (1.0 - std::exp (-twoPi * juce::jlimit (5.0, 20000.0, hz) / rate)); }
        float lowPass (float x) noexcept      { z += a * (x - z); return z; }
        float highPass (float x) noexcept     { return x - lowPass (x); }
    };

    /** Resonant low/band-pass (state variable, Chamberlin, stable to ~rate/6). */
    struct Svf
    {
        float low = 0.0f, band = 0.0f;
        float process (float x, double cutoff, double q, bool bandPass = false) noexcept
        {
            const float f = (float) (2.0 * std::sin (juce::MathConstants<double>::pi * juce::jlimit (20.0, rate / 6.5, cutoff) / rate));
            const float damp = (float) (1.0 / juce::jmax (0.5, q));
            for (int i = 0; i < 2; ++i)   // twice per sample: steadier at high cutoffs
            {
                low += f * band;
                const float high = x - low - damp * band;
                band += f * high;
            }
            return bandPass ? band : low;
        }
    };

    using Buffer = juce::AudioBuffer<float>;

    /** Mono, made sample by sample, without DC, with short fades at both ends (no clicks) and its peak at -1 dB. */
    Buffer render (double seconds, juce::uint32 seed, std::function<float (double t, Rng&)> fn, float peakGain = 0.89f)
    {
        const int n = juce::jmax (64, (int) (seconds * rate));
        Buffer b (1, n);
        Rng rng (seed);
        auto* d = b.getWritePointer (0);
        double lastIn = 0.0, lastOut = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double x = fn (i / rate, rng);
            lastOut = x - lastIn + 0.9995 * lastOut;   // DC blocker (~3.5 Hz)
            lastIn = x;
            d[i] = (float) lastOut;
        }
        b.applyGainRamp (0, 0, 24, 0.0f, 1.0f);
        const int fade = std::min (n / 2, 256);
        b.applyGainRamp (0, n - fade, fade, 1.0f, 0.0f);
        if (const float peak = b.getMagnitude (0, n); peak > 0.0f)
            b.applyGain (peakGain / peak);
        return b;
    }

    double noteHz (int midi)    { return 440.0 * std::pow (2.0, (midi - 69) / 12.0); }

    // ---------------------------------------------------------------- drums
    Buffer kick (int v)
    {
        const double base = 42.0 + 4.0 * (v % 5), extra = 70.0 + 30.0 * (v % 4), pitchDecay = 16.0 + 7.0 * (v % 3);
        const double ampDecay = 4.0 + 1.6 * (v % 4), click = 0.15 * (v % 5), drive = 1.2 + 0.3 * (v % 4);
        double phase = 0.0;
        OnePole lp; lp.setCutoff (2500.0);
        auto b = render (0.45 + 0.12 * (v % 3), (juce::uint32) v + 1, [=] (double t, Rng& r) mutable
        {
            phase += twoPi * (base + extra * std::exp (-t * pitchDecay)) / rate;
            const double body = std::sin (phase) * std::exp (-t * ampDecay);
            const double beater = lp.lowPass (r.next()) * click * std::exp (-t * 250.0);
            return (float) std::tanh ((body + beater) * drive);
        });
        return b;
    }

    Buffer snare (int v)
    {
        const double tone = 160.0 + 18.0 * (v % 5), toneDecay = 20.0 + 5.0 * (v % 3);
        const double noiseCut = 900.0 + 400.0 * (v % 4), noiseDecay = 10.0 + 4.0 * (v % 4), noiseMix = 0.7 + 0.15 * (v % 3);
        OnePole hp; hp.setCutoff (noiseCut);
        OnePole lp; lp.setCutoff (v % 2 == 0 ? 9000.0 : 5000.0);
        return render (0.3 + 0.05 * (v % 3), (juce::uint32) v + 101, [=] (double t, Rng& r) mutable
        {
            const double head = std::sin (twoPi * tone * t) * std::exp (-t * toneDecay)
                              + 0.45 * std::sin (twoPi * tone * 1.72 * t) * std::exp (-t * toneDecay * 1.4);
            const double wires = lp.lowPass (hp.highPass (r.next())) * std::exp (-t * noiseDecay);
            return (float) (0.55 * head + noiseMix * wires);
        });
    }

    Buffer clap (int v)
    {
        const int bursts = 3 + v % 2;
        const double gap = 0.008 + 0.002 * (v % 3), tail = 7.0 + 3.0 * (v % 3);
        OnePole hp; hp.setCutoff (800.0 + 250.0 * (v % 3));
        Svf bp;
        return render (0.35 + 0.1 * (v % 2), (juce::uint32) v + 201, [=] (double t, Rng& r) mutable
        {
            double env = 0.0;
            for (int k = 0; k < bursts; ++k)
            {
                const double start = k * gap;
                if (t >= start)
                    env = std::max (env, std::exp (-(t - start) * (k + 1 < bursts ? 200.0 : tail)));
            }
            return (float) (bp.process (hp.highPass (r.next()), 1300.0 + 200.0 * v, 1.2, true) * env);
        });
    }

    Buffer metalNoise (double seconds, double decay, double cutoff, double tone, juce::uint32 seed)
    {
        static const double ratios[] = { 1.0, 1.483, 1.932, 2.546, 2.630, 3.897 };
        double phases[6] = {};
        OnePole hp1, hp2; hp1.setCutoff (cutoff); hp2.setCutoff (cutoff);
        return render (seconds, seed, [=] (double t, Rng& r) mutable
        {
            double v = 0.0;
            for (int k = 0; k < 6; ++k)
            {
                phases[k] += 205.3 * tone * ratios[k] / rate;
                phases[k] -= std::floor (phases[k]);
                v += phases[k] < 0.5 ? 1.0 : -1.0;
            }
            const float x = (float) (v / 6.0 * 0.6 + r.next() * 0.7);
            return hp2.highPass (hp1.highPass (x)) * (float) std::exp (-t * decay);
        });
    }

    Buffer closedHat (int v)  { return metalNoise (0.12 + 0.03 * (v % 3), 45.0 + 10.0 * (v % 4), 6000.0 + 900.0 * (v % 3), 0.9 + 0.1 * (v % 4), (juce::uint32) v + 301); }
    Buffer openHat (int v)    { return metalNoise (0.6 + 0.15 * (v % 3), 4.5 + 1.2 * (v % 4), 5500.0 + 800.0 * (v % 3), 0.95 + 0.08 * (v % 3), (juce::uint32) v + 401); }

    Buffer cymbal (int v)
    {
        if (v < 3)   // crash
            return metalNoise (2.2 + 0.4 * v, 1.8 + 0.4 * v, 3500.0 + 500.0 * v, 1.3 + 0.2 * v, (juce::uint32) v + 501);
        // ride: a bell over a soft wash
        const double bell = 520.0 + 60.0 * v;
        OnePole hp; hp.setCutoff (5000.0);
        return render (1.8, (juce::uint32) v + 511, [=] (double t, Rng& r) mutable
        {
            const double ping = (std::sin (twoPi * bell * t) + 0.6 * std::sin (twoPi * bell * 2.41 * t) + 0.4 * std::sin (twoPi * bell * 3.73 * t))
                              * std::exp (-t * 3.5);
            const double wash = hp.highPass (r.next()) * std::exp (-t * 2.2);
            return (float) (0.35 * ping + 0.6 * wash);
        });
    }

    Buffer tom (int v)
    {
        const double base = 70.0 + 28.0 * v, drop = 40.0 + 10.0 * (v % 3);
        double phase = 0.0;
        return render (0.6 - 0.04 * v, (juce::uint32) v + 601, [=] (double t, Rng& r) mutable
        {
            phase += twoPi * (base + drop * std::exp (-t * 14.0)) / rate;
            return (float) (std::sin (phase) * std::exp (-t * (6.0 + v)) + r.next() * 0.06 * std::exp (-t * 50.0));
        });
    }

    Buffer perc (int v)
    {
        switch (v)
        {
            case 0: case 1: case 2:   // shakers
            {
                OnePole hp; hp.setCutoff (4000.0 + 1500.0 * v);
                const double len = 0.12 + 0.05 * v;
                return render (len + 0.05, (juce::uint32) v + 701, [=] (double t, Rng& r) mutable
                {
                    const double env = std::min (1.0, t / (0.02 + 0.01 * v)) * std::exp (-std::max (0.0, t - 0.03) * (30.0 - 5.0 * v));
                    return (float) (hp.highPass (r.next()) * env);
                });
            }
            case 3: case 4:   // cowbells
            {
                Svf bp;
                const double f = v == 3 ? 540.0 : 587.0;
                return render (0.45, (juce::uint32) v + 711, [=] (double t, Rng&) mutable
                {
                    const double sq = (std::fmod (f * t, 1.0) < 0.5 ? 1.0 : -1.0) + (std::fmod (f * 1.48 * t, 1.0) < 0.5 ? 1.0 : -1.0);
                    return (float) (bp.process ((float) sq, 2600.0, 2.0, true) * std::exp (-t * 9.0));
                });
            }
            case 5: case 6: case 7: case 8:   // congas and bongos
            {
                const double f = 190.0 + 70.0 * (v - 5) + (v >= 7 ? 120.0 : 0.0);
                double phase = 0.0;
                OnePole hp; hp.setCutoff (1500.0);
                return render (0.35, (juce::uint32) v + 721, [=] (double t, Rng& r) mutable
                {
                    phase += twoPi * f * (1.0 + 0.25 * std::exp (-t * 60.0)) / rate;
                    const double slap = hp.highPass (r.next()) * std::exp (-t * 120.0) * (v % 2 == 0 ? 0.6 : 0.2);
                    return (float) (std::sin (phase) * std::exp (-t * 14.0) + slap);
                });
            }
            case 9: case 10:   // tambourines
            {
                OnePole hp; hp.setCutoff (6500.0);
                return render (0.5, (juce::uint32) v + 731, [=] (double t, Rng& r) mutable
                {
                    double env = 0.0;
                    for (int k = 0; k < 4; ++k)
                        if (const double s = k * (0.018 + 0.004 * (v - 9)); t >= s)
                            env = std::max (env, std::exp (-(t - s) * (k == 3 ? 9.0 : 60.0)) * (1.0 - 0.15 * k));
                    return (float) (hp.highPass (r.next()) * env + 0.2 * std::sin (twoPi * 7200.0 * t) * env);
                });
            }
            case 11: case 12:   // wood blocks
            {
                const double f = v == 11 ? 900.0 : 1250.0;
                return render (0.12, (juce::uint32) v + 741, [=] (double t, Rng& r)
                {
                    return (float) ((std::sin (twoPi * f * t) + 0.3 * std::sin (twoPi * f * 2.7 * t) + 0.2 * r.next()) * std::exp (-t * 55.0));
                });
            }
            case 13: case 14:   // rim shots
            {
                const double f = v == 13 ? 820.0 : 1700.0;
                return render (0.08, (juce::uint32) v + 751, [=] (double t, Rng& r)
                {
                    return (float) ((std::sin (twoPi * f * t) + 0.5 * std::sin (twoPi * 2.0 * f * t) + r.next() * 0.6) * std::exp (-t * 75.0));
                });
            }
            case 15:   // finger snap
            {
                Svf bp;
                return render (0.18, 761, [=] (double t, Rng& r) mutable
                {
                    return (float) (bp.process (r.next(), 2400.0, 1.5, true) * std::exp (-t * 38.0));
                });
            }
            case 16:   // triangle
                return render (1.6, 771, [] (double t, Rng&)
                {
                    return (float) ((std::sin (twoPi * 2093.0 * t) + 0.4 * std::sin (twoPi * 5400.0 * t) + 0.25 * std::sin (twoPi * 7900.0 * t))
                                    * std::exp (-t * 2.4));
                });
            default:   // claves
                return render (0.25, 781, [] (double t, Rng&)
                {
                    return (float) ((std::sin (twoPi * 2500.0 * t) + 0.2 * std::sin (twoPi * 6800.0 * t)) * std::exp (-t * 28.0));
                });
        }
    }

    Buffer bass808 (int midi)
    {
        const double f = noteHz (midi);
        double phase = 0.0;
        return render (2.2, (juce::uint32) midi, [=] (double t, Rng&) mutable
        {
            phase += twoPi * f * (1.0 + 0.5 * std::exp (-t * 40.0)) / rate;
            const double env = std::exp (-t * 1.2) * std::min (1.0, t * 400.0);
            return (float) std::tanh (std::sin (phase) * env * 2.0);
        });
    }

    double saw (double phase)       { return 2.0 * (phase - std::floor (phase + 0.5)); }
    double square (double phase)    { return phase - std::floor (phase) < 0.5 ? 1.0 : -1.0; }

    Buffer bassOneShot (int v)
    {
        const double f = noteHz (36);   // C2
        Svf filter;
        double p1 = 0.0, p2 = 0.0, p3 = 0.0;
        return render (v == 1 ? 1.6 : 1.1, (juce::uint32) v + 801, [=] (double t, Rng&) mutable
        {
            p1 += f / rate; p2 += f * 1.007 / rate; p3 += f * 0.993 / rate;
            const double amp = std::min (1.0, t * 300.0) * (t < 0.8 ? 1.0 : std::exp (-(t - 0.8) * 10.0));
            switch (v)
            {
                case 0:   // reese: detuned saws, low-passed
                    return (float) (filter.process ((float) (saw (p1) + saw (p2) + saw (p3)) / 3.0f, 550.0, 0.9) * amp);
                case 1:   // sub
                    return (float) (std::sin (twoPi * p1) * amp + 0.1 * std::sin (twoPi * p1 * 2.0) * amp);
                case 2:   // saw with a filter envelope
                    return (float) (filter.process ((float) saw (p1), 180.0 + 2200.0 * std::exp (-t * 14.0), 1.4) * amp);
                case 3:   // square
                    return (float) (filter.process ((float) square (p1), 900.0, 0.8) * amp);
                case 4:   // FM
                    return (float) (std::sin (twoPi * p1 + 2.5 * std::exp (-t * 6.0) * std::sin (twoPi * p1 * 2.0)) * amp);
                default:  // acid: resonant sweep
                    return (float) std::tanh (filter.process ((float) saw (p1), 250.0 + 3000.0 * std::exp (-t * 9.0), 7.0) * amp * 1.5);
            }
        });
    }

    /** A chord (MIDI notes) with one of a few simple voices; seconds includes the release. */
    Buffer chordSound (const std::vector<int>& notes, int voice, double seconds, juce::uint32 seed)
    {
        std::vector<double> freqs;
        for (auto n : notes) freqs.push_back (noteHz (n));
        std::vector<double> phases (freqs.size() * 3, 0.0);
        Svf filter;
        return render (seconds, seed, [=] (double t, Rng& r) mutable
        {
            double x = 0.0;
            for (size_t i = 0; i < freqs.size(); ++i)
            {
                const double f = freqs[i];
                switch (voice)
                {
                    case 0:   // supersaw stab
                        for (int k = 0; k < 3; ++k)
                        {
                            phases[i * 3 + (size_t) k] += f * (1.0 + (k - 1) * 0.006) / rate;
                            x += saw (phases[i * 3 + (size_t) k]) / 3.0;
                        }
                        break;
                    case 1:   // organ
                        x += std::sin (twoPi * f * t) + 0.5 * std::sin (twoPi * 2.0 * f * t) + 0.25 * std::sin (twoPi * 3.0 * f * t);
                        break;
                    case 2:   // electric piano
                        x += std::sin (twoPi * f * t + 1.2 * std::exp (-t * 5.0) * std::sin (twoPi * f * t)) * std::exp (-t * 1.4);
                        break;
                    case 3:   // pluck
                        phases[i * 3] += f / rate;
                        x += saw (phases[i * 3]);
                        break;
                    case 4:   // bell (FM)
                        x += std::sin (twoPi * f * t + 3.0 * std::exp (-t * 2.0) * std::sin (twoPi * f * 3.5 * t)) * std::exp (-t * 1.8);
                        break;
                    default:  // pad: slow, soft saws
                        for (int k = 0; k < 3; ++k)
                        {
                            phases[i * 3 + (size_t) k] += f * (1.0 + (k - 1) * 0.004) / rate;
                            x += saw (phases[i * 3 + (size_t) k]) / 3.0;
                        }
                        break;
                }
            }
            x /= (double) juce::jmax<size_t> (1, freqs.size());
            const double end = seconds - 0.25;
            double env = t < end ? 1.0 : std::exp (-(t - end) * 18.0);
            if (voice == 0)      { env *= std::exp (-t * 3.0);   x = filter.process ((float) x, 900.0 + 5000.0 * std::exp (-t * 8.0), 1.0); }
            else if (voice == 3) { env *= std::exp (-t * 5.0);   x = filter.process ((float) x, 300.0 + 4000.0 * std::exp (-t * 18.0), 1.6); }
            else if (voice == 5) { env *= std::min (1.0, t / 0.8); x = filter.process ((float) x, 1400.0, 0.8); }
            else                   env *= std::min (1.0, t / 0.005);
            return (float) (x * env + r.next() * 1.0e-5);
        });
    }

    Buffer fx (int v)
    {
        OnePole hp; hp.setCutoff (300.0);
        Svf filter;
        switch (v)
        {
            case 0: case 1: case 2:   // risers: noise sweeping up with a rising tone
            {
                const double len = v == 0 ? 2.0 : v == 1 ? 4.0 : 8.0;
                double phase = 0.0;
                return render (len, (juce::uint32) v + 901, [=] (double t, Rng& r) mutable
                {
                    const double k = t / len;
                    phase += twoPi * (200.0 * std::pow (8.0, k)) / rate;
                    const double noise = filter.process (r.next(), 300.0 * std::pow (30.0, k), 3.0, true);
                    return (float) ((noise * 1.5 + 0.2 * saw (phase / twoPi)) * k * k);
                });
            }
            case 3: case 4:   // downlifters
            {
                const double len = v == 3 ? 2.0 : 4.0;
                return render (len, (juce::uint32) v + 911, [=] (double t, Rng& r) mutable
                {
                    const double k = t / len;
                    return (float) (filter.process (r.next(), 8000.0 * std::pow (0.02, k), 2.5, true) * (1.0 - k) * (1.0 - k));
                });
            }
            case 5: case 6: case 7:   // impacts: a deep drop with a noise tail
            {
                double phase = 0.0;
                const double base = 38.0 + 8.0 * (v - 5);
                OnePole lp; lp.setCutoff (1500.0);
                return render (3.0, (juce::uint32) v + 921, [=] (double t, Rng& r) mutable
                {
                    phase += twoPi * (base + 120.0 * std::exp (-t * 6.0)) / rate;
                    const double boom = std::sin (phase) * std::exp (-t * 1.3);
                    const double tail = lp.lowPass (r.next()) * std::exp (-t * (1.5 + 0.5 * (v - 5))) * 0.6;
                    return (float) std::tanh ((boom + tail) * 1.6);
                });
            }
            case 8: case 9:   // sweeps: up and back down
            {
                const double len = v == 8 ? 2.0 : 4.0;
                return render (len, (juce::uint32) v + 931, [=] (double t, Rng& r) mutable
                {
                    const double k = t / len, shape = std::sin (juce::MathConstants<double>::pi * k);
                    return (float) (filter.process (r.next(), 200.0 * std::pow (40.0, shape), 4.0, true) * shape);
                });
            }
            case 10:   // reverse cymbal
            {
                auto b = metalNoise (2.5, 1.6, 3500.0, 1.3, 941);
                b.reverse (0, b.getNumSamples());
                b.applyGainRamp (0, b.getNumSamples() - 441, 441, 1.0f, 0.0f);   // ends on its peak, without a click
                return b;
            }
            case 11:   // vinyl crackle, 4 s, loops cleanly
                return render (4.0, 951, [] (double, Rng& r)
                {
                    const float hiss = r.next() * 0.04f;
                    const float n = r.next();
                    return hiss + (std::abs (n) > 0.9993f ? n * 0.9f : 0.0f);
                }, 0.5f);
            default:   // laser
            {
                double phase = 0.0;
                return render (0.5, 961, [=] (double t, Rng&) mutable
                {
                    phase += (3000.0 * std::exp (-t * 9.0) + 100.0) / rate;
                    return (float) (square (phase) * std::exp (-t * 5.0) * 0.6);
                });
            }
        }
    }

    bool writeWav (const juce::File& file, const Buffer& buffer)
    {
        file.getParentDirectory().createDirectory();
        file.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        if (stream == nullptr)
            return false;
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                     .withSampleRate (rate)
                                                     .withNumChannels (buffer.getNumChannels())
                                                     .withBitsPerSample (24));
        return writer != nullptr && writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
    }

    bool writeMidi (const juce::File& file, const juce::MidiMessageSequence& notes, double bpm)
    {
        juce::MidiMessageSequence seq;
        seq.addEvent (juce::MidiMessage::tempoMetaEvent (juce::roundToInt (60000000.0 / bpm)), 0.0);
        seq.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0.0);
        seq.addSequence (notes, 0.0);
        seq.updateMatchedPairs();
        juce::MidiFile mf;
        mf.setTicksPerQuarterNote (960);
        mf.addTrack (seq);
        file.getParentDirectory().createDirectory();
        file.deleteFile();
        juce::FileOutputStream out (file);
        return out.openedOk() && mf.writeTo (out);
    }

    Buffer readAudio (const juce::File& f)
    {
        juce::WavAudioFormat wav;
        Buffer b;
        if (auto in = f.createInputStream())
            if (std::unique_ptr<juce::AudioFormatReader> r { wav.createReaderFor (in.release(), true) })
            {
                b.setSize (1, (int) r->lengthInSamples);
                r->read (&b, 0, (int) r->lengthInSamples, 0, true, false);
            }
        return b;
    }

    juce::String twoDigits (int n)   { return juce::String (n).paddedLeft ('0', 2); }

    juce::String fileSafe (const juce::String& s)
    {
        return normalise (s).replaceCharacters ("/()&", "-   ").retainCharacters ("abcdefghijklmnopqrstuvwxyz0123456789 -")
                            .trim().replace ("  ", " ").replaceCharacter (' ', '-');
    }

    /** The kit a style sounds best with. */
    juce::String kitFor (const juce::String& groove)
    {
        const auto g = normalise (groove);
        if (g.startsWith ("boom") || g.startsWith ("lo-fi"))                                                 return "lofi";
        if (g.startsWith ("pop") || g.startsWith ("balada") || g.startsWith ("sertanejo") || g.startsWith ("breakbeat")) return "acustico";
        if (g.startsWith ("trap") || g.startsWith ("funk") || g.startsWith ("r&b"))                         return "808";
        return "eletronico";
    }
}

juce::File getBuiltInFolder()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Imp").getChildFile ("Biblioteca");
}

bool isBuiltInReady (const juce::File& folder)
{
    auto xml = juce::parseXML (folder.getChildFile ("biblioteca.xml"));
    return xml != nullptr && xml->getIntAttribute ("version") == builtInVersion;
}

bool createBuiltIn (const juce::File& folder, std::function<bool (float)> progress)
{
    folder.createDirectory();
    folder.getChildFile ("biblioteca.xml").deleteFile();

    struct Job { juce::String path, label, suffix, category; Kind kind; double bpm; int key; bool minor; std::function<bool (const juce::File&)> write; };
    std::vector<Job> jobs;
    auto oneShot = [&jobs] (const juce::String& category, const juce::String& label, int count, std::function<Buffer (int)> make)
    {
        for (int i = 0; i < count; ++i)
            jobs.push_back ({ category + "/" + category + "-" + twoDigits (i + 1) + ".wav", label, twoDigits (i + 1), category,
                              Kind::oneShot, 0.0, -1, false, [make, i] (const juce::File& f) { return writeWav (f, make (i)); } });
    };

    oneShot ("kick", "Bumbo", 12, kick);
    oneShot ("snare", "Caixa", 10, snare);
    oneShot ("clap", "Palmas", 6, clap);
    for (int i = 0; i < 8; ++i)
        jobs.push_back ({ "hat/hat-closed-" + twoDigits (i + 1) + ".wav", "Chimbal fechado", twoDigits (i + 1), "hat", Kind::oneShot, 0.0, -1, false,
                          [i] (const juce::File& f) { return writeWav (f, closedHat (i)); } });
    for (int i = 0; i < 6; ++i)
        jobs.push_back ({ "hat/hat-open-" + twoDigits (i + 1) + ".wav", "Chimbal aberto", twoDigits (i + 1), "hat", Kind::oneShot, 0.0, -1, false,
                          [i] (const juce::File& f) { return writeWav (f, openHat (i)); } });
    for (int i = 0; i < 6; ++i)
        jobs.push_back ({ "cymbal/" + juce::String (i < 3 ? "crash-" : "ride-") + twoDigits (i % 3 + 1) + ".wav",
                          juce::String::fromUTF8 (i < 3 ? "Prato de ataque" : "Prato de condução"), twoDigits (i % 3 + 1), "cymbal", Kind::oneShot, 0.0, -1, false,
                          [i] (const juce::File& f) { return writeWav (f, cymbal (i)); } });
    oneShot ("tom", "bateria@@Tom", 6, tom);
    {
        static const char* const percNames[] = { "Shaker", "Shaker", "Shaker", "Cowbell", "Cowbell", "Conga", "Conga", "Bongô", "Bongô",
                                                 "Pandeirola", "Pandeirola", "Bloco de madeira", "Bloco de madeira", "Aro", "Aro",
                                                 "Estalo de dedos", "Triângulo", "Claves" };
        for (int i = 0; i < 18; ++i)
            jobs.push_back ({ "perc/perc-" + twoDigits (i + 1) + ".wav", juce::String::fromUTF8 (percNames[i]), twoDigits (i + 1), "perc", Kind::oneShot,
                              0.0, -1, false, [i] (const juce::File& f) { return writeWav (f, perc (i)); } });
    }
    for (int midi = 29; midi <= 40; ++midi)   // F1 .. E2
        jobs.push_back ({ "808/808-" + juce::String (keyNames[midi % 12]).replace ("#", "s").toLowerCase() + juce::String (midi / 12 - 1) + ".wav", "808",
                          juce::String (keyNames[midi % 12]) + juce::String (midi / 12 - 1), "808", Kind::oneShot, 0.0, midi % 12, false,
                          [midi] (const juce::File& f) { return writeWav (f, bass808 (midi)); } });
    {
        static const char* const bassNames[] = { "Baixo reese", "Sub", "Baixo serra", "Baixo quadrado", "Baixo FM", "Acid" };
        for (int i = 0; i < 6; ++i)
            jobs.push_back ({ "bass/bass-" + twoDigits (i + 1) + ".wav", bassNames[i], "C", "bass", Kind::oneShot, 0.0, 0, false,
                              [i] (const juce::File& f) { return writeWav (f, bassOneShot (i)); } });
    }
    {
        struct Synth { const char* label; int voice; std::vector<int> notes; double seconds; int key; bool minor; };
        const std::vector<Synth> synths {
            { "Stab maior",      0, { 60, 64, 67, 72 }, 0.8, 0, false },
            { "Stab menor",      0, { 57, 60, 64, 69 }, 0.8, 9, true },
            { "Acorde de órgão", 1, { 60, 64, 67 },     1.6, 0, false },
            { "Piano elétrico",  2, { 57, 60, 64, 67 }, 2.2, 9, true },
            { "Pluck",           3, { 72 },             0.6, 0, false },
            { "Pluck",           3, { 69 },             0.6, 9, false },
            { "Sino",            4, { 72, 79 },         2.5, 0, false },
            { "Pad",             5, { 48, 55, 60, 63, 67 }, 4.0, 0, true },
        };
        for (int i = 0; i < (int) synths.size(); ++i)
        {
            const auto s = synths[(size_t) i];
            jobs.push_back ({ "synth/synth-" + twoDigits (i + 1) + ".wav", juce::String::fromUTF8 (s.label), describeKey (s.key, s.minor), "synth",
                              Kind::oneShot, 0.0, s.key, s.minor,
                              [s, i] (const juce::File& f) { return writeWav (f, chordSound (s.notes, s.voice, s.seconds, (juce::uint32) i + 1001)); } });
        }
    }
    {
        static const char* const fxNames[] = { "Riser", "Riser", "Riser", "Descida", "Descida", "Impacto", "Impacto", "Impacto",
                                               "Varredura", "Varredura", "Prato ao contrário", "Ruído de vinil", "Laser" };
        static const int fxNumbers[] = { 1, 2, 3, 1, 2, 1, 2, 3, 1, 2, 0, 0, 0 };
        for (int i = 0; i < 13; ++i)
            jobs.push_back ({ "fx/fx-" + twoDigits (i + 1) + ".wav", juce::String::fromUTF8 (fxNames[i]), fxNumbers[i] > 0 ? twoDigits (fxNumbers[i]) : juce::String(),
                              "fx", i == 11 ? Kind::loop : Kind::oneShot, 0.0, -1, false,
                              [i] (const juce::File& f) { return writeWav (f, fx (i)); } });
    }

    // Drum loops (2 bars, audio and MIDI) in each style, with the kit that suits it; tails wrap around
    const auto kitsFolder = folder.getChildFile ("kits");
    const auto grooveNames = Patterns::getDrumPatternNames();
    for (int g = 0; g < grooveNames.size(); ++g)
    {
        const double bpm = Patterns::getDrumPatternBpm (g);
        const auto base = "drums/" + fileSafe (grooveNames[g]) + "-" + juce::String ((int) bpm) + "bpm";
        const auto kitId = kitFor (grooveNames[g]);
        jobs.push_back ({ base + ".wav", grooveNames[g], juce::String ((int) bpm) + " BPM", "drums", Kind::loop, bpm, -1, false,
                          [g, bpm, kitId, kitsFolder] (const juce::File& f)
        {
            const auto kit = DrumKit::getOrCreate (kitsFolder, kitId);
            std::vector<Buffer> sounds;
            for (auto& s : kit)
                sounds.push_back (readAudio (s.file));
            const auto steps = Patterns::getDrumPattern (g);
            const double stepSeconds = 60.0 / bpm / 4.0;
            const int length = juce::roundToInt (32 * stepSeconds * rate);
            static const float rowGain[] = { 1.0f, 0.85f, 0.7f, 0.45f, 0.45f, 0.7f, 0.6f, 0.45f };
            Buffer mix (1, length);
            mix.clear();
            for (int bar = 0; bar < 2; ++bar)
                for (size_t r = 0; r < std::min<size_t> (8, sounds.size()); ++r)
                    for (int s = 0; s < 16; ++s)
                        if (const int v = steps[r][(size_t) s]; v > 0)
                        {
                            const int at = juce::roundToInt ((bar * 16 + s) * stepSeconds * rate);
                            const float gain = (float) v / 127.0f * rowGain[r];
                            const auto* src = sounds[r].getReadPointer (0);
                            auto* dst = mix.getWritePointer (0);
                            for (int i = 0; i < sounds[r].getNumSamples(); ++i)
                                dst[(at + i) % length] += src[i] * gain;
                        }
            if (const float peak = mix.getMagnitude (0, length); peak > 0.0f)
                mix.applyGain (0.89f / peak);
            return writeWav (f, mix);
        } });
        jobs.push_back ({ base + ".mid", grooveNames[g], juce::String ((int) bpm) + " BPM", "drums", Kind::midi, bpm, -1, false,
                          [g, bpm] (const juce::File& f)
        {
            static const int notes[] = { 36, 38, 39, 42, 46, 45, 37, 49 };   // General MIDI, DrumKit row order
            const auto steps = Patterns::getDrumPattern (g);
            juce::MidiMessageSequence seq;
            for (int bar = 0; bar < 2; ++bar)
                for (size_t r = 0; r < 8; ++r)
                    for (int s = 0; s < 16; ++s)
                        if (const int v = steps[r][(size_t) s]; v > 0)
                        {
                            const double tick = (bar * 16 + s) * 240.0;
                            seq.addEvent (juce::MidiMessage::noteOn (10, notes[r], (juce::uint8) v), tick);
                            seq.addEvent (juce::MidiMessage::noteOff (10, notes[r]), tick + 200.0);
                        }
            return writeMidi (f, seq, bpm);
        } });
    }

    // Chord loops: each progression, 1 bar per chord at 100 BPM, as an electric piano and as MIDI
    auto& progressions = Patterns::getProgressions();
    for (int p = 0; p < (int) progressions.size(); ++p)
    {
        const int key = progressions[(size_t) p].minor ? 9 : 0;   // A minor / C major
        const bool minor = progressions[(size_t) p].minor;
        const auto label = progressions[(size_t) p].name;
        const auto base = "chords/" + fileSafe (label.upToFirstOccurrenceOf ("(", false, false)) + "-" + describeKey (key, minor).replace ("#", "s") + "-100bpm";
        jobs.push_back ({ base + ".wav", label, describeKey (key, minor) + " 100 BPM", "chords", Kind::loop, 100.0, key, minor,
                          [p, key] (const juce::File& f)
        {
            const auto chords = Patterns::getProgressionChords (p, key, true);
            const double bar = 4.0 * 60.0 / 100.0;
            const int length = juce::roundToInt (bar * (double) chords.size() * rate);
            Buffer mix (1, length);
            mix.clear();
            for (size_t c = 0; c < chords.size(); ++c)
            {
                auto sound = chordSound (chords[c], 2, bar + 0.25, (juce::uint32) (c + 1));
                const int at = juce::roundToInt ((double) c * bar * rate);
                for (int i = 0; i < sound.getNumSamples(); ++i)
                    mix.addSample (0, (at + i) % length, sound.getSample (0, i));
            }
            if (const float peak = mix.getMagnitude (0, length); peak > 0.0f)
                mix.applyGain (0.89f / peak);
            return writeWav (f, mix);
        } });
        jobs.push_back ({ base + ".mid", label, describeKey (key, minor) + " 100 BPM", "chords", Kind::midi, 100.0, key, minor,
                          [p, key] (const juce::File& f)
        {
            juce::MidiMessageSequence seq;
            const auto chords = Patterns::getProgressionChords (p, key, true);
            for (size_t c = 0; c < chords.size(); ++c)
                for (auto n : chords[c])
                {
                    seq.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) 85), (double) c * 3840.0);
                    seq.addEvent (juce::MidiMessage::noteOff (1, n), (double) c * 3840.0 + 3830.0);
                }
            return writeMidi (f, seq, 100.0);
        } });
    }

    // Make the files, then the list of them (only a complete library has one)
    juce::XmlElement xml ("IMPBIBLIOTECA");
    xml.setAttribute ("version", builtInVersion);
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    for (size_t i = 0; i < jobs.size(); ++i)
    {
        if (progress && ! progress ((float) i / (float) jobs.size()))
            return false;
        auto& job = jobs[i];
        const auto file = folder.getChildFile (job.path);
        if (! job.write (file))
            return false;
        auto* e = xml.createNewChildElement ("SOM");
        e->setAttribute ("file", job.path);
        e->setAttribute ("label", job.label);
        if (job.suffix.isNotEmpty()) e->setAttribute ("suffix", job.suffix);
        e->setAttribute ("category", job.category);
        e->setAttribute ("kind", (int) job.kind);
        if (job.bpm > 0.0) e->setAttribute ("bpm", job.bpm);
        if (job.key >= 0) { e->setAttribute ("key", job.key); e->setAttribute ("minor", job.minor ? 1 : 0); }
        if (job.kind != Kind::midi)
            if (std::unique_ptr<juce::AudioFormatReader> r { formats.createReaderFor (file) })
                e->setAttribute ("seconds", (double) r->lengthInSamples / r->sampleRate);
    }
    kitsFolder.deleteRecursively();
    folder.getChildFile ("LICENCA.txt").replaceWithText (juce::String::fromUTF8 (
        "Sons feitos pelo Imp, sem samples de terceiros. Use como quiser, em qualquer música, sem pedir nem citar (CC0 1.0).\n"
        "Sounds made by the Imp, no third-party samples. Use them any way you like, in any music, no permission or credit needed (CC0 1.0).\n"
        "https://creativecommons.org/publicdomain/zero/1.0/\n"));
    if (progress) progress (1.0f);
    return xml.writeTo (folder.getChildFile ("biblioteca.xml"));
}

juce::Array<Entry> readBuiltIn (const juce::File& folder)
{
    juce::Array<Entry> list;
    auto xml = juce::parseXML (folder.getChildFile ("biblioteca.xml"));
    if (xml == nullptr)
        return list;
    for (auto* e : xml->getChildWithTagNameIterator ("SOM"))
    {
        Entry entry;
        entry.file = folder.getChildFile (e->getStringAttribute ("file"));
        entry.label = e->getStringAttribute ("label");
        entry.suffix = e->getStringAttribute ("suffix");
        entry.category = e->getStringAttribute ("category");
        entry.kind = (Kind) juce::jlimit (0, 2, e->getIntAttribute ("kind"));
        entry.bpm = e->getDoubleAttribute ("bpm");
        entry.key = e->getIntAttribute ("key", -1);
        entry.minor = e->getBoolAttribute ("minor");
        entry.seconds = e->getDoubleAttribute ("seconds");
        entry.builtIn = true;
        if (entry.file.existsAsFile())
            list.add (entry);
    }
    return list;
}

//==============================================================================
int match (const Entry& e, const Query& q, bool favourite)
{
    if (q.favouritesOnly && ! favourite)
        return 0;
    if (q.category.isNotEmpty() && e.category != q.category)
        return 0;
    if (q.kind >= 0 && (int) e.kind != q.kind)
        return 0;

    auto terms = juce::StringArray::fromTokens (normalise (q.text), " ,;", {});
    terms.removeEmptyStrings();
    if (terms.isEmpty())
        return 1;

    // What can be found: the name (both the shown one and the Portuguese), the folder,
    // the category's words in both languages, the kind, the tempo and the key
    juce::StringArray haystack = words (normalise (e.getName()));
    haystack.addArray (words (normalise (e.label)));
    haystack.addArray (words (normalise (e.file.getParentDirectory().getFileName())));
    if (auto c = findCategory (e.category))
    {
        haystack.addArray (c->words);
        haystack.addArray (words (normalise (Language::translate (c->label))));
        haystack.add (c->id);
    }
    haystack.add (e.kind == Kind::loop ? "loop" : e.kind == Kind::midi ? "midi" : "oneshot");
    if (e.kind == Kind::oneShot) haystack.addArray ({ "one", "shot" });
    if (e.bpm > 0.0) haystack.addArray ({ juce::String (juce::roundToInt (e.bpm)), "bpm" });
    const auto key = normalise (describeKey (e.key, e.minor));
    const auto keyRoot = normalise (describeKey (e.key, false));

    // Each term must match: the key ("am", "c#"), or each of its words a word of the sound
    int score = 1;
    for (auto& term : terms)
    {
        if (key.isNotEmpty() && (term == key || term == keyRoot))
        {
            score += 3;
            continue;
        }
        // A key ("c#", "am", "ebm") never finds a sound in another key, unless the name has it as a word
        int termKey = -1;
        bool termMinor = false;
        if (e.key >= 0 && parseKey (term.substring (0, 1).toUpperCase() + term.substring (1), false, termKey, termMinor)
              && ! juce::StringArray::fromTokens (normalise (e.getName()), " -_()", {}).contains (term))
            return 0;
        const auto parts = words (term);
        if (parts.isEmpty())
            continue;
        int termScore = 0;
        for (auto& part : parts)
        {
            int best = 0;
            for (auto& w : haystack)
            {
                if (w == part)             { best = 3; break; }
                if (w.startsWith (part))   best = 2;
            }
            if (best == 0)
                return 0;
            termScore += best;
        }
        score += termScore;
    }
    return score;
}

juce::AudioBuffer<float> stretch (const juce::AudioBuffer<float>& input, double ratio, double sampleRate)
{
    const int channels = input.getNumChannels(), inLength = input.getNumSamples();
    const int outLength = juce::jmax (1, (int) std::llround (inLength * ratio));
    juce::AudioBuffer<float> out (channels, outLength);
    out.clear();
    if (inLength == 0 || channels == 0)
        return out;
    signalsmith::stretch::SignalsmithStretch<float> stretcher;
    stretcher.presetDefault (channels, (float) sampleRate);
    if (! stretcher.exact (input.getArrayOfReadPointers(), inLength, out.getArrayOfWritePointers(), outLength))
        for (int c = 0; c < channels; ++c)   // too short to stretch: resample
            for (int i = 0; i < outLength; ++i)
                out.setSample (c, i, input.getSample (c, juce::jmin (inLength - 1, (int) (i / ratio))));
    return out;
}

//==============================================================================
Library::Library (const juce::File& settings, const juce::File& builtIn)
    : juce::Thread ("Imp library"), settingsFile (settings), builtInFolder (builtIn)
{
    load();
}

Library::~Library()
{
    stopThread (10000);
    cancelPendingUpdate();
}

void Library::load()
{
    const juce::ScopedLock sl (lock);
    if (isBuiltInReady (builtInFolder))
        entries.addArray (readBuiltIn (builtInFolder));
    auto xml = juce::parseXML (settingsFile);
    if (xml == nullptr)
        return;
    for (auto* f : xml->getChildWithTagNameIterator ("PASTA"))
        folders.addIfNotAlreadyThere (juce::File (f->getStringAttribute ("path")));
    for (auto* f : xml->getChildWithTagNameIterator ("FAVORITO"))
        favourites.addIfNotAlreadyThere (f->getStringAttribute ("path"));
    // The index of the user's files, so they show at once (checked again in the background)
    for (auto* e : xml->getChildWithTagNameIterator ("ARQUIVO"))
    {
        Entry entry;
        entry.file = juce::File (e->getStringAttribute ("path"));
        entry.label = entry.file.getFileNameWithoutExtension();
        entry.category = e->getStringAttribute ("category");
        entry.kind = (Kind) juce::jlimit (0, 2, e->getIntAttribute ("kind"));
        entry.bpm = e->getDoubleAttribute ("bpm");
        entry.key = e->getIntAttribute ("key", -1);
        entry.minor = e->getBoolAttribute ("minor");
        entry.seconds = e->getDoubleAttribute ("seconds");
        entry.size = e->getStringAttribute ("size").getLargeIntValue();
        entry.modified = e->getStringAttribute ("modified").getLargeIntValue();
        entries.add (entry);
    }
}

void Library::save() const
{
    juce::XmlElement xml ("IMPBIBLIOTECAUSUARIO");
    {
        const juce::ScopedLock sl (lock);
        for (auto& f : folders)
            xml.createNewChildElement ("PASTA")->setAttribute ("path", f.getFullPathName());
        for (auto& f : favourites)
            xml.createNewChildElement ("FAVORITO")->setAttribute ("path", f);
        for (auto& e : entries)
            if (! e.builtIn)
            {
                auto* x = xml.createNewChildElement ("ARQUIVO");
                x->setAttribute ("path", e.file.getFullPathName());
                x->setAttribute ("category", e.category);
                x->setAttribute ("kind", (int) e.kind);
                if (e.bpm > 0.0) x->setAttribute ("bpm", e.bpm);
                if (e.key >= 0) { x->setAttribute ("key", e.key); x->setAttribute ("minor", e.minor ? 1 : 0); }
                x->setAttribute ("seconds", e.seconds);
                x->setAttribute ("size", juce::String (e.size));
                x->setAttribute ("modified", juce::String (e.modified));
            }
    }
    settingsFile.getParentDirectory().createDirectory();
    xml.writeTo (settingsFile);
}

void Library::refresh()
{
    again = true;
    if (! isThreadRunning())
    {
        busy = true;
        startThread (juce::Thread::Priority::low);
    }
}

bool Library::isBusy() const   { return busy.load(); }

juce::String Library::getStatus() const
{
    const juce::ScopedLock sl (lock);
    return status;
}

void Library::setStatus (const juce::String& s)
{
    {
        const juce::ScopedLock sl (lock);
        status = s;
    }
    triggerAsyncUpdate();
}

void Library::waitUntilReady (int timeoutMs)
{
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
    while ((busy.load() || isThreadRunning()) && juce::Time::getMillisecondCounter() < end)
    {
        if (juce::MessageManager::getInstance()->isThisTheMessageThread())
            juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
        else
            juce::Thread::sleep (20);
    }
    if (juce::MessageManager::getInstance()->isThisTheMessageThread())
        handleUpdateNowIfNeeded();
}

void Library::run()
{
    while (again.exchange (false) && ! threadShouldExit())
    {
        busy = true;
        // The Imp's sounds, made once
        if (! isBuiltInReady (builtInFolder))
        {
            createBuiltIn (builtInFolder, [this] (float p)
            {
                setStatus ("Preparando os sons do Imp"_t + " (" + juce::String (juce::roundToInt (p * 100.0f)) + "%)");
                return ! threadShouldExit();
            });
            if (threadShouldExit())
                break;
        }
        juce::Array<Entry> found = readBuiltIn (builtInFolder);

        // The user's folders: files already known keep their tags unless they changed
        juce::Array<juce::File> userFolders;
        std::map<juce::String, Entry> known;
        {
            const juce::ScopedLock sl (lock);
            userFolders = folders;
            for (auto& e : entries)
                if (! e.builtIn)
                    known[e.file.getFullPathName()] = e;
        }
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        int read = 0;
        for (auto& folder : userFolders)
        {
            for (const auto& item : juce::RangedDirectoryIterator (folder, true, "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3;*.mid;*.midi",
                                                                   juce::File::findFiles))
            {
                if (threadShouldExit() || found.size() > 50000)
                    break;
                const auto& f = item.getFile();
                if (f.getFileName().startsWithChar ('.'))
                    continue;
                auto it = known.find (f.getFullPathName());
                if (it != known.end() && it->second.size == item.getFileSize()
                    && it->second.modified == item.getModificationTime().toMilliseconds())
                {
                    found.add (it->second);
                    continue;
                }
                Entry e;
                if (describe (f, formats, e))
                    found.add (e);
                if (++read % 50 == 0)
                    setStatus ("Lendo "_t + folder.getFileName() + " (" + juce::String (found.size()) + ")");
            }
        }
        if (threadShouldExit())
            break;

        {
            const juce::ScopedLock sl (lock);
            entries = found;
            status = juce::String (found.size()) + " " + "sons"_t;
        }
        save();
        triggerAsyncUpdate();
    }
    busy = false;
    triggerAsyncUpdate();
}

void Library::handleAsyncUpdate()
{
    // A refresh asked for while the thread was finishing
    if (again.load() && ! isThreadRunning())
        refresh();
    if (onChange)
        onChange();
}

juce::Array<Entry> Library::getEntries() const
{
    const juce::ScopedLock sl (lock);
    return entries;
}

juce::Array<Entry> Library::search (const Query& q) const
{
    std::vector<std::pair<int, Entry>> scored;
    {
        const juce::ScopedLock sl (lock);
        for (auto& e : entries)
            if (const int score = match (e, q, favourites.contains (e.file.getFullPathName())); score > 0)
                scored.push_back ({ score, e });
    }
    // Best matches first; then the Imp's sounds in their order, then the user's by name
    std::stable_sort (scored.begin(), scored.end(), [] (const auto& a, const auto& b)
    {
        if (a.first != b.first) return a.first > b.first;
        if (a.second.builtIn != b.second.builtIn) return a.second.builtIn;
        if (a.second.builtIn) return false;
        return a.second.label.compareNatural (b.second.label) < 0;
    });
    juce::Array<Entry> out;
    for (auto& s : scored)
        out.add (s.second);
    return out;
}

juce::Array<juce::File> Library::getFolders() const
{
    const juce::ScopedLock sl (lock);
    return folders;
}

void Library::addFolder (const juce::File& f)
{
    {
        const juce::ScopedLock sl (lock);
        if (! f.isDirectory() || folders.contains (f))
            return;
        folders.add (f);
    }
    save();
    refresh();
}

void Library::removeFolder (const juce::File& f)
{
    {
        const juce::ScopedLock sl (lock);
        folders.removeAllInstancesOf (f);
        entries.removeIf ([&f] (const Entry& e) { return ! e.builtIn && e.file.isAChildOf (f); });
    }
    save();
    triggerAsyncUpdate();
}

bool Library::isFavourite (const juce::File& f) const
{
    const juce::ScopedLock sl (lock);
    return favourites.contains (f.getFullPathName());
}

void Library::setFavourite (const juce::File& f, bool on)
{
    {
        const juce::ScopedLock sl (lock);
        if (on) favourites.addIfNotAlreadyThere (f.getFullPathName());
        else    favourites.removeString (f.getFullPathName());
    }
    save();
    triggerAsyncUpdate();
}
}
