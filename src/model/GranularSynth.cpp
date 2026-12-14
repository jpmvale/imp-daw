#include "model/GranularSynth.h"
#include "model/ProjectFiles.h"
#include "model/InstrumentLibrary.h"

namespace imp
{
const char* GranularSynth::xmlTypeName = "impGranular";

namespace ids
{
    static const juce::Identifier sound ("sound"), source ("source"), root ("rootNote"), mode ("voiceMode");
}

static juce::String ms (float v)       { return v < 1000.0f ? juce::String (juce::roundToInt (v)) + " ms" : juce::String (v / 1000.0f, 2) + " s"; }
static juce::String percent (float v)  { return juce::String (juce::roundToInt (v * 100)) + "%"; }
static float parse (const juce::String& s) { return s.getFloatValue(); }

/** Hann window, sampled once. */
static const std::array<float, 1025>& hannTable()
{
    static const auto table = []
    {
        std::array<float, 1025> t {};
        for (size_t i = 0; i < t.size(); ++i)
            t[i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / 1024.0f);
        return t;
    }();
    return table;
}

GranularSynth::GranularSynth (te::PluginCreationInfo info) : ImpSynth (info)
{
    auto um = getUndoManager();
    soundPath.referTo (state, ids::sound, um);
    sourceId.referTo (state, ids::source, um, "coral");
    rootNote.referTo (state, ids::root, um, 60);
    voiceMode.referTo (state, ids::mode, um, 0);

    struct Def { juce::CachedValue<float>& value; te::AutomatableParameter::Ptr& param; const char* id; juce::String name;
                 juce::NormalisableRange<float> range; float def; std::function<juce::String (float)> text; };
    const juce::NormalisableRange<float> timeRange { 0.0f, 5000.0f, 0.0f, 0.3f };
    auto u8 = [] (const char* s) { return juce::String::fromUTF8 (s); };

    const Def defs[] = {
        { positionValue,  positionParam,  "position",  u8 ("Posição"), { 0.0f, 1.0f }, 0.3f, percent },
        { sprayValue,     sprayParam,     "spray",     u8 ("Espalhar"), { 0.0f, 1.0f }, 0.05f, percent },
        { sizeValue,      sizeParam,      "size",      u8 ("Grão"), { 5.0f, 1000.0f, 0.0f, 0.4f }, 120.0f, ms },
        { densityValue,   densityParam,   "density",   "Densidade", { 1.0f, 200.0f, 0.0f, 0.4f }, 30.0f,
          [] (float v) { return juce::String (juce::roundToInt (v)) + juce::String::fromUTF8 (" grãos/s"); } },
        { scanValue,      scanParam,      "scan",      "Andar", { -1.0f, 1.0f }, 0.0f,
          [] (float v) { return std::abs (v) < 0.005f ? juce::String ("parado") : juce::String (v, 2) + "x"; } },
        { pitchRandValue, pitchRandParam, "pitchRand", "Variar tom", { 0.0f, 1200.0f, 0.0f, 0.4f }, 0.0f,
          [] (float v) { return juce::String (juce::roundToInt (v)) + " cents"; } },
        { spreadValue,    spreadParam,    "spread",    "Abertura", { 0.0f, 1.0f }, 0.5f, percent },
        { reverseValue,   reverseParam,   "reverse",   u8 ("Ao contrário"), { 0.0f, 1.0f }, 0.0f, percent },
        { attackValue,    attackParam,    "attack",    "Attack", timeRange, 300.0f, ms },
        { decayValue,     decayParam,     "decay",     "Decay", timeRange, 500.0f, ms },
        { sustainValue,   sustainParam,   "sustain",   "Sustain", { 0.0f, 1.0f }, 1.0f, percent },
        { releaseValue,   releaseParam,   "release",   "Release", timeRange, 900.0f, ms },
        { glideValue,     glideParam,     "glide",     "Glide", { 0.0f, 1000.0f, 0.0f, 0.4f }, 0.0f, ms },
        { gainValue,      gainParam,      "gain",      "Ganho", { -40.0f, 12.0f }, 0.0f, [] (float v) { return juce::String (v, 1) + " dB"; } },
    };
    for (auto& d : defs)
    {
        defaults[d.id] = d.def;
        d.value.referTo (state, d.id, um, d.def);
        d.param = addParam (d.id, d.name, d.range, d.text, parse);
        d.param->attachToCurrentValue (d.value);
    }

    loadFromState();
}

GranularSynth::~GranularSynth()
{
    notifyListenersOfDeletion();
    for (auto p : getAutomatableParameters())
        p->detachFromCurrentValue();
}

void GranularSynth::initialise (const te::PluginInitialisationInfo& info)
{
    ImpSynth::initialise (info);
}

void GranularSynth::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, soundPath, sourceId, rootNote, voiceMode);
    for (auto p : getAutomatableParameters())
        if (v.hasProperty (p->paramID))
            state.setProperty (p->paramID, v.getProperty (p->paramID), getUndoManager());
    for (auto p : getAutomatableParameters())
        p->updateFromAttachedValue();
    loadFromState();
}

