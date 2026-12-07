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
        l.add ({ Kind::beat, 0, "Trap",         u ("140 BPM em Lá menor: bateria 808, baixo 808 com glide e um pad escuro.") });
        l.add ({ Kind::beat, 1, "Boom bap",     u ("90 BPM em Ré menor: bateria acústica, piano elétrico, baixo e vibrafone.") });
        l.add ({ Kind::beat, 2, "Funk carioca", u ("130 BPM em Sol menor: tamborzão no kit 808, baixo 808 e metais.") });
        l.add ({ Kind::beat, 3, "Lo-fi",        u ("80 BPM em Fá maior: bateria lo-fi, piano jazzístico, contrabaixo e kalimba.") });
        l.add ({ Kind::beat, 4, "House",        u ("124 BPM em Lá menor: four on the floor, baixo no contratempo, pluck e pad.") });
        l.add ({ Kind::song, 0, "Pop",          u ("100 BPM em Dó maior: bateria acústica, piano, baixo e a faixa de voz pronta.") });
        l.add ({ Kind::song, 1, "Balada",       u ("72 BPM em Ré maior: piano em arpejo, cordas, baixo e voz.") });
        l.add ({ Kind::song, 2, "Sertanejo",    u ("96 BPM em Sol maior: violão batido, sanfona, baixo e voz.") });
        l.add ({ Kind::song, 3, "R&B",          u ("85 BPM em Mi bemol: piano elétrico, sub grave, pad de vidro e voz.") });
        l.add ({ Kind::song, 4, "Pop rock",     u ("120 BPM em Mi maior: guitarra distorcida, baixo, bateria e voz.") });
        l.add ({ Kind::example, 0, "Exemplo",   u ("A demonstração do Imp: bateria, sintetizador com acordes e reverb.") });
        l.add ({ Kind::empty, 0, "Vazio",       u ("Comece do zero: só o master, a 120 BPM.") });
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

//==============================================================================
struct Hit { double beat, length; int velocity; int offset = 0; };

static void setDb (te::AudioTrack* t, float db)
{
    if (t != nullptr)
        if (auto v = Project::getVolumePlugin (*t))
            v->setVolumeDb (db);
}

static te::AudioTrack* synthTrack (Project& p, const juce::String& name, const juce::String& preset)
{
    auto t = p.addInstrumentTrack (name);
    if (t != nullptr)
        if (auto synth = t->pluginList.findFirstPluginOfType<te::FourOscPlugin>())
            if (const int i = SynthPresets::getNames().indexOf (preset); i >= 0)
            {
                SynthPresets::apply (*synth, i);
                t->state.setProperty ("impPreset", preset, nullptr);
            }
    return t;
}

static te::AudioTrack* libraryTrack (Project& p, const juce::String& id, const juce::String& name)
{
    auto t = p.addLibraryInstrumentTrack (id);
    if (t != nullptr)
        t->setName (name);
    return t;
}

static te::MidiClip* clipFor (Project& p, te::AudioTrack* t, int bars = 4)
{
    return t != nullptr ? p.addMidiClip (*t, te::BeatPosition(), te::BeatDuration::fromBeats (4.0 * bars)) : nullptr;
}

static void add (te::MidiClip& c, int note, double beat, double length, int velocity)
{
    c.getSequence().addNote (juce::jlimit (0, 127, note), te::BeatPosition::fromBeats (beat), te::BeatDuration::fromBeats (length),
                             juce::jlimit (1, 127, velocity), 0, nullptr);
}

/** Every chord tone on each hit of the bar's rhythm; strum spreads the notes a little (in beats). */
static void writeChords (te::MidiClip* c, int prog, int key, std::initializer_list<Hit> rhythm, int octave = 0, double strum = 0.0)
{
    if (c == nullptr) return;
    auto chords = Patterns::getProgressionChords (prog, key, false);
    for (size_t bar = 0; bar < chords.size(); ++bar)
        for (auto& h : rhythm)
            for (size_t i = 0; i < chords[bar].size(); ++i)
                add (*c, chords[bar][i] + 12 * octave + h.offset, 4.0 * (double) bar + h.beat + strum * (double) i, h.length, h.velocity);
}

