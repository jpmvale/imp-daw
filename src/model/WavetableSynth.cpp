#include "model/WavetableSynth.h"

namespace imp
{
using Complex = std::complex<float>;

//==============================================================================
std::shared_ptr<const Wavetable> Wavetable::fromHarmonics (const juce::String& name, const std::vector<std::vector<Complex>>& bins)
{
    if (bins.empty())
        return nullptr;

    auto t = std::make_shared<Wavetable>();
    t->name = name;
    t->frames = (int) std::min<size_t> (bins.size(), (size_t) maxFrames);
    t->data.assign ((size_t) levels * (size_t) t->frames * (size + 1), 0.0f);

    juce::dsp::FFT fft (11);   // 2048
    static_assert (size == 2048);
    std::vector<Complex> spectrum ((size_t) size), out ((size_t) size);
    constexpr int half = size / 2;

    for (int f = 0; f < t->frames; ++f)
    {
        // Frames beyond the limit are picked evenly from the source
        const auto& src = bins[(size_t) juce::roundToInt ((double) f * (double) (bins.size() - 1) / std::max (1, t->frames - 1))];
        float scale = 0.0f;
        for (int level = 0; level < levels; ++level)
        {
            const int maxHarmonic = std::min (half - 1, 1024 >> level);
            std::fill (spectrum.begin(), spectrum.end(), Complex());
            for (int k = 1; k <= maxHarmonic && k < (int) src.size(); ++k)
            {
                spectrum[(size_t) k] = src[(size_t) k];
                spectrum[(size_t) (size - k)] = std::conj (src[(size_t) k]);
            }
            fft.perform (spectrum.data(), out.data(), true);

            float* dest = t->data.data() + ((size_t) level * (size_t) t->frames + (size_t) f) * (size + 1);
            for (int i = 0; i < size; ++i)
                dest[i] = out[(size_t) i].real();
            if (level == 0)
            {
                // Each frame peaks at 1 (its band-limited copies use the same gain)
                float peak = 0.0f;
                for (int i = 0; i < size; ++i) peak = std::max (peak, std::abs (dest[i]));
                scale = peak > 1.0e-9f ? 1.0f / peak : 0.0f;
            }
            juce::FloatVectorOperations::multiply (dest, scale, size);
            dest[size] = dest[0];
        }
    }
    return t;
}

static std::vector<Complex> harmonicsOf (const float* cycle, int length)
{
    // Forward FFT of the cycle resampled to a power of two: the harmonics are what matter
    int order = 4;
    while ((1 << order) < length && order < 16) ++order;
    const int n = 1 << order;
    std::vector<Complex> in ((size_t) n), out ((size_t) n);
    for (int i = 0; i < n; ++i)
    {
        const double x = (double) i * length / n;
        const int a = (int) x;
        const float frac = (float) (x - a);
        const float va = cycle[a % length], vb = cycle[(a + 1) % length];
        in[(size_t) i] = Complex (va + (vb - va) * frac, 0.0f);
    }
    juce::dsp::FFT fft (order);
    fft.perform (in.data(), out.data(), false);
    std::vector<Complex> bins ((size_t) Wavetable::size / 2 + 1);
    for (int k = 1; k < (int) bins.size() && k < n / 2; ++k)
        bins[(size_t) k] = out[(size_t) k];
    return bins;
}

std::shared_ptr<const Wavetable> Wavetable::fromCycles (const juce::String& name, const std::vector<std::vector<float>>& cycles)
{
    std::vector<std::vector<Complex>> bins;
    for (auto& c : cycles)
        if (c.size() >= 4)
            bins.push_back (harmonicsOf (c.data(), (int) c.size()));
    return fromHarmonics (name, bins);
}

std::shared_ptr<const Wavetable> Wavetable::fromFile (const juce::File& file, juce::String* error)
{
    auto fail = [error] (const juce::String& why) -> std::shared_ptr<const Wavetable> { if (error != nullptr) *error = why; return nullptr; };
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples < 8)
        return fail (juce::String::fromUTF8 ("Não deu para ler o arquivo de áudio."));

