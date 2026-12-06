#include "model/Patterns.h"
#include "model/DrumKit.h"

namespace imp::Patterns
{
namespace
{
    struct Groove
    {
        const char* name;
        int bpm;
        const char* rows[8];   // x = accent, o = soft, . = off
    };

    // Rows: kick, snare, clap, closed hat, open hat, tom, rim, crash
    const Groove grooves[] = {
        { "Pop/Rock", 110,
          { "x.......x.x.....", "....x.......x...", "................", "x.x.x.x.x.x.x.x.",
            "................", "................", "................", "x..............." } },
        { "House", 124,
          { "x...x...x...x...", "................", "....x.......x...", "o.o.o.o.o.o.o.o.",
            "..x...x...x...x.", "................", "................", "................" } },
        { "Trap", 140,
          { "x......x..x.....", "................", "........x.......", "x.x.x.x.x.x.xoxo",
            "................", "...............o", "................", "................" } },
        { "Boom bap", 90,
          { "x......x..x.....", "....x.......x...", "................", "x.x.x.x.x.x.x.x.",
            "..............o.", "................", "..o.......o.....", "................" } },
        { "Reggaeton (dembow)", 95,
          { "x...x...x...x...", "...x..x....x..x.", "................", "x.x.x.x.x.x.x.x.",
            "................", "................", "................", "................" } },
        { "Breakbeat", 130,
          { "x.x.......xx....", "....x..o.o..x..o", "................", "x.x.x.x.x.x.x.x.",
            "................", "................", "................", "x..............." } },
        { "Drum and bass", 172,
          { "x.........x.....", "....x.......x...", "................", "x.x.x.x.x.x.x.x.",
            "..............x.", "................", "................", "................" } },
        { "Lo-fi", 80,
          { "x......x.x......", "....x.......x...", "................", "x.xox.x.x.xox.x.",
            "................", "................", "...o........o...", "................" } },
        { "Funk carioca", 130,
          { "x..x..x...x..x..", "................", "....x.......x...", "x.x.x.x.x.x.x.x.",
            "................", "..o....o..o....o", ".o...o...o...o..", "................" } },
        { "Balada", 72,
          { "x.......x.x.....", "....x.......x...", "................", "o.o.o.o.o.o.o.o.",
            "................", "..............o.", "................", "x..............." } },
        { "Sertanejo", 96,
          { "x.....x.x.....x.", "....x.......x...", "................", "xoxoxoxoxoxoxoxo",
            "......o.......o.", "................", "................", "x..............." } },
        { "R&B", 85,
          { "x......x..x.x...", "....x.......x...", "....o.......o...", "x.x.x.x.x.xxx.x.",
            "................", "................", ".......o......o.", "................" } },
    };

    constexpr int numGrooves = (int) (sizeof (grooves) / sizeof (grooves[0]));