//==============================================================================
const std::vector<GranularSynth::Source>& GranularSynth::getSources()
{
    auto u8 = [] (const char* s) { return juce::String::fromUTF8 (s); };
    static const std::vector<Source> list {
        { "coral", "Coral" }, { "cordas", "Cordas" }, { "flauta", "Flauta" }, { "orgao", u8 ("Órgão") },
        { "sax", "Saxofone" }, { "violao", u8 ("Violão") }, { "vibrafone", "Vibrafone" }, { "sinos", "Sinos" },
    };
    return list;
}

std::shared_ptr<GranularSynth::Sound> GranularSynth::readSound (const juce::File& f) const
{
    std::unique_ptr<juce::AudioFormatReader> reader (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (f));
    if (reader == nullptr || reader->lengthInSamples < 64)
        return nullptr;
    auto s = std::make_shared<Sound>();
    const int n = (int) std::min<juce::int64> (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 120.0));
    s->sampleRate = reader->sampleRate;
    s->audio.setSize (2, n);
    reader->read (&s->audio, 0, n, 0, true, true);
    if (reader->numChannels == 1)
        s->audio.copyFrom (1, 0, s->audio, 0, 0, n);
    s->name = f.getFileNameWithoutExtension();
    return s;
}

bool GranularSynth::loadSound (const juce::File& f, int root)
{
    auto s = readSound (f);
    if (s == nullptr)
        return false;
    {
        const juce::ScopedLock sl (lock);
        sound = s;
        for (auto& v : voices) v.amp.reset();
    }
    soundPath = f.getFullPathName();
    sourceId = juce::String();
    rootNote = juce::jlimit (0, 127, root);
    return true;
}

bool GranularSynth::loadSource (const juce::String& id)
{
    const Source* info = nullptr;
    for (auto& src : getSources())
        if (src.id == id) info = &src;
    if (info == nullptr)
        return false;

    // The instrument's zone nearest middle C
    auto xmlFile = InstrumentLibrary::getOrCreate (id);
    auto xml = juce::parseXML (xmlFile);
    if (xml == nullptr)
        return false;
    juce::File best;
    int bestRoot = 60, bestDistance = 1000;
    for (auto* z : xml->getChildWithTagNameIterator ("ZONE"))
    {
        const int r = z->getIntAttribute ("root", 60);
        if (std::abs (r - 60) < bestDistance)
        {
            bestDistance = std::abs (r - 60);
            bestRoot = r;
            best = xmlFile.getSiblingFile (z->getStringAttribute ("file"));
        }
    }
    auto s = best.existsAsFile() ? readSound (best) : nullptr;
    if (s == nullptr)
        return false;
    s->name = info->name;
    {
        const juce::ScopedLock sl (lock);
        sound = s;
        for (auto& v : voices) v.amp.reset();
    }
    soundPath = juce::String();
    sourceId = id;
    rootNote = bestRoot;
    return true;
}

void GranularSynth::loadFromState()
{
    const auto path = state.getProperty (ids::sound).toString();
    const auto id = state.getProperty (ids::source, "coral").toString();
    const int root = state.getProperty (ids::root, 60);
    auto file = path.isNotEmpty() && juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
    if (file != juce::File() && ! file.existsAsFile())
        file = ProjectFiles::findMoved (edit, file);   // the project was moved with its sounds
    if (file.existsAsFile())
        loadSound (file, root);
    else if (id.isNotEmpty())
        loadSource (id);
}

juce::String GranularSynth::getSoundName() const
{
    const juce::ScopedLock sl (lock);
    return sound != nullptr ? sound->name : juce::String();
}

bool GranularSynth::hasSound() const
{
    const juce::ScopedLock sl (lock);
    return sound != nullptr;
}