    const int length = (int) std::min<juce::int64> (reader->lengthInSamples, (juce::int64) size * 256);
    juce::AudioBuffer<float> audio ((int) reader->numChannels, length);
    reader->read (&audio, 0, length, 0, true, true);
    std::vector<float> mono ((size_t) length);
    for (int c = 0; c < audio.getNumChannels(); ++c)
        juce::FloatVectorOperations::add (mono.data(), audio.getReadPointer (c), length);

    std::vector<std::vector<float>> cycles;
    if (length >= size && length % size == 0)
        for (int start = 0; start + size <= length; start += size)
            cycles.emplace_back (mono.begin() + start, mono.begin() + start + size);
    else if (length <= 4096)
        cycles.push_back (mono);   // one cycle of any length
    else
        return fail (juce::String::fromUTF8 ("O arquivo não parece uma wavetable: use quadros de 2048 amostras ou um único ciclo."));

    // Keep at most maxFrames, evenly spread
    if ((int) cycles.size() > maxFrames)
    {
        std::vector<std::vector<float>> picked;
        for (int i = 0; i < maxFrames; ++i)
            picked.push_back (cycles[(size_t) juce::roundToInt ((double) i * (double) (cycles.size() - 1) / (maxFrames - 1))]);
        cycles = std::move (picked);
    }
    auto t = fromCycles (file.getFileNameWithoutExtension(), cycles);
    if (t == nullptr)
        return fail (juce::String::fromUTF8 ("O arquivo está vazio."));
    return t;
}