/** A line through the chord tones: each step picks a tone (0 = lowest; past the top goes up an octave, -1 rests). */
static void writeLine (te::MidiClip* c, int prog, int key, const std::vector<int>& steps, double stepBeats, double length,
                       int octave, int velocity)
{
    if (c == nullptr) return;
    auto chords = Patterns::getProgressionChords (prog, key, false);
    const int perBar = (int) std::round (4.0 / stepBeats);
    for (size_t bar = 0; bar < chords.size(); ++bar)
    {
        auto tones = chords[bar];
        std::sort (tones.begin(), tones.end());
        if (tones.empty()) continue;
        for (int s = 0; s < perBar; ++s)
        {
            const int idx = steps[(size_t) ((int) bar * perBar + s) % steps.size()];
            if (idx < 0) continue;
            const int n = (int) tones.size();
            const int note = tones[(size_t) (idx % n)] + 12 * (idx / n + octave);
            add (*c, note, 4.0 * (double) bar + s * stepBeats, length, velocity - (s % 2) * 12);
        }
    }
}

/** The bar's root (around `low`) on each hit, plus the hit's offset in semitones. */
static void writeBass (te::MidiClip* c, int prog, int key, int low, std::initializer_list<Hit> rhythm)
{
    if (c == nullptr) return;
    auto r = roots (prog, key, low);
    for (size_t bar = 0; bar < r.size(); ++bar)
        for (auto& h : rhythm)
            add (*c, r[bar] + h.offset, 4.0 * (double) bar + h.beat, h.length, h.velocity);
}

//==============================================================================
static void boomBap (Project& p)
{
    p.setBpm (90.0);
    const int prog = progressionIndex ("Descendente"), key = 2;   // D minor
    drums (p, "acustico", "Boom bap");
    auto keys = libraryTrack (p, "piano-eletrico", juce::String::fromUTF8 ("Piano elétrico"));
    writeChords (clipFor (p, keys), prog, key, { { 0.0, 1.4, 85 }, { 2.5, 1.2, 75 } });
    auto bass = libraryTrack (p, "baixo", "Baixo");
    writeBass (clipFor (p, bass), prog, key, 33, { { 0.0, 0.9, 105 }, { 1.75, 0.4, 80 }, { 2.5, 1.0, 95 }, { 3.5, 0.4, 75, 12 } });
    auto vib = libraryTrack (p, "vibrafone", "Vibrafone");
    writeLine (clipFor (p, vib), prog, key, { 4, -1, -1, 3, -1, 2, -1, -1,   -1, -1, 3, -1, 1, -1, -1, -1 }, 0.5, 0.45, 0, 80);
    setDb (vib, -4.0f);
    addReverbReturn (p, { { keys, -14.0f }, { vib, -10.0f } });
}

static void funkCarioca (Project& p)
{
    p.setBpm (130.0);
    const int prog = progressionIndex ("Reggaeton"), key = 7;   // G minor
    drums (p, "808", "Funk carioca");
    if (auto bass = p.add808Track ("808"))
        writeBass (clipFor (p, bass), prog, key, 31, { { 0.0, 0.6, 115 }, { 0.75, 0.5, 100 }, { 1.5, 0.4, 95 }, { 2.5, 0.6, 110 }, { 3.25, 0.4, 95, 12 } });
    auto brass = libraryTrack (p, "metais", "Metais");
    writeChords (clipFor (p, brass), prog, key, { { 0.0, 0.3, 110 }, { 0.75, 0.3, 95 }, { 2.0, 0.3, 100 }, { 3.5, 0.4, 105 } });
    setDb (brass, -5.0f);
    auto lead = synthTrack (p, "Lead", "Lead gritante");
    writeLine (clipFor (p, lead), prog, key, { 2, 2, -1, 1, -1, 2, -1, -1,   3, -1, 2, -1, 1, -1, 0, -1 }, 0.5, 0.35, 1, 90);
    setDb (lead, -9.0f);
    addReverbReturn (p, { { brass, -16.0f }, { lead, -12.0f } });
}