    int velocityFor (char c)    { return c == 'x' ? 110 : (c == 'o' ? 65 : 0); }
}

juce::StringArray getDrumPatternNames()
{
    juce::StringArray names;
    for (auto& g : grooves)
        names.add (g.name);
    return names;
}

int getDrumPatternBpm (int index)
{
    return grooves[juce::jlimit (0, numGrooves - 1, index)].bpm;
}

std::array<std::array<int, 16>, 8> getDrumPattern (int index)
{
    std::array<std::array<int, 16>, 8> result {};
    auto& g = grooves[juce::jlimit (0, numGrooves - 1, index)];
    for (int r = 0; r < 8; ++r)
        for (int s = 0; s < 16; ++s)
            result[(size_t) r][(size_t) s] = velocityFor (g.rows[r][s]);
    return result;
}

void applyDrumPattern (te::StepClip& clip, int index)
{
    auto steps = getDrumPattern (index);
    auto pattern = clip.getPattern (0);
    pattern.setNumNotes (16);
    pattern.setNoteLength (te::BeatDuration::fromBeats (0.25));
    pattern.clear();

    for (int r = 0; r < std::min (8, clip.getChannels().size()); ++r)
    {
        juce::Array<int> velocities;
        for (int s = 0; s < 16; ++s)
        {
            const int v = steps[(size_t) r][(size_t) s];
            pattern.setNote (r, s, v > 0);
            velocities.add (v > 0 ? v : 127);
        }
        pattern.setVelocities (r, velocities);
    }
    clip.setLoopRangeBeats (te::BeatRange (te::BeatPosition(), te::BeatDuration::fromBeats (4.0)));
}

//==============================================================================
const std::vector<Progression>& getProgressions()
{
    static const std::vector<Progression> list {
        { juce::String::fromUTF8 ("Pop (I–V–vi–IV)"),         false, { 0, 4, 5, 3 } },
        { juce::String::fromUTF8 ("Emotivo (vi–IV–I–V)"),     false, { 5, 3, 0, 4 } },
        { juce::String::fromUTF8 ("Anos 50 (I–vi–IV–V)"),     false, { 0, 5, 3, 4 } },
        { juce::String::fromUTF8 ("Simples (I–IV–V–IV)"),     false, { 0, 3, 4, 3 } },
        { juce::String::fromUTF8 ("Jazz (ii–V–I–vi)"),        false, { 1, 4, 0, 5 } },
        { juce::String::fromUTF8 ("Sombrio (i–VI–III–VII)"),  true,  { 0, 5, 2, 6 } },
        { juce::String::fromUTF8 ("Reggaeton (i–VII–VI–VII)"), true, { 0, 6, 5, 6 } },
        { juce::String::fromUTF8 ("Descendente (i–VII–VI–v)"), true, { 0, 6, 5, 4 } },
    };
    return list;
}

juce::StringArray getKeyNames()
{
    return { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
}

std::vector<std::vector<int>> getProgressionChords (int index, int key, bool withBass)
{
    static const int majorScale[] = { 0, 2, 4, 5, 7, 9, 11 };
    static const int minorScale[] = { 0, 2, 3, 5, 7, 8, 10 };

    auto& prog = getProgressions()[(size_t) juce::jlimit (0, (int) getProgressions().size() - 1, index)];
    auto scale = prog.minor ? minorScale : majorScale;

    std::vector<std::vector<int>> chords;
    std::vector<int> previous;

    for (auto degree : prog.degrees)
    {
        int pcs[3];
        for (int k = 0; k < 3; ++k)
        {
            const int d = degree + 2 * k;
            pcs[k] = (key + scale[d % 7]) % 12;
        }

        // Every inversion in two octaves; keep the one closest to the last chord (or to middle C)
        std::vector<int> best;
        double bestCost = 1.0e9;
        for (int inversion = 0; inversion < 3; ++inversion)
            for (int base : { 52, 60 })
            {
                std::vector<int> v;
                int last = base - 1;
                for (int k = 0; k < 3; ++k)
                {
                    int n = pcs[(inversion + k) % 3];
                    while (n <= last) n += 12;
                    v.push_back (n);
                    last = n;
                }

                double cost = 0.0;
                if (previous.empty())
                    cost = std::abs ((v[0] + v[1] + v[2]) / 3.0 - 64.0);
                else
                    for (int k = 0; k < 3; ++k)
                        cost += std::abs (v[(size_t) k] - previous[(size_t) k]);

                if (cost < bestCost) { bestCost = cost; best = v; }
            }

        previous = best;
        auto chord = best;
        if (withBass)
            chord.insert (chord.begin(), 36 + pcs[0]);
        chords.push_back (chord);
    }
    return chords;
}

void writeProgression (te::MidiClip& clip, int index, int key)
{
    auto um = &clip.edit.getUndoManager();
    auto& seq = clip.getSequence();
    seq.clear (um);

    auto chords = getProgressionChords (index, key, true);
    for (size_t c = 0; c < chords.size(); ++c)
    {
        const auto start = te::BeatPosition::fromBeats (4.0 * (double) c);
        for (size_t k = 0; k < chords[c].size(); ++k)
            seq.addNote (chords[c][k], start, te::BeatDuration::fromBeats (4.0), k == 0 ? 90 : 80, 0, um);
    }

    // The clip covers the whole progression
    auto& ts = clip.edit.tempoSequence;
    const auto clipStart = clip.getPosition().getStart();
    const auto startBeat = ts.toBeats (clipStart);
    const auto end = ts.toTime (startBeat + te::BeatDuration::fromBeats (4.0 * (double) chords.size()));
    clip.setEnd (end, true);
}

//==============================================================================
namespace
{
    void writeMidiFile (const juce::File& f, const juce::MidiMessageSequence& seq, double bpm)
    {
        juce::MidiMessageSequence tempo;
        tempo.addEvent (juce::MidiMessage::tempoMetaEvent (juce::roundToInt (60000000.0 / bpm)), 0.0);
        tempo.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0.0);

        juce::MidiFile mf;
        mf.setTicksPerQuarterNote (960);
        mf.addTrack (tempo);
        mf.addTrack (seq);
        f.deleteFile();
        juce::FileOutputStream out (f);
        if (out.openedOk())
            mf.writeTo (out);
    }

    void writeDrumLoops (const juce::File& folder, const juce::File& kitDir)
    {
        folder.createDirectory();
        auto kit = DrumKit::getOrCreate (kitDir);

        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::vector<juce::AudioBuffer<float>> samples;
        for (auto& s : kit)
        {
            juce::AudioBuffer<float> b;
            if (std::unique_ptr<juce::AudioFormatReader> r { formats.createReaderFor (s.file) })
            {
                b.setSize ((int) r->numChannels, (int) r->lengthInSamples);
                r->read (&b, 0, (int) r->lengthInSamples, 0, true, true);
            }
            samples.push_back (std::move (b));
        }

        const double rate = 44100.0;
        for (int g = 0; g < numGrooves; ++g)
        {
            const auto steps = getDrumPattern (g);
            const double bpm = grooves[g].bpm;
            const auto base = juce::String (grooves[g].name).replaceCharacters ("/()", "-  ").trim() + " " + juce::String ((int) bpm) + " BPM";

            // MIDI: General MIDI drums on channel 10, 1/16 notes, 2 bars
            juce::MidiMessageSequence seq;
            seq.addEvent (juce::MidiMessage::textMetaEvent (3, "Bateria"), 0.0);
            for (int bar = 0; bar < 2; ++bar)
                for (int r = 0; r < std::min (8, kit.size()); ++r)
                    for (int s = 0; s < 16; ++s)
                        if (auto v = steps[(size_t) r][(size_t) s])
                        {
                            const double tick = (bar * 16 + s) * 240.0;
                            seq.addEvent (juce::MidiMessage::noteOn (10, kit[r].noteNumber, (juce::uint8) v), tick);
                            seq.addEvent (juce::MidiMessage::noteOff (10, kit[r].noteNumber), tick + 200.0);
                        }
            seq.updateMatchedPairs();
            writeMidiFile (folder.getChildFile (base + ".mid"), seq, bpm);

            // WAV: 2 bars mixed from the kit; tails wrap around so the loop is seamless
            const double stepSeconds = 60.0 / bpm / 4.0;
            const int length = juce::roundToInt (32 * stepSeconds * rate);
            juce::AudioBuffer<float> mix (2, length);
            mix.clear();
            for (int bar = 0; bar < 2; ++bar)
                for (int r = 0; r < std::min (8, (int) samples.size()); ++r)
                    for (int s = 0; s < 16; ++s)
                        if (auto v = steps[(size_t) r][(size_t) s])
                        {
                            auto& smp = samples[(size_t) r];
                            const int at = juce::roundToInt ((bar * 16 + s) * stepSeconds * rate);
                            const float gain = (float) v / 127.0f * 0.6f;
                            for (int c = 0; c < 2; ++c)
                            {
                                auto src = smp.getReadPointer (std::min (c, smp.getNumChannels() - 1));
                                auto dst = mix.getWritePointer (c);
                                for (int i = 0; i < smp.getNumSamples(); ++i)
                                    dst[(at + i) % length] += src[i] * gain;
                            }
                        }

            const float peak = mix.getMagnitude (0, length);
            if (peak > 0.0f)
                mix.applyGain (juce::Decibels::decibelsToGain (-1.0f) / peak);

            auto f = folder.getChildFile (base + ".wav");
            f.deleteFile();
            juce::WavAudioFormat wav;
            if (auto stream = std::unique_ptr<juce::OutputStream> (f.createOutputStream()))
                if (auto writer = std::unique_ptr<juce::AudioFormatWriter> (wav.createWriterFor (stream.get(), rate, 2, 16, {}, 0)))
                {
                    stream.release();
                    writer->writeFromAudioSampleBuffer (mix, 0, length);
                }
        }
    }

    void writeChordLoops (const juce::File& folder)
    {
        folder.createDirectory();
        auto& progs = getProgressions();
        for (int p = 0; p < (int) progs.size(); ++p)
        {
            const int key = progs[(size_t) p].minor ? 9 : 0;   // C major / A minor
            juce::MidiMessageSequence seq;
            seq.addEvent (juce::MidiMessage::textMetaEvent (3, "Acordes"), 0.0);
            auto chords = getProgressionChords (p, key, true);
            for (size_t c = 0; c < chords.size(); ++c)
                for (auto n : chords[c])
                {
                    const double tick = (double) c * 4.0 * 960.0;
                    seq.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) 85), tick);
                    seq.addEvent (juce::MidiMessage::noteOff (1, n), tick + 4.0 * 960.0 - 10.0);
                }
            seq.updateMatchedPairs();

            auto name = progs[(size_t) p].name.replaceCharacters ("/", "-") + (progs[(size_t) p].minor ? " em Am" : " em C");
            writeMidiFile (folder.getChildFile (name + ".mid"), seq, 100.0);
        }
    }
}

juce::File getOrCreateLoopLibrary (const juce::File& directory)
{
    auto loops = directory.getChildFile ("Loops");
    auto version = loops.getChildFile (".versao");
    const juce::String current ("2");   // 2: funk carioca, balada, sertanejo, R&B

    if (version.loadFileAsString().trim() != current)
    {
        loops.createDirectory();
        writeDrumLoops (loops.getChildFile ("Bateria"), directory);
        writeChordLoops (loops.getChildFile ("Acordes"));
        version.replaceWithText (current);
    }
    return loops;
}
}