//==============================================================================
namespace Wavetables
{
static juce::String u8 (const char* s) { return juce::String::fromUTF8 (s); }

const std::vector<Info>& getBuiltIn()
{
    static const std::vector<Info> list {
        { "basico",      u8 ("Básico (seno, triângulo, serra, quadrada)") },
        { "pulso",       "Pulso (largura de pulso)" },
        { "orgao",       u8 ("Órgão (harmônicos somando)") },
        { "vogais",      "Vogais (a, e, i, o, u)" },
        { "sync",        "Sync (serra sincronizada)" },
        { "fm",          u8 ("FM (modulação crescente)") },
        { "digital",     "Digital (bits a menos)" },
        { "ressonancia", u8 ("Ressonância (pico que varre)") },
    };
    return list;
}

static constexpr int builtInFrames = 32;
static constexpr float pi = juce::MathConstants<float>::pi;

/** Harmonic amplitudes in sine phase: a[k] sin(2 pi k t). */
static std::vector<Complex> sineHarmonics (const std::function<float (int)>& amplitude)
{
    std::vector<Complex> bins ((size_t) Wavetable::size / 2 + 1);
    for (int k = 1; k < (int) bins.size() - 1; ++k)
        bins[(size_t) k] = Complex (0.0f, -amplitude (k));
    return bins;
}

/** A cycle given as a function of the phase (0..1), measured with 16x oversampling so the
    harmonics we keep are exact even for waves with jumps. */
static std::vector<Complex> cycleHarmonics (const std::function<float (double)>& wave)
{
    std::vector<float> cycle ((size_t) Wavetable::size * 16);
    for (size_t i = 0; i < cycle.size(); ++i)
        cycle[i] = wave ((double) i / (double) cycle.size());
    return harmonicsOf (cycle.data(), (int) cycle.size());
}

static std::shared_ptr<const Wavetable> makeBuiltIn (const juce::String& id)
{
    std::vector<std::vector<Complex>> frames;
    const int n = builtInFrames;
    auto frac = [n] (int f) { return (float) f / (float) (n - 1); };

    if (id == "basico")
    {
        auto shape = [] (int s, int k) -> float
        {
            switch (s)
            {
                case 0:  return k == 1 ? 1.0f : 0.0f;                                                            // sine
                case 1:  return (k % 2 == 1) ? (((k - 1) / 2) % 2 == 0 ? 1.0f : -1.0f) * 8.0f / (pi * pi * (float) (k * k)) : 0.0f;  // triangle
                case 2:  return 2.0f / (pi * (float) k) * (k % 2 == 1 ? 1.0f : -1.0f);                          // saw
                default: return (k % 2 == 1) ? 4.0f / (pi * (float) k) : 0.0f;                                  // square
            }
        };
        for (int f = 0; f < n; ++f)
        {
            const float x = frac (f) * 3.0f;
            const int s = std::min (2, (int) x);
            const float t = x - (float) s;
            frames.push_back (sineHarmonics ([&] (int k) { return shape (s, k) * (1.0f - t) + shape (s + 1, k) * t; }));
        }
    }
    else if (id == "pulso")
    {
        for (int f = 0; f < n; ++f)
        {
            const float duty = 0.5f - 0.47f * frac (f);
            std::vector<Complex> bins ((size_t) Wavetable::size / 2 + 1);
            for (int k = 1; k < (int) bins.size() - 1; ++k)   // pulse of width duty: (1 - e^{-i 2 pi k d}) / (i pi k)
                bins[(size_t) k] = (Complex (1.0f, 0.0f) - std::polar (1.0f, -2.0f * pi * (float) k * duty)) / Complex (0.0f, pi * (float) k);
            frames.push_back (std::move (bins));
        }
    }
    else if (id == "orgao")
    {
        static const int partials[] = { 1, 2, 3, 4, 6, 8, 10, 12, 16 };
        for (int f = 0; f < n; ++f)
        {
            const float amount = frac (f) * 9.0f;
            frames.push_back (sineHarmonics ([&] (int k)
            {
                for (int j = 0; j < 9; ++j)
                    if (partials[j] == k)
                        return juce::jlimit (0.0f, 1.0f, amount - (float) j + 1.0f) / std::sqrt ((float) (j + 1));
                return 0.0f;
            }));
        }
    }
    else if (id == "vogais")
    {
        struct Vowel { float f[3]; };
        static const Vowel vowels[] = { { { 730, 1090, 2440 } }, { { 530, 1840, 2480 } }, { { 270, 2290, 3010 } },
                                        { { 570, 840, 2410 } }, { { 300, 870, 2240 } } };
        static const float gains[] = { 1.0f, 0.5f, 0.25f }, widths[] = { 80.0f, 90.0f, 120.0f };
        for (int f = 0; f < n; ++f)
        {
            const float x = frac (f) * 4.0f;
            const int v = std::min (3, (int) x);
            const float t = x - (float) v;
            frames.push_back (sineHarmonics ([&] (int k)
            {
                const float hz = 110.0f * (float) k;   // the table's note is A2: formants sit where a voice has them
                float env = 0.02f;
                for (int j = 0; j < 3; ++j)
                {
                    const float centre = vowels[v].f[j] * (1.0f - t) + vowels[v + 1].f[j] * t;
                    const float d = (hz - centre) / widths[j];
                    env += gains[j] / (1.0f + d * d);
                }
                return env / (float) k;
            }));
        }
    }
    else if (id == "sync")
    {
        for (int f = 0; f < n; ++f)
        {
            const double ratio = 1.0 + 5.0 * frac (f);
            frames.push_back (cycleHarmonics ([ratio] (double p) { const double x = p * ratio; return (float) (2.0 * (x - std::floor (x)) - 1.0); }));
        }
    }
    else if (id == "fm")
    {
        for (int f = 0; f < n; ++f)
        {
            const double index = 6.0 * frac (f);
            frames.push_back (cycleHarmonics ([index] (double p)
            {
                return (float) std::sin (juce::MathConstants<double>::twoPi * p + index * std::sin (juce::MathConstants<double>::twoPi * 2.0 * p));
            }));
        }
    }
    else if (id == "digital")
    {
        for (int f = 0; f < n; ++f)
        {
            const double steps = std::pow (2.0, 7.0 - 6.0 * frac (f));
            frames.push_back (cycleHarmonics ([steps] (double p) { return (float) (std::floor ((2.0 * p - 1.0) * steps + 0.5) / steps); }));
        }
    }
    else if (id == "ressonancia")
    {
        for (int f = 0; f < n; ++f)
        {
            const float centre = 2.0f + 38.0f * frac (f);
            frames.push_back (sineHarmonics ([centre] (int k)
            {
                const float d = ((float) k - centre) / 2.5f;
                return (k == 1 ? 0.6f : 0.0f) + std::exp (-d * d);
            }));
        }
    }
    else
        return nullptr;

    for (auto& info : getBuiltIn())
        if (info.id == id)
            return Wavetable::fromHarmonics (info.name, frames);
    return nullptr;
}

std::shared_ptr<const Wavetable> get (const juce::String& idOrPath)
{
    static juce::CriticalSection cacheLock;
    static std::map<juce::String, std::weak_ptr<const Wavetable>> cache;

    const juce::ScopedLock sl (cacheLock);
    if (auto it = cache.find (idOrPath); it != cache.end())
        if (auto t = it->second.lock())
            return t;

    std::shared_ptr<const Wavetable> t;
    if (juce::File::isAbsolutePath (idOrPath))
        t = Wavetable::fromFile (juce::File (idOrPath));
    else
        t = makeBuiltIn (idOrPath);
    if (t != nullptr)
        cache[idOrPath] = t;
    return t;
}

juce::String getDisplayName (const juce::String& idOrPath)
{
    for (auto& info : getBuiltIn())
        if (info.id == idOrPath)
            return info.name;
    if (juce::File::isAbsolutePath (idOrPath))
        return juce::File (idOrPath).getFileNameWithoutExtension();
    return idOrPath;
}
}