juce::AudioBuffer<float> GranularSynth::getWaveformForDisplay (int maxPoints) const
{
    std::shared_ptr<Sound> s;
    {
        const juce::ScopedLock sl (lock);
        s = sound;
    }
    juce::AudioBuffer<float> out (1, std::max (1, maxPoints));
    out.clear();
    if (s == nullptr || s->audio.getNumSamples() == 0)
        return out;
    const int n = s->audio.getNumSamples();
    for (int i = 0; i < maxPoints; ++i)
    {
        const int a = (int) ((juce::int64) i * n / maxPoints), b = std::max (a + 1, (int) ((juce::int64) (i + 1) * n / maxPoints));
        float peak = 0.0f;
        for (int c = 0; c < 2; ++c)
            peak = std::max (peak, s->audio.getMagnitude (c, a, std::min (b, n) - a));
        out.setSample (0, i, peak);
    }
    return out;
}

//==============================================================================
juce::ADSR::Parameters GranularSynth::getAmpEnvelope() const
{
    return { std::max (0.001f, attackParam->getCurrentValue() / 1000.0f), std::max (0.001f, decayParam->getCurrentValue() / 1000.0f),
             sustainParam->getCurrentValue(), std::max (0.005f, releaseParam->getCurrentValue() / 1000.0f) };
}

void GranularSynth::voiceStarted (int index)
{
    auto& s = states[index];
    for (auto& g : s.grains) g.active = false;
    s.untilNext = 0.0;
    s.scan = 0.0;
    s.random.setSeed ((juce::int64) index * 7919 + voices[index].note);
}

void GranularSynth::prepareBlock()
{
    auto& b = block;
    b.position = positionParam->getCurrentValue();
    b.spray = sprayParam->getCurrentValue();
    b.pitchRand = pitchRandParam->getCurrentValue();
    b.spread = spreadParam->getCurrentValue();
    b.reverse = reverseParam->getCurrentValue();
    const double sizeSeconds = sizeParam->getCurrentValue() / 1000.0;
    const double density = densityParam->getCurrentValue();
    b.grainLength = std::max (16.0, sizeSeconds * sampleRate);
    b.interval = sampleRate / std::max (0.5, density);
    // Overlapping grains add up: keep the cloud about as loud as the sound
    const double overlap = std::max (1.0, density * sizeSeconds * 0.5);
    b.gain = juce::Decibels::decibelsToGain (gainParam->getCurrentValue()) / (float) std::sqrt (overlap);
    const double seconds = sound != nullptr ? sound->audio.getNumSamples() / sound->sampleRate : 1.0;
    b.scanPerSample = scanParam->getCurrentValue() / (sampleRate * std::max (0.05, seconds));
    if (getNumActiveVoices() == 0)
        playPosition = -1.0f;
}