static void loFi (Project& p)
{
    p.setBpm (80.0);
    const int prog = progressionIndex ("Jazz"), key = 5;   // F major
    drums (p, "lofi", "Lo-fi");
    auto piano = libraryTrack (p, "piano", "Piano");
    writeChords (clipFor (p, piano), prog, key, { { 0.0, 2.6, 70 }, { 3.0, 0.9, 55 } }, 0, 0.03);
    auto bass = libraryTrack (p, "contrabaixo", "Contrabaixo");
    writeBass (clipFor (p, bass), prog, key, 36, { { 0.0, 1.8, 100 }, { 2.0, 0.9, 85, 7 }, { 3.0, 0.9, 80, 12 } });
    auto kalimba = libraryTrack (p, "kalimba", "Kalimba");
    writeLine (clipFor (p, kalimba), prog, key, { 0, 2, 4, 2, 3, -1, 1, -1,   -1, 2, -1, 4, 3, -1, -1, -1 }, 0.5, 0.45, 1, 70);
    setDb (kalimba, -6.0f);
    addReverbReturn (p, { { piano, -12.0f }, { kalimba, -8.0f } });
}

static void house (Project& p)
{
    p.setBpm (124.0);
    const int prog = progressionIndex ("Emotivo"), key = 0;   // Am F C G
    drums (p, "eletronico", "House");
    auto bass = synthTrack (p, "Baixo", "Baixo funk");
    writeBass (clipFor (p, bass), prog, key, 33, { { 0.5, 0.4, 105 }, { 1.5, 0.4, 100 }, { 2.5, 0.4, 105 }, { 3.5, 0.4, 100, 12 } });
    auto pluck = synthTrack (p, "Pluck", "Pluck house");
    writeChords (clipFor (p, pluck), prog, key, { { 0.0, 0.4, 100 }, { 0.75, 0.4, 85 }, { 1.5, 0.4, 95 }, { 2.5, 0.4, 90 }, { 3.25, 0.4, 85 } });
    auto pad = synthTrack (p, "Pad", juce::String::fromUTF8 ("Pad etéreo"));
    writeChords (clipFor (p, pad), prog, key, { { 0.0, 3.9, 70 } }, -1);
    setDb (pad, -6.0f);
    addReverbReturn (p, { { pluck, -10.0f }, { pad, -8.0f } });
}

static te::AudioTrack* voiceTrack (Project& p)
{
    return p.addAudioTrack ("Voz");
}

static void ballad (Project& p)
{
    p.setBpm (72.0);
    const int prog = progressionIndex ("Emotivo"), key = 2;   // D major
    drums (p, "acustico", "Balada");
    auto piano = libraryTrack (p, "piano", "Piano");
    writeLine (clipFor (p, piano), prog, key, { 0, 1, 2, 3, 2, 1, 2, 4 }, 0.5, 0.9, 0, 80);
    auto strings = libraryTrack (p, "cordas", "Cordas");
    writeChords (clipFor (p, strings), prog, key, { { 0.0, 3.95, 65 } });
    setDb (strings, -7.0f);
    auto bass = libraryTrack (p, "baixo", "Baixo");
    writeBass (clipFor (p, bass), prog, key, 38, { { 0.0, 2.9, 95 }, { 3.0, 0.9, 80, 7 } });
    auto voice = voiceTrack (p);
    addReverbReturn (p, { { piano, -12.0f }, { strings, -10.0f }, { voice, -9.0f } });
    if (voice != nullptr) VocalChains::apply (p, *voice, VocalChains::Style::pop);
}

static void sertanejo (Project& p)
{
    p.setBpm (96.0);
    const int prog = progressionIndex ("Pop"), key = 7;   // G major
    drums (p, "acustico", "Sertanejo");
    auto guitar = libraryTrack (p, "violao", juce::String::fromUTF8 ("Violão"));
    writeChords (clipFor (p, guitar), prog, key, { { 0.0, 0.45, 105 }, { 0.5, 0.25, 70 }, { 1.0, 0.45, 95 }, { 1.5, 0.25, 70 },
                                                    { 2.0, 0.45, 100 }, { 2.5, 0.25, 70 }, { 3.0, 0.45, 95 }, { 3.5, 0.25, 75 } }, -1, 0.02);
    auto accordion = libraryTrack (p, "sanfona", "Sanfona");
    writeLine (clipFor (p, accordion), prog, key, { 2, -1, 1, 2, 3, -1, 2, -1,   1, -1, 0, 1, 2, -1, -1, -1 }, 0.5, 0.45, 1, 85);
    setDb (accordion, -6.0f);
    auto bass = libraryTrack (p, "baixo", "Baixo");
    writeBass (clipFor (p, bass), prog, key, 36, { { 0.0, 1.4, 100 }, { 1.5, 0.45, 80, 7 }, { 2.0, 1.4, 95 }, { 3.5, 0.45, 80, 7 } });
    auto voice = voiceTrack (p);
    addReverbReturn (p, { { guitar, -16.0f }, { accordion, -12.0f }, { voice, -11.0f } });
    if (voice != nullptr) VocalChains::apply (p, *voice, VocalChains::Style::pop);
}