//==============================================================================
const char* WavetableSynth::xmlTypeName = "impWavetable";

namespace ids
{
    static const juce::Identifier tableA ("tableA"), tableB ("tableB"), mode ("voiceMode"), filter ("filterType");
}

static juce::String ms (float v)       { return v < 1000.0f ? juce::String (juce::roundToInt (v)) + " ms" : juce::String (v / 1000.0f, 2) + " s"; }
static juce::String percent (float v)  { return juce::String (juce::roundToInt (v * 100)) + "%"; }
static float parse (const juce::String& s) { return s.getFloatValue(); }

WavetableSynth::WavetableSynth (te::PluginCreationInfo info) : ImpSynth (info)
{
    auto um = getUndoManager();
    tableA.referTo (state, ids::tableA, um, "basico");
    tableB.referTo (state, ids::tableB, um, "vogais");
    voiceMode.referTo (state, ids::mode, um, 0);
    filterType.referTo (state, ids::filter, um, (int) FilterType::lowpass);

    struct Def { juce::CachedValue<float>& value; te::AutomatableParameter::Ptr& param; const char* id; juce::String name;
                 juce::NormalisableRange<float> range; float def; std::function<juce::String (float)> text; };
    const juce::NormalisableRange<float> timeRange { 0.0f, 5000.0f, 0.0f, 0.3f };
    auto semis = [] (float v) { return (v > 0 ? "+" : "") + juce::String (juce::roundToInt (v)) + " st"; };
    auto u8 = [] (const char* s) { return juce::String::fromUTF8 (s); };

    const Def defs[] = {
        { posAValue,      posAParam,      "posA",      u8 ("Posição A"), { 0.0f, 1.0f }, 0.0f, percent },
        { levelAValue,    levelAParam,    "levelA",    u8 ("Nível A"), { 0.0f, 1.0f }, 0.8f, percent },
        { posBValue,      posBParam,      "posB",      u8 ("Posição B"), { 0.0f, 1.0f }, 0.0f, percent },
        { levelBValue,    levelBParam,    "levelB",    u8 ("Nível B"), { 0.0f, 1.0f }, 0.0f, percent },
        { semiBValue,     semiBParam,     "semiB",     "Tom B", { -24.0f, 24.0f, 1.0f }, 0.0f, semis },
        { unisonValue,    unisonParam,    "unison",    u8 ("Uníssono"), { 1.0f, 7.0f, 1.0f }, 1.0f, [] (float v) { return juce::String (juce::roundToInt (v)) + "x"; } },
        { detuneValue,    detuneParam,    "detune",    "Desafinar", { 0.0f, 1.0f }, 0.25f, percent },
        { widthValue,     widthParam,     "width",     "Abertura", { 0.0f, 1.0f }, 0.6f, percent },
        { cutoffValue,    cutoffParam,    "cutoff",    "Corte", { 20.0f, 20000.0f, 0.0f, 0.25f }, 20000.0f,
          [] (float v) { return v < 1000.0f ? juce::String (juce::roundToInt (v)) + " Hz" : juce::String (v / 1000.0f, 1) + " kHz"; } },
        { resonanceValue, resonanceParam, "resonance", u8 ("Ressonância"), { 0.0f, 1.0f }, 0.1f, percent },
        { envAmountValue, envAmountParam, "envAmount", "Env. filtro", { -1.0f, 1.0f }, 0.0f, percent },
        { glideValue,     glideParam,     "glide",     "Glide", { 0.0f, 1000.0f, 0.0f, 0.4f }, 0.0f, ms },
        { fAttackValue,   fAttackParam,   "fAttack",   "F. Attack", timeRange, 5.0f, ms },
        { fDecayValue,    fDecayParam,    "fDecay",    "F. Decay", timeRange, 400.0f, ms },
        { fSustainValue,  fSustainParam,  "fSustain",  "F. Sustain", { 0.0f, 1.0f }, 0.3f, percent },
        { fReleaseValue,  fReleaseParam,  "fRelease",  "F. Release", timeRange, 300.0f, ms },
        { attackValue,    attackParam,    "attack",    "Attack", timeRange, 5.0f, ms },
        { decayValue,     decayParam,     "decay",     "Decay", timeRange, 300.0f, ms },
        { sustainValue,   sustainParam,   "sustain",   "Sustain", { 0.0f, 1.0f }, 0.8f, percent },
        { releaseValue,   releaseParam,   "release",   "Release", timeRange, 250.0f, ms },
        { lfoRateValue,   lfoRateParam,   "lfoRate",   "LFO vel.", { 0.05f, 20.0f, 0.0f, 0.35f }, 0.5f, [] (float v) { return juce::String (v, 2) + " Hz"; } },
        { lfoAmountValue, lfoAmountParam, "lfoAmount", u8 ("LFO posição"), { 0.0f, 1.0f }, 0.0f, percent },
        { gainValue,      gainParam,      "gain",      "Ganho", { -40.0f, 12.0f }, 0.0f, [] (float v) { return juce::String (v, 1) + " dB"; } },

    };

    for (auto& d : defs)
    {
        defaults[d.id] = d.def;
        d.value.referTo (state, d.id, um, d.def);
        d.param = addParam (d.id, d.name, d.range, d.text, parse);
        d.param->attachToCurrentValue (d.value);
    }

    loadTables();
}