void GranularSynth::spawnGrain (VoiceState& s, double pitchRatio, const Sound& snd, double positionOffset)
{
    Grain* g = nullptr;
    for (auto& candidate : s.grains)
        if (! candidate.active) { g = &candidate; break; }
    if (g == nullptr)
        return;   // the cloud is full

    const auto& b = block;
    const int len = snd.audio.getNumSamples();
    double ratio = pitchRatio;
    if (b.pitchRand > 0.0f)
        ratio *= std::exp2 ((s.random.nextFloat() * 2.0f - 1.0f) * b.pitchRand / 1200.0f);
    const bool backwards = b.reverse > 0.0f && s.random.nextFloat() < b.reverse;

    g->length = (int) b.grainLength;
    g->age = 0;
    g->inc = backwards ? -ratio : ratio;
    const double span = std::min ((double) len - 2.0, g->length * ratio);

    double where = b.position + positionOffset + s.scan + b.spray * 0.5 * (s.random.nextDouble() * 2.0 - 1.0);
    where -= std::floor (where);   // wraps around the sound
    double start = where * (len - 1);
    if (backwards)
        start = juce::jlimit (span, (double) len - 2.0, start + span);
    else
        start = juce::jlimit (0.0, std::max (0.0, len - 2.0 - span), start);
    g->pos = start;

    const float pan = b.spread * (s.random.nextFloat() * 2.0f - 1.0f);
    const float angle = (pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
    g->gainL = std::cos (angle) * juce::MathConstants<float>::sqrt2;
    g->gainR = std::sin (angle) * juce::MathConstants<float>::sqrt2;
    g->active = true;
}

void GranularSynth::renderVoice (int index, float* left, float* right, int numSamples)
{
    auto& v = voices[index];
    auto& s = states[index];
    const auto* snd = sound.get();
    if (snd == nullptr || snd->audio.getNumSamples() < 4) { v.amp.reset(); return; }

    const auto& b = block;
    const auto& hann = hannTable();
    const float* srcL = snd->audio.getReadPointer (0);
    const float* srcR = snd->audio.getReadPointer (1);
    const int len = snd->audio.getNumSamples();
    const double rateRatio = snd->sampleRate / sampleRate;
    const int root = rootNote.get();
    // MPE: pressure swells the level and thickens the cloud, timbre (slide) moves through the sound
    const float press = getPressure (v);
    const double slide = 0.6 * (getTimbre (v) - 0.5f);
    const double densityBoost = 1.0 + press;

    for (int i = 0; i < numSamples; ++i)
    {
        const double pitch = nextPitch (v);
        const float env = v.amp.getNextSample() * v.velocity * b.gain * (1.0f + 0.35f * press);

        s.untilNext -= densityBoost;
        if (s.untilNext <= 0.0)
        {
            spawnGrain (s, std::exp2 ((pitch - root) / 12.0) * rateRatio, *snd, slide);
            // A little jitter keeps dense clouds from buzzing at the grain rate
            s.untilNext += b.interval * (0.85 + 0.3 * s.random.nextDouble());
        }

        float l = 0.0f, r = 0.0f;
        for (auto& g : s.grains)
        {
            if (! g.active) continue;
            const float w = hann[(size_t) std::min (1024, (int) ((juce::int64) g.age * 1024 / g.length))];
            const int idx = (int) g.pos;
            if (idx >= 0 && idx + 1 < len)
            {
                const float frac = (float) (g.pos - idx);
                l += (srcL[idx] + (srcL[idx + 1] - srcL[idx]) * frac) * w * g.gainL;
                r += (srcR[idx] + (srcR[idx + 1] - srcR[idx]) * frac) * w * g.gainR;
            }
            g.pos += g.inc;
            if (++g.age >= g.length)
                g.active = false;
        }

        left[i] += l * env;
        right[i] += r * env;

        s.scan += b.scanPerSample;
        s.scan -= std::floor (s.scan);

        if (! v.amp.isActive())
            break;
    }

    const double where = b.position + s.scan;
    playPosition = (float) (where - std::floor (where));
}

//==============================================================================
void GranularSynth::set (const juce::String& paramId, float value)
{
    for (auto p : getAutomatableParameters())
        if (p->paramID == paramId)
        {
            p->setParameter (value, juce::sendNotification);
            return;
        }
    jassertfalse;
}

const std::vector<GranularSynth::Preset>& GranularSynth::getPresets()
{
    using G = GranularSynth;
    static const std::vector<Preset> presets {
        { "Nuvem de coral", [] (G& g) { g.loadSource ("coral"); } },
        { "Cordas congeladas", [] (G& g)
          {
              g.loadSource ("cordas"); g.set ("position", 0.45f); g.set ("spray", 0.02f); g.set ("size", 250); g.set ("density", 24);
              g.set ("attack", 900); g.set ("release", 2000);
          } },
        { "Textura que anda", [] (G& g)
          {
              g.loadSource ("flauta"); g.set ("position", 0.1f); g.set ("scan", 0.3f); g.set ("spray", 0.1f); g.set ("size", 90);
              g.set ("density", 45); g.set ("spread", 0.9f);
          } },
        { "Brilho de sinos", [] (G& g)
          {
              g.loadSource ("sinos"); g.set ("position", 0.05f); g.set ("spray", 0.15f); g.set ("size", 60); g.set ("density", 60);
              g.set ("pitchRand", 1200); g.set ("spread", 1.0f); g.set ("attack", 50); g.set ("release", 2500);
          } },
        { "Glitch", [] (G& g)
          {
              g.loadSource ("sax"); g.set ("position", 0.2f); g.set ("spray", 0.4f); g.set ("size", 25); g.set ("density", 18);
              g.set ("reverse", 0.5f); g.set ("attack", 5); g.set ("release", 150); g.set ("spread", 1.0f);
          } },
        { "Pad de órgão", [] (G& g)
          {
              g.loadSource ("orgao"); g.set ("position", 0.5f); g.set ("spray", 0.3f); g.set ("size", 400); g.set ("density", 16);
              g.set ("pitchRand", 8); g.set ("attack", 1200); g.set ("release", 3000);
          } },
    };
    return presets;
}

juce::StringArray GranularSynth::getPresetNames()
{
    juce::StringArray names;
    for (auto& p : getPresets()) names.add (juce::String::fromUTF8 (p.name));
    return names;
}

void GranularSynth::applyPreset (int index)
{
    auto& presets = getPresets();
    if (! juce::isPositiveAndBelow (index, (int) presets.size()))
        return;
    voiceMode = 0;
    for (auto p : getAutomatableParameters())
        if (auto it = defaults.find (p->paramID); it != defaults.end())
            p->setParameter (it->second, juce::sendNotification);
    presets[(size_t) index].apply (*this);
}
}