static void rnb (Project& p)
{
    p.setBpm (85.0);
    const int prog = progressionIndex ("Jazz"), key = 3;   // E flat major
    drums (p, "eletronico", "R&B");
    auto keys = libraryTrack (p, "piano-eletrico", juce::String::fromUTF8 ("Piano elétrico"));
    writeChords (clipFor (p, keys), prog, key, { { 0.0, 1.4, 80 }, { 1.5, 2.4, 68 } }, 0, 0.02);
    auto sub = synthTrack (p, "Sub", "Sub grave");
    writeBass (clipFor (p, sub), prog, key, 34, { { 0.0, 1.4, 105 }, { 1.75, 0.5, 85 }, { 2.5, 1.4, 100 } });
    auto pad = synthTrack (p, "Pad", "Pad de vidro");
    writeChords (clipFor (p, pad), prog, key, { { 0.0, 3.9, 60 } }, 1);
    setDb (pad, -10.0f);
    auto voice = voiceTrack (p);
    addReverbReturn (p, { { keys, -12.0f }, { pad, -8.0f }, { voice, -10.0f } });
    if (voice != nullptr) VocalChains::apply (p, *voice, VocalChains::Style::pop);
}

static void popRock (Project& p)
{
    p.setBpm (120.0);
    const int prog = progressionIndex ("Simples"), key = 4;   // E major
    drums (p, "acustico", "Pop/Rock");
    auto guitar = libraryTrack (p, "guitarra-distorcida", "Guitarra");
    if (auto c = clipFor (p, guitar))
    {
        auto r = roots (prog, key, 40);
        for (size_t bar = 0; bar < r.size(); ++bar)
            for (int e = 0; e < 8; ++e)
                for (int interval : { 0, 7, 12 })   // power chord
                    add (*c, r[bar] + interval, 4.0 * (double) bar + 0.5 * e, 0.42, e % 2 == 0 ? 105 : 80);
    }
    setDb (guitar, -4.0f);
    auto bass = libraryTrack (p, "baixo", "Baixo");
    writeBass (clipFor (p, bass), prog, key, 28, { { 0.0, 0.45, 105 }, { 0.5, 0.45, 85 }, { 1.0, 0.45, 95 }, { 1.5, 0.45, 85 },
                                                   { 2.0, 0.45, 100 }, { 2.5, 0.45, 85 }, { 3.0, 0.45, 95 }, { 3.5, 0.45, 85, 12 } });
    auto voice = voiceTrack (p);
    addReverbReturn (p, { { guitar, -20.0f }, { voice, -12.0f } });
    if (voice != nullptr) VocalChains::apply (p, *voice, VocalChains::Style::pop);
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

void create (Project& p, Kind kind, int variant)
{
    p.createNew (kind == Kind::example);
    if (kind == Kind::beat)
    {
        switch (variant)
        {
            case 1:  boomBap (p); break;
            case 2:  funkCarioca (p); break;
            case 3:  loFi (p); break;
            case 4:  house (p); break;
            default: beat (p); break;
        }
    }
    if (kind == Kind::song)
    {
        switch (variant)
        {
            case 1:  ballad (p); break;
            case 2:  sertanejo (p); break;
            case 3:  rnb (p); break;
            case 4:  popRock (p); break;
            default: song (p); break;
        }
    }
    if (kind == Kind::empty) p.setBpm (120.0);
    if (kind == Kind::beat || kind == Kind::song)
    {
        p.setLoopRangeBars (0, 4);   // play the four bars around and around (bars count from 0)
        p.setLooping (true);
    }
    p.getUndoManager().clearUndoHistory();
    p.getEdit().resetChangedStatus();
}
}