WavetableSynth::~WavetableSynth()
{
    notifyListenersOfDeletion();
    for (auto p : getAutomatableParameters())
        p->detachFromCurrentValue();
}

juce::StringArray WavetableSynth::getFilterNames()
{
    return { "Passa-baixa", "Passa-banda", "Passa-alta" };
}

void WavetableSynth::initialise (const te::PluginInitialisationInfo& info)
{
    ImpSynth::initialise (info);
    const juce::ScopedLock sl (lock);
    for (auto& s : states)
    {
        s.filterEnv.setSampleRate (info.sampleRate);
        s.filterEnv.reset();
    }
}

void WavetableSynth::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, tableA, tableB, voiceMode, filterType);
    for (auto p : getAutomatableParameters())
        if (v.hasProperty (p->paramID))
            state.setProperty (p->paramID, v.getProperty (p->paramID), getUndoManager());
    for (auto p : getAutomatableParameters())
        p->updateFromAttachedValue();
    loadTables();
}

void WavetableSynth::valueTreePropertyChanged (juce::ValueTree& v, const juce::Identifier& id)
{
    ImpSynth::valueTreePropertyChanged (v, id);
    if (v == state && (id == ids::tableA || id == ids::tableB))
        loadTables();
}

void WavetableSynth::loadTables()
{
    auto a = Wavetables::get (state.getProperty (ids::tableA, "basico").toString());
    auto b = Wavetables::get (state.getProperty (ids::tableB, "vogais").toString());
    if (a == nullptr) a = Wavetables::get ("basico");
    if (b == nullptr) b = Wavetables::get ("basico");
    const juce::ScopedLock sl (lock);
    tables[0] = a;
    tables[1] = b;
}

