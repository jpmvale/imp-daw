#include "model/Templates.h"
#include "model/VocalEffects.h"
#include "model/Project.h"
#include "model/Patterns.h"
#include "model/SynthPresets.h"
#include "model/ImpEffects.h"

namespace imp::Templates
{
using namespace tracktion::literals;
static juce::String u (const char* s) { return juce::String::fromUTF8 (s); }

const juce::Array<Info>& getAll()
{
    static const juce::Array<Info> list = []
    {
        juce::Array<Info> l;
        l.add ({ Kind::beat,    "Beat",               u ("Trap a 140 BPM: bateria 808, baixo 808 com glide e um pad escuro em Lá menor.") });
        l.add ({ Kind::song,    u ("Música com voz"), u ("Pop a 100 BPM: bateria acústica, piano, baixo e uma faixa pronta para gravar a voz.") });
        l.add ({ Kind::example, "Exemplo",            u ("A demonstração do Imp: bateria, sintetizador com acordes e reverb.") });
        l.add ({ Kind::empty,   "Vazio",              u ("Comece do zero: só o master, a 120 BPM.") });
        return l;
    }();
    return list;
}

static int indexOfName (const juce::StringArray& names, const juce::String& start)
{
    for (int i = 0; i < names.size(); ++i)
        if (names[i].startsWith (start)) return i;
    return 0;
}

static int progressionIndex (const juce::String& start)
{
    auto& progs = Patterns::getProgressions();
    for (int i = 0; i < (int) progs.size(); ++i)
        if (progs[(size_t) i].name.startsWith (start)) return i;
    return 0;
}

static void drums (Project& p, const juce::String& kit, const juce::String& groove)
{
    if (auto t = p.addDrumTrack ("Bateria"))
    {
        p.setDrumKit (*t, kit);
        if (auto clip = dynamic_cast<te::StepClip*> (t->getClips().getFirst()))
            Patterns::applyDrumPattern (*clip, indexOfName (Patterns::getDrumPatternNames(), groove));
    }
}

/** Roots of the progression (one per bar), in the octave around `low`. */
static std::vector<int> roots (int progression, int key, int low)
{
    std::vector<int> r;
    for (auto& chord : Patterns::getProgressionChords (progression, key, true))
    {
        int n = chord.empty() ? low : chord.front();
        while (n < low) n += 12;
        while (n >= low + 12) n -= 12;
        r.push_back (n);
    }
    return r;
}

// The reverb return goes last, below the tracks that send to it
static void addReverbReturn (Project& p, std::initializer_list<std::pair<te::AudioTrack*, float>> sends)
{
    p.addReturnTrack (ImpReverbPlugin::xmlTypeName, "Reverb");
    if (p.getReturnTracks().isEmpty())
        return;
    for (auto& [t, db] : sends)
        if (t != nullptr)
            p.setSendDb (*t, 0, db);
}

static void beat (Project& p)
{
    p.setBpm (140.0);
    const int prog = progressionIndex ("Sombrio"), key = 9;   // A minor
    drums (p, "808", "Trap");

    if (auto bass = p.add808Track ("808"))
        if (auto clip = p.addMidiClip (*bass, 0_bp, 16_bd))
        {
            auto r = roots (prog, key, 33);
            for (size_t bar = 0; bar < r.size(); ++bar)
            {
                const double b = 4.0 * (double) bar;
                clip->getSequence().addNote (r[bar], te::BeatPosition::fromBeats (b), te::BeatDuration::fromBeats (2.5), 110, 0, nullptr);
                clip->getSequence().addNote (r[bar], te::BeatPosition::fromBeats (b + 2.75), te::BeatDuration::fromBeats (0.5), 90, 0, nullptr);
                clip->getSequence().addNote (r[bar] + 12, te::BeatPosition::fromBeats (b + 3.5), te::BeatDuration::fromBeats (0.5), 90, 0, nullptr);
            }
        }

    auto pad = p.addInstrumentTrack ("Pad");
    if (pad != nullptr)
    {
        if (auto synth = pad->pluginList.findFirstPluginOfType<te::FourOscPlugin>())
        {
            const int preset = SynthPresets::getNames().indexOf ("Pad escuro");
            if (preset >= 0)
            {
                SynthPresets::apply (*synth, preset);
                pad->state.setProperty ("impPreset", "Pad escuro", nullptr);
            }
        }
        if (auto clip = p.addMidiClip (*pad, 0_bp, 16_bd))
            Patterns::writeProgression (*clip, prog, key);
    }
    addReverbReturn (p, { { pad, -8.0f } });
}

static void song (Project& p)
{
    p.setBpm (100.0);
    const int prog = progressionIndex ("Pop"), key = 0;   // C major
    drums (p, "acustico", "Pop");

    auto piano = p.addLibraryInstrumentTrack ("piano");
    if (piano != nullptr)
    {
        piano->setName ("Piano");
        if (auto clip = p.addMidiClip (*piano, 0_bp, 16_bd))
            Patterns::writeProgression (*clip, prog, key);
    }
    if (auto bass = p.addLibraryInstrumentTrack ("baixo"))
    {
        bass->setName ("Baixo");
        if (auto clip = p.addMidiClip (*bass, 0_bp, 16_bd))
        {
            auto r = roots (prog, key, 36);
            for (size_t bar = 0; bar < r.size(); ++bar)
                for (double b : { 0.0, 2.0, 3.0 })
                    clip->getSequence().addNote (r[bar], te::BeatPosition::fromBeats (4.0 * (double) bar + b),
                                                 te::BeatDuration::fromBeats (b == 0.0 ? 1.75 : 0.9), b == 0.0 ? 100 : 85, 0, nullptr);
        }
    }
    auto voice = p.addAudioTrack ("Voz");
    addReverbReturn (p, { { piano, -14.0f }, { voice, -10.0f } });
    if (voice != nullptr)
        VocalChains::apply (p, *voice, VocalChains::Style::pop);   // ready to sing into
}

void create (Project& p, Kind kind)
{
    p.createNew (kind == Kind::example);
    if (kind == Kind::beat)  beat (p);
    if (kind == Kind::song)  song (p);
    if (kind == Kind::empty) p.setBpm (120.0);
    p.getUndoManager().clearUndoHistory();
    p.getEdit().resetChangedStatus();
}
}