std::shared_ptr<const Wavetable> WavetableSynth::getTable (int osc) const
{
    const juce::ScopedLock sl (lock);
    return tables[juce::jlimit (0, 1, osc)];
}

juce::ADSR::Parameters WavetableSynth::getAmpEnvelope() const
{
    return { std::max (0.001f, attackParam->getCurrentValue() / 1000.0f), std::max (0.001f, decayParam->getCurrentValue() / 1000.0f),
             sustainParam->getCurrentValue(), std::max (0.005f, releaseParam->getCurrentValue() / 1000.0f) };
}

juce::ADSR::Parameters WavetableSynth::getFilterEnvelope() const
{
    return { std::max (0.001f, fAttackParam->getCurrentValue() / 1000.0f), std::max (0.001f, fDecayParam->getCurrentValue() / 1000.0f),
             fSustainParam->getCurrentValue(), std::max (0.005f, fReleaseParam->getCurrentValue() / 1000.0f) };
}

void WavetableSynth::voiceStarted (int index)
{
    auto& s = states[index];
    const int unison = juce::jlimit (1, maxUnison, juce::roundToInt (unisonParam->getCurrentValue()));
    for (int u = 0; u < maxUnison; ++u)
    {
        // One voice starts at phase 0 (a clean attack); unison voices at random phases
        s.phaseA[u] = unison > 1 ? random.nextDouble() : 0.0;
        s.phaseB[u] = unison > 1 ? random.nextDouble() : 0.0;
    }
    s.ic1[0] = s.ic1[1] = s.ic2[0] = s.ic2[1] = 0.0f;
    s.filterEnv.setParameters (getFilterEnvelope());
    s.filterEnv.reset();
    s.filterEnv.noteOn();
    s.filterReleased = false;
}

void WavetableSynth::prepareBlock()
{
    auto& b = block;
    b.posA = posAParam->getCurrentValue();
    b.posB = posBParam->getCurrentValue();
    b.levelA = levelAParam->getCurrentValue();
    b.levelB = levelBParam->getCurrentValue();
    b.semiB = (float) juce::roundToInt (semiBParam->getCurrentValue());
    b.unison = juce::jlimit (1, maxUnison, juce::roundToInt (unisonParam->getCurrentValue()));
    b.detune = detuneParam->getCurrentValue();
    b.width = widthParam->getCurrentValue();
    b.cutoff = cutoffParam->getCurrentValue();
    b.resonance = resonanceParam->getCurrentValue();
    b.envAmount = envAmountParam->getCurrentValue();
    b.gain = juce::Decibels::decibelsToGain (gainParam->getCurrentValue()) * 0.5f / std::sqrt ((float) b.unison);
    b.lfoAmount = lfoAmountParam->getCurrentValue();
    b.lfoInc = lfoRateParam->getCurrentValue() / sampleRate;
    b.filter = filterType.get();

    b.ratioB = std::exp2 (b.semiB / 12.0);
    for (int u = 0; u < b.unison; ++u)
    {
        const float spread = b.unison > 1 ? 2.0f * (float) u / (float) (b.unison - 1) - 1.0f : 0.0f;   // -1..1
        b.detuneRatio[u] = std::exp2 (spread * b.detune * 0.5 / 12.0);                               // up to +-50 cents
        const float pan = spread * b.width;
        const float angle = (pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
        b.panL[u] = std::cos (angle) * juce::MathConstants<float>::sqrt2;
        b.panR[u] = std::sin (angle) * juce::MathConstants<float>::sqrt2;
    }
}

void WavetableSynth::renderEnd (float*, float*, int numSamples)
{
    // One free-running LFO for all voices
    lfoPhase += block.lfoInc * numSamples;
    lfoPhase -= std::floor (lfoPhase);
}

void WavetableSynth::renderVoice (int index, float* left, float* right, int numSamples)
{
    auto& v = voices[index];
    auto& s = states[index];
    const auto* ta = tables[0].get();
    const auto* tb = tables[1].get();
    if (ta == nullptr || tb == nullptr) { v.amp.reset(); return; }

    if (! v.held && ! v.sustained && ! s.filterReleased)
    {
        s.filterEnv.noteOff();
        s.filterReleased = true;
    }

    const auto& b = block;
    const float framesA = (float) (ta->getNumFrames() - 1), framesB = (float) (tb->getNumFrames() - 1);
    const double invRate = 1.0 / sampleRate;
    const bool useB = b.levelB > 0.0001f;
    const float k = 2.0f - 1.98f * b.resonance;   // SVF damping: 2 = none, ~0 = self-oscillation
    float g = 0.0f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f;
    // MPE: pressure opens the filter and swells the level, timbre (slide) moves the tables
    const float press = getPressure (v), slide = getTimbre (v) - 0.5f;
    const bool filterOn = b.filter != (int) FilterType::lowpass || b.cutoff < 19900.0f || b.envAmount != 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        const double pitch = nextPitch (v);
        const float env = v.amp.getNextSample() * v.velocity * b.gain * (1.0f + 0.35f * press);
        const float fenv = s.filterEnv.getNextSample();

        // LFO on the table position
        const float lfo = b.lfoAmount > 0.0f ? b.lfoAmount * 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * (lfoPhase + b.lfoInc * i)) : 0.0f;
        const float posA = juce::jlimit (0.0f, 1.0f, b.posA + lfo + slide) * framesA;
        const float posB = juce::jlimit (0.0f, 1.0f, b.posB + lfo + slide) * framesB;

        const double inc = 440.0 * std::exp2 ((pitch - 69.0) / 12.0) * invRate;   // cycles per sample
        const int levelA = Wavetable::levelFor (inc * 1.03), levelB = Wavetable::levelFor (inc * b.ratioB * 1.03);

        float outL = 0.0f, outR = 0.0f;
        for (int u = 0; u < b.unison; ++u)
        {
            const double incA = inc * b.detuneRatio[u];
            float x = ta->read (levelA, posA, s.phaseA[u]) * b.levelA;
            s.phaseA[u] += incA;
            s.phaseA[u] -= std::floor (s.phaseA[u]);
            if (useB)
            {
                x += tb->read (levelB, posB, s.phaseB[u]) * b.levelB;
                s.phaseB[u] += incA * b.ratioB;
                s.phaseB[u] -= std::floor (s.phaseB[u]);
            }
            outL += x * b.panL[u];
            outR += x * b.panR[u];
        }

        if (filterOn)
        {
            if ((i & 15) == 0)
            {
                // Cutoff moves with the filter envelope (up to +-6 octaves)
                const float hz = juce::jlimit (20.0f, (float) sampleRate * 0.45f, b.cutoff * std::exp2 (b.envAmount * 6.0f * fenv + 2.5f * press));
                g = std::tan (juce::MathConstants<float>::pi * hz / (float) sampleRate);
                a1 = 1.0f / (1.0f + g * (g + k));
                a2 = g * a1;
                a3 = g * a2;
            }
            float* io[2] = { &outL, &outR };
            for (int c = 0; c < 2; ++c)
            {
                const float in = *io[c];
                const float v3 = in - s.ic2[c];
                const float v1 = a1 * s.ic1[c] + a2 * v3;
                const float v2 = s.ic2[c] + a2 * s.ic1[c] + a3 * v3;
                s.ic1[c] = 2.0f * v1 - s.ic1[c];
                s.ic2[c] = 2.0f * v2 - s.ic2[c];
                *io[c] = b.filter == (int) FilterType::lowpass ? v2
                       : b.filter == (int) FilterType::bandpass ? v1 * k
                       : in - k * v1 - v2;
            }
        }

        left[i] += outL * env;
        right[i] += outR * env;

        if (! v.amp.isActive())
        {
            s.filterEnv.reset();
            break;
        }
    }
}

//==============================================================================
void WavetableSynth::set (const juce::String& paramId, float value)
{
    for (auto p : getAutomatableParameters())
        if (p->paramID == paramId)
        {
            p->setParameter (value, juce::sendNotification);
            return;
        }
    jassertfalse;
}

const std::vector<WavetableSynth::Preset>& WavetableSynth::getPresets()
{
    using W = WavetableSynth;
    static const std::vector<Preset> presets {
        { "Inicial", [] (W& w) { w.set ("posA", 0.66f); } },
        { "Supersaw", [] (W& w)
          {
              w.set ("posA", 0.66f); w.set ("unison", 7); w.set ("detune", 0.45f); w.set ("width", 0.9f);
              w.set ("cutoff", 9000); w.set ("attack", 10); w.set ("release", 400); w.set ("gain", -3);
          } },
        { "Pad vocal", [] (W& w)
          {
              w.tableA = "vogais"; w.set ("posA", 0.0f); w.set ("lfoAmount", 0.8f); w.set ("lfoRate", 0.12f);
              w.tableB = "basico"; w.set ("posB", 0.33f); w.set ("levelB", 0.35f); w.set ("semiB", 12);
              w.set ("unison", 3); w.set ("detune", 0.2f); w.set ("attack", 700); w.set ("release", 1800); w.set ("cutoff", 6000);
          } },
        { "Baixo wobble", [] (W& w)
          {
              w.voiceMode = 1; w.tableA = "ressonancia"; w.set ("posA", 0.35f); w.set ("lfoAmount", 0.7f); w.set ("lfoRate", 4.0f);
              w.tableB = "basico"; w.set ("posB", 0.0f); w.set ("levelB", 0.7f); w.set ("semiB", -12);
              w.set ("glide", 30); w.set ("release", 120); w.set ("cutoff", 5000);
          } },
        { "Pluck digital", [] (W& w)
          {
              w.tableA = "digital"; w.set ("posA", 0.35f); w.set ("cutoff", 700); w.set ("resonance", 0.3f); w.set ("envAmount", 0.6f);
              w.set ("fDecay", 250); w.set ("fSustain", 0.0f); w.set ("decay", 450); w.set ("sustain", 0.0f); w.set ("release", 250);
              w.set ("unison", 2); w.set ("detune", 0.12f);
          } },
        { "Lead sync", [] (W& w)
          {
              w.voiceMode = 1; w.tableA = "sync"; w.set ("posA", 0.5f); w.set ("unison", 2); w.set ("detune", 0.15f);
              w.set ("glide", 45); w.set ("cutoff", 12000); w.set ("release", 150);
          } },
        { "Sino FM", [] (W& w)
          {
              w.tableA = "fm"; w.set ("posA", 0.5f); w.set ("attack", 1); w.set ("decay", 1600); w.set ("sustain", 0.0f); w.set ("release", 1400);
              w.tableB = "basico"; w.set ("posB", 0.0f); w.set ("levelB", 0.3f); w.set ("semiB", 12);
          } },
        { "Órgão", [] (W& w)
          {
              w.tableA = "orgao"; w.set ("posA", 0.6f); w.set ("attack", 5); w.set ("sustain", 1.0f); w.set ("release", 80);
          } },
        { "Pulso PWM", [] (W& w)
          {
              w.tableA = "pulso"; w.set ("posA", 0.25f); w.set ("lfoAmount", 0.5f); w.set ("lfoRate", 0.8f);
              w.set ("unison", 2); w.set ("detune", 0.1f); w.set ("cutoff", 5000);
          } },
    };
    return presets;
}

juce::StringArray WavetableSynth::getPresetNames()
{
    juce::StringArray names;
    for (auto& p : getPresets()) names.add (juce::String::fromUTF8 (p.name));
    return names;
}

void WavetableSynth::applyPreset (int index)
{
    auto& presets = getPresets();
    if (! juce::isPositiveAndBelow (index, (int) presets.size()))
        return;
    // From the defaults, so presets don't inherit each other's settings
    tableA = "basico";
    tableB = "vogais";
    voiceMode = 0;
    filterType = (int) FilterType::lowpass;
    for (auto p : getAutomatableParameters())
        if (auto it = defaults.find (p->paramID); it != defaults.end())
            p->setParameter (it->second, juce::sendNotification);
    presets[(size_t) index].apply (*this);
}
}
