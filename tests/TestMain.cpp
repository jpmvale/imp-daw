// Headless tests for the Imp model layer: run with `ctest` or ./ImpTests
#include <JuceHeader.h>
#include <set>
#include <map>
#include <csignal>
#include <mutex>
#include <atomic>
#include <cstdio>
#if JUCE_LINUX || JUCE_MAC
 #include <sys/stat.h>
#endif
#include "model/Project.h"
#include "model/EngineBehaviour.h"
#include "model/SynthPresets.h"
#include "model/Automation.h"
#include "model/Session.h"
#include "model/AudioClips.h"
#include "model/Exporter.h"
#include "model/LimiterPlugin.h"
#include "model/ImpEffects.h"
#include "model/LoopSlicer.h"
#include "model/AudioQuantize.h"
#include "model/Templates.h"
#include "model/MidiEffects.h"
#include "model/Patterns.h"
#include "model/Updater.h"
#include "model/CrashReports.h"
#include "model/SandboxOS.h"
#include <filesystem>
#include "model/ClipEdit.h"
#include "model/Takes.h"
#include "model/MidiEdit.h"
#include "model/Timeline.h"
#include "model/VocalTuner.h"
#include "model/PitchEdit.h"
#include "model/VocalEffects.h"
#include "model/Loudness.h"
#include "model/Mastering.h"
#include "model/PitchDetect.h"
#include "model/AudioToMidi.h"
#include "model/DrumKit.h"
#include "model/DrumPads.h"
#include "model/Grooves.h"
#include "model/MidiTools.h"
#include "model/AudioWarp.h"
#include "model/ClipEnvelopes.h"
#include "model/Spectrum.h"
#include "model/ClipOps.h"
#include "model/InstrumentLibrary.h"
#include "model/Shortcuts.h"
#include "model/StemSeparator.h"
#include "model/WavetableSynth.h"
#include "model/GranularSynth.h"
#include "model/LinkSync.h"
#include "model/PadController.h"
#include "model/Scales.h"
#include "model/NoteExpression.h"
#include "model/Notation.h"
#include "model/ScoreLayout.h"
#include "model/MusicXml.h"
#include "model/Racks.h"
#include "model/Surround.h"
#include "model/AtmosExport.h"
#include "model/SamplerInstrument.h"
#include "model/Modulation.h"
#include "model/ProjectFiles.h"
#include "model/PluginGuard.h"
#include "model/Language.h"
#include "model/SampleLibrary.h"
#include "model/Manual.h"
#include "model/Assistant.h"
#include "model/MixEffects.h"
#include "model/ModEffects.h"
#include "model/ConvolutionReverb.h"
#include "model/UndoHistory.h"
#include "model/CpuUsage.h"
#include "model/Vocoder.h"
#include "model/PluginSandbox.h"
#include "model/SandboxOS.h"
#include "model/PluginGuard.h"

using namespace std::literals;
namespace te = tracktion;

/** What the test's plugin processes did (printed when the sandbox test fails). */
static juce::File sandboxTestLog()
{
    return juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("imp-sandbox-test.log");
}

namespace
{
    int failures = 0, checks = 0;

    void check (bool ok, const juce::String& what)
    {
        ++checks;
        static const bool verbose = juce::SystemStats::getEnvironmentVariable ("IMP_VERBOSE", {}).isNotEmpty();
        if (! ok) { ++failures; std::cout << "  FALHOU: " << what << std::endl; }
        else if (verbose) std::cout << "  ok: " << what << std::endl;
    }

    struct AudioStats { double seconds = 0; float rms = 0; float peak = 0; };

    AudioStats analyse (te::Engine& engine, const juce::File& f, double fromSec = 0, double toSec = 1e9)
    {
        AudioStats s;
        std::unique_ptr<juce::AudioFormatReader> r (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (f));
        if (r == nullptr) return s;

        s.seconds = (double) r->lengthInSamples / r->sampleRate;
        auto start = (juce::int64) (fromSec * r->sampleRate);
        auto end = std::min (r->lengthInSamples, (juce::int64) (toSec * r->sampleRate));
        auto n = (int) std::max<juce::int64> (0, end - start);

        juce::AudioBuffer<float> buf ((int) r->numChannels, n);
        r->read (&buf, 0, n, start, true, true);
        s.rms = buf.getRMSLevel (0, 0, n);
        s.peak = buf.getMagnitude (0, n);
        return s;
    }

    void writeWav (const juce::File& f, double seconds, std::function<float (double)> fn, double rate = 44100.0)
    {
        f.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> out (f.createOutputStream().release());
        auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (1).withBitsPerSample (24));
        const int n = (int) (seconds * rate);
        juce::AudioBuffer<float> buf (1, n);
        for (int i = 0; i < n; ++i)
            buf.setSample (0, i, fn (i / rate));
        writer->writeFromAudioSampleBuffer (buf, 0, n);
    }

    /** Average frequency from zero crossings between two times. */
    double zeroCrossingHz (te::Engine& engine, const juce::File& f, double from, double to)
    {
        std::unique_ptr<juce::AudioFormatReader> r (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (f));
        if (r == nullptr) return 0;
        auto start = (juce::int64) (from * r->sampleRate);
        auto n = (int) ((to - from) * r->sampleRate);
        juce::AudioBuffer<float> buf ((int) r->numChannels, n);
        r->read (&buf, 0, n, start, true, true);
        int crossings = 0;
        for (int i = 1; i < n; ++i)
            if ((buf.getSample (0, i - 1) < 0.0f) != (buf.getSample (0, i) < 0.0f)) ++crossings;
        return crossings / 2.0 / (to - from);
    }


    /** Not a test: prints the loudness of every template and of each of its tracks (with its reverb),
        to keep the web version (Imp LITE) at the same levels. IMP_TEMPLATE_LEVELS=1 runs it. */
    void printTemplateLevels (te::Engine& engine)
    {
        namespace T = imp::Templates;
        imp::Project p (engine);
        auto lufsOf = [&p] (bool master)
        {
            juce::AudioBuffer<float> b;
            double sr = 44100.0;
            if (imp::Export::renderToBuffer (p, false, master, b, sr).failed()) return -100.0f;
            return imp::Loudness::measureIntegrated (b, sr);
        };
        for (auto& info : T::getAll())
        {
            if (info.kind != T::Kind::beat && info.kind != T::Kind::song && info.kind != T::Kind::example) continue;
            T::create (p, info.kind, info.variant);
            juce::String line = "LEVELS " + info.name + " | mix " + juce::String (lufsOf (true), 1);
            auto tracks = p.getTracks();
            for (auto solo : tracks)
            {
                if (imp::getTrackKind (*solo) == imp::TrackKind::returnBus) continue;
                for (auto t : tracks)
                    if (imp::getTrackKind (*t) != imp::TrackKind::returnBus) t->setMute (t != solo);
                line << " | " << solo->getName() << " " << juce::String (lufsOf (false), 1);
            }
            std::cout << line << std::endl;
        }

        // Each synth preset and library instrument alone: a chord, then a low note
        if (juce::SystemStats::getEnvironmentVariable ("IMP_SOUND_LEVELS", {}).isNotEmpty())
        {
            auto measureOne = [&] (const juce::String& label, std::function<te::AudioTrack*()> make)
            {
                T::create (p, T::Kind::empty);
                p.setBpm (120.0);
                if (auto t = make())
                    if (auto c = p.addMidiClip (*t, te::BeatPosition(), te::BeatDuration::fromBeats (8.0)))
                    {
                        for (int n : { 60, 64, 67 })
                            c->getSequence().addNote (n, te::BeatPosition(), te::BeatDuration::fromBeats (3.5), 100, 0, nullptr);
                        c->getSequence().addNote (48, te::BeatPosition::fromBeats (4.0), te::BeatDuration::fromBeats (3.5), 100, 0, nullptr);
                    }
                std::cout << "SOUND " << label << " | " << juce::String (lufsOf (false), 1) << std::endl;
            };
            for (auto& name : imp::SynthPresets::getNames())
                measureOne ("preset:" + name, [&] {
                    auto t = p.addInstrumentTrack ("x");
                    if (auto synth = t->pluginList.findFirstPluginOfType<te::FourOscPlugin>())
                        imp::SynthPresets::apply (*synth, imp::SynthPresets::getNames().indexOf (name));
                    return t;
                });
            for (auto& i : imp::InstrumentLibrary::getInstruments())
                measureOne ("inst:" + i.id, [&] { return p.addLibraryInstrumentTrack (i.id); });
        }

        // The fixture the web tests read: a v0.2 template, mastered
        if (auto dest = juce::SystemStats::getEnvironmentVariable ("IMP_WRITE_WEB_FIXTURE", {}); dest.isNotEmpty())
        {
            T::create (p, T::Kind::beat, 1);
            imp::Mastering::master (p, imp::Loudness::getTargets()[0]);
            p.setLooping (true);
            std::cout << "fixture: " << (p.saveAs (juce::File (dest)).wasOk() ? "ok" : "falhou") << std::endl;
        }
    }


    /** Stem separation: the piece/thread plumbing with a stand-in network, the clip -> stems
        tracks flow, and the real Demucs model when it is on this computer (CI downloads it). */
    //==============================================================================
    /** Magnitude spectrum (Hann window) of channel 0 from a time, 16384 points. */
    std::vector<float> spectrumOf (const juce::AudioBuffer<float>& b, double sr, double from, int channel = 0)
    {
        constexpr int order = 14, n = 1 << order;
        std::vector<float> data ((size_t) n * 2, 0.0f);
        const int start = (int) (from * sr);
        for (int i = 0; i < n && start + i < b.getNumSamples(); ++i)
            data[(size_t) i] = b.getSample (channel, start + i) * (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) n));
        juce::dsp::FFT fft (order);
        fft.performFrequencyOnlyForwardTransform (data.data());
        data.resize ((size_t) n / 2);
        return data;
    }

    double centroidOf (const std::vector<float>& mags, double sr)
    {
        double num = 0, den = 0;
        const double binHz = sr / (2.0 * (double) mags.size());
        for (size_t k = 1; k < mags.size(); ++k) { num += k * binHz * mags[k]; den += mags[k]; }
        return den > 0 ? num / den : 0.0;
    }

    float pitchAt (const juce::AudioBuffer<float>& b, double sr, double from, int channel = 0)
    {
        const int n = (int) (0.1 * sr);
        if ((int) (from * sr) + n > b.getNumSamples()) return 0.0f;
        return imp::PitchDetect::detect (b.getReadPointer (channel, (int) (from * sr)), n, sr, 60.0f, 2000.0f);
    }

    bool finiteAndSane (const juce::AudioBuffer<float>& b, float maxPeak)
    {
        for (int c = 0; c < b.getNumChannels(); ++c)
            for (int i = 0; i < b.getNumSamples(); ++i)
                if (! std::isfinite (b.getSample (c, i)) || std::abs (b.getSample (c, i)) > maxPeak) return false;
        return true;
    }

    void testSynths (te::Engine& engine)
    {
        std::cout << "Wavetable e granular" << std::endl;
        auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("imp-synth-tests");
        tmp.deleteRecursively();
        tmp.createDirectory();

        // Tables: every built-in exists, band limits never pass Nyquist, frame 0 of Básico is a sine
        for (auto& info : imp::Wavetables::getBuiltIn())
        {
            auto t = imp::Wavetables::get (info.id);
            check (t != nullptr && t->getNumFrames() == 32, "tabela " + info.id);
        }
        bool limits = true;
        for (double c = 1.0e-4; c < 0.49; c *= 1.05)
        {
            const int l = imp::Wavetable::levelFor (c);
            if (l < imp::Wavetable::levels - 1 && (1024 >> l) * c >= 0.5) limits = false;
            if (l > 0 && (1024 >> (l - 1)) * c < 0.5 * 0.45) limits = false;   // not needlessly dull
        }
        check (limits, "cada oitava guarda os harmonicos que cabem abaixo de Nyquist");
        if (auto basic = imp::Wavetables::get ("basico"))
        {
            float err = 0.0f;
            for (int i = 0; i < imp::Wavetable::size; ++i)
                err = std::max (err, std::abs (basic->getFrame (0, 0)[i] - (float) std::sin (juce::MathConstants<double>::twoPi * i / imp::Wavetable::size)));
            check (err < 1.0e-3f, "Basico comeca num seno (erro " + juce::String (err, 5) + ")");
        }

        // A wavetable WAV: 4 frames of 2048 samples
        {
            auto f = tmp.getChildFile ("tabela.wav");
            writeWav (f, 4 * 2048 / 44100.0, [] (double t)
            {
                const int i = (int) std::llround (t * 44100.0), frame = i / 2048;
                const double ph = (i % 2048) / 2048.0;
                return (float) (frame == 0 ? std::sin (juce::MathConstants<double>::twoPi * ph) : 2.0 * ph - 1.0) * 0.8f;
            });
            juce::String why;
            auto t = imp::Wavetable::fromFile (f, &why);
            check (t != nullptr && t->getNumFrames() == 4, "wavetable de arquivo com 4 quadros " + why);
            auto single = tmp.getChildFile ("ciclo.wav");
            writeWav (single, 600 / 44100.0, [] (double t) { return (float) std::sin (juce::MathConstants<double>::twoPi * t * 44100.0 / 600.0); });
            auto one = imp::Wavetable::fromFile (single);
            check (one != nullptr && one->getNumFrames() == 1 && std::abs (one->getFrame (0, 0)[512] - 1.0f) < 0.01f, "um ciclo de qualquer tamanho vira tabela");
        }

        imp::Project p (engine);
        auto render = [&] (juce::AudioBuffer<float>& b) { double sr = 0; p.getEdit().getTransport().stop (false, true); imp::Export::renderToBuffer (p, false, false, b, sr); return sr; };
        auto fresh = [&] (std::function<te::AudioTrack*()> make, std::initializer_list<std::array<double, 3>> notes)   // pitch, start beat, length
        {
            p.createNew (false);
            p.setBpm (120.0);
            auto t = make();
            if (t != nullptr)
                if (auto c = p.addMidiClip (*t, te::BeatPosition(), te::BeatDuration::fromBeats (8.0)))
                    for (auto& n : notes)
                        c->getSequence().addNote ((int) n[0], te::BeatPosition::fromBeats (n[1]), te::BeatDuration::fromBeats (n[2]), 100, 0, nullptr);
            return t;
        };
        auto wavetableOf = [] (te::AudioTrack* t) { return t != nullptr ? t->pluginList.findFirstPluginOfType<imp::WavetableSynth>() : nullptr; };
        auto granularOf = [] (te::AudioTrack* t) { return t != nullptr ? t->pluginList.findFirstPluginOfType<imp::GranularSynth>() : nullptr; };

        // Pitch and timbre: a sine is A4, the saw further along the table is brighter
        juce::AudioBuffer<float> sine, saw;
        double sr = 44100.0;
        {
            auto t = fresh ([&] { return p.addWavetableTrack (0); }, { { 69, 0, 2 } });
            auto w = wavetableOf (t);
            check (w != nullptr, "faixa com o Wavetable");
            if (w != nullptr)
            {
                w->set ("posA", 0.0f);
                sr = render (sine);
                const float hz = pitchAt (sine, sr, 0.3);
                check (std::abs (hz - 440.0f) < 2.0f, "Wavetable afinado: A4 = " + juce::String (hz, 1) + " Hz");
                check (sine.getRMSLevel (0, (int) (0.2 * sr), (int) (0.5 * sr)) > 0.05f, "Wavetable soa");
                w->set ("posA", 0.66f);
                render (saw);
                const double cSine = centroidOf (spectrumOf (sine, sr, 0.2), sr), cSaw = centroidOf (spectrumOf (saw, sr, 0.2), sr);
                check (cSaw > cSine * 3.0, "andar na tabela muda o timbre (centroide " + juce::String (cSine, 0) + " -> " + juce::String (cSaw, 0) + " Hz)");
                check (std::abs (pitchAt (saw, sr, 0.3) - 440.0f) < 3.0f, "a serra continua em A4");
                const float diff = [&] { float d = 0; for (int i = 0; i < saw.getNumSamples(); ++i) d = std::max (d, std::abs (saw.getSample (0, i) - saw.getSample (1, i))); return d; }();
                check (diff < 1.0e-4f, "uma voz so: mono no centro");
            }
        }

        // No aliasing: C8 saw only has energy at its harmonics
        {
            auto t = fresh ([&] { return p.addWavetableTrack (0); }, { { 108, 0, 2 } });
            if (auto w = wavetableOf (t))
            {
                juce::AudioBuffer<float> b;
                sr = render (b);
                auto mags = spectrumOf (b, sr, 0.5);   // after the decay: a steady note
                const double f0 = 440.0 * std::pow (2.0, (108 - 69) / 12.0), binHz = sr / (2.0 * mags.size());
                double inside = 0, outside = 0;
                for (size_t k = 1; k < mags.size(); ++k)
                {
                    const double hz = k * binHz, nearest = std::round (hz / f0) * f0;
                    const double e = (double) mags[k] * mags[k];
                    (std::abs (hz - nearest) < 12 * binHz && nearest > 0 ? inside : outside) += e;   // the window's skirt counts as the harmonic
                }
                const double db = 10.0 * std::log10 (outside / std::max (1.0e-12, inside));
                check (db < -50.0, "serra em C8 sem aliasing (" + juce::String (db, 1) + " dB fora dos harmonicos)");
            }
        }

        // Unison opens the stereo; the filter darkens; mono glides to the last note
        {
            auto t = fresh ([&] { return p.addWavetableTrack (0); }, { { 57, 0, 2 } });
            if (auto w = wavetableOf (t))
            {
                w->set ("unison", 7); w->set ("detune", 0.5f); w->set ("width", 1.0f);
                juce::AudioBuffer<float> b;
                sr = render (b);
                double lr = 0, ll = 0, rr = 0;
                for (int i = (int) (0.2 * sr); i < (int) (0.8 * sr); ++i)
                {
                    lr += b.getSample (0, i) * b.getSample (1, i); ll += b.getSample (0, i) * b.getSample (0, i); rr += b.getSample (1, i) * b.getSample (1, i);
                }
                const double corr = lr / std::sqrt (ll * rr + 1e-12);
                check (corr < 0.9, "unissono abre o estereo (correlacao " + juce::String (corr, 2) + ")");

                w->set ("unison", 1);
                juce::AudioBuffer<float> open, closed;
                render (open);
                w->set ("cutoff", 400.0f);
                render (closed);
                const double cOpen = centroidOf (spectrumOf (open, sr, 0.2), sr), cClosed = centroidOf (spectrumOf (closed, sr, 0.2), sr);
                check (cClosed < cOpen * 0.5, "filtro fecha o som (" + juce::String (cOpen, 0) + " -> " + juce::String (cClosed, 0) + " Hz)");
                w->filterType = (int) imp::WavetableSynth::FilterType::highpass;
                juce::AudioBuffer<float> high;
                render (high);
                check (centroidOf (spectrumOf (high, sr, 0.2), sr) > cOpen, "passa-alta deixa so o brilho");
            }

            t = fresh ([&] { return p.addWavetableTrack (0); }, { { 57, 0, 1.5 }, { 69, 1, 1.5 } });
            if (auto w = wavetableOf (t))
            {
                w->set ("posA", 0.0f);
                w->voiceMode = 1;
                w->set ("glide", 80.0f);
                juce::AudioBuffer<float> b;
                sr = render (b);
                const float before = pitchAt (b, sr, 0.3), after = pitchAt (b, sr, 0.8);
                check (std::abs (before - 220.0f) < 2.0f && std::abs (after - 440.0f) < 3.0f,
                       "mono com glide: " + juce::String (before, 1) + " -> " + juce::String (after, 1) + " Hz");
            }
        }

        // Every preset plays a chord, sanely, and the state survives saving
        {
            const auto names = imp::WavetableSynth::getPresetNames();
            juce::StringArray bad;
            for (int i = 0; i < names.size(); ++i)
            {
                fresh ([&] { return p.addWavetableTrack (i); }, { { 48, 0, 3 }, { 60, 0, 3 }, { 64, 0, 3 }, { 67, 0, 3 } });
                juce::AudioBuffer<float> b;
                sr = render (b);
                if (! finiteAndSane (b, 2.0f) || b.getRMSLevel (0, 0, (int) (2.0 * sr)) < 0.01f) bad.add (names[i]);
            }
            check (names.size() == 9 && bad.isEmpty(), "presets do Wavetable tocam: " + bad.joinIntoString (", "));

            auto t = fresh ([&] { return p.addWavetableTrack (2); }, {});
            if (auto w = wavetableOf (t))
            {
                w->tableB = "fm";
                w->set ("posB", 0.4f);
                auto f = tmp.getChildFile ("wavetable.impdaw");
                check (p.saveAs (f).wasOk(), "salvar com o Wavetable");
                imp::Project q (engine);
                check (q.load (f).wasOk(), "abrir com o Wavetable");
                auto w2 = q.getTracks().isEmpty() ? nullptr : q.getTracks()[0]->pluginList.findFirstPluginOfType<imp::WavetableSynth>();
                check (w2 != nullptr && w2->tableA.get() == "vogais" && w2->tableB.get() == "fm" && std::abs (w2->posBParam->getCurrentValue() - 0.4f) < 1.0e-4f
                       && std::abs (w2->lfoAmountParam->getCurrentValue() - 0.8f) < 1.0e-4f && w2->getTable (1) != nullptr && w2->getTable (1)->name.startsWith ("FM"),
                       "Wavetable reabre com tabelas e botoes");
            }
        }

        // Granular: a sound in two halves (330 Hz, then 660 Hz)
        auto halves = tmp.getChildFile ("metades.wav");
        writeWav (halves, 2.0, [] (double t) { return (float) (0.5 * std::sin (juce::MathConstants<double>::twoPi * (t < 1.0 ? 330.0 : 660.0) * t)); });
        {
            auto t = fresh ([&] { return p.addGranularTrack (0); }, { { 64, 0, 2 } });   // E4 = 329.6 Hz plays the sound at its pitch
            auto g = granularOf (t);
            check (g != nullptr && g->getSoundName() == "Coral", "Granular comeca com o coral do Imp");
            if (g != nullptr)
            {
                check (g->loadSound (halves, 64), "Granular carrega um arquivo");
                g->set ("spray", 0.0f); g->set ("attack", 5.0f); g->set ("size", 80.0f); g->set ("density", 40.0f);
                g->set ("position", 0.25f);
                juce::AudioBuffer<float> b;
                sr = render (b);
                const float first = pitchAt (b, sr, 0.4);
                check (std::abs (first - 330.0f) < 4.0f, "posicao no comeco: " + juce::String (first, 1) + " Hz");
                const float rms = b.getRMSLevel (0, (int) (0.3 * sr), (int) (0.5 * sr));
                check (rms > 0.5f * 0.707f * 0.3f && rms < 0.5f * 0.707f * 2.5f, "a nuvem tem o volume do som (rms " + juce::String (rms, 3) + ")");
                g->set ("position", 0.75f);
                render (b);
                const float second = pitchAt (b, sr, 0.4);
                check (std::abs (second - 660.0f) < 6.0f, "posicao no fim: " + juce::String (second, 1) + " Hz");

                // A key an octave up plays the cloud an octave up
                if (auto c = dynamic_cast<te::MidiClip*> (t->getClips().getFirst()))
                {
                    c->getSequence().clear (nullptr);
                    c->getSequence().addNote (76, {}, te::BeatDuration::fromBeats (2.0), 100, 0, nullptr);
                }
                render (b);
                const float octave = pitchAt (b, sr, 0.4);
                check (std::abs (octave - 1320.0f) < 12.0f, "uma oitava acima: " + juce::String (octave, 1) + " Hz");

                // Scan at 1x walks through the sound in real time
                if (auto c = dynamic_cast<te::MidiClip*> (t->getClips().getFirst()))
                {
                    c->getSequence().clear (nullptr);
                    c->getSequence().addNote (64, {}, te::BeatDuration::fromBeats (3.6), 100, 0, nullptr);
                }
                g->set ("position", 0.0f);
                g->set ("scan", 1.0f);
                render (b);
                const float early = pitchAt (b, sr, 0.3), late = pitchAt (b, sr, 1.4);
                check (std::abs (early - 330.0f) < 5.0f && std::abs (late - 660.0f) < 8.0f,
                       "andar percorre o som: " + juce::String (early, 1) + " -> " + juce::String (late, 1) + " Hz");

                auto f = tmp.getChildFile ("granular.impdaw");
                check (p.saveAs (f).wasOk(), "salvar com o Granular");
                imp::Project q (engine);
                check (q.load (f).wasOk(), "abrir com o Granular");
                auto g2 = q.getTracks().isEmpty() ? nullptr : q.getTracks()[0]->pluginList.findFirstPluginOfType<imp::GranularSynth>();
                check (g2 != nullptr && g2->hasSound() && g2->getSoundName() == "metades" && g2->rootNote.get() == 64
                       && std::abs (g2->scanParam->getCurrentValue() - 1.0f) < 1.0e-4f, "Granular reabre com o som e os botoes");
            }
        }
        {
            const auto names = imp::GranularSynth::getPresetNames();
            juce::StringArray bad;
            for (int i = 0; i < names.size(); ++i)
            {
                fresh ([&] { return p.addGranularTrack (i); }, { { 60, 0, 4 }, { 67, 0, 4 } });
                juce::AudioBuffer<float> b;
                sr = render (b);
                if (! finiteAndSane (b, 2.0f) || b.getRMSLevel (0, 0, (int) (2.0 * sr)) < 0.005f) bad.add (names[i]);
            }
            check (names.size() == 6 && bad.isEmpty(), "presets do Granular tocam: " + bad.joinIntoString (", "));
        }
        tmp.deleteRecursively();
    }

    void testLink (te::Engine& engine)
    {
        std::cout << "Ableton Link" << std::endl;
        imp::Project a (engine), b (engine);
        a.createNew (false);
        b.createNew (false);
        a.setBpm (120.0);
        b.setBpm (90.0);
        imp::LinkSync linkA (a), linkB (b);
        check (! linkA.isEnabled() && linkA.getNumPeers() == 0, "Link comeca desligado");

        auto pump = [] (std::function<bool()> done, int ms)
        {
            for (int waited = 0; waited < ms && ! done(); waited += 50)
                juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
            return done();
        };

        linkA.setEnabled (true);
        linkB.setEnabled (true);
        check (linkA.isEnabled() && a.getEdit().getAbletonLink().isEnabled(), "Link liga");
        if (! pump ([&] { return linkA.getNumPeers() >= 1 && linkB.getNumPeers() >= 1; }, 10000))
        {
            std::cout << "  (sem rede para o Link aqui: so ligar e desligar testado)" << std::endl;
        }
        else
        {
            check (true, "dois Imps se acham pelo Link");
            // The one that joined adopts the session tempo; then any change goes to both
            pump ([&] { return std::abs (a.getBpm() - b.getBpm()) < 0.01; }, 3000);
            check (std::abs (a.getBpm() - b.getBpm()) < 0.01, "entrar na sessao pega o andamento dela (" + juce::String (a.getBpm()) + " / " + juce::String (b.getBpm()) + ")");
            linkA.setBpm (97.0);
            check (pump ([&] { return std::abs (b.getBpm() - 97.0) < 0.01; }, 3000), "mudar o andamento num muda no outro (" + juce::String (b.getBpm()) + ")");
            linkB.setBpm (133.0);
            check (pump ([&] { return std::abs (a.getBpm() - 133.0) < 0.01; }, 3000), "e no outro sentido (" + juce::String (a.getBpm()) + ")");
            check (linkA.getSessionTempo().has_value() && std::abs (*linkA.getSessionTempo() - 133.0) < 0.01, "andamento da sessao");

            // A new project keeps Link on and stays in the session
            b.onEditAboutToChange = [&] { linkB.editAboutToChange(); };
            b.onEditChanged = [&] { linkB.editChanged(); };
            b.createNew (false);
            b.onEditAboutToChange = nullptr;
            b.onEditChanged = nullptr;
            check (linkB.isEnabled() && b.getEdit().getAbletonLink().isEnabled(), "Link continua ligado num projeto novo");
            // (and the others keep theirs, even when they are the only other peer)
            const bool joined = pump ([&] { return std::abs (b.getBpm() - 133.0) < 0.01; }, 6000);
            pump ([] { return false; }, 1000);
            check (joined && std::abs (a.getBpm() - 133.0) < 0.01, "projeto novo entra no andamento da sessao (" + juce::String (b.getBpm()) + ", A " + juce::String (a.getBpm())
                   + ", pares " + juce::String (linkB.getNumPeers()) + "/" + juce::String (linkA.getNumPeers())
                   + ", sessao " + juce::String (linkB.getSessionTempo().value_or (0)) + "/" + juce::String (linkA.getSessionTempo().value_or (0)) + ")");
        }

        // Other Link apps on this computer count as peers too: B leaving takes one away
        const int peersWithB = (int) linkA.getNumPeers();
        linkB.setEnabled (false);
        check (pump ([&] { return (int) linkA.getNumPeers() < std::max (1, peersWithB); }, 5000), "desligar sai da sessao");
        linkA.setBpm (101.0);
        check (std::abs (a.getBpm() - 101.0) < 0.01 && std::abs (b.getBpm() - 101.0) > 0.01, "desligado, o andamento e so seu");

        // The choice is remembered
        auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("imp-link-test.xml");
        linkA.settingsFile = f;
        linkA.setStartStopSync (false);
        auto xml = juce::parseXML (f);
        check (xml != nullptr && xml->getBoolAttribute ("enabled") && ! xml->getBoolAttribute ("startStop", true), "Link lembra a escolha");
        imp::LinkSync linkC (a);
        linkC.load (f);
        check (linkC.isEnabled() && ! linkC.isStartStopSync(), "Link volta ligado ao abrir o Imp");
        linkC.setEnabled (false);
        linkA.setEnabled (false);
        f.deleteFile();
    }

    void testPadControllers (te::Engine& engine)
    {
        std::cout << "Launchpad e Push" << std::endl;
        using PC = imp::PadController;
        check (PC::detect ("LPX MIDI") == PC::Model::launchpadX && PC::detect ("Launchpad X LPX MIDI In") == PC::Model::launchpadX
               && ! PC::detect ("LPX DAW").has_value() && ! PC::detect ("Launchpad X LPX DAW Out").has_value(), "acha o Launchpad X pela porta MIDI");
        check (PC::detect ("LPMiniMK3 MIDI") == PC::Model::launchpadMiniMk3 && PC::detect ("Launchpad Pro MK3 LPProMK3 MIDI") == PC::Model::launchpadProMk3,
               "acha o Mini MK3 e o Pro MK3");
        check (PC::detect ("Ableton Push 2 User Port") == PC::Model::push2 && ! PC::detect ("Ableton Push 2 Live Port").has_value()
               && PC::detect ("Ableton Push 3") == PC::Model::push3, "acha o Push pela porta do usuario");
        check (! PC::detect ("Arturia KeyStep").has_value() && ! PC::detect ("Teclado do Imp").has_value(), "teclados comuns continuam tocando as faixas");

        imp::Project p (engine);
        p.createNew (false);
        p.addInstrumentTrack ("Teclas");
        p.addDrumTrack ("Bateria");
        imp::Session::ensureSlots (p.getEdit());
        auto tracks = p.getTracks();
        juce::Array<te::AudioTrack*> columns;
        for (auto t : tracks) if (imp::getTrackKind (*t) != imp::TrackKind::returnBus) columns.add (t);
        check (columns.size() >= 2, "projeto com duas faixas");
        if (columns.size() < 2) return;
        auto c00 = imp::Session::createClip (p, *columns[0], 0);
        auto c12 = imp::Session::createClip (p, *columns[1], 2);
        check (c00 != nullptr && c12 != nullptr, "clipes na Session View");

        std::vector<juce::MidiMessage> sent;
        auto sysexHas = [] (const juce::MidiMessage& m, std::vector<int> bytes)
        {
            if (! m.isSysEx()) return false;
            auto d = m.getSysExData();
            const int n = m.getSysExDataSize();
            for (int i = 0; i + (int) bytes.size() <= n; ++i)
                if (std::equal (bytes.begin(), bytes.end(), d + i, [] (int a, juce::uint8 b) { return a == (int) b; })) return true;
            return false;
        };

        // Launchpad X: programmer mode, then the lights
        {
            PC pad (PC::Model::launchpadX, p, [&] (const juce::MidiMessage& m) { sent.push_back (m); });
            check (pad.padNote (0, 0) == 81 && pad.padNote (7, 7) == 18 && pad.padNote (1, 2) == 62 && pad.sceneButton (0) == 89 && pad.sceneButton (7) == 19,
                   "grade do Launchpad (81 no canto de cima)");
            check (pad.padFromNote (62) == std::make_pair (1, 2) && ! pad.padFromNote (19).has_value() && ! pad.padFromNote (91).has_value(), "nota para pad");
            pad.start();
            check (! sent.empty() && sysexHas (sent[0], { 0x00, 0x20, 0x29, 0x02, 0x0C, 0x0E, 0x01 }), "liga o modo programador");
            auto colour = columns[0]->getColour();
            bool lit = false, otherOff = false;
            for (auto& m : sent)
            {
                lit = lit || sysexHas (m, { 0x03, 0x03, 81, colour.getRed() >> 1, colour.getGreen() >> 1, colour.getBlue() >> 1 });
                otherOff = otherOff || sysexHas (m, { 0x03, 0x00, 71, 0 });
            }
            check (lit, "pad do clipe acende na cor da faixa");
            check (otherOff, "slot vazio fica apagado");
            check (pad.getPadLight (0, 0) == PC::Light::colour && pad.getPadLight (1, 2) == PC::Light::colour && pad.getPadLight (1, 0) == PC::Light::off,
                   "luzes certas para cada slot");

            sent.clear();
            pad.refresh();
            check (sent.empty(), "nada muda, nada e enviado");

            // Press the clip: it waits for the bar (or plays)
            check (pad.handleIncoming (juce::MidiMessage::noteOn (1, 81, (juce::uint8) 100)), "apertar o pad");
            const auto light = pad.getPadLight (0, 0);
            check (light == PC::Light::queued || light == PC::Light::playing, "o clipe foi lancado");
            bool animated = false;
            for (auto& m : sent) animated = animated || sysexHas (m, { 0x03, 0x01, 81 }) || sysexHas (m, { 0x03, 0x02, 81 });
            check (animated, "o pad pisca enquanto espera e pulsa tocando");

            // Arrows move the window
            pad.handleIncoming (juce::MidiMessage::controllerEvent (1, 94, 127));
            check (pad.getTrackOffset() == 1 && pad.getPadLight (0, 2) == PC::Light::colour, "seta para a direita anda uma faixa");
            pad.handleIncoming (juce::MidiMessage::controllerEvent (1, 93, 127));
            pad.handleIncoming (juce::MidiMessage::controllerEvent (1, 92, 127));
            check (pad.getTrackOffset() == 0 && pad.getSceneOffset() == 1, "setas para a esquerda e para baixo");
            pad.handleIncoming (juce::MidiMessage::controllerEvent (1, 91, 127));

            // A scene button launches the scene
            imp::Session::stopAll (p.getEdit());
            check (pad.handleIncoming (juce::MidiMessage::controllerEvent (1, 79, 127)), "botao de cena");
            const auto l12 = pad.getPadLight (1, 2);
            check (pad.getPadLight (1, 1) == PC::Light::off && pad.handleIncoming (juce::MidiMessage::controllerEvent (1, 69, 127))
                   && (pad.getPadLight (1, 2) == PC::Light::queued || pad.getPadLight (1, 2) == PC::Light::playing), "cena 3 lanca o clipe dela (" + juce::String ((int) l12) + ")");

            sent.clear();
            pad.stop();
            bool exitMode = false;
            for (auto& m : sent) exitMode = exitMode || sysexHas (m, { 0x00, 0x20, 0x29, 0x02, 0x0C, 0x0E, 0x00 });
            check (exitMode, "devolve o Launchpad ao modo normal");
        }

        // Push 2: user mode, own palette, notes 36..99
        imp::Session::stopAll (p.getEdit());
        sent.clear();
        {
            PC pad (PC::Model::push2, p, [&] (const juce::MidiMessage& m) { sent.push_back (m); });
            check (pad.padNote (0, 0) == 92 && pad.padNote (0, 7) == 36 && pad.padNote (7, 0) == 99 && pad.sceneButton (0) == 43, "grade do Push (36 embaixo a esquerda)");
            pad.start();
            check (! sent.empty() && sysexHas (sent[0], { 0x00, 0x21, 0x1D, 0x01, 0x01, 0x0A, 0x01 }), "liga o modo usuario");
            bool palette = false, padLit = false;
            for (auto& m : sent)
            {
                palette = palette || sysexHas (m, { 0x00, 0x21, 0x1D, 0x01, 0x01, 0x05 });
                padLit = padLit || (m.isNoteOn() && m.getNoteNumber() == 92 && m.getVelocity() > 0 && m.getChannel() == 1);
            }
            check (palette && padLit, "programa a paleta e acende o pad do clipe");
            check (pad.handleIncoming (juce::MidiMessage::noteOn (1, 92, (juce::uint8) 90))
                   && (pad.getPadLight (0, 0) == PC::Light::queued || pad.getPadLight (0, 0) == PC::Light::playing), "pad do Push lanca o clipe");
            pad.handleIncoming (juce::MidiMessage::controllerEvent (1, 29, 127));
            check (! imp::Session::isAnyTrackInSession (p.getEdit()) || pad.getPadLight (0, 0) == PC::Light::stopping, "Stop Clip para tudo");
        }
    }

    /** Piano roll tools: the song scale (steps, folding, key detection), notes of other
        tracks shown as ghosts, and MPE expression per note played by Imp's synths. */
    void testPianoRollTools (te::Engine& engine)
    {
        std::cout << "Piano roll: escala, notas fantasmas e MPE" << std::endl;
        namespace S = imp::Scales;
        namespace NE = imp::NoteExpression;
        const S::Scale cMajor { 0, 1 }, aMinor { 9, 2 }, dDorian { 2, 6 };

        check (S::contains (cMajor, 64) && ! S::contains (cMajor, 61) && S::contains ({}, 61), "C maior tem E e nao tem C#; sem escala tem tudo");
        check (S::snap (cMajor, 61) == 60 && S::snap (cMajor, 66) == 65 && S::snap ({}, 61) == 61, "nota fora vai para a mais perto da escala");
        check (S::step (cMajor, 60, 1) == 62 && S::step (cMajor, 64, 1) == 65 && S::step (cMajor, 60, -1) == 59 && S::step (cMajor, 60, 7) == 72,
               "setas andam pelos graus da escala (7 graus = oitava)");
        check (S::step (cMajor, 61, 1) == 62 && S::step (cMajor, 61, -1) == 60 && S::step ({}, 60, 1) == 61, "fora da escala anda para a vizinha; sem escala, semitom");
        const auto rows = S::getRows (cMajor, true);
        check (rows.size() == 75 && rows.front() == 127 && rows.back() == 0, "dobrar na escala: 75 linhas de C maior (" + juce::String ((int) rows.size()) + ")");
        check (S::getRows (cMajor, false).size() == 128, "sem dobrar: as 128 notas");
        check (S::contains (dDorian, 71) && ! S::contains (dDorian, 70) && S::isRoot (dDorian, 62), "D dorica: B natural, raiz D");
        check (S::describe (aMinor) == "A menor" && S::describe ({}) == "Sem escala", "nome da escala: " + S::describe (aMinor));
        check (imp::PitchDetect::getScaleNames().size() == 12, "12 escalas (6 novas: modos e menores)");

        {
            juce::Array<int> pitches { 60, 62, 64, 65, 67, 69, 71, 72, 60, 64, 67, 67, 65, 64, 62, 60 };
            juce::Array<double> w;
            for (int i = 0; i < pitches.size(); ++i) w.add (i == 0 || i == pitches.size() - 1 ? 2.0 : 1.0);
            const auto found = S::detect (pitches, w);
            check (found == cMajor, "descobre C maior pela melodia (" + S::describe (found) + ")");
            juce::Array<int> minor { 57, 60, 64, 57, 64, 68, 69, 71, 72, 69, 64, 57, 62, 65, 69, 57 };
            juce::Array<double> wm;
            for (int i = 0; i < minor.size(); ++i) wm.add (minor[i] % 12 == 9 ? 2.0 : 1.0);
            const auto foundMinor = S::detect (minor, wm);
            check (foundMinor == aMinor, "descobre A menor (" + S::describe (foundMinor) + ")");
            check (! S::detect (juce::Array<int> { 60, 62 }, {}).isOn(), "poucas notas: nao chuta");
        }

        imp::Project p (engine);
        p.createNew (false);
        p.setBpm (120.0);
        auto& edit = p.getEdit();
        auto& um = edit.getUndoManager();
        um.beginNewTransaction();
        S::set (edit, aMinor, &um);
        check (S::get (edit) == aMinor, "escala guardada no projeto");
        um.beginNewTransaction();
        um.undo();
        check (! S::get (edit).isOn(), "desfazer volta a escala");
        S::set (edit, cMajor, nullptr);

        auto a = p.addInstrumentTrack ("A");
        auto b = p.addInstrumentTrack ("B");
        auto clipA = p.addMidiClip (*a, te::BeatPosition::fromBeats (4.0), te::BeatDuration::fromBeats (8.0));
        auto clipB = p.addMidiClip (*b, te::BeatPosition(), te::BeatDuration::fromBeats (16.0));
        check (clipA != nullptr && clipB != nullptr, "dois clipes MIDI");
        if (clipA != nullptr && clipB != nullptr)
        {
            for (auto n : { 61, 63, 64 })
                clipA->getSequence().addNote (n, te::BeatPosition::fromBeats ((n - 61) * 0.5), te::BeatDuration::fromBeats (0.5), 100, 0, nullptr);
            const int moved = S::conform (*clipA, cMajor, nullptr);
            juce::Array<int> after;
            for (auto n : clipA->getSequence().getNotes()) after.add (n->getNoteNumber());
            after.sort();
            check (moved == 2 && after == juce::Array<int> { 60, 62, 64 }, "mover para a escala: C# e D# viram C e D");

            clipB->getSequence().addNote (72, te::BeatPosition::fromBeats (6.0), te::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
            clipB->getSequence().addNote (74, te::BeatPosition::fromBeats (14.0), te::BeatDuration::fromBeats (1.0), 100, 0, nullptr);

            // Ghosts of A seen from B: A starts at beat 4, so its note at 0 is at 4 in B
            auto ghostsInB = imp::MidiEdit::getGhostNotes (*clipB, {}, 16.0);
            bool found = false;
            for (auto& g : ghostsInB) found = found || (g.pitch == 60 && std::abs (g.start - 4.0) < 1.0e-6 && g.track == a->itemID);
            check (found && ghostsInB.size() == 3, "notas fantasmas da faixa A no lugar certo (" + juce::String ((int) ghostsInB.size()) + ")");
            // Seen from A: only B's notes while A plays (beats 4-12)
            auto ghostsInA = imp::MidiEdit::getGhostNotes (*clipA, {}, 8.0);
            check (ghostsInA.size() == 1 && ghostsInA[0].pitch == 72 && std::abs (ghostsInA[0].start - 2.0) < 1.0e-6,
                   "so as notas de B que tocam junto com A");
            check (imp::MidiEdit::getGhostNotes (*clipB, { b->itemID }, 16.0).empty() && imp::MidiEdit::getGhostNotes (*clipB, { a->itemID }, 16.0).size() == 3,
                   "escolher de quais faixas");
            check (imp::MidiEdit::getGhostSourceTracks (*clipB).size() == 1, "lista de faixas com notas");
        }

        // Session: the same scene, looped
        imp::Session::ensureSlots (edit);
        auto slotA = dynamic_cast<te::MidiClip*> (imp::Session::createClip (p, *a, 0));
        auto slotB = dynamic_cast<te::MidiClip*> (imp::Session::createClip (p, *b, 0));
        check (slotA != nullptr && slotB != nullptr, "clipes na cena 1");
        if (slotA != nullptr && slotB != nullptr)
        {
            slotA->setLoopRangeBeats ({ te::BeatPosition(), te::BeatPosition::fromBeats (4.0) });
            slotA->getSequence().addNote (50, te::BeatPosition::fromBeats (1.0), te::BeatDuration::fromBeats (0.5), 100, 0, nullptr);
            auto gs = imp::MidiEdit::getGhostNotes (*slotB, {}, 8.0);
            check (gs.size() == 2 && std::abs (gs[0].start - 1.0) < 1.0e-6 && std::abs (gs[1].start - 5.0) < 1.0e-6,
                   "Session: notas da mesma cena repetem no loop (" + juce::String ((int) gs.size()) + ")");
        }

        // A song template: the piano sees the bass
        imp::Templates::create (p, imp::Templates::Kind::song, 0);
        {
            te::MidiClip* piano = nullptr;
            te::AudioTrack* bass = nullptr;
            for (auto t : te::getAudioTracks (p.getEdit()))
                for (auto c : t->getClips())
                    if (auto mc = dynamic_cast<te::MidiClip*> (c))
                    {
                        if (t->getName() == "Piano" && piano == nullptr) piano = mc;
                        if (t->getName() == "Baixo") bass = t;
                    }
            check (piano != nullptr && bass != nullptr, "modelo Pop tem piano e baixo");
            if (piano != nullptr && bass != nullptr)
            {
                const auto gs = imp::MidiEdit::getGhostNotes (*piano, {}, piano->getLengthInBeats().inBeats() + piano->getOffsetInBeats().inBeats());
                int fromBass = 0;
                for (auto& g : gs) fromBass += g.track == bass->itemID ? 1 : 0;
                check (fromBass > 0, "no modelo Pop o piano mostra as notas do baixo (" + juce::String (fromBass) + ")");
            }
        }

        // MPE expression on a note
        p.createNew (false);
        p.setBpm (120.0);
        auto w = p.addWavetableTrack (0);
        auto synth = w != nullptr ? w->pluginList.findFirstPluginOfType<imp::WavetableSynth>() : nullptr;
        auto clip = w != nullptr ? p.addMidiClip (*w, te::BeatPosition(), te::BeatDuration::fromBeats (8.0)) : nullptr;
        check (synth != nullptr && clip != nullptr, "faixa Wavetable com clipe");
        if (synth == nullptr || clip == nullptr) return;
        auto& eum = p.getEdit().getUndoManager();
        auto n = clip->getSequence().addNote (69, te::BeatPosition(), te::BeatDuration::fromBeats (2.0), 100, 0, nullptr);
        eum.beginNewTransaction();
        NE::drawLine (*clip, *n, NE::Type::pitch, 1.0, 0.0f, 2.0, 12.0f, 1.0 / 64.0, &eum);
        check (std::abs (NE::getValueAt (*n, NE::Type::pitch, 0.5)) < 1.0e-4f
                 && std::abs (NE::getValueAt (*n, NE::Type::pitch, 1.5) - 6.0f) < 0.3f
                 && std::abs (NE::getValueAt (*n, NE::Type::pitch, 2.0) - 12.0f) < 1.0e-3f,
               "linha de pitch numa nota: 0 -> 12 semitons");
        check (NE::hasExpression (*n, NE::Type::pitch) && ! NE::hasExpression (*n, NE::Type::pressure), "so o pitch tem expressao");
        NE::erase (*clip, *n, NE::Type::pitch, 1.6, 2.0, &eum);
        check (NE::getValueAt (*n, NE::Type::pitch, 1.99) < 7.5f, "apagar um trecho");
        eum.beginNewTransaction();
        eum.undo();
        check (! NE::hasExpression (*n), "desfazer tira a expressao");

        {
            auto n1 = clip->getSequence().addNote (60, te::BeatPosition::fromBeats (4.0), te::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
            clip->getSequence().addNote (67, te::BeatPosition::fromBeats (5.0), te::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
            check (NE::glideToNext (*clip, *n1, 0.5, nullptr), "glide ate a proxima nota");
            check (std::abs (NE::getValueAt (*n1, NE::Type::pitch, 0.4)) < 1.0e-4f && std::abs (NE::getValueAt (*n1, NE::Type::pitch, 1.0) - 7.0f) < 1.0e-3f
                     && std::abs (NE::getValueAt (*n1, NE::Type::pitch, 0.75) - 3.5f) < 0.3f,
                   "glide: parado, depois sobe 7 semitons no fim da nota");
            NE::addVibrato (*clip, *n1, 0.5f, 3.0, 0.25, nullptr);
            float peak = 0.0f;
            for (auto& pt : NE::getPoints (*n1, NE::Type::pitch)) peak = std::max (peak, std::abs (pt.value));
            check (peak > 0.4f && peak <= 0.5001f && std::abs (NE::getValueAt (*n1, NE::Type::pitch, 0.1)) < 1.0e-4f, "vibrato de meio semitom depois de um atraso");
            clip->getSequence().removeNote (*n1, nullptr);
        }

        // MPE mode on the clip turns MPE on in the track's synths (4OSC too)
        NE::setClipMPE (*clip, true, nullptr);
        check (clip->getMPEMode() && synth->mpe.get(), "MPE no clipe liga o MPE do Wavetable");
        auto four = p.addInstrumentTrack ("4OSC");
        auto fourClip = four != nullptr ? p.addMidiClip (*four, te::BeatPosition(), te::BeatDuration::fromBeats (4.0)) : nullptr;
        if (fourClip != nullptr)
        {
            auto osc = four->pluginList.findFirstPluginOfType<te::FourOscPlugin>();
            NE::setClipMPE (*fourClip, true, nullptr);
            const bool on = osc != nullptr && (bool) osc->state[te::IDs::mpe];
            NE::setClipMPE (*fourClip, false, nullptr);
            check (on && osc != nullptr && ! (bool) osc->state[te::IDs::mpe], "e o do 4OSC (liga e desliga)");
            p.getEdit().deleteTrack (four);
        }

        // Playback: A3 stays, A4 bends an octave up on its own channel (sine table)
        auto render = [&] (juce::AudioBuffer<float>& buf) { double rate = 0; p.getEdit().getTransport().stop (false, true); imp::Export::renderToBuffer (p, false, false, buf, rate); return rate; };
        synth->set ("posA", 0.0f);
        clip->getSequence().clear (nullptr);
        auto low = clip->getSequence().addNote (57, te::BeatPosition(), te::BeatDuration::fromBeats (3.0), 100, 0, nullptr);
        auto high = clip->getSequence().addNote (69, te::BeatPosition(), te::BeatDuration::fromBeats (3.0), 100, 0, nullptr);
        juce::ignoreUnused (low);
        NE::drawLine (*clip, *high, NE::Type::pitch, 1.0, 0.0f, 1.2, 12.0f, 1.0 / 64.0, nullptr);
        NE::drawLine (*clip, *high, NE::Type::pitch, 1.2, 12.0f, 3.0, 12.0f, 1.0 / 16.0, nullptr);
        {
            juce::AudioBuffer<float> buf;
            const double rate = render (buf);
            auto energyAt = [&] (const std::vector<float>& mags, double hz)
            {
                const double binHz = rate / (2.0 * (double) mags.size());
                double e = 0;
                for (int k = (int) (hz / binHz) - 4; k <= (int) (hz / binHz) + 4; ++k)
                    if (k > 0 && k < (int) mags.size()) e += (double) mags[(size_t) k] * mags[(size_t) k];
                return e;
            };
            const auto before = spectrumOf (buf, rate, 0.05), after = spectrumOf (buf, rate, 0.75);
            const double b220 = energyAt (before, 220.0), b440 = energyAt (before, 440.0);
            const double a220 = energyAt (after, 220.0), a440 = energyAt (after, 440.0), a880 = energyAt (after, 880.0);
            check (b440 > b220 * 0.3 && b440 > 100.0 * energyAt (before, 880.0), "antes do bend: A3 e A4");
            check (a880 > a440 * 100.0 && a220 > a440 * 100.0,
                   "depois: A4 subiu uma oitava (880 Hz) e o A3 ficou (" + juce::String (10.0 * std::log10 (a880 / std::max (1.0e-12, a440)), 0) + " dB)");
        }

        // Pressure swells the level
        clip->getSequence().clear (nullptr);
        auto pressed = clip->getSequence().addNote (69, te::BeatPosition(), te::BeatDuration::fromBeats (3.0), 100, 0, nullptr);
        NE::drawLine (*clip, *pressed, NE::Type::pressure, 1.0, 0.0f, 1.05, 1.0f, 1.0 / 64.0, nullptr);
        {
            juce::AudioBuffer<float> buf;
            const double rate = render (buf);
            const float soft = buf.getRMSLevel (0, (int) (0.3 * rate), (int) (0.15 * rate));
            const float hard = buf.getRMSLevel (0, (int) (0.75 * rate), (int) (0.15 * rate));
            check (hard > soft * 1.25f, "pressao aumenta o volume (" + juce::String (juce::Decibels::gainToDecibels (hard / std::max (1.0e-6f, soft)), 1) + " dB)");
        }

        // Imp's sampled instruments bend each note too
        {
            auto organ = p.addLibraryInstrumentTrack ("orgao");
            auto oc = organ != nullptr ? p.addMidiClip (*organ, te::BeatPosition(), te::BeatDuration::fromBeats (4.0)) : nullptr;
            if (oc != nullptr)
            {
                w->setMute (true);
                auto on = oc->getSequence().addNote (57, te::BeatPosition(), te::BeatDuration::fromBeats (3.0), 100, 0, nullptr);
                NE::drawLine (*oc, *on, NE::Type::pitch, 1.0, 0.0f, 1.1, 12.0f, 1.0 / 64.0, nullptr);
                NE::drawLine (*oc, *on, NE::Type::pitch, 1.1, 12.0f, 3.0, 12.0f, 1.0 / 16.0, nullptr);
                NE::setClipMPE (*oc, true, nullptr);
                juce::AudioBuffer<float> buf;
                const double rate = render (buf);
                const float f1 = pitchAt (buf, rate, 0.25), f2 = pitchAt (buf, rate, 0.9);
                check (std::abs (f1 - 220.0f) < 4.0f && std::abs (f2 - 440.0f) < 8.0f,
                       "orgao do Imp com MPE: " + juce::String (f1, 1) + " -> " + juce::String (f2, 1) + " Hz");
                p.getEdit().deleteTrack (organ);
                w->setMute (false);
            }
        }

        // A recording from an MPE keyboard keeps each note's bend
        {
            juce::MidiMessageSequence seq;
            seq.addEvent (juce::MidiMessage::pitchWheel (2, 8192), 0.0);
            seq.addEvent (juce::MidiMessage::pitchWheel (3, 8192), 0.0);
            seq.addEvent (juce::MidiMessage::noteOn (2, 60, (juce::uint8) 100), 0.0);
            seq.addEvent (juce::MidiMessage::noteOn (3, 64, (juce::uint8) 100), 0.0);
            seq.addEvent (juce::MidiMessage::pitchWheel (2, 8192 + 4096), 0.25);   // +24 semitones of 48
            seq.addEvent (juce::MidiMessage::noteOff (2, 60), 0.5);
            seq.addEvent (juce::MidiMessage::noteOff (3, 64), 0.5);
            seq.updateMatchedPairs();
            auto rec = p.addMidiClip (*w, te::BeatPosition::fromBeats (8.0), te::BeatDuration::fromBeats (4.0));
            if (rec != nullptr)
            {
                rec->getSequence().importFromEditTimeSequenceWithNoteExpression (seq, &p.getEdit(), rec->getPosition().getStart(), nullptr);
                te::MidiNote* bent = nullptr; te::MidiNote* still = nullptr;
                for (auto note : rec->getSequence().getNotes()) (note->getNoteNumber() == 60 ? bent : still) = note;
                check (bent != nullptr && still != nullptr && std::abs (NE::getValueAt (*bent, NE::Type::pitch, 0.75) - 24.0f) < 0.05f
                         && std::abs (NE::getValueAt (*still, NE::Type::pitch, 0.75)) < 1.0e-3f,
                       "gravacao MPE: so a nota dobrada tem o bend");
            }

            // The same as a MIDI file
            juce::MidiMessageSequence track;
            for (auto e : seq)
            {
                auto m = e->message;
                m.setTimeStamp (m.getTimeStamp() * 2.0 * 960.0);   // seconds at 120 bpm -> ticks
                track.addEvent (m);
            }
            juce::MidiFile mf;
            mf.setTicksPerQuarterNote (960);
            mf.addTrack (track);
            auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("imp-mpe.mid");
            file.deleteFile();
            {
                juce::FileOutputStream out (file);
                mf.writeTo (out);
            }
            auto imported = p.importMidi (*w, file, te::BeatPosition::fromBeats (16.0));
            check (imported != nullptr && imported->getMPEMode() && imported->getSequence().getNotes().size() == 2, "arquivo MIDI MPE vira clipe MPE");
            if (imported != nullptr)
                for (auto note : imported->getSequence().getNotes())
                    if (note->getNoteNumber() == 60)
                        check (std::abs (NE::getValueAt (*note, NE::Type::pitch, 0.75) - 24.0f) < 0.05f, "com o bend da nota");
            file.deleteFile();

            // A General MIDI song with bends on two channels stays a normal clip
            juce::MidiMessageSequence gm;
            gm.addEvent (juce::MidiMessage::programChange (1, 0), 0.0);
            gm.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0.0);
            gm.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 0.0);
            gm.addEvent (juce::MidiMessage::noteOn (2, 40, (juce::uint8) 100), 0.0);
            gm.addEvent (juce::MidiMessage::pitchWheel (1, 12000), 480.0);
            gm.addEvent (juce::MidiMessage::pitchWheel (2, 12000), 480.0);
            gm.addEvent (juce::MidiMessage::noteOff (1, 60), 960.0);
            gm.addEvent (juce::MidiMessage::noteOff (1, 64), 960.0);
            gm.addEvent (juce::MidiMessage::noteOff (2, 40), 960.0);
            juce::MidiFile gmf;
            gmf.setTicksPerQuarterNote (960);
            gmf.addTrack (gm);
            {
                juce::FileOutputStream out (file);
                gmf.writeTo (out);
            }
            auto normal = p.importMidi (*w, file, te::BeatPosition::fromBeats (24.0));
            check (normal != nullptr && ! normal->getMPEMode() && normal->getSequence().getNotes().size() == 3, "arquivo MIDI comum continua comum");
            file.deleteFile();
        }

        check (NE::looksLikeMPEController ("Seaboard RISE 49") && NE::looksLikeMPEController ("LinnStrument MIDI")
                 && NE::looksLikeMPEController ("Osmose") && ! NE::looksLikeMPEController ("Arturia KeyStep 37"),
               "reconhece teclados MPE pelo nome");
    }

    /** Sheet music: key signatures, spelling, note values, measures, beams, layout,
        PDF and MusicXML (out and back in). */
    void testNotation (te::Engine& engine)
    {
        std::cout << "Partitura" << std::endl;
        namespace N = imp::Notation;
        using V = N::Value;

        // Keys
        auto key = [] (int k, int scale) { return N::keyFor ({ k, scale }); };
        check (key (0, 1) == N::KeySig { 0, false } && key (9, 2) == N::KeySig { 0, true } && key (7, 1).fifths == 1
               && key (5, 1).fifths == -1 && key (10, 1).fifths == -2 && key (4, 2) == N::KeySig { 1, true }
               && key (3, 2).fifths == -6 && key (2, 6).fifths == 0 && key (7, 9).fifths == 0 && key (5, 8).fifths == 0
               && key (9, 4) == N::KeySig { 0, true } && ! key (0, 0).minor && key (0, 0).fifths == 0,
               "armaduras das escalas (maior, menor, modos)");
        check (N::describeKey ({ 1, false }) == juce::String::fromUTF8 ("Sol maior") && N::describeKey ({ -2, false }) == "Si bemol maior"
               && N::describeKey ({ 3, true }) == juce::String::fromUTF8 ("Fá sustenido menor") && N::describeKey ({ 0, true }) == juce::String::fromUTF8 ("Lá menor"),
               "nomes dos tons: " + N::describeKey ({ 1, false }) + ", " + N::describeKey ({ -2, false }) + ", " + N::describeKey ({ 3, true }));

        // Spelling
        auto sp = [] (int p, int fifths) { return N::spell (p, { fifths, false }); };
        auto is = [] (N::Spelling s, int step, int alter, int octave) { return s.step == step && s.alter == alter && s.octave == octave; };
        check (is (sp (61, 0), 0, 1, 4) && is (sp (63, 0), 2, -1, 4) && is (sp (66, 1), 3, 1, 4) && is (sp (65, 1), 3, 0, 4)
               && is (sp (70, -1), 6, -1, 4) && is (sp (72, 0), 0, 0, 5) && is (sp (59, 0), 6, 0, 3) && is (sp (71, -7), 0, -1, 5),
               "nome das notas no tom (C#, Mi bemol, F# em Sol, Dó bemol...)");
        bool roundTrip = true;
        for (int f = -7; f <= 7; ++f)
            for (int p = 21; p <= 108; ++p)
                roundTrip = roundTrip && N::spell (p, { f, false }).pitch() == p;
        check (roundTrip, "a nota escrita volta para a mesma altura em todos os tons");
        check (N::pitchOfDiatonic (4 * 7 + 3, { 1, false }) == 66 && N::pitchOfDiatonic (4 * 7 + 6, { -1, false }) == 70
               && N::pitchOfDiatonic (5 * 7, { 0, false }) == 72, "posicao na pauta vira nota no tom (Fá em Sol e F#)");

        // Note values
        auto values = [] (double s, double len, int beats)
        {
            juce::StringArray out;
            for (auto& d : N::splitDurations (s, len, beats))
                out.add (N::musicXmlType (d.value) + (d.dots > 0 ? "." : ""));
            return out.joinIntoString (" ");
        };
        check (values (0, 4, 4) == "whole" && values (0, 3, 4) == "half." && values (1, 2, 4) == "quarter quarter"
               && values (0.5, 1, 4) == "eighth eighth" && values (0, 1.5, 4) == "quarter." && values (0.25, 0.75, 4) == "eighth."
               && values (0, 2.5, 3) == "half eighth" && values (2, 2, 4) == "half" && values (0, 0.125, 4) == "32nd",
               "figuras que mostram o tempo: " + values (1, 2, 4) + " / " + values (0.5, 1, 4) + " / " + values (0, 2.5, 3));

        // Measures
        auto notes = [] (std::initializer_list<std::array<double, 3>> list)
        {
            std::vector<N::Note> out;
            int i = 0;
            for (auto& n : list) out.push_back ({ n[0], n[1], (int) n[2], 100, i++ });
            return out;
        };
        N::Options o;
        {
            auto s = N::build (notes ({ { 0, 1, 60 }, { 1, 1, 62 }, { 2, 1, 64 }, { 3, 1, 65 } }), 4, o);
            check (s.measures.size() == 1 && s.measures[0].staves[0].size() == 4 && s.clef == N::Clef::treble
                   && s.measures[0].staves[0][2].pitches[0] == 64 && s.measures[0].showTime, "melodia em semínimas, um compasso, clave de sol");
        }
        {
            auto s = N::build (notes ({ { 3, 2, 67 } }), 8, o);
            const auto& m0 = s.measures[0].staves[0];
            const auto& m1 = s.measures[1].staves[0];
            check (s.measures.size() == 2 && m0.size() == 2 && m0[0].isRest() && m0[0].duration.value == V::half && m0[0].duration.dots == 1
                   && m0[1].tieToNext && m1[0].tiedFromPrevious && ! m1[0].tieToNext && m1.back().isRest(),
                   "nota que passa da barra vira duas ligadas, com pausas no resto");
        }
        {
            auto s = N::build (notes ({ { 0, 4, 60 }, { 0, 4, 64 }, { 0, 4, 67 } }), 8, o);
            const auto& m1 = s.measures[1].staves[0];
            check (s.measures[0].staves[0].size() == 1 && s.measures[0].staves[0][0].pitches.size() == 3
                   && s.measures[0].staves[0][0].duration.value == V::whole
                   && m1.size() == 1 && m1[0].isRest() && m1[0].length == 4.0, "acorde de semibreve e compasso vazio com pausa inteira");
        }
        {
            std::vector<N::Note> eighths;
            for (int i = 0; i < 8; ++i) eighths.push_back ({ i * 0.5, 0.5, 72, 100, i });
            auto s = N::build (eighths, 4, o);
            const auto& ev = s.measures[0].staves[0];
            check (ev.size() == 8 && ev[0].beam == ev[3].beam && ev[4].beam == ev[7].beam && ev[0].beam != ev[4].beam && ev[0].beam >= 0,
                   "colcheias em grupos de quatro em 4/4");
            std::vector<N::Note> sixteenths;
            for (int i = 0; i < 4; ++i) sixteenths.push_back ({ i * 0.25, 0.25, 72, 100, i });
            sixteenths.push_back ({ 1.0, 0.75, 74, 100, 4 });
            sixteenths.push_back ({ 1.75, 0.25, 76, 100, 5 });
            auto s2 = N::build (sixteenths, 4, o);
            const auto& e2 = s2.measures[0].staves[0];
            check (e2.size() >= 6 && e2[0].beam >= 0 && e2[0].beam == e2[3].beam && e2[4].duration.dots == 1 && e2[4].beam == e2[5].beam
                   && e2[4].beam != e2[0].beam, "semicolcheias por tempo e colcheia pontuada com semicolcheia");
        }
        {
            auto s = N::build (notes ({ { 0, 1, 48 }, { 0, 1, 72 }, { 1, 1, 43 }, { 1, 1, 76 }, { 2, 2, 52 }, { 2, 2, 79 } }), 4, o);
            check (s.clef == N::Clef::piano && s.numStaves() == 2 && s.measures[0].staves[1].size() == 3 && s.measures[0].staves[1][0].pitches[0] == 48
                   && s.measures[0].staves[0][0].pitches[0] == 72, "piano em duas pautas (sol e fá)");
            auto bass = N::build (notes ({ { 0, 1, 36 }, { 1, 1, 43 }, { 2, 1, 40 } }), 4, o);
            check (bass.clef == N::Clef::bass, "baixo na clave de fá");
        }
        {
            N::Options q;
            q.grid = 0.25;
            auto s = N::build (notes ({ { 0.02, 0.97, 60 }, { 1.1, 0.4, 62 } }), 4, q);
            const auto& ev = s.measures[0].staves[0];
            check (ev.size() >= 2 && std::abs (ev[0].start) < 1e-9 && ev[0].duration.value == V::quarter && std::abs (ev[1].start - 1.0) < 1e-9,
                   "notas tocadas um pouco fora do tempo caem na grade");
            N::Options t;
            t.timeSigs = { { 0.0, 4 }, { 4.0, 3 } };
            auto s3 = N::build (notes ({ { 0, 4, 60 }, { 4, 3, 62 } }), 7, t);
            check (s3.measures.size() == 2 && s3.measures[1].beats == 3 && s3.measures[1].showTime && s3.measures[1].staves[0][0].duration.value == V::half
                   && s3.measures[1].staves[0][0].duration.dots == 1, "mudanca de compasso para 3/4");
        }

        // Layout and drawing
        check (N::getMusicTypeface() != nullptr, "fonte musical (Bravura) carregada");
        std::vector<N::Note> tune;
        {
            const int melody[] = { 60, 62, 64, 65, 67, 69, 71, 72, 74, 72, 71, 69, 67, 65, 64, 62 };
            for (int i = 0; i < 64; ++i)
                tune.push_back ({ i * 0.5, i == 63 ? 1.0 : 0.5, melody[i % 16] + (i % 5 == 0 ? 1 : 0), 100, i });
        }
        N::Options to;
        to.title = "Teste";
        to.key = { 0, false };
        auto score = N::build (tune, 32, to);
        N::LayoutOptions lo;
        lo.width = 1000.0f;
        lo.space = 8.0f;
        N::ScoreLayout layout (score, lo);
        check (layout.getSystems().size() >= 2 && layout.getHeight() > 200.0f, "compassos quebram em linhas (" + juce::String ((int) layout.getSystems().size()) + ")");
        int pieces = 0;
        for (auto& m : score.measures) for (auto& e : m.staves[0]) pieces += e.pitches.size();
        check ((int) layout.getNoteHeads().size() == pieces, "uma cabeca de nota para cada nota escrita");
        {
            const auto& h = layout.getNoteHeads()[3];
            auto hit = layout.noteAt (h.bounds.getCentre());
            check (hit.has_value() && hit->source == h.source, "clicar numa nota acha a nota");
            const auto& sys = layout.getSystems()[0];
            // G4 sits on the second line of the treble staff
            auto place = layout.placeAt ({ h.bounds.getX() + 1.0f, sys.staffTop[0] + 3.0f * lo.space });
            check (place.has_value() && place->pitch == 67 && place->beat >= 0.0 && place->beat < 4.0,
                   "clicar na segunda linha da clave de sol e Sol (" + juce::String (place ? place->pitch : -1) + ")");
            auto p0 = layout.pointForBeat (0.0), p1 = layout.pointForBeat (1.0);
            check (p0.has_value() && p1.has_value() && p1->x > p0->x && p0->system == 0, "o cursor de tocar anda pela pauta");
        }
        {
            juce::Image img (juce::Image::RGB, 1000, juce::roundToInt (layout.getHeight()), true);
            juce::Graphics g (img);
            g.fillAll (juce::Colours::white);
            layout.paint (g);
            int dark = 0;
            for (int y = 0; y < img.getHeight(); y += 2)
                for (int x = 0; x < img.getWidth(); x += 2)
                    if (img.getPixelAt (x, y).getBrightness() < 0.5f) ++dark;
            check (dark > 2000, "desenha a partitura (" + juce::String (dark) + " pontos escuros)");
            if (auto dir = juce::SystemStats::getEnvironmentVariable ("IMP_SCORE_PNG", {}); dir.isNotEmpty())
            {
                juce::File png { dir };
                png.deleteFile();
                juce::FileOutputStream out { png };
                juce::PNGImageFormat().writeImageToStream (img, out);
            }
        }
        {
            std::vector<N::Note> longTune;
            for (int i = 0; i < 64 * 16; ++i) longTune.push_back ({ i * 0.25, 0.25, 60 + (i * 5) % 19, 100, i });
            auto big = N::build (longTune, 256, to);
            auto pages = N::renderPages (big);
            auto pdf = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("imp-partitura.pdf");
            const bool ok = N::writePdf (pages, pdf);
            juce::MemoryBlock data;
            pdf.loadFileAsData (data);
            const auto text = juce::String::createStringFromData (data.getData(), (int) std::min ((size_t) 64, data.getSize()));
            const auto tail = juce::String::createStringFromData ((const char*) data.getData() + data.getSize() - 6, 6);
            check (pages.size() >= 3 && ok && text.startsWith ("%PDF-1.4") && tail.contains ("%%EOF") && data.getSize() < 4 * 1024 * 1024,
                   "PDF com " + juce::String ((int) pages.size()) + " paginas (" + juce::String ((int) data.getSize() / 1024) + " KB)");
            pdf.deleteFile();
        }

        // MusicXML out and back in
        {
            namespace X = imp::MusicXml;
            X::Part melodyPart { "Flauta", N::build (tune, 32, to), 74 };
            auto drumNotes = notes ({ { 0, 0.5, 36 }, { 0, 0.5, 42 }, { 0.5, 0.5, 42 }, { 1, 0.5, 38 }, { 1, 0.5, 42 }, { 1.5, 0.5, 42 } });
            N::Options dopts;
            dopts.clef = N::Clef::percussion;
            X::Part drumPart { "Bateria", N::build (drumNotes, 32, dopts), -1 };
            auto pianoNotes = notes ({ { 0, 4, 48 }, { 0, 2, 72 }, { 2, 2, 76 }, { 4, 6, 50 }, { 4, 1, 74 } });
            N::Options popts;
            popts.key = { -1, false };
            X::Part pianoPart { "Piano", N::build (pianoNotes, 32, popts), 1 };
            auto xml = X::write ({ melodyPart, drumPart, pianoPart }, "Teste");
            const auto text = xml->toString();
            check (text.contains ("<divisions>8</divisions>") && text.contains ("<beam number=\"1\">begin</beam>") && text.contains ("<unpitched>")
                   && text.contains ("<sign>percussion</sign>") && text.contains ("<staves>2</staves>") && text.contains ("<tied type=\"start\"/>")
                   && text.contains ("<midi-unpitched>37</midi-unpitched>") && text.contains ("<fifths>-1</fifths>"),
                   "MusicXML com colchetes, ligaduras, bateria e piano em duas pautas");

            if (auto png = juce::SystemStats::getEnvironmentVariable ("IMP_SCORE_PNG", {}); png.isNotEmpty())
            {
                // Pictures to look at: piano with a key, drums, a PDF page
                auto dump = [&] (const N::Score& sc, const juce::String& suffix)
                {
                    N::ScoreLayout l (sc, lo);
                    juce::Image img (juce::Image::RGB, 1000, juce::roundToInt (l.getHeight()), true);
                    juce::Graphics g (img);
                    g.fillAll (juce::Colours::white);
                    l.paint (g);
                    juce::File f (png + suffix + ".png");
                    f.deleteFile();
                    juce::FileOutputStream out (f);
                    juce::PNGImageFormat().writeImageToStream (img, out);
                };
                auto chords = notes ({ { 0, 1, 48 }, { 0, 1, 55 }, { 0, 1, 64 }, { 0, 1, 65 }, { 0, 1, 70 }, { 1, 0.5, 72 }, { 1.5, 0.25, 74 }, { 1.75, 0.25, 76 },
                                       { 2, 3, 77 }, { 2, 3, 81 }, { 2, 2, 41 }, { 4, 0.75, 84 }, { 4.75, 0.25, 86 }, { 5, 1, 52 }, { 5, 1, 53 }, { 6, 2, 38 }, { 6, 2, 45 } });
                N::Options co;
                co.key = { -3, true };
                co.title = "Piano";
                dump (N::build (chords, 8, co), "-piano");
                N::Options dd;
                dd.clef = N::Clef::percussion;
                std::vector<N::Note> beat;
                for (int i = 0; i < 16; ++i)
                {
                    beat.push_back ({ i * 0.5, 0.5, 42, 100, -1 });
                    if (i % 4 == 0) beat.push_back ({ i * 0.5, 0.5, 36, 100, -1 });
                    if (i % 4 == 2) beat.push_back ({ i * 0.5, 0.5, 38, 100, -1 });
                }
                dump (N::build (beat, 8, dd), "-drums");
                auto pages = N::renderPages (pianoPart.score);
                juce::File f (png + "-page.png");
                f.deleteFile();
                juce::FileOutputStream out (f);
                juce::PNGImageFormat().writeImageToStream (pages[0], out);
            }

            auto back = X::parse (*xml);
            check (back.has_value() && back->parts.size() == 3 && back->title == "Teste" && std::abs (back->bpm - 120.0) < 0.01,
                   "MusicXML volta a abrir");
            if (back.has_value() && back->parts.size() == 3)
            {
                auto same = [] (std::vector<N::Note> a, std::vector<N::Note> b, double grid)
                {
                    auto key = [grid] (const N::Note& n) { return std::make_tuple (juce::roundToInt (n.start / grid), n.pitch, juce::roundToInt (n.length / grid)); };
                    auto cmp = [&] (const N::Note& x, const N::Note& y) { return key (x) < key (y); };
                    std::sort (a.begin(), a.end(), cmp);
                    std::sort (b.begin(), b.end(), cmp);
                    if (a.size() != b.size()) return false;
                    for (size_t i = 0; i < a.size(); ++i) if (key (a[i]) != key (b[i])) return false;
                    return true;
                };
                check (same (tune, back->parts[0].notes, 0.25) && ! back->parts[0].drums && back->parts[0].midiProgram == 74,
                       "melodia volta igual (" + juce::String ((int) back->parts[0].notes.size()) + " notas)");
                check (back->parts[1].drums && same (drumNotes, back->parts[1].notes, 0.25), "bateria volta com as mesmas pecas");
                check (same (pianoNotes, back->parts[2].notes, 0.25), "piano volta com as notas ligadas inteiras");
                check (back->key.has_value() && back->key->fifths == 0 && ! back->timeSigs.empty() && back->timeSigs[0].beats == 4,
                       "tom e compasso voltam");
            }

            // .mxl (zip)
            auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("imp-mxl-test");
            dir.deleteRecursively();
            dir.createDirectory();
            auto scoreFile = dir.getChildFile ("partitura.musicxml");
            X::writeFile ({ melodyPart }, "Zipada", scoreFile);
            auto container = dir.getChildFile ("container.xml");
            container.replaceWithText ("<?xml version=\"1.0\"?><container><rootfiles><rootfile full-path=\"partitura.musicxml\"/></rootfiles></container>");
            auto mxl = dir.getChildFile ("teste.mxl");
            {
                juce::ZipFile::Builder zb;
                zb.addFile (container, 9, "META-INF/container.xml");
                zb.addFile (scoreFile, 9, "partitura.musicxml");
                juce::FileOutputStream out (mxl);
                zb.writeToStream (out, nullptr);
            }
            juce::String error;
            auto zipped = X::read (mxl, &error);
            check (zipped.has_value() && zipped->parts.size() == 1 && zipped->parts[0].notes.size() == tune.size() && zipped->title == "Zipada",
                   "abre .mxl (MusicXML zipado) " + error);

            check (X::instrumentFor ("Violin", -1) == "cordas" && X::instrumentFor ("Flauta", -1) == "flauta" && X::instrumentFor ("Electric Bass", -1) == "baixo"
                   && X::instrumentFor ("Acoustic Guitar", -1) == "violao" && X::instrumentFor (juce::String::fromUTF8 ("Violão"), -1) == "violao"
                   && X::instrumentFor ("P1", 1) == "piano" && X::instrumentFor ("Voice", -1) == "coral" && X::instrumentFor ("Contrabass", -1) == "contrabaixo"
                   && X::instrumentFor ("Trumpet in Bb", -1) == "metais" && X::instrumentFor ("Part 3", 57) == "metais",
                   "escolhe o instrumento pelo nome da parte");

            // Import into a new song: tracks, tempo, key
            {
                imp::Project p (engine);
                p.createNew (false);
                const int before = p.getTracks().size();
                N::Options g;
                g.key = { 1, false };
                g.bpm = 96.0;
                auto gTune = N::build (notes ({ { 0, 1, 67 }, { 1, 1, 66 }, { 2, 2, 67 } }), 4, g);
                auto file = dir.getChildFile ("sol.musicxml");
                X::writeFile ({ { "Violino", gTune, 41 }, drumPart }, "Em Sol", file);
                auto tracks = X::importInto (p, file, &error);
                auto clipOf = [] (te::AudioTrack* t) { return t != nullptr && ! t->getClips().isEmpty() ? dynamic_cast<te::MidiClip*> (t->getClips()[0]) : nullptr; };
                auto c0 = tracks.size() == 2 ? clipOf (tracks[0]) : nullptr;
                check (tracks.size() == 2 && p.getTracks().size() == before + 2 && c0 != nullptr && c0->getSequence().getNotes().size() == 3
                       && tracks[0]->getName() == "Violino" && imp::getTrackKind (*tracks[1]) == imp::TrackKind::drums,
                       "importar cria uma faixa por parte " + error);
                const auto scale = imp::Scales::get (p.getEdit());
                check (std::abs (p.getBpm() - 96.0) < 0.01 && scale.key == 7 && scale.scale == 1, "musica nova pega andamento e tom da partitura ("
                       + imp::Scales::describe (scale) + ")");
                if (c0 != nullptr)
                {
                    double len = 0.0;
                    auto clipNotes = N::notesOf (*c0, len);
                    auto opts = N::optionsFor (p.getEdit(), clipNotes, false);
                    check (clipNotes.size() == 3 && opts.key.fifths == 1 && std::abs (opts.bpm - 96.0) < 0.01, "notas e tom do clipe para a partitura");
                    double trackLen = 0.0;
                    auto trackNotes = N::notesOfTrack (*tracks[0], trackLen);
                    check (trackNotes.size() == 3 && trackLen >= 4.0, "notas da faixa inteira");
                }
                auto parts = X::partsOfSong (p, 0.25);
                check (parts.size() == 2 && parts[1].score.clef == N::Clef::percussion && parts[0].score.key.fifths == 1, "a musica inteira vira partes");
            }
            dir.deleteRecursively();
        }
    }

    /** Session View follow actions: the model on top of Tracktion's, and live launching
        when there is an audio device (JACK dummy in CI). */
    void testFollowActions (te::Engine& engine)
    {
        std::cout << "Session View: acoes seguintes" << std::endl;
        namespace S = imp::Session;
        using FA = te::FollowAction;
        imp::Project p (engine);
        p.createNew (false);
        p.setBpm (120.0);
        auto& edit = p.getEdit();
        auto& um = edit.getUndoManager();
        auto t = p.addInstrumentTrack ("Synth");
        S::ensureSlots (edit);
        juce::Array<te::MidiClip*> clips;
        for (int i = 0; i < 3; ++i)
            if (auto c = dynamic_cast<te::MidiClip*> (S::createClip (p, *t, i)))
            {
                c->setLoopRangeBeats ({ te::BeatPosition(), te::BeatPosition::fromBeats (4.0) });
                c->getSequence().addNote (60 + i * 4, te::BeatPosition(), te::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
                clips.add (c);
            }
        check (clips.size() == 3, "3 clipes na coluna");
        if (clips.size() != 3) return;
        auto& a = *clips[0];

        check (! S::getFollow (a).isOn() && S::describeFollow (a).isEmpty(), "clipe novo continua em loop");
        um.beginNewTransaction();
        S::setFollow (a, { FA::trackNext, FA::none, 1.0, true, 2.0 });
        auto f = S::getFollow (a);
        check (f.isOn() && f.action == FA::trackNext && f.inLoops && std::abs (f.amount - 2.0) < 1.0e-9
                 && S::describeFollow (a) == juce::String::fromUTF8 ("Próximo"), "proximo depois de 2 loops: " + S::describeFollow (a));
        S::setFollow (a, { FA::trackNext, FA::trackOther, 0.75, false, 2.0 });
        f = S::getFollow (a);
        check (! f.inLoops && std::abs (a.followActionBeats.get().inBeats() - 8.0) < 1.0e-9 && f.other == FA::trackOther
                 && std::abs (f.chance - 0.75) < 1.0e-9, "2 compassos = 8 tempos, com 25% de outro");
        check (S::describeFollow (a) == juce::String::fromUTF8 ("Próximo 75% / Outro"), "descricao: " + S::describeFollow (a));
        S::setFollow (a, {});
        check (! S::getFollow (a).isOn() && a.getFollowActions()->getActions().empty() && a.followActionBeats.get() == te::BeatDuration(), "desligar tira as acoes");
        um.beginNewTransaction();
        um.undo();
        check (! S::getFollow (a).isOn(), "desfazer volta ao clipe sem acao");
        um.redo();

        S::playColumnInOrder (*t, 1.0);
        bool all = true;
        for (auto c : clips) all = all && S::getFollow (*c).action == FA::trackRoundRobin;
        check (all, "coluna em sequencia: todos em ciclo");
        S::playColumnShuffled (*t, 2.0);
        check (S::getFollow (*clips[1]).action == FA::trackOther && std::abs (S::getFollow (*clips[1]).amount - 2.0) < 1.0e-9, "coluna aleatoria");
        S::clearColumnFollow (*t);
        check (! S::getFollow (*clips[2]).isOn(), "tirar as acoes da coluna");
        check (S::getFollowChoices().size() == 17 && S::getFollowChoices()[0].action == FA::none, "17 opcoes, nenhuma primeiro");

        if (engine.getDeviceManager().deviceManager.getCurrentAudioDevice() == nullptr)
        {
            std::cout << "  (sem dispositivo de audio: acoes seguintes ao vivo nao testadas)" << std::endl;
            return;
        }
        auto wait = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
        auto state = [&] (int i) { return S::getState (*S::getSlot (*t, i)); };
        // Tracktion rescans the MIDI devices a few seconds after starting and that restarts the
        // transport: do it now, before playing
        engine.getDeviceManager().rescanMidiDeviceList();
        wait (200);
        // A plays one bar then B; B one bar then back to the arrangement
        S::setFollow (*clips[0], { FA::trackNext, FA::none, 1.0, true, 1.0 });
        S::setFollow (*clips[1], { FA::globalReturnToArrangement, FA::none, 1.0, false, 1.0 });
        edit.getTransport().ensureContextAllocated();
        wait (300);   // the graph rebuilds after the follow actions change
        S::launchClip (*clips[0]);
        wait (1000);
        check (state (0) == S::SlotState::playing, "A tocando (" + juce::String ((int) state (0)) + ")");
        wait (2000);   // a bar at 120 BPM is 2 s
        check (state (1) == S::SlotState::playing && state (0) != S::SlotState::playing, "depois de um loop, B");
        wait (2200);
        check (state (1) != S::SlotState::playing && ! S::isTrackInSession (*t), "depois de um compasso, B volta ao arranjo ("
                 + juce::String ((int) state (1)) + ", " + juce::String ((int) S::isTrackInSession (*t)) + ")");
        edit.getTransport().stop (false, true);
    }

    void testStems (te::Engine& engine)
    {
        namespace SS = imp::StemSeparator;
        auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("imp_tests_stems");
        tmp.deleteRecursively();
        tmp.createDirectory();
        std::cout << "Separar stems" << std::endl;

        auto pieces = SS::planPieces ((int) (5 * 44100), 4);
        check (pieces.size() == 1 && pieces[0].start == 0 && pieces[0].end == 5 * 44100, "musica curta: um pedaco so");
        pieces = SS::planPieces ((int) (60 * 44100), 4);
        check (pieces.size() == 4 && pieces[3].end == 60 * 44100 && pieces[1].start == pieces[0].end, "60 s em 4 threads: 4 pedacos colados");
        check (SS::planPieces ((int) (25 * 44100), 4).size() == 2, "25 s: pedacos de pelo menos 10 s");

        // A stand-in network: drums = half the input, bass = a quarter, other = a quarter, no vocals
        juce::Random rnd (7);
        juce::AudioBuffer<float> song (2, (int) (41.3 * 44100));
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < song.getNumSamples(); ++i)
                song.setSample (c, i, 0.5f * (rnd.nextFloat() * 2.0f - 1.0f));
        std::atomic<int> calls { 0 };
        SS::Separate fake = [&calls] (const juce::AudioBuffer<float>& in, const std::function<void (float)>& progress)
        {
            ++calls;
            std::vector<juce::AudioBuffer<float>> out;
            for (float g : { 0.5f, 0.25f, 0.25f, 0.0f })
            {
                juce::AudioBuffer<float> b (in);
                b.applyGain (g);
                out.push_back (std::move (b));
            }
            for (int k = 1; k <= 10; ++k) { progress ((float) k / 10.0f); juce::Thread::sleep (2); }
            return out;
        };
        float lastProgress = 0.0f;
        juce::String why;
        auto stems = SS::separateInPieces (song, 3, fake, [&] (float p) { lastProgress = p; return true; }, &why);
        float maxErr = 0.0f;
        if (stems.size() == 4)
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < song.getNumSamples(); ++i)
                    maxErr = std::max ({ maxErr, std::abs (stems[0].getSample (c, i) - 0.5f * song.getSample (c, i)),
                                         std::abs (stems[1].getSample (c, i) - 0.25f * song.getSample (c, i)),
                                         std::abs (stems[3].getSample (c, i)) });
        check (stems.size() == 4 && calls == 3 && maxErr < 1.0e-5f, "3 pedacos em paralelo juntam sem emenda (erro " + juce::String (maxErr, 7) + ")");
        check (lastProgress == 1.0f, "progresso chega a 100%");

        auto cancelled = SS::separateInPieces (song, 3, fake, [] (float) { return false; }, &why);
        check (cancelled.empty() && why.isNotEmpty(), "cancelar para a separacao");
        SS::Separate broken = [] (const juce::AudioBuffer<float>&, const std::function<void (float)>&) -> std::vector<juce::AudioBuffer<float>>
        { throw std::runtime_error ("sem memoria"); };
        why = {};
        check (SS::separateInPieces (song, 2, broken, {}, &why).empty() && why.contains ("sem memoria"), "erro do modelo vira mensagem");

        // A clip into stems tracks (with the stand-in network): silent stems get no track
        {
            imp::Project p (engine);
            p.createNew (false);
            auto t = p.addAudioTrack ("Musica");
            auto f = tmp.getChildFile ("musica.wav");
            writeWav (f, 12.0, [] (double x) { return (float) (0.3 * std::sin (juce::MathConstants<double>::twoPi * 220.0 * x)); }, 48000.0);
            auto clip = p.importAudio (*t, f, te::TimePosition::fromSeconds (2.0));
            check (clip != nullptr, "clipe da musica");
            if (clip != nullptr)
            {
                SS::Job job;
                check (SS::prepare (p, *clip, job, &why), "prepara o clipe: " + why);
                SS::Separate split = [] (const juce::AudioBuffer<float>& in, const std::function<void (float)>&)
                {
                    std::vector<juce::AudioBuffer<float>> out;
                    for (float g : { 0.3f, 0.0f, 0.1f, 0.6f })   // drums, bass, other, vocals
                    {
                        juce::AudioBuffer<float> b (in);
                        b.applyGain (g);
                        out.push_back (std::move (b));
                    }
                    return out;
                };
                check (SS::run (job, split, {}, &why, 2), "separa: " + why);
                juce::StringArray names;
                for (auto& file : job.files) names.add (file.getFileNameWithoutExtension());
                check (names == juce::StringArray { "Voz", "Bateria", "Outros" }, "stems com som, voz primeiro: " + names.joinIntoString (", "));
                auto tracks = SS::addTracks (p, *clip, job);
                check (tracks.size() == 3 && tracks[0]->getName() == "musica - Voz", "3 faixas novas");
                check (tracks.size() == 3 && imp::Project::getGroup (*tracks[0]) != nullptr
                       && imp::Project::getGroup (*tracks[0])->getName() == "musica (stems)", "num grupo com o nome do clipe");
                check (clip->isMuted(), "o clipe original fica mudo");
                bool aligned = true;
                for (auto tr : tracks)
                    if (auto c = tr->getClips().getFirst(); c == nullptr || std::abs (c->getPosition().getStart().inSeconds() - 2.0) > 1.0e-6
                        || std::abs (c->getPosition().getLength().inSeconds() - 12.0) > 0.01)
                        aligned = false;
                juce::String where;
                for (auto tr : tracks)
                    if (auto c = tr->getClips().getFirst())
                        where << c->getPosition().getStart().inSeconds() << "+" << c->getPosition().getLength().inSeconds() << " ";
                check (aligned, "stems no mesmo lugar e com o mesmo tamanho do clipe: " + where);
                auto out = tmp.getChildFile ("stems.wav");
                const auto a = p.exportWav (out).wasOk() ? analyse (engine, out, 3.0, 12.0) : AudioStats {};
                // 0.6 + 0.3 + 0.1 = the original level (0.3 / sqrt 2 rms)
                check (std::abs (a.rms - 0.212f) < 0.02f, "as faixas somam o som original (rms " + juce::String (a.rms, 3) + ")");
            }
        }

        // The real network, when its model is here
        const auto model = SS::modelFile();
        if (! SS::isModelInstalled (model))
        {
            std::cout << "  (modelo Demucs nao instalado: separacao de verdade nao testada)" << std::endl;
            return;
        }
        SS::Demucs demucs;
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        check (demucs.load (model, &why), "carrega o modelo: " + why);
        std::cout << "  modelo carregado em " << juce::String ((juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0, 1) << " s" << std::endl;
        if (! demucs.isLoaded())
            return;
        // 8 s of drums (kick + snare + hats), then 8 s of a bass line
        const double rate = 44100.0;
        juce::AudioBuffer<float> mix (2, (int) (16 * rate));
        mix.clear();
        juce::Random noise (11);
        for (int i = 0; i < mix.getNumSamples(); ++i)
        {
            const double t = i / rate, beat = std::fmod (t, 0.5), sixteenth = std::fmod (t, 0.125);
            float x = 0.0f;
            if (t < 8.0)
            {
                const bool kickBeat = std::fmod (t, 1.0) < 0.5;
                if (kickBeat) x += 0.8f * (float) (std::exp (-beat * 18.0) * std::sin (juce::MathConstants<double>::twoPi * (55.0 + 120.0 * std::exp (-beat * 40.0)) * beat));
                else x += 0.5f * (float) std::exp (-beat * 25.0) * (noise.nextFloat() * 2.0f - 1.0f);
                x += 0.12f * (float) std::exp (-sixteenth * 90.0) * (noise.nextFloat() * 2.0f - 1.0f);
            }
            else
            {
                static const double notes[] = { 41.2, 41.2, 55.0, 49.0 };
                const double hz = notes[(int) ((t - 8.0) / 0.5) % 4];
                const double ph = std::fmod (t * hz, 1.0);
                x += 0.5f * (float) ((2.0 * ph - 1.0) * std::exp (-beat * 3.0));
            }
            mix.setSample (0, i, x);
            mix.setSample (1, i, x);
        }
        const auto t1 = juce::Time::getMillisecondCounterHiRes();
        auto real = demucs.separate (mix, {}, &why);
        const double secs = (juce::Time::getMillisecondCounterHiRes() - t1) / 1000.0;
        std::cout << "  16 s de audio separados em " << juce::String (secs, 1) << " s" << std::endl;
        check (real.size() == 4, "Demucs devolve 4 stems: " + why);
        if (real.size() != 4)
            return;
        auto energy = [&] (int stem, double from, double to)
        {
            double e = 0.0;
            for (int c = 0; c < 2; ++c)
                for (int i = (int) (from * rate); i < (int) (to * rate); ++i) e += juce::square ((double) real[(size_t) stem].getSample (c, i));
            return e;
        };
        auto share = [&] (int stem, double from, double to)
        {
            double total = 0.0;
            for (int s = 0; s < 4; ++s) total += energy (s, from, to);
            return total > 0.0 ? energy (stem, from, to) / total : 0.0;
        };
        const double drumShare = share (SS::drums, 0.5, 7.5), bassShare = share (SS::bass, 8.5, 15.5);
        std::cout << "  bateria na parte da bateria: " << juce::String (100.0 * drumShare, 0) << "%, baixo na parte do baixo: "
                  << juce::String (100.0 * bassShare, 0) << "%" << std::endl;
        check (drumShare > 0.6, "a bateria vai para o stem de bateria");
        check (bassShare > 0.4, "o baixo vai para o stem de baixo");
        double sumErr = 0.0, ref = 0.0;
        for (int i = (int) (0.5 * rate); i < (int) (15.5 * rate); ++i)
        {
            double sum = 0.0;
            for (int s = 0; s < 4; ++s) sum += real[(size_t) s].getSample (0, i);
            sumErr += juce::square (sum - mix.getSample (0, i));
            ref += juce::square ((double) mix.getSample (0, i));
        }
        const double sumDb = 10.0 * std::log10 (std::max (1.0e-12, sumErr / ref));
        std::cout << "  soma dos stems vs musica: " << juce::String (sumDb, 1) << " dB de diferenca" << std::endl;
        check (sumDb < -15.0, "os stems somados voltam a musica");
    }


    // Audio that follows the tempo must stay on the beat at any speed, from wherever playback
    // starts and for the whole song (Tracktion's stretch reader got both wrong: see patches/)
    void testTempoFollowTiming (te::Engine& engine)
    {
        std::cout << "Audio no andamento: no tempo em qualquer BPM" << std::endl;
        imp::Project p (engine);
        p.createNew (false);
        p.setBpm (120.0);
        const double len = 13.0;
        const std::vector<double> hits { 0.0, 4.0, 8.0, 12.0 };
        auto wav = juce::File::createTempFile (".wav");
        writeWav (wav, len, [&] (double t)
        {
            for (auto h : hits)
                if (t >= h && t < h + 0.03)
                    return (float) (0.8 * std::sin (juce::MathConstants<double>::twoPi * 1000.0 * (t - h)) * (1.0 - (t - h) / 0.03));
            return 0.0f;
        });
        auto track = p.addAudioTrack ("Loop");
        auto clip = p.importAudio (*track, wav, te::TimePosition());
        check (clip != nullptr, "clipe de audio");
        if (clip == nullptr) return;
        imp::AudioClips::setFollowTempo (*clip, true, 120.0);
        imp::AudioClips::setQuality (*clip, imp::AudioClips::Quality::high);

        double sr = 44100.0;
        for (double bpm : { 100.0, 80.0, 150.0 })
        {
            p.setBpm (bpm);
            for (double startSec : { 0.0, 1.0 })
            {
                auto& tr = p.getEdit().getTransport();
                tr.setLoopRange ({ te::TimePosition::fromSeconds (startSec), te::TimePosition::fromSeconds (len * 120.0 / bpm + 0.5) });
                juce::AudioBuffer<float> b;
                tr.stop (false, true);
                imp::AudioClips::waitUntilPlayable (p.getEdit());
                imp::Export::renderToBuffer (p, startSec > 0, false, b, sr);

                // Each burst's energy centre against where it belongs (stretching smears the
                // attack, so a threshold would read pre-echo as an early hit)
                double worst = 0.0;
                juce::String got;
                for (auto h : hits)
                {
                    const double want = (h + 0.0075) * 120.0 / bpm;
                    if (want < startSec + 0.2) continue;
                    double e = 0, et = 0;
                    for (int i = std::max (0, (int) ((want - startSec - 0.15) * sr)); i < std::min (b.getNumSamples(), (int) ((want - startSec + 0.15) * sr)); ++i)
                    {
                        const double v = b.getSample (0, i);
                        e += v * v;
                        et += v * v * (startSec + i / sr);
                    }
                    const double err = e > 1e-3 ? et / e - want : 1.0;
                    worst = std::max (worst, std::abs (err));
                    got << juce::String (err * 1000.0, 1) << " ";
                }
                check (worst < 0.004, "a " + juce::String (bpm, 0) + " BPM, tocando de " + juce::String (startSec, 0)
                                        + " s, o loop fica no tempo (erro em ms: " + got + ")");
            }
        }
    }

    void testTrackSpectrum (te::Engine& engine)
    {
        std::cout << "Analisador de espectro por faixa" << std::endl;
        imp::Project p (engine);
        p.createNew (false);
        p.setBpm (120.0);

        // 80 Hz and 5 kHz together
        auto wav = juce::File::createTempFile (".wav");
        writeWav (wav, 3.0, [] (double t)
        {
            return (float) (0.3 * std::sin (juce::MathConstants<double>::twoPi * 80.0 * t)
                          + 0.3 * std::sin (juce::MathConstants<double>::twoPi * 5000.0 * t));
        });
        auto track = p.addAudioTrack ("Baixo");
        auto clip = p.importAudio (*track, wav, te::TimePosition());
        check (clip != nullptr, "clipe de audio");
        if (clip == nullptr) return;
        imp::AudioClips::setFollowTempo (*clip, false);

        bool listed = false;
        for (auto& e : imp::getBuiltInEffects())
            listed = listed || e.xmlTypeName == imp::SpectrumPlugin::xmlTypeName;
        check (listed, "analisador na lista de efeitos");

        auto eq = dynamic_cast<te::EqualiserPlugin*> (p.addEffect (*track, te::EqualiserPlugin::xmlTypeName));
        check (eq != nullptr, "equalizador");
        if (eq == nullptr) return;
        check (imp::Spectrum::getAfter (*eq) == nullptr, "EQ sem analisador");
        p.getEdit().getUndoManager().beginNewTransaction();
        auto tap = imp::Spectrum::addAfter (*eq);
        auto plugins = track->pluginList.getPlugins();
        check (tap != nullptr && plugins.indexOf (tap) == plugins.indexOf (eq) + 1, "analisador logo depois do EQ");
        check (imp::Spectrum::addAfter (*eq) == tap, "nao duplica");
        check (imp::Spectrum::getOnTrack (*track) == tap, "achado na faixa");
        if (tap == nullptr) return;

        double sr = 44100.0;
        auto& tr = p.getEdit().getTransport();
        tr.setLoopRange ({ te::TimePosition(), te::TimePosition::fromSeconds (1.5) });
        auto measure = [&] (imp::Spectrum::Analyser& a)
        {
            juce::AudioBuffer<float> b;
            tr.stop (false, true);
            imp::Export::renderToBuffer (p, true, false, b, sr);
            a.clear();
            return a.pull (*tap);
        };

        imp::Spectrum::Analyser flat;
        check (measure (flat), "o analisador recebe o som no render");
        const float low = flat.levelAt (80.0f), high = flat.levelAt (5000.0f), gap = flat.levelAt (700.0f);
        check (low > gap + 30.0f && high > gap + 30.0f,
               "picos em 80 Hz e 5 kHz (" + juce::String (low, 1) + ", " + juce::String (high, 1) + ", entre eles " + juce::String (gap, 1) + " dB)");

        // After an export Tracktion sets the plugins up again at the device's rate (48 kHz on
        // the macOS CI machine): the history still holds the export's samples, read at their own
        // rate. Checked on an analyser outside the song, which the live audio thread can't feed.
        {
            auto loose = p.getEdit().getPluginCache().createNewPlugin (imp::SpectrumPlugin::xmlTypeName, {});
            auto sp = dynamic_cast<imp::SpectrumPlugin*> (loose.get());
            check (sp != nullptr, "analisador avulso");
            if (sp != nullptr)
            {
                const int n = imp::SpectrumPlugin::historySize;
                juce::AudioBuffer<float> b (2, n);
                for (int i = 0; i < n; ++i)
                    for (int c = 0; c < 2; ++c)
                        b.setSample (c, i, (float) (0.3 * std::sin (juce::MathConstants<double>::twoPi * 5000.0 * i / 44100.0)));
                sp->initialise ({ te::TimePosition(), 44100.0, n });
                te::PluginRenderContext fc (&b, 0, n, nullptr, 0.0, te::TimeRange (te::TimePosition(), te::TimeDuration::fromSeconds (n / 44100.0)),
                                            true, false, true, false);
                sp->applyToBuffer (fc);
                sp->initialise ({ te::TimePosition(), 48000.0, 512 });
                imp::Spectrum::Analyser later;
                const bool got = later.pull (*sp);
                const float at5k = later.levelAt (5000.0f), at700 = later.levelAt (700.0f);
                check (got && at5k > at700 + 30.0f,
                       "a taxa do som guardado, nao a do dispositivo (" + juce::String (at5k, 1) + " dB em 5 kHz, " + juce::String (at700, 1) + " dB em 700 Hz)");
            }
        }

        // The analyser sees what comes out of the EQ: a low shelf lifts 80 Hz and leaves 5 kHz
        eq->loFreq->setParameter (300.0f, juce::sendNotification);
        eq->loGain->setParameter (12.0f, juce::sendNotification);
        imp::Spectrum::Analyser boosted;
        measure (boosted);
        const float lift = boosted.levelAt (80.0f) - low, same = boosted.levelAt (5000.0f) - high;
        check (std::abs (lift - 12.0f) < 2.5f && std::abs (same) < 1.5f,
               "mostra o som depois do EQ (+" + juce::String (lift, 1) + " dB em 80 Hz, " + juce::String (same, 1) + " dB em 5 kHz)");

        // Compare: another track with its own analyser
        auto other = p.addAudioTrack ("Bumbo");
        auto otherTap = dynamic_cast<imp::SpectrumPlugin*> (p.addEffect (*other, imp::SpectrumPlugin::xmlTypeName));
        check (otherTap != nullptr, "analisador direto na faixa");
        auto withAnalyser = imp::Spectrum::getTracksWithAnalyser (p.getEdit(), track);
        check (withAnalyser.size() == 1 && withAnalyser[0] == other, "faixas para comparar");
        tap->compareTrack = other->itemID.toString();

        // Saved and loaded back
        auto file = juce::File::createTempFile (".impdaw");
        check (p.saveAs (file).wasOk(), "salvar");
        imp::Project q (engine);
        check (q.load (file).wasOk(), "abrir");
        te::Track* loaded = nullptr;
        for (auto t : te::getAudioTracks (q.getEdit()))
            if (t->getName() == "Baixo") loaded = t;
        auto loadedTap = loaded != nullptr ? imp::Spectrum::getOnTrack (*loaded) : nullptr;
        check (loadedTap != nullptr && loadedTap->compareTrack.get() == other->itemID.toString(), "volta ao abrir, com a comparacao");

        // Undo takes the EQ's analyser away
        p.getEdit().getUndoManager().beginNewTransaction();
        tap->deleteFromParent();
        check (imp::Spectrum::getAfter (*eq) == nullptr, "tirar o analisador");
        p.getEdit().getUndoManager().undo();
        check (imp::Spectrum::getAfter (*eq) != nullptr, "desfazer traz de volta");
        file.deleteFile();
        wav.deleteFile();
    }

    void testEffects (te::Engine& engine)
    {
        std::cout << "Efeitos da Fase 3" << std::endl;
        imp::Project p (engine);
        p.createNew (false);
        static constexpr double rate = 44100.0;
        const double twoPi = juce::MathConstants<double>::twoPi;

        auto make = [&] (const char* type) { return p.getEdit().getPluginCache().createNewPlugin (type, {}); };
        auto process = [&] (te::Plugin& fx, juce::AudioBuffer<float>& b, int block, double startSec = 0.0)
        {
            fx.initialise ({ te::TimePosition::fromSeconds (startSec), rate, block });
            for (int start = 0; start < b.getNumSamples(); start += block)
            {
                const int n = std::min (block, b.getNumSamples() - start);
                te::PluginRenderContext fc (&b, start, n, nullptr, 0.0,
                                            te::TimeRange (te::TimePosition::fromSeconds (startSec + start / rate), te::TimeDuration::fromSeconds (n / rate)),
                                            true, false, true, false);
                fx.applyToBuffer (fc);
            }
        };
        auto level = [] (const juce::AudioBuffer<float>& b, int ch, double hz, double from, double len)
        {
            const int a = (int) (from * rate), n = (int) (len * rate);
            const double w = juce::MathConstants<double>::twoPi * hz / rate, k = 2.0 * std::cos (w);
            double s1 = 0, s2 = 0;
            for (int i = a; i < a + n; ++i) { const double s0 = b.getSample (ch, i) + k * s1 - s2; s2 = s1; s1 = s0; }
            return std::sqrt (std::max (0.0, s1 * s1 + s2 * s2 - k * s1 * s2)) * 2.0 / n;
        };
        auto rms = [] (const juce::AudioBuffer<float>& b, int ch, double from, double len)
        {
            return (double) b.getRMSLevel (ch, (int) (from * rate), (int) (len * rate));
        };
        auto dB = [] (double x) { return (double) juce::Decibels::gainToDecibels ((float) x, -200.0f); };
        auto makeStereo = [&] (double seconds, std::function<std::pair<float, float> (double)> fn)
        {
            juce::AudioBuffer<float> b (2, (int) (seconds * rate));
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                auto [l, r] = fn (i / rate);
                b.setSample (0, i, l);
                b.setSample (1, i, r);
            }
            return b;
        };
        auto sine = [twoPi] (double hz, double t) { return (float) std::sin (twoPi * hz * t); };
        auto finite = [] (const juce::AudioBuffer<float>& b)
        {
            for (int c = 0; c < b.getNumChannels(); ++c)
                for (int i = 0; i < b.getNumSamples(); ++i)
                    if (! std::isfinite (b.getSample (c, i))) return false;
            return true;
        };
        auto set = [] (te::AutomatableParameter::Ptr param, float v) { param->setParameter (v, juce::sendNotification); };
        auto listed = [] (const char* type)
        {
            for (auto& e : imp::getBuiltInEffects())
                if (e.xmlTypeName == type) return e.category.isNotEmpty();
            return false;
        };

        // Utilidade
        {
            auto plugin = make (imp::UtilityPlugin::xmlTypeName);
            auto u = dynamic_cast<imp::UtilityPlugin*> (plugin.get());
            check (u != nullptr && listed (imp::UtilityPlugin::xmlTypeName), "Utilidade criada e no menu");
            if (u != nullptr)
            {
                auto in = makeStereo (1.0, [&] (double t) { return std::pair { 0.3f * sine (440, t), 0.3f * sine (660, t) }; });
                auto out = in;
                set (u->widthParam, 0.0f);
                process (*u, out, 512);
                float diff = 0.0f;
                for (int i = 0; i < out.getNumSamples(); ++i) diff = std::max (diff, std::abs (out.getSample (0, i) - out.getSample (1, i)));
                check (diff < 1.0e-5f, "largura 0% deixa mono (L = R)");
                check (std::abs (dB (level (out, 0, 440, 0.2, 0.5)) - dB (0.15)) < 0.2, "mono soma os dois lados pela metade");

                // Side-only bass and treble: the bass leaves the sides, the treble stays
                set (u->widthParam, 1.0f);
                set (u->monoBelowParam, 120.0f);
                auto sides = makeStereo (1.0, [&] (double t) { const float a = 0.3f * sine (60, t) + 0.3f * sine (1000, t); return std::pair { a, -a }; });
                auto sidesOut = sides;
                process (*u, sidesOut, 512);
                const double bassCut = dB (level (sidesOut, 0, 60, 0.3, 0.6)) - dB (level (sides, 0, 60, 0.3, 0.6));
                const double trebleChange = dB (level (sidesOut, 0, 1000, 0.3, 0.6)) - dB (level (sides, 0, 1000, 0.3, 0.6));
                check (bassCut < -20.0, "mono abaixo de 120 Hz tira o grave dos lados (" + juce::String (bassCut, 1) + " dB)");
                check (std::abs (trebleChange) < 0.5, "o agudo dos lados fica (" + juce::String (trebleChange, 2) + " dB)");

                auto centre = makeStereo (1.0, [&] (double t) { const float a = 0.3f * sine (60, t); return std::pair { a, a }; });
                auto centreOut = centre;
                process (*u, centreOut, 512);
                check (std::abs (dB (level (centreOut, 0, 60, 0.3, 0.6)) - dB (level (centre, 0, 60, 0.3, 0.6))) < 0.1, "grave no centro nao muda");

                set (u->monoBelowParam, 0.0f);
                set (u->gainParam, 6.0f);
                auto loud = in;
                process (*u, loud, 512);
                check (std::abs (dB (level (loud, 0, 440, 0.2, 0.5)) - dB (level (in, 0, 440, 0.2, 0.5)) - 6.0) < 0.1, "ganho +6 dB");

                set (u->gainParam, 0.0f);
                set (u->balanceParam, -1.0f);
                auto left = in;
                process (*u, left, 512);
                check (rms (left, 1, 0.1, 0.8) < 1.0e-6 && std::abs (dB (rms (left, 0, 0.1, 0.8)) - dB (rms (in, 0, 0.1, 0.8))) < 0.1,
                       "balanco todo para a esquerda cala a direita");

                set (u->balanceParam, 0.0f);
                set (u->phaseParam, (float) imp::UtilityPlugin::Phase::invertLeft);
                set (u->channelsParam, (float) imp::UtilityPlugin::Channels::swap);
                auto swapped = in;
                process (*u, swapped, 512);
                bool ok = true;
                for (int i = 0; i < in.getNumSamples(); ++i)
                    ok = ok && std::abs (swapped.getSample (0, i) + in.getSample (1, i)) < 1.0e-6f
                            && std::abs (swapped.getSample (1, i) - in.getSample (0, i)) < 1.0e-6f;
                check (ok, "trocar E/D e inverter a fase da esquerda");
            }
        }

        // Transientes: hits of a 200 Hz tone with an instant start and an 80 ms decay
        {
            auto plugin = make (imp::TransientPlugin::xmlTypeName);
            auto tr = dynamic_cast<imp::TransientPlugin*> (plugin.get());
            check (tr != nullptr && listed (imp::TransientPlugin::xmlTypeName), "Transientes criado e no menu");
            if (tr != nullptr)
            {
                const double hits[] = { 0.1, 0.8, 1.5 };
                auto drums = makeStereo (2.2, [&] (double t)
                {
                    float x = 0.0f;
                    for (auto h : hits)
                        if (t >= h) x += 0.5f * (float) std::exp (-(t - h) / 0.08) * sine (200, t - h);
                    return std::pair { x, x };
                });
                struct Change { double onset = 0, tail = 0; };
                auto measure = [&] (float attack, float sustain)
                {
                    set (tr->attackParam, attack);
                    set (tr->sustainParam, sustain);
                    auto out = drums;
                    process (*tr, out, 256);
                    Change c;
                    for (int h = 1; h < 3; ++h)
                    {
                        c.onset += (dB (rms (out, 0, hits[h], 0.005)) - dB (rms (drums, 0, hits[h], 0.005))) / 2.0;
                        c.tail += (dB (rms (out, 0, hits[h] + 0.15, 0.1)) - dB (rms (drums, 0, hits[h] + 0.15, 0.1))) / 2.0;
                    }
                    check (finite (out), "Transientes: saida valida");
                    return c;
                };
                auto moreAttack = measure (1.0f, 0.0f);
                check (moreAttack.onset > 3.0 && std::abs (moreAttack.tail) < 1.5,
                       "ataque +100%: inicio da batida mais forte, cauda igual (" + juce::String (moreAttack.onset, 1) + " / " + juce::String (moreAttack.tail, 1) + " dB)");
                auto lessAttack = measure (-1.0f, 0.0f);
                check (lessAttack.onset < -3.0 && std::abs (lessAttack.tail) < 1.5,
                       "ataque -100%: inicio mais macio (" + juce::String (lessAttack.onset, 1) + " / " + juce::String (lessAttack.tail, 1) + " dB)");
                auto moreSustain = measure (0.0f, 1.0f);
                check (moreSustain.tail > 3.0 && std::abs (moreSustain.onset) < 2.0,
                       "sustentacao +100%: cauda mais longa (" + juce::String (moreSustain.onset, 1) + " / " + juce::String (moreSustain.tail, 1) + " dB)");
                auto lessSustain = measure (0.0f, -1.0f);
                check (lessSustain.tail < -3.0 && std::abs (lessSustain.onset) < 2.0,
                       "sustentacao -100%: cauda mais curta (" + juce::String (lessSustain.onset, 1) + " / " + juce::String (lessSustain.tail, 1) + " dB)");

                for (double hz : { 1000.0, 50.0 })
                {
                    set (tr->attackParam, 1.0f);
                    set (tr->sustainParam, 1.0f);
                    auto steady = makeStereo (2.0, [&] (double t) { const float x = 0.3f * sine (hz, t); return std::pair { x, x }; });
                    auto out = steady;
                    process (*tr, out, 256);
                    const double change = dB (level (out, 0, hz, 0.5, 1.0)) - dB (level (steady, 0, hz, 0.5, 1.0));
                    check (std::abs (change) < 0.5, "som continuo (" + juce::String (hz, 0) + " Hz) nao muda (" + juce::String (change, 2) + " dB)");
                }
            }
        }

        // Multibanda (OTT)
        {
            using MB = imp::MultibandPlugin;
            check (MB::compressionGainDb (-30.0f, 1.0f, 1.0f) == 0.0f, "OTT: entre os limiares nada muda");
            check (MB::compressionGainDb (-6.0f, 1.0f, 1.0f) < -15.0f && MB::compressionGainDb (-6.0f, 1.0f, 0.0f) == 0.0f, "OTT: alto abaixa (so com Para baixo)");
            check (MB::compressionGainDb (-56.0f, 1.0f, 1.0f) > 10.0f && MB::compressionGainDb (-56.0f, 0.0f, 1.0f) == 0.0f, "OTT: baixo sobe (so com Para cima)");
            check (MB::compressionGainDb (-90.0f, 1.0f, 1.0f) == 0.0f, "OTT: silencio nao sobe");

            auto plugin = make (MB::xmlTypeName);
            auto mb = dynamic_cast<MB*> (plugin.get());
            check (mb != nullptr && listed (MB::xmlTypeName), "Multibanda criado e no menu");
            if (mb != nullptr)
            {
                auto tone = [&] (double hz, float amp)
                {
                    return makeStereo (1.5, [&] (double t) { const float x = amp * sine (hz, t); return std::pair { x, x }; });
                };
                auto changeAt = [&] (double hz, float amp)
                {
                    auto in = tone (hz, amp), out = in;
                    process (*mb, out, 512);
                    return dB (level (out, 0, hz, 0.8, 0.6)) - dB (level (in, 0, hz, 0.8, 0.6));
                };

                set (mb->depthParam, 0.0f);
                double worst = 0.0;
                for (double hz : { 50.0, 120.0, 400.0, 2500.0, 8000.0 })
                    worst = std::max (worst, std::abs (changeAt (hz, 0.3f)));
                check (worst < 0.3, "profundidade 0: as tres bandas somam reto (" + juce::String (worst, 2) + " dB)");

                set (mb->bandGainParam[0], 6.0f);
                const double lowUp = changeAt (50.0, 0.3f), highSame = changeAt (8000.0, 0.3f);
                check (std::abs (lowUp - 6.0) < 0.4 && std::abs (highSame) < 0.3,
                       "ganho dos graves so mexe nos graves (" + juce::String (lowUp, 2) + " / " + juce::String (highSame, 2) + " dB)");
                set (mb->bandGainParam[0], 0.0f);

                set (mb->depthParam, 1.0f);
                const double loud = changeAt (1000.0, 0.7f);
                const double quiet = changeAt (1000.0, 0.003f);
                check (mb->getBandGainDb (1) > 3.0f, "medidor da banda do meio mostra o ganho");
                const double silence = changeAt (1000.0, 0.00001f);
                check (loud < -8.0, "OTT: som alto abaixa (" + juce::String (loud, 1) + " dB)");
                check (quiet > 6.0, "OTT: som baixo sobe (" + juce::String (quiet, 1) + " dB)");
                check (std::abs (silence) < 1.0, "OTT: quase silencio fica onde esta (" + juce::String (silence, 1) + " dB)");

                auto noise = makeStereo (1.0, [rnd = juce::Random (5)] (double) mutable { const float x = 0.5f * (rnd.nextFloat() * 2.0f - 1.0f); return std::pair { x, x }; });
                process (*mb, noise, 333);
                check (finite (noise), "OTT: saida valida com ruido");
            }
        }

        // Lo-fi
        {
            auto plugin = make (imp::LoFiPlugin::xmlTypeName);
            auto lf = dynamic_cast<imp::LoFiPlugin*> (plugin.get());
            check (lf != nullptr && listed (imp::LoFiPlugin::xmlTypeName), "Lo-fi criado e no menu");
            if (lf != nullptr)
            {
                auto neutral = [&]
                {
                    set (lf->bitsParam, 16.0f);
                    set (lf->rateParam, 44100.0f);
                    for (auto prm : { lf->wowParam, lf->flutterParam, lf->hissParam, lf->crackleParam, lf->driveParam })
                        set (prm, 0.0f);
                    set (lf->toneParam, 1.0f);
                    set (lf->mixParam, 1.0f);
                };
                auto in = makeStereo (2.0, [&] (double t) { return std::pair { 0.5f * sine (1000, t), 0.4f * sine (1000, t) }; });

                neutral();
                auto clean = in;
                process (*lf, clean, 512);
                const int lat = lf->getLatencySamples();
                check (lat > 0 && std::abs (lf->getLatencySeconds() * rate - lat) < 1.0e-6, "Lo-fi informa a latencia (" + juce::String (lat) + " amostras)");
                float err = 0.0f;
                for (int c = 0; c < 2; ++c)
                    for (int i = lat; i < clean.getNumSamples(); ++i)
                        err = std::max (err, std::abs (clean.getSample (c, i) - in.getSample (c, i - lat)));
                check (err < 1.0e-4f, "Lo-fi zerado so atrasa pela latencia informada (erro " + juce::String (err, 6) + ")");

                auto errorRms = [&] (const juce::AudioBuffer<float>& b)
                {
                    double sum = 0.0;
                    const int from = (int) (0.2 * rate), to = (int) (1.8 * rate);
                    for (int i = from; i < to; ++i) { const double d = b.getSample (0, i) - in.getSample (0, i - lat); sum += d * d; }
                    return std::sqrt (sum / (to - from));
                };
                set (lf->bitsParam, 4.0f);
                auto crushed = in;
                process (*lf, crushed, 512);
                const double crushErr = errorRms (crushed);
                check (crushErr > 0.01 && crushErr < 0.1, "4 bits: degraus no som (" + juce::String (dB (crushErr), 1) + " dB de erro)");

                neutral();
                set (lf->rateParam, 4000.0f);
                auto decimated = in;
                process (*lf, decimated, 512);
                const double alias = dB (level (decimated, 0, 3000, 0.2, 1.5)) - dB (level (decimated, 0, 1000, 0.2, 1.5));
                const double cleanAlias = dB (level (clean, 0, 3000, 0.2, 1.5)) - dB (level (clean, 0, 1000, 0.2, 1.5));
                check (alias > -30.0 && cleanAlias < -80.0, "taxa 4 kHz: aparece o espelho em 3 kHz (" + juce::String (alias, 1) + " dB)");

                // Wow: the pitch of a steady 1 kHz tone wobbles
                auto pitchRange = [&] (const juce::AudioBuffer<float>& b)
                {
                    std::vector<double> crossings;
                    for (int i = (int) (0.2 * rate); i < b.getNumSamples(); ++i)
                    {
                        const float a = b.getSample (0, i - 1), c = b.getSample (0, i);
                        if (a < 0.0f && c >= 0.0f) crossings.push_back ((i - 1 + a / (a - c)) / rate);
                    }
                    double lo = 1.0e9, hi = 0.0;
                    for (size_t k = 0; k + 50 < crossings.size(); k += 10)
                    {
                        const double f = 50.0 / (crossings[k + 50] - crossings[k]);
                        lo = std::min (lo, f); hi = std::max (hi, f);
                    }
                    return hi - lo;
                };
                neutral();
                set (lf->wowParam, 1.0f);
                auto wobbly = in;
                process (*lf, wobbly, 512);
                const double wobble = pitchRange (wobbly), steady = pitchRange (clean);
                check (wobble > 5.0 && steady < 0.5, "wow: a afinacao balanca (" + juce::String (wobble, 1) + " Hz, sem wow " + juce::String (steady, 2) + " Hz)");

                juce::AudioBuffer<float> silence (2, (int) (2.0 * rate));
                neutral();
                set (lf->hissParam, 1.0f);
                auto hissy = silence;
                hissy.clear();
                process (*lf, hissy, 512);
                const double hissDb = dB (rms (hissy, 0, 0.1, 1.8));
                check (hissDb > -60.0 && hissDb < -20.0, "chiado de fita no silencio (" + juce::String (hissDb, 1) + " dB)");

                neutral();
                set (lf->crackleParam, 1.0f);
                auto vinyl = silence;
                vinyl.clear();
                process (*lf, vinyl, 512);
                int clicks = 0;
                for (int i = 1; i < vinyl.getNumSamples(); ++i)
                    if (std::abs (vinyl.getSample (0, i)) > 0.02f && std::abs (vinyl.getSample (0, i - 1)) <= 0.02f) ++clicks;
                check (clicks > 10 && clicks < 200, "estalos de vinil (" + juce::String (clicks) + " em 2 s)");

                neutral();
                auto quiet = silence;
                quiet.clear();
                process (*lf, quiet, 512);
                check (quiet.getMagnitude (0, quiet.getNumSamples()) == 0.0f, "sem chiado e sem vinil: silencio continua silencio");

                // The defaults do something audible and stay sane
                auto defaults = make (imp::LoFiPlugin::xmlTypeName);
                auto noisy = makeStereo (1.0, [rnd = juce::Random (9)] (double) mutable { const float x = 0.9f * (rnd.nextFloat() * 2.0f - 1.0f); return std::pair { x, -x }; });
                process (*defaults, noisy, 300);
                check (finite (noisy) && noisy.getMagnitude (0, noisy.getNumSamples()) < 2.0f, "Lo-fi padrao: saida valida");
            }
        }

        // Auto-filtro and auto-pan follow the song's beat
        {
            using L = imp::TempoLfo;
            check (L::getCycleBeats (5, 4) == 1.0 && L::getCycleBeats (3, 4) == 4.0 && L::getCycleBeats (3, 3) == 3.0
                   && std::abs (L::getCycleBeats (10, 4) - 1.0 / 3.0) < 1.0e-9 && L::getCycleBeats (0, 4) == 0.0, "ritmos do LFO em batidas");
            check (L::getRateNames().size() == 15 && L::getShapeNames().size() == 6, "nomes de ritmos e formas");
            check (std::abs (L::shapeValue (L::Shape::sine, 0.25, 0) - 1.0f) < 1.0e-5f && L::shapeValue (L::Shape::square, 0.6, 0) == -1.0f
                   && std::abs (L::shapeValue (L::Shape::triangle, 0.5, 0) - 0.0f) < 1.0e-5f && L::shapeValue (L::Shape::sawUp, 0.0, 0) == -1.0f,
                   "formas do LFO");
            bool repeatable = true, varied = false;
            for (int k = 0; k < 20; ++k)
            {
                const float v = L::shapeValue (L::Shape::random, k + 0.3, k);
                repeatable = repeatable && v == L::shapeValue (L::Shape::random, k + 0.9, k) && v >= -1.0f && v <= 1.0f;
                varied = varied || std::abs (v - L::shapeValue (L::Shape::random, 0.3, 0)) > 0.2f;
            }
            check (repeatable && varied, "forma aleatoria: um valor por ciclo, igual em cada render");

            p.setBpm (120.0);   // a beat every 0.5 s
            auto plugin = make (imp::AutoFilterPlugin::xmlTypeName);
            auto af = dynamic_cast<imp::AutoFilterPlugin*> (plugin.get());
            check (af != nullptr && listed (imp::AutoFilterPlugin::xmlTypeName), "Auto-filtro criado e no menu");
            if (af != nullptr)
            {
                // Square LFO at 1/4: the first half of each beat open (8 kHz), the second closed (125 Hz)
                set (af->typeParam, 0.0f);
                set (af->cutoffParam, 1000.0f);
                set (af->resonanceParam, 0.0f);
                set (af->depthParam, 1.0f);
                set (af->rateParam, 5.0f);
                set (af->shapeParam, (float) L::Shape::square);
                auto in = makeStereo (2.0, [&] (double t) { const float x = 0.3f * sine (2000, t); return std::pair { x, x }; });
                auto halves = [&] (double startSec)
                {
                    auto out = in;
                    process (*af, out, 256, startSec);
                    double open = 0, closed = 0;
                    for (int beat = 1; beat < 3; ++beat)
                    {
                        // windows in song time, converted to the buffer's time
                        open += dB (rms (out, 0, beat * 0.5 + 0.08 - startSec, 0.12)) / 2.0;
                        closed += dB (rms (out, 0, beat * 0.5 + 0.33 - startSec, 0.12)) / 2.0;
                    }
                    return open - closed;
                };
                const double fromStart = halves (0.0), fromMiddle = halves (0.25);
                check (fromStart > 20.0, "auto-filtro abre e fecha em cada batida (" + juce::String (fromStart, 1) + " dB)");
                check (fromMiddle > 20.0, "tocando do meio de uma batida, continua no tempo da musica (" + juce::String (fromMiddle, 1) + " dB)");

                set (af->depthParam, 0.0f);
                set (af->cutoffParam, 200.0f);
                auto dull = in;
                process (*af, dull, 256);
                set (af->envelopeParam, 1.0f);
                auto bright = in;
                process (*af, bright, 256);
                const double envelopeGain = dB (rms (bright, 0, 0.5, 1.0)) - dB (rms (dull, 0, 0.5, 1.0));
                check (envelopeGain > 10.0, "envelope: som forte abre o filtro (" + juce::String (envelopeGain, 1) + " dB)");
                check (af->getCurrentCutoff() > 1000.0f, "corte atual para a tela");
            }

            auto panPlugin = make (imp::AutoPanPlugin::xmlTypeName);
            auto ap = dynamic_cast<imp::AutoPanPlugin*> (panPlugin.get());
            check (ap != nullptr && listed (imp::AutoPanPlugin::xmlTypeName), "Auto-pan criado e no menu");
            if (ap != nullptr)
            {
                set (ap->depthParam, 1.0f);
                set (ap->rateParam, 5.0f);
                set (ap->shapeParam, (float) L::Shape::sine);
                auto in = makeStereo (2.0, [&] (double t) { const float x = 0.3f * sine (500, t); return std::pair { x, x }; });
                auto out = in;
                process (*ap, out, 256);
                // At a quarter of each beat (sine top) the left dips, at three quarters the right does
                const double leftAtQuarter = dB (rms (out, 0, 1.125 - 0.005, 0.01)), rightAtQuarter = dB (rms (out, 1, 1.125 - 0.005, 0.01));
                const double leftAtThree = dB (rms (out, 0, 1.375 - 0.005, 0.01)), rightAtThree = dB (rms (out, 1, 1.375 - 0.005, 0.01));
                check (leftAtQuarter < rightAtQuarter - 25.0 && rightAtThree < leftAtThree - 25.0,
                       "auto-pan vai de um lado para o outro a cada batida (" + juce::String (leftAtQuarter, 1) + " / " + juce::String (rightAtQuarter, 1) + " dB)");

                set (ap->modeParam, 1.0f);
                auto trem = in;
                process (*ap, trem, 256);
                bool same = true;
                for (int i = 0; i < trem.getNumSamples(); ++i) same = same && trem.getSample (0, i) == trem.getSample (1, i);
                const double dip = dB (rms (trem, 0, 1.125 - 0.005, 0.01)), top = dB (rms (trem, 0, 1.375 - 0.005, 0.01));
                check (same && dip < top - 25.0, "tremolo: os dois lados pulsam juntos (" + juce::String (dip, 1) + " / " + juce::String (top, 1) + " dB)");

                set (ap->depthParam, 0.0f);
                auto untouched = in;
                process (*ap, untouched, 256);
                check (std::abs (dB (rms (untouched, 0, 0.1, 1.8)) - dB (rms (in, 0, 0.1, 1.8))) < 0.01, "profundidade 0 nao muda nada");
            }
        }

        // Reverb de convolução
        {
            using CR = imp::ConvolutionReverbPlugin;
            check (CR::getRoomNames().size() == 6, "seis espacos prontos");
            // Schroeder decay: time from -5 to -25 dB, times 3
            auto rt60 = [] (const juce::AudioBuffer<float>& ir, double irRate)
            {
                std::vector<double> tail ((size_t) ir.getNumSamples() + 1, 0.0);
                for (int i = ir.getNumSamples() - 1; i >= 0; --i)
                    tail[(size_t) i] = tail[(size_t) i + 1] + (double) ir.getSample (0, i) * ir.getSample (0, i) + (double) ir.getSample (1, i) * ir.getSample (1, i);
                int at5 = -1, at25 = -1;
                for (int i = 0; i < ir.getNumSamples(); ++i)
                {
                    const double d = 10.0 * std::log10 (tail[(size_t) i] / tail[0] + 1.0e-30);
                    if (at5 < 0 && d <= -5.0) at5 = i;
                    if (at25 < 0 && d <= -25.0) { at25 = i; break; }
                }
                return at5 >= 0 && at25 > at5 ? 3.0 * (at25 - at5) / irRate : 0.0;
            };
            const double quarto = rt60 (CR::makeRoom (0, 48000.0), 48000.0), sala = rt60 (CR::makeRoom (2, 48000.0), 48000.0),
                         igreja = rt60 (CR::makeRoom (4, 48000.0), 48000.0);
            check (quarto > 0.3 && quarto < 0.8 && sala > 1.0 && sala < 2.2 && igreja > 3.2 && igreja < 6.5,
                   "tempos de reverb: quarto " + juce::String (quarto, 2) + " s, sala " + juce::String (sala, 2) + " s, igreja " + juce::String (igreja, 2) + " s");
            auto placa = CR::makeRoom (5, 48000.0);
            bool decorrelated = false;
            for (int i = 0; i < 2000; ++i) decorrelated = decorrelated || std::abs (placa.getSample (0, i) - placa.getSample (1, i)) > 1.0e-3f;
            check (decorrelated, "esquerda e direita diferentes (reverb estereo)");

            auto plugin = make (CR::xmlTypeName);
            auto cr = dynamic_cast<CR*> (plugin.get());
            check (cr != nullptr && listed (CR::xmlTypeName), "Reverb de convolucao criada e no menu");
            if (cr != nullptr)
            {
                check (cr->getRoom() == 2 && std::abs (cr->getIrSeconds() - 1.8) < 0.01, "comeca na Sala");
                set (cr->mixParam, 1.0f);
                set (cr->predelayParam, 0.0f);
                set (cr->lowCutParam, 20.0f);
                set (cr->highCutParam, 20000.0f);
                auto impulseAt = [&] (double seconds, double hit)
                {
                    juce::AudioBuffer<float> b (2, (int) (seconds * rate));
                    b.clear();
                    b.setSample (0, (int) (hit * rate), 1.0f);
                    b.setSample (1, (int) (hit * rate), 1.0f);
                    return b;
                };
                auto room = [&] (int index)
                {
                    cr->setRoom (index);
                    auto b = impulseAt (3.0, 0.1);
                    process (*cr, b, 512);
                    return b;
                };
                auto placaOut = room (5);
                check (rms (placaOut, 0, 0.0, 0.0995) < 1.0e-7 && rms (placaOut, 0, 0.1, 0.01) > 1.0e-3,
                       "sem latencia: a reverb comeca junto com o som (" + juce::String (dB (rms (placaOut, 0, 0.0, 0.0995)), 1) + " / "
                       + juce::String (dB (rms (placaOut, 0, 0.1, 0.01)), 1) + " dB)");
                check (finite (placaOut), "Reverb: saida valida");
                auto quartoOut = room (0), igrejaOut = room (4);
                const double quartoLate = dB (rms (quartoOut, 0, 1.1, 0.3)), igrejaLate = dB (rms (igrejaOut, 0, 1.1, 0.3));
                check (igrejaLate > quartoLate + 20.0, "igreja soa muito mais longa que o quarto (" + juce::String (igrejaLate, 1) + " / " + juce::String (quartoLate, 1) + " dB)");

                set (cr->predelayParam, 50.0f);
                auto delayed = room (5);
                check (rms (delayed, 0, 0.0, 0.149) < 1.0e-7 && rms (delayed, 0, 0.15, 0.01) > 1.0e-3, "pre-delay de 50 ms");
                set (cr->predelayParam, 0.0f);

                set (cr->mixParam, 0.0f);
                auto dryOnly = impulseAt (1.0, 0.1);
                process (*cr, dryOnly, 512);
                check (dryOnly.getSample (0, (int) (0.1 * rate)) == 1.0f && rms (dryOnly, 0, 0.11, 0.5) == 0.0, "mistura 0%: so o som seco");
                set (cr->mixParam, 1.0f);

                // An IR file: one echo 100 ms after the hit
                auto irFile = juce::File::createTempFile (".wav");
                writeWav (irFile, 0.3, [] (double t) { return t < 1.0 / 44100.0 ? 1.0f : (std::abs (t - 0.1) < 0.5 / 44100.0 ? 0.5f : 0.0f); });
                check (cr->setIrFile (irFile) && cr->getRoom() == -1 && ! cr->isIrFileMissing() && cr->getIrFile() == irFile, "carrega IR de arquivo");
                auto echoed = impulseAt (1.0, 0.1);
                process (*cr, echoed, 512);
                int loudest = 0;
                for (int i = (int) (0.15 * rate); i < echoed.getNumSamples(); ++i)
                    if (std::abs (echoed.getSample (0, i)) > std::abs (echoed.getSample (0, loudest))) loudest = i;
                check (std::abs (loudest / rate - 0.2) < 0.002, "o eco do arquivo aparece 100 ms depois (" + juce::String (loudest / rate, 3) + " s)");
                check (! cr->setIrFile (juce::File::createTempFile (".wav")), "arquivo vazio nao vira IR");

                const auto missing = irFile.getSiblingFile ("nao-existe-ir.wav");
                cr->state.setProperty ("irFile", missing.getFullPathName(), nullptr);
                check (cr->isIrFileMissing() && std::abs (cr->getIrSeconds() - 1.8) < 0.01, "IR sumiu: toca a Sala e avisa");
                irFile.deleteFile();

                // Changing the space while playing: picked up by the audio thread without stopping
                cr->setRoom (0);
                juce::AudioBuffer<float> live (2, (int) (4.0 * rate));
                live.clear();
                live.setSample (0, (int) (2.5 * rate), 1.0f);
                live.setSample (1, (int) (2.5 * rate), 1.0f);
                cr->initialise ({ te::TimePosition(), rate, 512 });
                for (int start = 0; start < live.getNumSamples(); start += 512)
                {
                    if (start == (int) (1.0 * rate) / 512 * 512)
                    {
                        cr->setRoom (4);
                        for (int k = 0; k < 50 && cr->getIrSeconds() < 5.0; ++k) juce::Thread::sleep (10);
                    }
                    const int n = std::min (512, live.getNumSamples() - start);
                    te::PluginRenderContext fc (&live, start, n, nullptr, 0.0,
                                                te::TimeRange (te::TimePosition::fromSeconds (start / rate), te::TimeDuration::fromSeconds (n / rate)),
                                                true, false, true, false);
                    cr->applyToBuffer (fc);
                    if (start > (int) (1.0 * rate) && start < (int) (2.0 * rate))
                        juce::Thread::sleep (2);   // give JUCE's loader thread time, as a real-time callback would
                }
                const double liveLate = dB (rms (live, 0, 3.5, 0.3));
                check (liveLate > quartoLate + 20.0, "troca de espaco tocando: a igreja entra sem parar (" + juce::String (liveLate, 1) + " dB)");
                check (finite (live), "troca de espaco: saida valida");
            }
        }

        // Vocoder
        {
            using V = imp::VocoderPlugin;
            auto plugin = make (V::xmlTypeName);
            auto voc = dynamic_cast<V*> (plugin.get());
            check (voc != nullptr && listed (V::xmlTypeName), "Vocoder criado e no menu");
            if (voc != nullptr)
            {
                check (voc->getInputChannelNames().size() == 3, "vocoder tem entrada de portadora (sidechain)");
                check (std::abs (V::getBandHz (0) - 100.0f) < 0.01f && std::abs (V::getBandHz (V::numBands - 1) - 8000.0f) < 1.0f, "20 bandas de 100 Hz a 8 kHz");

                auto voice = makeStereo (2.0, [&] (double t) { const float x = 0.3f * sine (1000, t); return std::pair { x, x }; });
                set (voc->carrierParam, (float) V::Carrier::saw);
                set (voc->noteParam, 48.0f);   // C3, 130.8 Hz
                set (voc->sibilanceParam, 0.0f);
                auto robot = voice;
                process (*voc, robot, 512);
                const double h8 = dB (level (robot, 0, 130.81 * 8, 0.5, 1.0)), h30 = dB (level (robot, 0, 130.81 * 30, 0.5, 1.0)),
                             at1k = dB (level (robot, 0, 1000.0, 0.5, 1.0));
                check (h8 > h30 + 20.0, "a voz em 1 kHz acende a regiao de 1 kHz da serra (" + juce::String (h8, 1) + " / " + juce::String (h30, 1) + " dB)");
                check (h8 > at1k + 15.0, "o que sai tem a afinacao da portadora, nao da voz (" + juce::String (h8, 1) + " / " + juce::String (at1k, 1) + " dB)");
                const double levelChange = dB (rms (robot, 0, 0.5, 1.0)) - dB (rms (voice, 0, 0.5, 1.0));
                check (std::abs (levelChange) < 5.0, "volume parecido com o da voz (" + juce::String (levelChange, 1) + " dB)");
                // Noise with a voice-like spectrum (most of it under 3 kHz)
                auto breath = makeStereo (2.0, [rnd = juce::Random (4), a = 0.0f, b = 0.0f] (double) mutable
                {
                    a += 0.35f * (rnd.nextFloat() * 2.0f - 1.0f - a);
                    b += 0.35f * (a - b);
                    return std::pair { b, b };
                });
                auto breathOut = breath;
                process (*voc, breathOut, 512);
                const double breathChange = dB (rms (breathOut, 0, 0.5, 1.0)) - dB (rms (breath, 0, 0.5, 1.0));
                check (std::abs (breathChange) < 5.0, "volume parecido com som largo (ruido) tambem (" + juce::String (breathChange, 1) + " dB)");
                check (finite (robot), "Vocoder: saida valida");

                set (voc->formantParam, 1.0f);
                auto shifted = voice;
                process (*voc, shifted, 512);
                check (dB (level (shifted, 0, 130.81 * 16, 0.5, 1.0)) > dB (level (shifted, 0, 130.81 * 8, 0.5, 1.0)) + 6.0, "formante +1 oitava sobe o brilho");
                set (voc->formantParam, 0.0f);

                juce::AudioBuffer<float> silentVoice (2, (int) (1.0 * rate));
                silentVoice.clear();
                set (voc->carrierParam, (float) V::Carrier::noise);
                process (*voc, silentVoice, 512);
                check (rms (silentVoice, 0, 0.2, 0.7) < 1.0e-4, "sem voz, sem som");

                // Sidechain carrier: a 220 Hz sawtooth on the third channel
                juce::AudioBuffer<float> withCarrier (3, voice.getNumSamples());
                for (int i = 0; i < withCarrier.getNumSamples(); ++i)
                {
                    withCarrier.setSample (0, i, voice.getSample (0, i));
                    withCarrier.setSample (1, i, voice.getSample (1, i));
                    float saw = 0.0f;
                    for (int h = 1; h < 40; ++h) saw += 0.3f * sine (220.0 * h, i / rate) / (float) h;
                    withCarrier.setSample (2, i, saw);
                }
                set (voc->carrierParam, (float) V::Carrier::sidechain);
                process (*voc, withCarrier, 512);
                check (dB (level (withCarrier, 0, 1100.0, 0.5, 1.0)) > dB (level (withCarrier, 0, 130.81 * 8, 0.5, 1.0)) + 15.0,
                       "portadora de outra faixa: sai com as notas dela");

                set (voc->mixParam, 0.0f);
                auto dry = voice;
                process (*voc, dry, 512);
                bool same = true;
                for (int i = 0; i < dry.getNumSamples(); ++i) same = same && dry.getSample (0, i) == voice.getSample (0, i);
                check (same, "mistura 0%: so a voz");

                // Choosing a carrier track wires the sidechain and switches the carrier to it
                auto vocalTrack = p.addAudioTrack ("Voz");
                auto synthTrack = p.addAudioTrack ("Synth");
                auto added = dynamic_cast<V*> (p.addEffect (*vocalTrack, V::xmlTypeName));
                check (added != nullptr, "vocoder na faixa");
                if (added != nullptr)
                {
                    p.setSidechainSource (*added, synthTrack);
                    check (p.getSidechainSource (*added) == synthTrack && juce::roundToInt (added->carrierParam->getCurrentValue()) == (int) V::Carrier::sidechain,
                           "escolher a faixa portadora liga o sidechain");
                    p.setSidechainSource (*added, nullptr);
                    check (p.getSidechainSource (*added) == nullptr && juce::roundToInt (added->carrierParam->getCurrentValue()) == (int) V::Carrier::saw,
                           "tirar a faixa volta para a serra");
                }
            }
        }

        // Every new effect on a track renders to a valid file
        {
            auto track = p.addAudioTrack ("Todos os efeitos");
            auto wav = juce::File::createTempFile (".wav");
            writeWav (wav, 2.0, [] (double t) { return (float) (0.4 * std::sin (juce::MathConstants<double>::twoPi * 220.0 * t) * std::exp (-3.0 * std::fmod (t, 0.5))); });
            p.importAudio (*track, wav, te::TimePosition());
            for (auto type : { imp::UtilityPlugin::xmlTypeName, imp::TransientPlugin::xmlTypeName, imp::MultibandPlugin::xmlTypeName,
                               imp::LoFiPlugin::xmlTypeName, imp::AutoFilterPlugin::xmlTypeName, imp::AutoPanPlugin::xmlTypeName,
                               imp::ConvolutionReverbPlugin::xmlTypeName, imp::VocoderPlugin::xmlTypeName })
                check (p.addEffect (*track, type) != nullptr, juce::String ("na faixa: ") + type);
            auto out = juce::File::createTempFile (".wav");
            const bool rendered = imp::Export::render (p, out, imp::Export::Settings()).wasOk();
            auto stats = analyse (engine, out);
            check (rendered && stats.seconds > 1.9 && stats.rms > 0.001f && stats.peak < 4.0f,
                   "exporta com os 8 efeitos novos (pico " + juce::String (stats.peak, 2) + ", rms " + juce::String (stats.rms, 3) + ")");
            wav.deleteFile();
            out.deleteFile();
        }

        // "Tipo" of the filter and the saturator: saved and opened again, the effects are still there
        {
            imp::Project q (engine);
            q.createNew (false);
            auto track = q.addAudioTrack ("Tipos");
            auto af = q.addEffect (*track, imp::AutoFilterPlugin::xmlTypeName);
            auto sat = q.addEffect (*track, imp::SaturatorPlugin::xmlTypeName);
            for (auto [fx, v] : { std::pair { af, 2.0f }, std::pair { sat, 3.0f } })
                if (auto param = fx != nullptr ? fx->getAutomatableParameterByID ("type") : nullptr)
                    param->setParameter (v, juce::sendNotificationSync);
            if (auto drive = sat != nullptr ? sat->getAutomatableParameterByID ("drive") : nullptr)
                drive->setParameter (12.0f, juce::sendNotificationSync);
            auto f = juce::File::createTempFile (".impdaw");
            check (q.saveAs (f).wasOk(), "salva com os tipos trocados");
            imp::Project r (engine);
            r.load (f);
            auto t = r.getTracks().isEmpty() ? nullptr : r.getTracks().getFirst();
            auto af2 = t != nullptr ? t->pluginList.findFirstPluginOfType<imp::AutoFilterPlugin>() : nullptr;
            auto sat2 = t != nullptr ? t->pluginList.findFirstPluginOfType<imp::SaturatorPlugin>() : nullptr;
            check (af2 != nullptr && juce::roundToInt (af2->typeParam->getCurrentValue()) == 2, "auto-filtro passa-banda volta do arquivo");
            check (sat2 != nullptr && juce::roundToInt (sat2->typeParam->getCurrentValue()) == 3, "saturacao lo-fi volta do arquivo");

            // A song saved before the fix (type="2.0" on the plugin) opens with the effects in place
            auto xml = f.loadFileAsString().replace ("type=\"impAutoFilter\"", "type=\"1.0\"").replace ("filterType=\"2.0\"", "")
                                           .replace ("type=\"impSaturator\"", "type=\"2.0\"").replace ("satType=\"3.0\"", "");
            f.replaceWithText (xml);
            imp::Project old (engine);
            old.load (f);
            auto t3 = old.getTracks().isEmpty() ? nullptr : old.getTracks().getFirst();
            auto af3 = t3 != nullptr ? t3->pluginList.findFirstPluginOfType<imp::AutoFilterPlugin>() : nullptr;
            auto sat3 = t3 != nullptr ? t3->pluginList.findFirstPluginOfType<imp::SaturatorPlugin>() : nullptr;
            check (af3 != nullptr && juce::roundToInt (af3->typeParam->getCurrentValue()) == 1
                   && sat3 != nullptr && juce::roundToInt (sat3->typeParam->getCurrentValue()) == 2, "arquivo antigo com o tipo quebrado e consertado ao abrir");
            f.deleteFile();
        }
    }

    void testUndoHistory (te::Engine& engine)
    {
        std::cout << "Historico do desfazer" << std::endl;
        imp::Project p (engine);
        p.createNew (false);
        auto& edit = p.getEdit();
        auto& um = edit.getUndoManager();
        auto& history = p.getUndoHistory();
        um.clearUndoHistory();
        auto last = [&] { history.flush(); auto s = history.getSteps(); return s.isEmpty() ? juce::String() : s[history.getCurrentIndex()]; };
        auto u = [] (const char* s) { return juce::String::fromUTF8 (s); };

        um.beginNewTransaction();
        auto baixo = p.addInstrumentTrack ("Baixo");
        check (baixo != nullptr && last() == "Nova faixa: Baixo", "nova faixa ganha o nome dela (" + last() + ")");
        const int tracksAfterFirst = p.getTracks().size();

        um.beginNewTransaction();
        auto clip = p.addMidiClip (*baixo, te::BeatPosition(), te::BeatDuration::fromBeats (4.0));
        check (clip != nullptr && last() == "Clipe criado", "clipe criado (" + last() + ")");
        if (clip == nullptr) return;

        um.beginNewTransaction();
        for (int i = 0; i < 3; ++i)
            clip->getSequence().addNote (60 + i, te::BeatPosition::fromBeats (i), te::BeatDuration::fromBeats (0.5), 100, 0, &um);
        check (last() == u ("3 notas adicionadas"), "tres notas num passo (" + last() + ")");

        um.beginNewTransaction();
        clip->setStart (te::TimePosition::fromSeconds (2.0), false, true);
        check (last() == "Clipe movido", "mover o clipe (" + last() + ")");

        um.beginNewTransaction();
        clip->setMuted (true);
        check (last() == "Clipe editado", "silenciar um clipe e um passo com nome (" + last() + ")");
        um.undo();
        check (! clip->isMuted(), "desfazer tira o mudo do clipe");

        um.beginNewTransaction();
        auto other = p.addInstrumentTrack ("Teclas");
        check (last() == "Nova faixa: Teclas", "segunda faixa (" + last() + ")");
        um.beginNewTransaction();
        const auto clipId = clip->itemID;
        clip->moveTo (*other);
        clip = dynamic_cast<te::MidiClip*> (te::findClipForID (edit, clipId));
        if (clip == nullptr) { check (false, "clipe achado depois de mudar de faixa"); return; }
        check (last() == "Clipe movido", "clipe para outra faixa e movido, nao apagado e criado (" + last() + ")");

        um.beginNewTransaction();
        p.addEffect (*other, imp::ConvolutionReverbPlugin::xmlTypeName);
        check (last() == u ("Efeito: Reverb de convolução"), "efeito com o nome do menu (" + last() + ")");

        um.beginNewTransaction();
        p.setBpm (97.0);
        check (last() == "Andamento", "andamento (" + last() + ")");

        other->setMute (true);   // not undoable in Tracktion: no step, no name
        um.beginNewTransaction();
        other->setName ("Piano");
        check (last() == "Renomear" && history.getSteps().size() == 9, "renomear; mudo nao e passo (" + last() + ")");

        um.beginNewTransaction (u ("Quantizar"));
        clip->getSequence().getNotes()[0]->setStartAndLength (te::BeatPosition::fromBeats (0.25), te::BeatDuration::fromBeats (0.5), &um);
        check (last() == "Quantizar", "passo com nome proprio fica com ele (" + last() + ")");

        // The real path: the name comes with the undo manager's message, without flush
        um.beginNewTransaction();
        clip->getSequence().removeNote (*clip->getSequence().getNotes()[1], &um);
        for (int i = 0; i < 20; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
        check (um.getUndoDescription() == "Nota apagada", "nome chega sozinho pela mensagem do desfazer (" + um.getUndoDescription() + ")");

        // A drag: many changes in one step
        um.beginNewTransaction();
        for (int i = 1; i <= 10; ++i)
        {
            clip->setStart (te::TimePosition::fromSeconds (2.0 + i * 0.1), false, true);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (5);
        }
        check (last() == "Clipe movido" && history.getSteps().size() == 12, "arrastar e um passo so (" + juce::String (history.getSteps().size()) + " passos)");

        const auto steps = history.getSteps();
        check (steps.size() == 12 && history.getCurrentIndex() == 11, "12 passos, o ultimo em efeito");

        // Jump back to after the first step and forward again
        history.goTo (0);
        check (history.getCurrentIndex() == 0 && p.getTracks().size() == tracksAfterFirst && baixo->getClips().isEmpty(),
               "voltar ao primeiro passo desfaz o resto");
        check (history.getSteps() == steps, "os nomes continuam na lista para refazer");
        history.goTo (-1);
        check (history.getCurrentIndex() == -1 && ! um.canUndo() && p.getTracks().size() == tracksAfterFirst - 1, "voltar ao inicio");
        history.goTo (steps.size() - 1);
        auto redone = dynamic_cast<te::MidiClip*> (te::findClipForID (edit, clipId));
        check (history.getCurrentIndex() == steps.size() - 1 && std::abs (p.getBpm() - 97.0) < 1.0e-6 && redone != nullptr
                && redone->getSequence().getNumNotes() == 2, "ir ao fim refaz tudo (passo " + juce::String (history.getCurrentIndex()) + ", " + juce::String (p.getBpm())
                + " BPM, " + juce::String (redone != nullptr ? redone->getSequence().getNumNotes() : -1) + " notas)");
        check (history.getSteps() == steps, "mesmos nomes depois de desfazer e refazer");

        // A new step after going back drops the ones ahead
        history.goTo (5);
        um.beginNewTransaction();
        p.setBpm (110.0);
        check (history.getSteps().size() == 7 && last() == "Andamento", "passo novo depois de voltar corta os da frente");

        // Two steps before the undo manager's message: the second keeps its own name
        um.beginNewTransaction();
        p.addAudioTrack ("Voz");
        um.beginNewTransaction();
        p.setBpm (120.0);
        check (last() == "Andamento", "dois passos seguidos: o segundo nao herda o nome do primeiro (" + last() + ")");

        // More steps than Tracktion's 30
        um.clearUndoHistory();
        for (int i = 0; i < 60; ++i)
        {
            um.beginNewTransaction();
            p.setBpm (100.0 + i);
        }
        check (history.getSteps().size() == 60, "guarda 60 passos (" + juce::String (history.getSteps().size()) + ")");
    }

    void testCpuAndPowerSaving (te::Engine& engine)
    {
        std::cout << "CPU por faixa e modo economico" << std::endl;
        namespace PS = imp::PowerSaving;
        namespace CU = imp::CpuUsage;
        check (PS::chooseBufferSize ({ 64, 128, 256, 512, 1024, 2048 }, 256) == 1024, "economico: buffer de 1024");
        check (PS::chooseBufferSize ({ 64, 128, 256, 512 }, 128) == 512, "sem 1024 na lista: o maior que houver");
        check (PS::chooseBufferSize ({ 480, 960, 1440, 1920 }, 480) == 1440, "o menor de pelo menos 1024 (1440)");
        check (PS::chooseBufferSize ({ 256, 1024, 2048 }, 2048) == 2048, "nunca diminui o buffer");
        check (CU::describe (0.0).isEmpty() && CU::describe (0.004) == "<1%" && CU::describe (0.123) == "12%", "texto da CPU");
        check (CU::severity (0.1) == 0 && CU::severity (0.3) == 1 && CU::severity (0.7) == 2, "cores: leve, pesado, demais");

        auto settings = juce::File::createTempFile (".xml");
        PS::setSettingsFile (settings);
        auto* device = engine.getDeviceManager().deviceManager.getCurrentAudioDevice();
        const int bufferBefore = device != nullptr ? device->getCurrentBufferSizeSamples() : 0;
        PS::setOn (engine, true);
        check (PS::isOn() && PS::numAudioThreads (8) == 4 && PS::numAudioThreads (1) == 1 && PS::uiRate (30) == 10, "economico: metade dos nucleos, telas a um terco");
        auto xml = juce::XmlDocument::parse (settings);
        check (xml != nullptr && xml->getBoolAttribute ("on"), "economico fica guardado");
        if (device != nullptr)
        {
            const auto sizes = device->getAvailableBufferSizes();
            const int expected = PS::chooseBufferSize (sizes, bufferBefore);
            check (device->getCurrentBufferSizeSamples() == expected, "buffer do aparelho " + juce::String (bufferBefore) + " -> "
                   + juce::String (device->getCurrentBufferSizeSamples()) + " (esperado " + juce::String (expected) + ")");
        }
        PS::setOn (engine, false);
        check (! PS::isOn() && PS::numAudioThreads (8) == 8 && PS::uiRate (30) == 30, "desligar volta ao normal");
        if (device != nullptr)
            check (device->getCurrentBufferSizeSamples() == bufferBefore, "buffer volta ao de antes (" + juce::String (device->getCurrentBufferSizeSamples()) + ")");
        PS::setOn (engine, true);
        PS::setOn (engine, false);
        xml = juce::XmlDocument::parse (settings);
        check (xml != nullptr && ! xml->getBoolAttribute ("on", true), "desligado fica guardado");
        PS::setSettingsFile ({});
        settings.deleteFile();

        // Who weighs: a long convolution reverb against the utility
        imp::Project p (engine);
        p.createNew (false);
        auto heavy = p.addInstrumentTrack ("Pesada");
        auto light = p.addInstrumentTrack ("Leve");
        if (heavy == nullptr || light == nullptr) { check (false, "faixas para medir a CPU"); return; }
        for (auto t : { heavy, light })
            if (auto c = p.addMidiClip (*t, te::BeatPosition(), te::BeatDuration::fromBeats (16.0)))
                c->getSequence().addNote (60, te::BeatPosition(), te::BeatDuration::fromBeats (8.0), 100, 0, nullptr);
        auto conv = dynamic_cast<imp::ConvolutionReverbPlugin*> (p.addEffect (*heavy, imp::ConvolutionReverbPlugin::xmlTypeName));
        auto util = p.addEffect (*light, imp::UtilityPlugin::xmlTypeName);
        if (conv == nullptr || util == nullptr) { check (false, "efeitos para medir a CPU"); return; }
        conv->setRoom (4);   // Igreja, 4.5 s
        // In the app the playback keeps the plugins running (and measured); here, without an
        // audio device, the render is the only playback: keep them initialised past its end
        juce::Array<te::Plugin::Ptr> held;
        for (auto t : { heavy, light })
            for (auto pl : t->pluginList.getPlugins())
            {
                if (! pl->shouldMeasureCpuUsage())
                    continue;
                pl->baseClassInitialise ({ te::TimePosition(), 44100.0, 512 });
                held.add (pl);
            }
        auto out = juce::File::createTempFile (".wav");
        check (imp::Export::render (p, out, imp::Export::Settings()).wasOk(), "tocar para medir");
        out.deleteFile();
        // The live audio thread (if any) keeps measuring: give it a moment
        for (int i = 0; i < 10; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (20);

        const double uConv = CU::ofPlugin (*conv), uUtil = CU::ofPlugin (*util);
        check (uConv > 0.0, "a convolucao foi medida (" + juce::String (uConv * 100.0, 2) + "%)");
        check (uConv > uUtil, "convolucao pesa mais que a utilidade (" + juce::String (uConv * 100.0, 2) + "% x " + juce::String (uUtil * 100.0, 3) + "%)");
        check (CU::ofTrack (*heavy) >= uConv && CU::ofTrack (*heavy) > CU::ofTrack (*light), "a faixa soma os plugins dela ("
               + juce::String (CU::ofTrack (*heavy) * 100.0, 2) + "% x " + juce::String (CU::ofTrack (*light) * 100.0, 2) + "%)");
        auto top = CU::heaviest (p.getEdit(), 3, 0.0);
        check (! top.empty() && top[0].plugin == conv && top[0].track == heavy, "a lista dos mais pesados comeca pela convolucao");
        heavy->setMute (true);
        check (CU::ofTrack (*heavy) == 0.0, "faixa muda nao toca os plugins: 0");
        bool listed = false;
        for (auto& l : CU::heaviest (p.getEdit(), 10, 0.0)) listed = listed || l.track == heavy;
        check (! listed, "faixa muda sai da lista");
        for (auto pl : held)
            pl->baseClassDeinitialise();
    }

    /** Builds a production-sized song (128 tracks, ~1000 clips, ~10000 notes) and times what
        users wait for: creating, saving, opening, undo and the render of a stretch. */
    /** The VST3 built next to the tests (tests/TestPlugin). */
    static juce::File findTestPlugin()
    {
        juce::File best;
        for (auto& f : juce::File (IMP_BINARY_DIR).getChildFile ("ImpTestPlugin_artefacts")
                           .findChildFiles (juce::File::findFilesAndDirectories, true, "Imp Teste.vst3"))
            if (best == juce::File() || f.getFullPathName().length() < best.getFullPathName().length())
                best = f;
        return best;
    }

    void testPluginSandbox (te::Engine& engine)
    {
        std::cout << "Plugins isolados (fora do processo)" << std::endl;
        using SP = imp::SandboxedPlugin;
        namespace PS = imp::PluginSandbox;
        auto pump = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
        auto waitFor = [&] (std::function<bool()> done, int timeoutMs)
        {
            const auto end = juce::Time::getMillisecondCounterHiRes() + timeoutMs;
            while (! done() && juce::Time::getMillisecondCounterHiRes() < end)
                pump (10);
            return done();
        };

        sandboxTestLog().deleteFile();
        const int failuresBefore = failures;
        auto settings = juce::File::createTempFile (".xml");
        PS::setSettingsFile (settings);
        check (PS::isEnabled(), "plugins de terceiros isolados vem ligado");
        auto guardDir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("imp-sandbox-guard");
        const auto oldGuard = imp::PluginGuard::getFolder();
        imp::PluginGuard::setFolder (guardDir);

        auto file = findTestPlugin();
        juce::VST3PluginFormat vst3;
        juce::OwnedArray<juce::PluginDescription> found;
        if (file.exists())
            vst3.findAllTypesForFile (found, file.getFullPathName());
        if (found.isEmpty())
        {
            check (false, "plugin de teste (Imp Teste.vst3) compilado e lido: " + file.getFullPathName());
            return;
        }
        const auto desc = *found[0];

        imp::Project p (engine);
        p.createNew (false);
        auto& edit = p.getEdit();
        juce::Array<int> pids;

        auto param = [] (te::Plugin& plugin, const juce::String& name) -> te::AutomatableParameter*
        {
            for (auto a : plugin.getAutomatableParameters())
                if (a->getParameterName() == name)
                    return a;
            return nullptr;
        };

        double songTime = 0.0;
        auto run = [&] (te::Plugin& plugin, float input, bool rendering, te::MidiMessageArray* midi = nullptr)
        {
            juce::AudioBuffer<float> b (2, 512);
            for (int c = 0; c < 2; ++c)
                juce::FloatVectorOperations::fill (b.getWritePointer (c), input, 512);
            te::MidiMessageArray none;
            const auto start = te::TimePosition::fromSeconds (songTime);
            te::PluginRenderContext rc (&b, 0, 512, midi != nullptr ? midi : &none, 0.0,
                                        { start, start + te::TimeDuration::fromSeconds (512 / 44100.0) },
                                        true, false, rendering, false);
            plugin.applyToBuffer (rc);
            songTime += 512 / 44100.0;
            return b;
        };
        auto near = [] (float a, float b) { return std::abs (a - b) < 1.0e-3f; };

        // A plugin on its own (not on a track: nothing else plays it)
        te::Plugin::Ptr holder = edit.getPluginCache().createNewPlugin (SP::create (desc));
        auto sp = dynamic_cast<SP*> (holder.get());
        if (sp == nullptr) { check (false, "plugin isolado criado"); return; }
        const bool started = sp->waitUntilStarted (60000);
        check (started, "o plugin abre no seu proprio processo " + sp->getProblem());
        if (! started)
        {
            std::cout << "  processo do plugin:\n" << sandboxTestLog().loadFileAsString() << std::endl;
            return;
        }
        pids.add (sp->getProcessId());
        check (sp->getProcessId() > 0 && sp->getProcessId() != imp::sandbox::currentProcessId(), "num processo separado do Imp (pid " + juce::String (sp->getProcessId()) + ")");
        check (PS::isIsolated (*sp) && PS::isThirdParty (*sp) && sp->getName() == "Imp Teste", "conta como plugin de terceiros isolado");

        auto gain = param (*sp, "Gain");
        auto tempo = param (*sp, "Tempo");
        auto autoParam = param (*sp, "Auto");
        auto crash = param (*sp, "Crash");
        auto hang = param (*sp, "Hang");
        if (gain == nullptr || tempo == nullptr || autoParam == nullptr || crash == nullptr || hang == nullptr)
        {
            check (false, "parametros do plugin chegam ao Imp (" + juce::String (sp->getAutomatableParameters().size()) + ")");
            return;
        }
        check (near (gain->getCurrentValue(), 0.5f), "Gain comeca no valor do plugin (0.5)");
        check (gain->getCurrentValueAsString().isNotEmpty() && gain->getCurrentValueAsString() != "50%", "texto do valor vem do plugin: " + gain->getCurrentValueAsString());

        sp->baseClassInitialise ({ te::TimePosition(), 44100.0, 512 });
        auto out = run (*sp, 0.25f, true);
        check (near (out.getSample (0, 100), 0.5f) && near (out.getSample (1, 400), 0.5f), "o som passa pelo outro processo (0.25 x 2 = " + juce::String (out.getSample (0, 100)) + ")");

        gain->setParameter (1.0f, juce::sendNotification);
        out = run (*sp, 0.25f, true);
        check (near (out.getSample (0, 100), 1.0f), "mexer no parametro no Imp muda o som (" + juce::String (out.getSample (0, 100)) + ")");

        te::MidiMessageArray midi;
        midi.addMidiMessage (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 200 / 44100.0, te::createUniqueMPESourceID());
        out = run (*sp, 0.25f, true, &midi);
        check (near (out.getSample (0, 190), 1.0f) && near (out.getSample (0, 210), 1.25f), "as notas MIDI chegam na hora certa");
        check (midi.isEmpty(), "o plugin consome as notas, como os outros");

        tempo->setParameter (1.0f, juce::sendNotification);
        out = run (*sp, 0.25f, true);
        const double bpm = edit.tempoSequence.getTempoAt (te::TimePosition()).getBpm();
        check (near (out.getSample (1, 100), (float) (bpm / 1000.0)), "o plugin sabe o andamento da musica (" + juce::String (out.getSample (1, 100) * 1000.0f) + " BPM)");
        tempo->setParameter (0.0f, juce::sendNotification);

        autoParam->setParameter (1.0f, juce::sendNotification);
        run (*sp, 0.25f, true);
        check (waitFor ([&] { return near (gain->getCurrentValue(), 0.9f); }, 5000), "o plugin mexe no proprio botao e o Imp acompanha (" + juce::String (gain->getCurrentValue()) + ")");
        autoParam->setParameter (0.0f, juce::sendNotification);
        out = run (*sp, 0.25f, true);
        check (near (out.getSample (0, 100), 0.9f), "e o som segue o valor novo");

        // The project keeps its settings
        check (sp->fetchState().getSize() > 0, "o Imp pega o estado do plugin");
        sp->flushPluginStateToValueTree();
        check (sp->state.hasProperty (te::IDs::state) && sp->state.hasProperty ("impDesc"), "estado e descricao guardados no projeto");
        {
            auto copy = sp->state.createCopy();
            edit.createNewItemID().writeID (copy, nullptr);
            te::Plugin::Ptr again = edit.getPluginCache().createNewPlugin (copy);
            auto sp2 = dynamic_cast<SP*> (again.get());
            check (sp2 != nullptr && sp2->waitUntilStarted (60000), "abrir o projeto de novo abre o plugin");
            if (sp2 != nullptr)
            {
                pids.add (sp2->getProcessId());
                auto g2 = param (*sp2, "Gain");
                check (g2 != nullptr && near (g2->getCurrentValue(), 0.9f), "com o ajuste que tinha (Gain 0.9)");
                sp2->baseClassInitialise ({ te::TimePosition(), 44100.0, 512 });
                out = run (*sp2, 0.25f, true);
                check (near (out.getSample (0, 100), 0.9f), "e o mesmo som");
                sp2->baseClassDeinitialise();
                const int pid2 = sp2->getProcessId();
                again = nullptr;
                check (waitFor ([&] { return ! imp::sandbox::isProcessRunning (pid2); }, 8000), "apagar o plugin fecha o seu processo");
            }
        }

        // A crash takes only the plugin's process
        crash->setParameter (1.0f, juce::sendNotification);
        const int missedBefore = sp->getMissedBlocks();
        const int crashedPid = sp->getProcessId();
        out = run (*sp, 0.25f, true);
        check (near (out.getSample (0, 100), 0.0f), "o bloco em que o plugin travou sai em silencio");
        check (waitFor ([&] { return sp->getStatus() == SP::Status::crashed; }, 8000), "o Imp percebe que o plugin travou e continua de pe");
        check (sp->getProblem().isNotEmpty() && sp->getMissedBlocks() > missedBefore, "o cartao diz o que houve: " + sp->getProblem());
        check (waitFor ([&] { return ! imp::sandbox::isProcessRunning (crashedPid); }, 5000), "o processo do plugin acabou");
        out = run (*sp, 0.25f, true);
        check (near (out.getSample (0, 100), 0.25f), "depois do travamento o som passa direto (sem o plugin)");

        crash->setParameter (0.0f, juce::sendNotification);
        sp->restart();
        check (sp->waitUntilStarted (60000), "Recarregar abre o plugin de novo " + sp->getProblem());
        pids.add (sp->getProcessId());
        out = run (*sp, 0.25f, true);
        check (near (out.getSample (0, 100), 0.9f), "com o ultimo estado salvo (" + juce::String (out.getSample (0, 100)) + ")");

        // A plugin that stops answering is closed
        hang->setParameter (1.0f, juce::sendNotification);
        const int hungPid = sp->getProcessId();
        const auto hangStart = juce::Time::getMillisecondCounterHiRes();
        bool silent = true;
        while (sp->getStatus() == SP::Status::running && juce::Time::getMillisecondCounterHiRes() - hangStart < 15000)
        {
            out = run (*sp, 0.25f, false);
            silent = silent && out.getMagnitude (0, 512) < 1.0e-6f;
            pump (5);
        }
        const auto hangMs = juce::Time::getMillisecondCounterHiRes() - hangStart;
        check (sp->getStatus() == SP::Status::hung, "um plugin que congela e fechado (" + juce::String (juce::roundToInt (hangMs)) + " ms)");
        check (silent, "enquanto isso o audio do Imp segue (blocos em silencio, sem esperar o plugin)");
        check (waitFor ([&] { return ! imp::sandbox::isProcessRunning (hungPid); }, 5000), "o processo congelado foi encerrado");

        hang->setParameter (0.0f, juce::sendNotification);
        sp->restart();
        check (sp->waitUntilStarted (60000), "e volta com Recarregar " + sp->getProblem());
        pids.add (sp->getProcessId());
        out = run (*sp, 0.25f, true);
        check (near (out.getSample (0, 100), 0.9f), "tocando de novo");
        sp->baseClassDeinitialise();

        // In and out of isolation, keeping the settings and the place in the chain
        engine.getPluginManager().knownPluginList.addType (desc);
        auto track = p.addAudioTrack ("Isolada");
        if (track != nullptr)
        {
            edit.getUndoManager().beginNewTransaction();
            auto onTrack = track->pluginList.insertPlugin (SP::create (desc), 0);
            auto isolated = dynamic_cast<SP*> (onTrack.get());
            check (isolated != nullptr && isolated->waitUntilStarted (60000), "plugin isolado numa faixa");
            if (isolated != nullptr)
            {
                pids.add (isolated->getProcessId());
                if (auto g = param (*isolated, "Gain"))
                    g->setParameter (0.3f, juce::sendNotification);
                pump (100);
                const auto id = isolated->itemID;
                const int swappedPid = isolated->getProcessId();
                edit.getUndoManager().beginNewTransaction();
                auto inside = PS::setIsolated (*isolated, false);
                onTrack = nullptr;
                auto ext = dynamic_cast<te::ExternalPlugin*> (inside.get());
                check (ext != nullptr && track->pluginList.indexOf (inside.get()) == 0 && inside->itemID == id, "tirar do isolamento: mesmo lugar e mesmo plugin");
                if (ext != nullptr)
                {
                    waitFor ([&] { return ext->getAudioPluginInstance() != nullptr; }, 10000);
                    auto g = param (*ext, "Gain");
                    check (g != nullptr && near (g->getCurrentValue(), 0.3f), "com o mesmo ajuste dentro do Imp");
                    // The undo history still holds the isolated one, but not its process
                    check (waitFor ([&] { return ! imp::sandbox::isProcessRunning (swappedPid); }, 10000), "o processo do plugin que saiu do projeto fecha");
                    edit.getUndoManager().beginNewTransaction();
                    auto back = PS::setIsolated (*ext, true);
                    inside = nullptr;
                    auto again = dynamic_cast<SP*> (back.get());
                    check (again != nullptr && again->waitUntilStarted (60000) && track->pluginList.indexOf (back.get()) == 0, "e isolar de novo");
                    if (again != nullptr)
                    {
                        pids.add (again->getProcessId());
                        auto g3 = param (*again, "Gain");
                        check (g3 != nullptr && near (g3->getCurrentValue(), 0.3f), "o ajuste atravessa as duas mudancas");
                        imp::sandbox::killProcess (again->getProcessId());
                        check (waitFor ([&] { return PS::getStopped (edit).contains (again); }, 8000), "um plugin da faixa que travou fica na lista para recarregar");
                    }
                }
            }
        }
        engine.getPluginManager().knownPluginList.removeType (desc);

        PS::setEnabled (false);
        {
            auto plain = PS::createPlugin (edit, desc);
            check (! PS::isEnabled() && dynamic_cast<te::ExternalPlugin*> (plain.get()) != nullptr, "desligado, plugins novos rodam dentro do Imp");
        }
        PS::setEnabled (true);
        {
            auto boxed = PS::createPlugin (edit, desc);
            check (dynamic_cast<SP*> (boxed.get()) != nullptr, "ligado, rodam isolados");
            if (auto b = dynamic_cast<SP*> (boxed.get()); b != nullptr && b->waitUntilStarted (60000))
                pids.add (b->getProcessId());
        }

        holder = nullptr;
        for (auto t : te::getAudioTracks (edit))
            for (auto pl : t->pluginList.getPlugins())
                if (PS::isThirdParty (*pl))
                    pl->deleteFromParent();
        edit.getUndoManager().clearUndoHistory();
        pump (2500);   // the plugin cache lets go of removed plugins after a second
        bool allClosed = true;
        for (auto pid : pids)
            allClosed = allClosed && waitFor ([pid] { return ! imp::sandbox::isProcessRunning (pid); }, 8000);
        check (allClosed, "nenhum processo de plugin fica para tras (" + juce::String (pids.size()) + " abertos no teste)");

        PS::setSettingsFile ({});
        settings.deleteFile();
        imp::PluginGuard::setFolder (oldGuard);
        guardDir.deleteRecursively();
        if (failures > failuresBefore)
            std::cout << "  processos dos plugins:\n" << sandboxTestLog().loadFileAsString() << std::endl;
    }

    void testBigProject (te::Engine& engine)
    {
        std::cout << "Projeto grande (128 faixas)" << std::endl;
        auto seconds = [] (double startMs) { return (juce::Time::getMillisecondCounterHiRes() - startMs) / 1000.0; };
        auto say = [] (const juce::String& what, double s) { std::cout << "    " << what << ": " << juce::String (s, 2) << " s" << std::endl; };
        auto wavFile = juce::File::createTempFile (".wav");
        writeWav (wavFile, 4.0, [] (double t) { return (float) (0.3 * std::sin (juce::MathConstants<double>::twoPi * 110.0 * t) * std::exp (-3.0 * std::fmod (t, 0.5))); });

        auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("imp-grande").getChildFile ("grande").withFileExtension (imp::Project::fileExtension);
        file.getParentDirectory().deleteRecursively();
        file.getParentDirectory().createDirectory();

        int numClips = 0, numNotes = 0;
        double tCreate = 0.0;
        {
            imp::Project p (engine);
            p.createNew (false);
            auto& um = p.getUndoManager();
            const double start = juce::Time::getMillisecondCounterHiRes();
            for (int i = 0; i < 128; ++i)
            {
                um.beginNewTransaction();
                const int kind = i % 4;
                te::AudioTrack* t = kind == 0 ? p.addAudioTrack ("Audio " + juce::String (i))
                                  : kind == 1 ? p.addDrumTrack ("Bateria " + juce::String (i))
                                              : p.addInstrumentTrack ("Synth " + juce::String (i));
                if (t == nullptr) { check (false, "faixa " + juce::String (i)); return; }
                for (int c = 0; c < 8; ++c)
                {
                    const auto at = te::BeatPosition::fromBeats (c * 16.0);
                    if (kind == 0)
                    {
                        if (c < 4 && p.importAudio (*t, wavFile, p.getEdit().tempoSequence.toTime (at)) != nullptr) ++numClips;
                    }
                    else if (kind == 1)
                    {
                        if (p.addStepClip (*t, at, te::BeatDuration::fromBeats (16.0)) != nullptr)
                            ++numClips;
                    }
                    else if (auto mc = p.addMidiClip (*t, at, te::BeatDuration::fromBeats (16.0)))
                    {
                        ++numClips;
                        for (int n = 0; n < 16; ++n, ++numNotes)
                            mc->getSequence().addNote (48 + (n * 7 + i) % 24, te::BeatPosition::fromBeats (n), te::BeatDuration::fromBeats (0.5), 90, 0, &um);
                    }
                }
                if (i % 2 == 0) p.addEffect (*t, te::EqualiserPlugin::xmlTypeName);
                if (i % 8 == 0) p.addEffect (*t, imp::UtilityPlugin::xmlTypeName);
            }
            tCreate = seconds (start);
            numClips = 0;
            for (auto t : p.getTracks())
                if (auto ct = dynamic_cast<te::ClipTrack*> (t))
                    numClips += ct->getClips().size();
            say ("criar " + juce::String (p.getTracks().size()) + " faixas, " + juce::String (numClips) + " clipes, " + juce::String (numNotes) + " notas", tCreate);
            check (p.getTracks().size() >= 128 && numClips >= 890 && numNotes >= 8000, "projeto grande montado");

            // Undo history keeps naming steps quickly with thousands of changes in one step
            double t0 = juce::Time::getMillisecondCounterHiRes();
            um.beginNewTransaction();
            auto keys = dynamic_cast<te::AudioTrack*> (p.getTracks()[2]);
            int removed = 0;
            for (auto c : keys != nullptr ? keys->getClips() : juce::Array<te::Clip*>())
                if (auto mc = dynamic_cast<te::MidiClip*> (c))
                    for (auto n : mc->getSequence().getNotes())
                    {
                        mc->getSequence().removeNote (*n, &um);
                        ++removed;
                    }
            p.getUndoHistory().flush();
            const double tBulk = seconds (t0);
            say ("apagar " + juce::String (removed) + " notas num passo (com o historico nomeando)", tBulk);
            check (um.getUndoDescription() == juce::String (removed) + " notas apagadas" && tBulk < 5.0, "passo grande nomeado: " + um.getUndoDescription());
            um.undo();

            t0 = juce::Time::getMillisecondCounterHiRes();
            check (p.saveAs (file).wasOk(), "salvar o projeto grande");
            const double tSave = seconds (t0);
            say ("salvar (" + juce::String (file.getSize() / 1024) + " KB)", tSave);
            check (tSave < 20.0, "salvar em menos de 20 s");
        }

        imp::Project q (engine);
        double t0 = juce::Time::getMillisecondCounterHiRes();
        check (q.load (file).wasOk(), "abrir o projeto grande");
        const double tLoad = seconds (t0);
        say ("abrir", tLoad);
        check (q.getTracks().size() >= 128 && tLoad < 30.0, "abrir em menos de 30 s (" + juce::String (q.getTracks().size()) + " faixas)");

        int clipsLoaded = 0;
        for (auto t : q.getTracks())
            if (auto ct = dynamic_cast<te::ClipTrack*> (t))
                clipsLoaded += ct->getClips().size();
        check (clipsLoaded == numClips, "todos os clipes voltaram (" + juce::String (clipsLoaded) + ")");

        t0 = juce::Time::getMillisecondCounterHiRes();
        auto heaviest = imp::CpuUsage::heaviest (q.getEdit(), 8);
        double tracksCpu = 0.0;
        for (auto t : q.getTracks()) tracksCpu += imp::CpuUsage::ofTrack (*t);
        const double tCpu = seconds (t0);
        check (tCpu < 0.05, "medir a CPU de 128 faixas leva " + juce::String (tCpu * 1000.0, 2) + " ms");

        // Render 4 bars of everything at once: how far from real time
        q.setLoopRangeBars (0, 4);
        imp::Export::Settings s;
        s.loopOnly = true;
        auto out = file.getParentDirectory().getChildFile ("trecho.wav");
        t0 = juce::Time::getMillisecondCounterHiRes();
        check (imp::Export::render (q, out, s).wasOk(), "renderizar 4 compassos do projeto grande");
        const double tRender = seconds (t0);
        const double songSeconds = q.getEdit().tempoSequence.toTime (te::BeatPosition::fromBeats (16.0)).inSeconds();
        say ("renderizar " + juce::String (songSeconds, 1) + " s de musica", tRender);
        check (tRender < songSeconds * 10.0, "render do trecho em menos de 10x o tempo real");

        file.getParentDirectory().deleteRecursively();
        wavFile.deleteFile();
    }

    /** The "..."_t texts in the Imp's sources, decoded (adjacent literals joined). */
    juce::StringArray findTranslatableTexts (const juce::File& sourceFolder, juce::StringArray& where)
    {
        juce::StringArray texts;
        for (auto& f : sourceFolder.findChildFiles (juce::File::findFiles, true, "*.cpp;*.h"))
        {
            if (f.getFileName() == "Language.h" || f.getFileName() == "Language.cpp")
                continue;
            juce::MemoryBlock block;
            f.loadFileAsData (block);
            const std::string src (static_cast<const char*> (block.getData()), block.getSize());
            const size_t n = src.size();
            auto isWord = [] (char c) { return std::isalnum ((unsigned char) c) || c == '_'; };
            auto at = [&src, n] (size_t i, const char* text)
            {
                const auto len = std::strlen (text);
                return i + len <= n && src.compare (i, len, text) == 0;
            };
            auto skipSpace = [&src, n, &at] (size_t i)
            {
                for (;;)
                {
                    while (i < n && std::isspace ((unsigned char) src[i])) ++i;
                    if (at (i, "//")) { i = src.find ('\n', i); if (i == std::string::npos) return n; continue; }
                    if (at (i, "/*")) { i = src.find ("*/", i); if (i == std::string::npos) return n; i += 2; continue; }
                    return i;
                }
            };
            size_t i = 0;
            while (i < n)
            {
                const char c = src[i];
                if (at (i, "//")) { i = src.find ('\n', i); if (i == std::string::npos) break; continue; }
                if (at (i, "/*")) { i = src.find ("*/", i); if (i == std::string::npos) break; i += 2; continue; }
                if (c == '\'') { ++i; while (i < n && src[i] != '\'') i += src[i] == '\\' ? 2 : 1; ++i; continue; }
                if (c != '"') { ++i; continue; }   // L"..." and u8"..." are read too, never marked
                std::string bytes;
                for (;;)
                {
                    ++i;   // past the opening quote
                    while (i < n && src[i] != '"')
                    {
                        if (src[i] == '\\' && i + 1 < n)
                        {
                            const char e = src[i + 1];
                            if (e == 'x')
                            {
                                size_t j = i + 2; int v = 0, digits = 0;
                                while (j < n && digits < 2 && std::isxdigit ((unsigned char) src[j]))
                                    { v = v * 16 + (std::isdigit ((unsigned char) src[j]) ? src[j] - '0' : (std::tolower (src[j]) - 'a' + 10)); ++j; ++digits; }
                                bytes += (char) v; i = j; continue;
                            }
                            bytes += e == 'n' ? '\n' : e == 't' ? '\t' : e == 'r' ? '\r' : e == '0' ? '\0' : e;
                            i += 2; continue;
                        }
                        bytes += src[i++];
                    }
                    i = std::min (i + 1, n);   // past the closing quote
                    if (at (i, "_t") && (i + 2 >= n || ! isWord (src[i + 2])))
                    {
                        texts.add (juce::String::fromUTF8 (bytes.data(), (int) bytes.size()));
                        where.add (f.getFileName());
                        i += 2;
                        break;
                    }
                    const auto next = skipSpace (i);
                    if (next < n && src[next] == '"' && ! (i < n && isWord (src[i]))) { i = next; continue; }
                    break;
                }
            }
        }
        return texts;
    }

    void testAssistant (te::Engine& engine)
    {
        std::cout << "Assistente de producao (IA)" << std::endl;
        namespace AT = imp::AssistantTools;
        using A = imp::Assistant;
        imp::Language::setCurrent ("pt");

        // The tools: unique names, an object schema each, valid JSON
        const auto defs = AT::getDefinitions();
        std::set<juce::String> names;
        bool schemas = true;
        for (auto& t : *defs.getArray())
        {
            names.insert (t["name"].toString());
            schemas = schemas && t["input_schema"]["type"].toString() == "object" && t["description"].toString().length() > 20;
        }
        check (names.size() == 13 && (int) names.size() == defs.getArray()->size(), "13 ferramentas, nomes unicos (" + juce::String ((int) names.size()) + ")");
        check (schemas, "cada ferramenta tem descricao e esquema de objeto");
        check (juce::JSON::parse (juce::JSON::toString (defs, true)).getArray()->size() == 13, "as ferramentas viram JSON valido");

        imp::Project p (engine);
        p.createNew (false);
        AT::Context ctx { p, nullptr, {} };
        auto run = [&] (const char* name, const juce::String& json) { return AT::run (ctx, name, juce::JSON::parse (json)); };
        auto tracks = [&] { return te::getAudioTracks (p.getEdit()); };

        // Tracks
        auto r = run ("add_track", R"({"kind":"drums","name":"Bateria"})");
        check (! r.error && tracks().size() == 1 && imp::getTrackKind (*tracks()[0]) == imp::TrackKind::drums, "add_track: bateria");
        const auto preset = imp::SynthPresets::getNames()[2];
        r = run ("add_track", "{\"kind\":\"synth\",\"name\":\"Baixo\",\"sound\":" + juce::JSON::toString (preset) + "}");
        auto synth = tracks().size() == 2 ? tracks()[1]->pluginList.findFirstPluginOfType<te::FourOscPlugin>() : nullptr;
        check (! r.error && synth != nullptr && synth->state.getProperty ("impPreset").toString() == preset, "add_track: sintetizador com o preset pedido");
        check (r.summary.contains ("Baixo"), "o resumo para o usuario cita a faixa: " + r.summary);
        r = run ("add_track", R"({"kind":"spaceship"})");
        check (r.error && tracks().size() == 2, "tipo de faixa desconhecido da erro");
        r = run ("add_track", R"({"kind":"synth","sound":"nao existe"})");
        check (r.error && r.content.contains ("Presets"), "preset desconhecido lista os presets");

        // Tempo
        r = run ("set_tempo", R"({"bpm":95})");
        check (! r.error && std::abs (p.getBpm() - 95.0) < 0.01, "set_tempo: 95 BPM");
        r = run ("set_tempo", R"({"bpm":900})");
        check (r.error && std::abs (p.getBpm() - 95.0) < 0.01, "andamento fora da faixa da erro");

        // Drums
        r = run ("set_drum_pattern", R"({"track":"Bateria","rows":{"kick":"x...x...x...x...","snare":"....X.......X...","closed_hat":"o.x.o.x.o.x.o.x."}})");
        auto stepClip = dynamic_cast<te::StepClip*> (tracks()[0]->getClips().getFirst());
        bool drumsOk = ! r.error && stepClip != nullptr;
        if (drumsOk)
        {
            auto pattern = stepClip->getPattern (0);
            drumsOk = pattern.getNote (0, 0) && ! pattern.getNote (0, 1) && pattern.getNote (0, 12)
                   && pattern.getNote (1, 4) && pattern.getVelocities (1)[4] == 127
                   && pattern.getNote (3, 0) && pattern.getVelocities (3)[0] == 60 && pattern.getVelocities (3)[2] == 100;
        }
        check (drumsOk, "set_drum_pattern: bumbo, caixa com acento, chimbal com notas fantasmas");
        r = run ("set_drum_pattern", R"({"track":"Bateria","rows":{"cowbell":"x...............","kick":"x..............."}})");
        check (r.error && stepClip != nullptr && stepClip->getPattern (0).getNote (0, 4), "linha desconhecida da erro sem mudar nada");
        r = run ("set_drum_pattern", R"({"track":"Bateria","rows":{"kick":"x.x"}})");
        check (r.error, "linha com numero errado de passos da erro");
        const auto groove = imp::Language::translate (imp::Patterns::getDrumPatternNames()[1]);
        r = run ("set_drum_pattern", "{\"track\":0,\"bar\":5,\"bars\":2,\"groove\":" + juce::JSON::toString (groove) + "}");
        check (! r.error && tracks()[0]->getClips().size() == 2
               && std::abs (tracks()[0]->getClips()[1]->getStartBeat().inBeats() - 16.0) < 0.01
               && std::abs (tracks()[0]->getClips()[1]->getEndBeat().inBeats() - 24.0) < 0.01,
               "groove pronto num clipe novo no compasso 5 (2 compassos)");
        r = run ("set_drum_pattern", R"({"track":"Baixo","rows":{"kick":"x..............."}})");
        check (r.error, "padrao de bateria so em faixa de bateria");

        // MIDI
        r = run ("write_midi_clip", R"({"track":"Baixo","bar":2,"notes":[{"pitch":36,"start":0,"length":1},{"pitch":43,"start":1.5,"length":0.5,"velocity":90},{"pitch":41,"start":3,"length":1}]})");
        auto midi = dynamic_cast<te::MidiClip*> (tracks()[1]->getClips().getFirst());
        check (! r.error && midi != nullptr && midi->getSequence().getNotes().size() == 3
               && std::abs (midi->getStartBeat().inBeats() - 4.0) < 0.01 && std::abs (midi->getEndBeat().inBeats() - 8.0) < 0.01,
               "write_midi_clip: 3 notas no compasso 2, um compasso de clipe: " + r.content
               + (midi != nullptr ? " " + juce::String (midi->getStartBeat().inBeats()) + "-" + juce::String (midi->getEndBeat().inBeats())
                                    + " notas " + juce::String (midi->getSequence().getNotes().size()) : juce::String()));
        r = run ("write_midi_clip", R"({"track":"Baixo","bar":2,"notes":[{"pitch":38,"start":0,"length":4}]})");
        check (! r.error && tracks()[1]->getClips().size() == 1 && r.content.contains ("replaced_clips"), "escrever de novo no mesmo lugar troca o clipe");
        r = run ("write_midi_clip", R"({"track":"Baixo","notes":[{"pitch":200,"start":0,"length":1}]})");
        check (r.error, "nota fora de 0-127 da erro");
        p.addAudioTrack ("Voz");
        r = run ("write_midi_clip", R"({"track":"Voz","notes":[{"pitch":60,"start":0,"length":1}]})");
        check (r.error, "notas MIDI nao vao em faixa de audio");

        // Reading
        r = run ("get_project", "{}");
        auto project = juce::JSON::parse (r.content);
        check (! r.error && (int) project["tracks"].getArray()->size() == 3 && std::abs ((double) project["bpm"] - 95.0) < 0.01
               && project["tracks"][0]["clips"][0]["rows"]["kick"].toString() == "x...x...x...x..."
               && project["tracks"][1]["clips"][0]["start"]["bar"].toString() == "2",
               "get_project: faixas, andamento, linhas da bateria e posicao em compassos");
        r = run ("get_clip_notes", R"({"track":1,"clip":0})");
        check (! r.error && juce::JSON::parse (r.content)["notes"][0]["pitch"].toString() == "38", "get_clip_notes le as notas");
        r = run ("get_clip_notes", R"({"track":"Ninguem","clip":0})");
        check (r.error && r.content.contains ("Bateria"), "faixa desconhecida lista as faixas");

        // Mix and effects
        r = run ("add_effect", "{\"track\":\"Baixo\",\"effect\":\"" + juce::String (imp::getBuiltInEffects()[9].xmlTypeName) + "\"}");
        check (! r.error && p.getUserPlugins (*tracks()[1]).size() == 2, "add_effect: reverb no baixo");
        r = run ("add_effect", R"({"track":"Baixo","effect":"flanger magico"})");
        check (r.error, "efeito desconhecido da erro");
        r = run ("set_track", R"({"track":"Baixo","volume_db":-6,"pan":-0.5,"mute":true,"name":"Baixo grave"})");
        auto vol = imp::Project::getVolumePlugin (*tracks()[1]);
        check (! r.error && vol != nullptr && std::abs (vol->getVolumeDb() + 6.0f) < 0.1f && std::abs (vol->getPan() + 0.5f) < 0.01f
               && tracks()[1]->isMuted (false) && tracks()[1]->getName() == "Baixo grave", "set_track: volume, pan, mudo e nome");

        // Manual and library
        r = run ("search_manual", R"({"query":"exportar mp3"})");
        check (! r.error && r.content.contains ("MP3"), "search_manual acha o capitulo de exportar");
        r = run ("search_manual", R"({"query":"como faço para exportar minha musica em mp3 para o spotify"})");
        check (! r.error && r.content.contains ("MP3"), "pergunta longa ainda acha o capitulo");
        r = run ("search_sounds", R"({"query":"kick"})");
        check (r.error, "sem biblioteca, search_sounds explica");
        r = run ("add_sound", R"({"sound":"s9"})");
        check (r.error, "som desconhecido da erro");
        r = run ("teleport", "{}");
        check (r.error, "ferramenta desconhecida da erro");

        // Deleting
        r = run ("delete_clip", R"({"track":"Bateria","clip":1})");
        check (! r.error && tracks()[0]->getClips().size() == 1, "delete_clip");
        r = run ("delete_track", R"({"track":"Voz"})");
        check (! r.error && tracks().size() == 2, "delete_track");

        //==============================================================================
        // The conversation, with a scripted API
        auto settings = juce::File::createTempFile (".xml");
        A::Settings::setFile (settings);
        A::Settings::setApiKey ("sk-ant-teste");
        check (A::Settings::getApiKey() == "sk-ant-teste" && A::Settings::hasSavedKey(), "a chave fica salva");
       #if JUCE_LINUX || JUCE_MAC
        struct stat info {};
        check (::stat (settings.getFullPathName().toRawUTF8(), &info) == 0 && (info.st_mode & 0077) == 0, "so o usuario le o arquivo da chave");
       #endif

        std::mutex lock;
        std::vector<A::Request> requests;
        std::vector<A::Response> script;
        size_t next = 0;
        auto reply = [] (const juce::String& json) { A::Response r; r.status = 200; r.body = json; return r; };
        A assistant (p);
        assistant.setTransport ([&] (const A::Request& req)
        {
            std::lock_guard<std::mutex> l (lock);
            requests.push_back (req);
            return next < script.size() ? script[next++] : reply (R"({"content":[{"type":"text","text":"?"}],"stop_reason":"end_turn"})");
        });
        auto wait = [&]
        {
            for (int i = 0; i < 500 && assistant.isBusy(); ++i)
                juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
            return ! assistant.isBusy();
        };
        auto body = [&] (size_t i) { std::lock_guard<std::mutex> l (lock); return i < requests.size() ? juce::JSON::parse (requests[i].body) : juce::var(); };

        script = { reply (R"({"id":"msg_1","type":"message","role":"assistant","model":"claude-opus-5-5","content":[)"
                          R"({"type":"thinking","thinking":"","signature":"sig-123"},{"type":"text","text":"Vou acelerar."},)"
                          R"({"type":"tool_use","id":"toolu_1","name":"set_tempo","input":{"bpm":128}},)"
                          R"({"type":"tool_use","id":"toolu_2","name":"get_project","input":{}}],"stop_reason":"tool_use"})"),
                   reply (R"({"content":[{"type":"text","text":"Pronto: **128 BPM**."}],"stop_reason":"end_turn"})") };
        p.getUndoManager().beginNewTransaction();
        assistant.send ("Acelera para 128");
        check (wait() && std::abs (p.getBpm() - 128.0) < 0.01, "a conversa roda a ferramenta: 128 BPM");
        check (requests.size() == 2, "dois pedidos (ferramenta e resposta final)");
        auto first = body (0);
        check (first["model"].toString() == "claude-opus-5-5" && (int) first["max_tokens"] == 16000
               && first["output_config"]["effort"].toString() == "medium" && first["fallbacks"].toString() == "default"
               && first["cache_control"]["type"].toString() == "ephemeral" && first["tools"].getArray()->size() == 13
               && first["system"].toString().contains ("Brazilian Portuguese"),
               "pedido: modelo, esforco, fallbacks, cache, ferramentas e idioma");
        check (requests[0].headers.contains ("x-api-key: sk-ant-teste") && requests[0].headers.contains ("anthropic-version: 2026-10-21")
               && requests[0].headers.contains ("anthropic-beta: server-side-fallback-2026-07-01") && requests[0].url == A::apiUrl,
               "cabecalhos: chave, versao e fallback");
        auto second = body (1);
        auto msgs = second["messages"];
        check (msgs.getArray() != nullptr && msgs.getArray()->size() == 3
               && msgs[1]["role"].toString() == "assistant" && msgs[1]["content"][0]["signature"].toString() == "sig-123"
               && msgs[2]["content"][0]["tool_use_id"].toString() == "toolu_1" && msgs[2]["content"][1]["tool_use_id"].toString() == "toolu_2"
               && ! msgs[2]["content"][0].hasProperty ("is_error") && msgs[2]["content"][1]["content"].toString().contains ("\"bpm\""),
               "a resposta volta inteira (com o pensamento) e os resultados com os ids certos");
        const auto& entries = assistant.getEntries();
        check (entries.size() == 4 && entries[0].type == A::Entry::Type::user && entries[1].text == "Vou acelerar."
               && entries[2].type == A::Entry::Type::action && entries[2].text.contains ("128") && entries[3].text.contains ("**128 BPM**"),
               "a janela mostra pedido, resposta, a mudanca feita e a resposta final");
        p.getUndoManager().undo();
        check (std::abs (p.getBpm() - 95.0) < 0.01, "um Ctrl+Z desfaz o que o assistente fez");

        // Errors: bad key, then try again
        script = { [] { A::Response r; r.status = 401; r.body = R"({"type":"error","error":{"type":"authentication_error","message":"invalid x-api-key"}})"; return r; }(),
                   reply (R"({"content":[{"type":"text","text":"Oi!"}],"stop_reason":"end_turn"})") };
        next = 0;
        assistant.send ("Oi");
        check (wait() && assistant.getEntries().back().type == A::Entry::Type::error
               && assistant.getEntries().back().text.contains ("invalid x-api-key") && assistant.canRetry(),
               "chave recusada: erro explicado e da para tentar de novo");
        assistant.retry();
        check (wait() && assistant.getEntries().back().text == "Oi!" && ! assistant.canRetry(), "tentar de novo funciona");

        // A declined answer: its tools don't run, and the conversation stays valid
        script = { reply (R"({"content":[{"type":"tool_use","id":"toolu_9","name":"set_tempo","input":{"bpm":60}}],"stop_reason":"refusal"})") };
        next = 0;
        assistant.send ("Algo recusado");
        const bool refused = wait();
        const auto lastMessage = assistant.getMessages().getLast();
        check (refused && std::abs (p.getBpm() - 95.0) < 0.01 && lastMessage["role"].toString() == "user"
               && (bool) lastMessage["content"][0]["is_error"] && assistant.getEntries().back().type == A::Entry::Type::notice,
               "recusa: a ferramenta nao roda e a conversa continua valida");
        script = {};
        next = 0;
        assistant.send ("Outra coisa");
        const bool answered = wait();
        auto merged = body (requests.size() - 1)["messages"];
        const int numMerged = merged.getArray() != nullptr ? merged.getArray()->size() : 0;
        check (answered && numMerged % 2 == 1 && merged[numMerged - 1]["content"][1]["text"].toString() == "Outra coisa",
               "a proxima mensagem entra junto com os resultados pendentes");

        // Network error
        script = { [] { A::Response r; r.networkError = true; return r; }() };
        next = 0;
        assistant.send ("Sem internet");
        check (wait() && assistant.getEntries().back().type == A::Entry::Type::error && assistant.canRetry(), "sem internet: erro e tentar de novo");

        // Too many rounds: it stops
        assistant.reset();
        check (assistant.getEntries().empty() && assistant.getMessages().isEmpty(), "nova conversa limpa tudo");
        script.clear();
        for (int i = 0; i < 30; ++i)
            script.push_back (reply ("{\"content\":[{\"type\":\"tool_use\",\"id\":\"toolu_l" + juce::String (i) + "\",\"name\":\"get_project\",\"input\":{}}],\"stop_reason\":\"tool_use\"}"));
        next = 0;
        const size_t before = requests.size();
        assistant.send ("Loop");
        check (wait() && requests.size() - before == (size_t) A::maxSteps && assistant.getEntries().back().type == A::Entry::Type::notice
               && assistant.getMessages().getLast()["role"].toString() == "user",
               "para depois de " + juce::String (A::maxSteps) + " rodadas de ferramentas");

        // Stop: the late answer is dropped
        assistant.reset();
        assistant.setTransport ([&] (const A::Request&)
        {
            juce::Thread::sleep (300);
            return reply (R"({"content":[{"type":"tool_use","id":"toolu_s","name":"set_tempo","input":{"bpm":70}}],"stop_reason":"tool_use"})");
        });
        assistant.send ("Devagar");
        assistant.stop();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (500);
        check (! assistant.isBusy() && std::abs (p.getBpm() - 95.0) < 0.01 && assistant.canRetry(), "parar descarta a resposta atrasada");

        A::Settings::setApiKey ({});
        check (! settings.existsAsFile() && ! A::Settings::hasSavedKey(), "apagar a chave apaga o arquivo");
        A::Settings::setFile ({});
    }

    void testManual (te::Engine&)
    {
        std::cout << "Manual" << std::endl;
        namespace M = imp::Manual;
        auto pt = M::parse (M::getText ("pt"));
        auto en = M::parse (M::getText ("en"));
        check (pt.size() >= 12 && pt.size() == en.size(), "manual em portugues e ingles com os mesmos capitulos ("
               + juce::String ((int) pt.size()) + " e " + juce::String ((int) en.size()) + ")");

        // Every chapter has text, the same kinds of blocks in both languages and balanced marks
        juce::StringArray problems;
        for (size_t c = 0; c < std::min (pt.size(), en.size()); ++c)
        {
            if (pt[c].blocks.size() < 2)
                problems.add ("capitulo curto: " + pt[c].title);
            std::map<int, int> kindsPt, kindsEn;
            for (auto& b : pt[c].blocks) ++kindsPt[(int) b.type];
            for (auto& b : en[c].blocks) ++kindsEn[(int) b.type];
            if (kindsPt != kindsEn)
                problems.add ("blocos diferentes: " + pt[c].title + " / " + en[c].title);
            for (auto* chapters : { &pt, &en })
                for (auto& b : (*chapters)[c].blocks)
                {
                    const auto t = b.text;
                    if ((t.length() - t.replace ("**", {}).length()) % 4 != 0 || (t.length() - t.replace ("`", {}).length()) % 2 != 0)
                        problems.add ("marca sem par: " + t.substring (0, 40));
                }
        }
        check (problems.isEmpty(), "capitulos completos e iguais nas duas linguas" + (problems.isEmpty() ? juce::String() : ": " + problems.joinIntoString ("; ")));

        // The shortcuts table: a header and a row for each default shortcut it lists
        const M::Chapter* keys = nullptr;
        for (auto& c : pt)
            if (c.title == "Atalhos")
                keys = &c;
        int rows = 0, headers = 0;
        if (keys != nullptr)
            for (auto& b : keys->blocks)
            {
                rows += b.type == M::Block::Type::tableRow ? 1 : 0;
                headers += b.type == M::Block::Type::tableHeader ? 1 : 0;
            }
        check (headers == 1 && rows >= 15, "tabela de atalhos (" + juce::String (rows) + " linhas)");
        check (keys != nullptr && keys->blocks[1].cells.size() == 2 && keys->blocks[1].cells[0] == juce::String::fromUTF8 ("Espaço"),
               "celulas da tabela");

        // Lists and numbered steps
        int bullets = 0, numbered = 0;
        for (auto& c : pt)
            for (auto& b : c.blocks)
            {
                bullets += b.type == M::Block::Type::bullet ? 1 : 0;
                numbered += b.type == M::Block::Type::numbered && b.number >= 1 ? 1 : 0;
            }
        check (bullets > 40 && numbered >= 3, "listas e passos numerados");

        // Search: accents and case ignored, the chapter with the words first, the block that has them
        auto first = [] (const std::vector<M::Chapter>& chapters, const char* query) -> juce::String
        {
            auto hits = M::search (chapters, juce::String::fromUTF8 (query));
            return hits.empty() ? juce::String() : chapters[(size_t) hits[0].chapter].title;
        };
        check (first (pt, "biblioteca") == "Biblioteca de sons", "buscar 'biblioteca': " + first (pt, "biblioteca"));
        check (first (pt, "exportar mp3") == "Exportar", "buscar 'exportar mp3': " + first (pt, "exportar mp3"));
        check (first (pt, "sessao") == "Session View", "busca sem acento: " + first (pt, "sessao"));
        check (first (en, "export mp3") == "Exporting", "em ingles: " + first (en, "export mp3"));
        check (M::search (pt, "palavra-que-nao-existe").empty(), "busca sem resultado");
        auto hits = M::search (pt, "808 glide");
        check (! hits.empty() && hits[0].block >= 0
                 && M::plain (pt[(size_t) hits[0].chapter].blocks[(size_t) hits[0].block].text).containsIgnoreCase ("glide"),
               "a busca aponta o paragrafo");
        check (M::plain ("Aperte **Play** e `F1`") == "Aperte Play e F1", "texto sem marcas");

        // The manual follows the interface's language
        imp::Language::setCurrent ("en");
        check (! M::get().empty() && M::get()[0].title == "Getting started", "em ingles o manual e o ingles");
        imp::Language::setCurrent ("pt");
        check (! M::get().empty() && M::get()[0].title == "Primeiros passos", "em portugues, o portugues");
    }

    void testSampleLibrary (te::Engine&)
    {
        std::cout << "Biblioteca de sons" << std::endl;
        namespace SL = imp::SampleLibrary;

        // What a file name says
        struct NameCase { const char* path; const char* category; double bpm; int key; bool minor; };
        const NameCase names[] = {
            { "/x/Drums/Kicks/Kick_Hard_01.wav",          "kick",   0,   -1, false },
            { "/x/Samples/808s/808 Long C#m.wav",         "808",    0,    1, true },
            { "/x/Loops/Boom Bap Drums 90 BPM.wav",       "drums",  90,  -1, false },
            { "/x/Sons/Bateria/caixa seca.wav",           "snare",  0,   -1, false },
            { "/x/FX/Riser_8bars.wav",                    "fx",     0,   -1, false },
            { "/x/Vocals/Vox_Chop_Am_120bpm.wav",         "vocal",  120,  9, true },
            { "/x/Pads/Warm Pad in F.wav",                "synth",  0,    5, false },
            { "/x/Kick A.wav",                            "kick",   0,   -1, false },
            { "/x/Percussão/Pandeiro.wav",                "perc",   0,   -1, false },
            { "/x/stuff/hihat_open Bb.wav",               "hat",    0,   10, false },
            { "/x/Meus sons/sem nome.wav",                "",       0,   -1, false },
        };
        for (auto& c : names)
        {
            const auto g = SL::guessFromPath (juce::String::fromUTF8 (c.path));
            check (g.category == c.category && std::abs (g.bpm - c.bpm) < 0.01 && g.key == c.key && (c.key < 0 || g.minor == c.minor),
                   juce::String::fromUTF8 (c.path) + " -> " + g.category + " " + juce::String (g.bpm) + " BPM, tom " + juce::String (g.key) + (g.minor ? "m" : ""));
        }
        check (SL::guessFromPath ("/x/Loops/Trap.wav").loopWord && ! SL::guessFromPath ("/x/One shots/Trap.wav").loopWord, "pasta Loops marca loop");
        check (SL::normalise (juce::String::fromUTF8 ("Música AÇÃO")) == "musica acao", "busca sem acentos");

        // The Imp's own sounds
        auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("imp-biblioteca-teste");
        root.deleteRecursively();
        auto builtIn = root.getChildFile ("Biblioteca");
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        float lastProgress = -1.0f;
        const bool made = SL::createBuiltIn (builtIn, [&lastProgress] (float p) { lastProgress = p; return true; });
        const double seconds = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
        check (made && SL::isBuiltInReady (builtIn) && lastProgress >= 1.0f, "sons do Imp feitos em " + juce::String (seconds, 1) + " s");
        check (builtIn.getChildFile ("LICENCA.txt").loadFileAsString().contains ("CC0"), "sons livres (CC0), sem samples de terceiros");
        const auto entries = SL::readBuiltIn (builtIn);
        check (entries.size() >= 120, juce::String (entries.size()) + " sons do Imp");

        std::set<juce::String> categories;
        juce::StringArray problems;
        std::set<int> keys808;
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        const auto table = imp::Language::getTable ("en");
        for (auto& e : entries)
        {
            categories.insert (e.category);
            if (! table.containsKey (e.label) && problems.size() < 8)
                problems.add ("sem ingles: " + e.label);
            if (e.category == "808")
                keys808.insert (e.key);
            if (e.kind == SL::Kind::midi)
            {
                juce::MidiFile mf;
                juce::FileInputStream in (e.file);
                int notes = 0;
                if (in.openedOk() && mf.readFrom (in))
                    for (int t = 0; t < mf.getNumTracks(); ++t)
                        for (auto* ev : *mf.getTrack (t))
                            notes += ev->message.isNoteOn() ? 1 : 0;
                if (notes == 0 && problems.size() < 8)
                    problems.add ("MIDI sem notas: " + e.file.getFileName());
                continue;
            }
            std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (e.file));
            if (r == nullptr) { problems.add ("nao abre: " + e.file.getFileName()); continue; }
            juce::AudioBuffer<float> b ((int) r->numChannels, (int) r->lengthInSamples);
            r->read (&b, 0, b.getNumSamples(), 0, true, true);
            const float peak = b.getMagnitude (0, b.getNumSamples());
            const double len = (double) r->lengthInSamples / r->sampleRate;
            bool ok = peak > 0.05f && peak <= 1.0f && std::abs (len - e.seconds) < 0.01;
            if (e.kind == SL::Kind::loop && e.bpm > 0.0)
            {
                // Whole bars: drum loops 2, chord loops 4 (one chord per bar)
                const double bar = 4.0 * 60.0 / e.bpm;
                ok = ok && std::abs (len / bar - std::round (len / bar)) < 0.001 && std::round (len / bar) >= 2.0;
            }
            if (e.kind == SL::Kind::oneShot)
                ok = ok && len < 9.0;
            if (! ok && problems.size() < 8)
                problems.add (e.file.getFileName() + " (pico " + juce::String (peak, 2) + ", " + juce::String (len, 2) + " s)");
        }
        for (auto& c : SL::getCategories())
            if (! table.containsKey (c.label) && problems.size() < 8)
                problems.add ("categoria sem ingles: " + c.label);
        check (problems.isEmpty(), "todos os sons abrem, tem som, duram o certo e tem nome em ingles" + (problems.isEmpty() ? juce::String() : ": " + problems.joinIntoString (", ")));
        juce::StringArray missing;
        for (auto id : { "kick", "snare", "clap", "hat", "cymbal", "tom", "perc", "808", "bass", "chords", "synth", "fx", "drums" })
            if (categories.count (id) == 0)
                missing.add (id);
        check (missing.isEmpty(), "sons em todas as categorias" + (missing.isEmpty() ? juce::String() : ": faltam " + missing.joinIntoString (", ")));
        check (keys808.size() == 12, "808 nas 12 notas (" + juce::String ((int) keys808.size()) + ")");

        // The library: the Imp's sounds plus a folder of the user's
        auto userFolder = root.getChildFile ("Meus sons");
        auto writeTone = [] (const juce::File& f, double secs)
        {
            f.getParentDirectory().createDirectory();
            juce::AudioBuffer<float> b (1, (int) (secs * 44100.0));
            for (int i = 0; i < b.getNumSamples(); ++i)
                b.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * i / 44100.0));
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::OutputStream> out = f.createOutputStream();
            if (auto w = wav.createWriterFor (out, juce::AudioFormatWriterOptions{}.withSampleRate (44100.0).withNumChannels (1).withBitsPerSample (16)))
                w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        };
        writeTone (userFolder.getChildFile ("Kicks/Meu Kick 01.wav"), 0.3);
        writeTone (userFolder.getChildFile ("Loops/Groove 120 BPM Am.wav"), 4.0);
        userFolder.getChildFile ("leia-me.txt").replaceWithText ("nao e som");
        userFolder.getChildFile ("quebrado.wav").replaceWithText ("nao e wav");
        builtIn.getChildFile ("drums").findChildFiles (juce::File::findFiles, false, "*.mid")[0].copyFileTo (userFolder.getChildFile ("ritmo.mid"));

        auto settings = root.getChildFile ("biblioteca-usuario.xml");
        {
            SL::Library lib (settings, builtIn);
            check (lib.getEntries().size() == entries.size(), "sons do Imp aparecem na hora");
            lib.addFolder (userFolder);
            lib.waitUntilReady (20000);
            const auto all = lib.getEntries();
            const SL::Entry* myKick = nullptr;
            const SL::Entry* myLoop = nullptr;
            int mine = 0;
            for (auto& e : all)
                if (! e.builtIn)
                {
                    ++mine;
                    if (e.file.getFileName() == "Meu Kick 01.wav") myKick = &e;
                    if (e.file.getFileName() == "Groove 120 BPM Am.wav") myLoop = &e;
                }
            check (mine == 3, "a pasta do usuario entra com 3 sons (sem o texto e o wav quebrado): " + juce::String (mine));
            check (myKick != nullptr && myKick->category == "kick" && myKick->kind == SL::Kind::oneShot && std::abs (myKick->seconds - 0.3) < 0.01,
                   "o bumbo do usuario: categoria, one-shot e duracao");
            check (myLoop != nullptr && myLoop->kind == SL::Kind::loop && myLoop->bpm == 120.0 && myLoop->key == 9 && myLoop->minor,
                   "o loop do usuario: 120 BPM, Am");
            check (lib.getStatus().contains (juce::String (all.size())), "status com o total: " + lib.getStatus());

            auto count = [&lib] (const SL::Query& q, std::function<bool (const SL::Entry&)> all = {})
            {
                auto r = lib.search (q);
                for (auto& e : r)
                    if (all && ! all (e)) return -1;
                return r.size();
            };
            SL::Query q;
            q.text = "bumbo";
            const int kicks = count (q, [] (const SL::Entry& e) { return e.category == "kick"; });
            check (kicks >= 13, "buscar 'bumbo' acha os bumbos (" + juce::String (kicks) + ")");
            q.text = "kick";
            check (count (q) == kicks, "'kick' acha os mesmos");
            q.text = "808 c#";
            auto found = lib.search (q);
            check (! found.isEmpty() && found[0].category == "808" && found[0].key == 1, "'808 c#' acha o 808 em C#");
            q.text = "loop 90";
            found = lib.search (q);
            check (! found.isEmpty() && found[0].bpm == 90.0, "'loop 90' acha loops a 90 BPM primeiro");
            q.text = "am";
            check (count (q, [] (const SL::Entry& e) { return (e.key == 9 && e.minor) || SL::normalise (e.getName()).contains ("am"); }) > 0, "'am' acha o que esta em La menor");
            q.text = juce::String::fromUTF8 ("percussão");
            check (count (q) >= 18, "busca com acento");
            q.text = "nada disso existe";
            check (count (q) == 0, "busca sem resultado");
            SL::Query fx;
            fx.category = "fx";
            check (count (fx, [] (const SL::Entry& e) { return e.category == "fx"; }) >= 12, "categoria FX");
            SL::Query midi;
            midi.kind = (int) SL::Kind::midi;
            check (count (midi, [] (const SL::Entry& e) { return e.kind == SL::Kind::midi; }) >= 21, "so MIDI");

            lib.setFavourite (myKick != nullptr ? myKick->file : juce::File(), true);
            SL::Query favs;
            favs.favouritesOnly = true;
            check (count (favs) == 1, "favoritos");
        }
        {
            SL::Library again (settings, builtIn);
            SL::Query favs;
            favs.favouritesOnly = true;
            check (again.search (favs).size() == 1 && again.getFolders().size() == 1 && again.getEntries().size() == entries.size() + 3,
                   "pasta, favorito e indice ficam guardados");
            again.removeFolder (userFolder);
            check (again.getEntries().size() == entries.size(), "tirar a pasta tira os sons dela");

            imp::Language::setCurrent ("en");
            SL::Query q;
            q.text = "kick";
            auto r = again.search (q);
            check (! r.isEmpty() && r[0].getName() == "Kick 01" && SL::getCategoryName ("hat") == "Hi-hat",
                   "em ingles: " + (r.isEmpty() ? juce::String() : r[0].getName()) + ", " + SL::getCategoryName ("hat"));
            q.text = "bumbo";
            check (again.search (q).size() == r.size(), "em ingles, buscar em portugues tambem acha");
            imp::Language::setCurrent ("pt");
        }

        // Preview in tempo: longer, same pitch
        juce::AudioBuffer<float> tone (1, 44100);
        for (int i = 0; i < tone.getNumSamples(); ++i)
            tone.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / 44100.0));
        auto slower = SL::stretch (tone, 1.25, 44100.0);
        int crossings = 0;
        for (int i = 11025 + 1; i < 11025 + 22050; ++i)
            crossings += (slower.getSample (0, i - 1) < 0.0f) != (slower.getSample (0, i) < 0.0f) ? 1 : 0;
        const double hz = crossings / 2.0 / 0.5;
        check (slower.getNumSamples() == 55125 && std::abs (hz - 440.0) < 8.0, "previa no andamento: 1,25x mais longa, mesmo tom (" + juce::String (hz, 1) + " Hz)");

        if (juce::SystemStats::getEnvironmentVariable ("IMP_KEEP_LIBRARY", {}).isEmpty())   // set it to listen to the sounds
            root.deleteRecursively();
    }

    void testLanguage (te::Engine&)
    {
        std::cout << "Idiomas (interface em ingles)" << std::endl;
        namespace L = imp::Language;
        check (L::getCurrent() == "pt" && L::isSource(), "os testes rodam em portugues");
        check (L::getAvailable().contains ("pt") && L::getAvailable().contains ("en"), "portugues e ingles disponiveis");
        check (L::getDisplayName ("en") == "English" && L::getDisplayName ("pt") == juce::String::fromUTF8 ("Português"), "nome de cada idioma");

        const auto table = L::getTable ("en");
        check (table.size() > 1000, "tabela inglesa com " + juce::String (table.size()) + " textos");

        // Every marked text of the interface has its English
        juce::StringArray where;
        const auto texts = findTranslatableTexts (juce::File (IMP_SOURCE_DIR).getChildFile ("src"), where);
        juce::StringArray missing;
        for (int i = 0; i < texts.size(); ++i)
            if (! table.containsKey (texts[i]) && missing.size() < 12)
                missing.add (where[i] + ": \"" + texts[i].replace ("\n", "\\n") + "\"");
        check (texts.size() > 1500 && missing.isEmpty(), "todos os " + juce::String (texts.size()) + " textos marcados tem ingles"
               + (missing.isEmpty() ? juce::String() : ": faltam " + missing.joinIntoString (", ")));

        // The names kept in Portuguese in the data (presets, beats, progressions) translate where shown
        juce::StringArray dataNames (imp::SynthPresets::getNames());
        dataNames.addArray (imp::Patterns::getDrumPatternNames());
        for (auto& p : imp::Patterns::getProgressions())
            dataNames.add (p.name);
        juce::StringArray untranslated;
        for (auto& name : dataNames)
            if (! table.containsKey (name))
                untranslated.add (name);
        check (untranslated.isEmpty(), "nomes de presets, batidas e progressoes na tabela" + (untranslated.isEmpty() ? juce::String() : ": faltam " + untranslated.joinIntoString (", ")));

        // A translation keeps the spaces at its ends and the % placeholders; no Portuguese left in it
        juce::StringArray bad;
        const juce::String portugueseLetters = juce::String::fromUTF8 ("ãõçÃÕÇ");
        for (int i = 0; i < table.size(); ++i)
        {
            const auto key = table.getAllKeys()[i], value = table.getAllValues()[i];
            const bool spacesOk = key.startsWithChar (' ') == value.startsWithChar (' ') && key.endsWithChar (' ') == value.endsWithChar (' ')
                               && key.startsWithChar ('\n') == value.startsWithChar ('\n') && key.endsWithChar ('\n') == value.endsWithChar ('\n');
            const bool percentOk = key.retainCharacters ("%").length() == value.retainCharacters ("%").length();
            bool portuguese = false;
            for (auto& word : juce::StringArray::fromTokens (value, " ,.:;()/\n", {}))
                portuguese = portuguese || (word.containsAnyOf (portugueseLetters) && ! key.contains (word));
            if ((! spacesOk || ! percentOk || portuguese || value.isEmpty()) && bad.size() < 10)
                bad.add ("\"" + key + "\" = \"" + value + "\"");
        }
        check (bad.isEmpty(), "traducoes com espacos, % e sem portugues" + (bad.isEmpty() ? juce::String() : ": " + bad.joinIntoString (" | ")));

        // Switching: literals, contexts, names from the data, model texts
        L::setCurrent ("en");
        check (L::getCurrent() == "en" && ! L::isSource(), "troca para ingles");
        check ("Gravar"_t == "Record" && "Sem título"_t == "Untitled", "textos em ingles: " + "Gravar"_t + ", " + "Sem título"_t);
        check ("arpejador@@Velocidade"_t == "Rate" && "afinador@@Velocidade"_t == "Speed" && "Velocidade"_t == "Velocity",
               "a mesma palavra com contextos diferentes");
        check (L::translate ("Pad escuro") == "Dark pad" && L::translateAll ({ "Baixo", "Lead" }).joinIntoString (",") == "Bass,Lead",
               "nomes guardados em portugues aparecem em ingles");
        check (imp::Export::getFormatName (imp::Export::Format::wav) == "WAV (24-bit, lossless)", "formato de exportacao em ingles");
        check (imp::Notation::describeKey ({ -3, false }) == "E flat major" && imp::Notation::describeKey ({ 1, true }) == "E minor",
               "tom em ingles: " + imp::Notation::describeKey ({ -3, false }));
        check ("texto que nao esta na tabela"_t == "texto que nao esta na tabela", "texto sem traducao fica como esta");
        L::setCurrent ("pt");
        check ("Gravar"_t == "Gravar" && "arpejador@@Velocidade"_t == "Velocidade" && L::translate ("Pad escuro") == "Pad escuro"
               && imp::Notation::describeKey ({ -3, false }) == juce::String::fromUTF8 ("Mi bemol maior"), "de volta ao portugues");

        // The choice is saved for the next start; the system's language decides the first time
        auto settings = juce::File::createTempFile (".xml");
        L::setSettingsFile (settings);
        L::setPreferred ("en");
        check (L::getPreferred() == "en", "a escolha do idioma fica guardada");
        L::setPreferred ("pt");
        check (L::getPreferred() == "pt", "e volta para portugues");
        settings.deleteFile();
        const auto system = juce::SystemStats::getUserLanguage().toLowerCase().substring (0, 2);
        check (L::getPreferred() == (system == "pt" ? "pt" : L::getAvailable().contains (system) ? system : juce::String ("en")),
               "sem escolha: o idioma do sistema (" + system + ") ou ingles");
        L::setSettingsFile ({});
    }

    void testReverseToggle (te::Engine& engine)
    {
        // Reversing renders a proxy file on a background job. Turning reverse off (or deleting the clip)
        // right away used to free the job while the thread pool still had it queued: a crash
        // ("pure virtual method called") seen once in a full test run.
        std::cout << "Inverter e desinverter rapido" << std::endl;
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("imp-reverse-toggle");
        dir.deleteRecursively();
        dir.createDirectory();
        juce::Random rnd (7);
        int done = 0;
        {
            imp::Project p (engine);
            p.createNew (false);
            auto track = p.addAudioTrack ("Inverter");
            for (int i = 0; i < 60; ++i)
            {
                auto f = dir.getChildFile ("som" + juce::String (i) + ".wav");
                const double hz = 200.0 + 10.0 * i;
                writeWav (f, 1.0 + 0.05 * (i % 7), [hz] (double t) { return (float) (0.5 * std::sin (juce::MathConstants<double>::twoPi * hz * t)); });
                auto clip = p.importAudio (*track, f, te::TimePosition::fromSeconds (2.0 * i));
                if (clip == nullptr)
                    continue;
                imp::AudioClips::setReversed (*clip, true);
                const int wait = rnd.nextInt (4);
                if (wait > 0)
                    juce::MessageManager::getInstance()->runDispatchLoopUntil (wait - 1);
                if (i % 3 == 0)
                    clip->removeFromParent();
                else
                    imp::AudioClips::setReversed (*clip, false);
                juce::MessageManager::getInstance()->runDispatchLoopUntil (rnd.nextInt (3));
                ++done;
            }
            for (int i = 0; i < 300 && engine.getRenderManager().getNumJobs() > 0; ++i)
                juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        }
        check (done == 60, "60 vezes sem travar");
        dir.deleteRecursively();
    }

    void testWarpAndEnvelopes (te::Engine& engine)
    {
        std::cout << "Warp markers e envelopes de clipe" << std::endl;
        namespace W = imp::AudioWarp;
        namespace E = imp::ClipEnvelopes;
        auto near = [] (double a, double b, double tol) { return std::abs (a - b) < tol; };

        imp::Project p (engine);
        p.createNew (false);
        p.setBpm (120.0);
        auto& ts = p.getEdit().tempoSequence;
        auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("imp-warp-test");
        folder.deleteRecursively();

        // Four short bursts played a little off the beat (120 BPM: beats at 0.5, 1.0, 1.5 s)
        const double hits[] = { 0.0, 0.53, 1.04, 1.47 };
        auto wav = juce::File::createTempFile (".wav");
        writeWav (wav, 2.0, [&] (double t)
        {
            for (auto h : hits)
                if (t >= h && t < h + 0.03)
                    return (float) (0.8 * std::sin (juce::MathConstants<double>::twoPi * 1000.0 * (t - h)) * (1.0 - (t - h) / 0.03));
            return 0.0f;
        });
        auto track = p.addAudioTrack ("Voz");
        auto clip = p.importAudio (*track, wav, te::TimePosition());
        check (clip != nullptr, "clipe de audio");
        if (clip == nullptr) return;
        imp::AudioClips::setFollowTempo (*clip, false);

        double sr = 44100.0;
        auto render = [&] { juce::AudioBuffer<float> b; p.getEdit().getTransport().stop (false, true); imp::AudioClips::waitUntilPlayable (p.getEdit()); imp::Export::renderToBuffer (p, false, false, b, sr); return b; };
        auto onsets = [&] (const juce::AudioBuffer<float>& b)
        {
            std::vector<double> o;
            int quietFor = 100000;
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                const bool loud = std::abs (b.getSample (0, i)) > 0.1f;
                if (loud && quietFor > (int) (0.1 * sr)) o.push_back (i / sr);
                quietFor = loud ? 0 : quietFor + 1;
            }
            return o;
        };

        // Defaults: not warped, two markers at the project tempo
        check (! W::isWarped (*clip) && near (W::getBpm (*clip), 120.0, 1e-6), "sem warp, no andamento do projeto");
        auto m = W::getMarkers (*clip);
        check (m.size() == 2 && near (m[1].source, 2.0, 1e-3) && near (m[1].beat, 4.0, 1e-3), "marcadores do inicio e do fim");
        check (near (W::beatToSource (m, 2.0), 1.0, 1e-9) && near (W::sourceToBeat (m, 1.5), 3.0, 1e-9), "beat <-> fonte, linear");

        // Pin each hit to its beat
        W::Markers pins { { 0.0, 0.0 }, { 0.53, 1.0 }, { 1.04, 2.0 }, { 1.47, 3.0 }, { 2.0, 4.0 } };
        check (near (W::beatToSource (pins, 1.5), 0.785, 1e-9) && near (W::sourceToBeat (pins, 0.785), 1.5, 1e-9), "mapa entre marcadores");
        check (W::apply (*clip, pins, 120.0, folder), "aplicar warp");
        check (W::isWarped (*clip) && W::getOriginalFile (*clip) == wav && W::getMarkers (*clip).size() == 5, "clipe toca o render, lembra o original");
        check (imp::AudioClips::isFollowingTempo (*clip) && near (imp::AudioClips::getSourceBpm (*clip), 120.0, 1e-3), "render segue o andamento do projeto");
        auto b = render();
        auto o = onsets (b);
        juce::String got;
        for (auto x : o) got << juce::String (x, 4) << " ";
        check (o.size() == 4 && near (o[0], 0.0, 0.004) && near (o[1], 0.5, 0.004) && near (o[2], 1.0, 0.004) && near (o[3], 1.5, 0.004),
               "cada batida no seu tempo (" + got + ")");

        // Tempo change: the beats follow
        p.setBpm (100.0);
        b = render();
        o = onsets (b);
        got = {};
        for (auto x : o) got << juce::String (x, 4) << " ";
        check (o.size() == 4 && near (o[1], 0.6, 0.006) && near (o[2], 1.2, 0.006) && near (o[3], 1.8, 0.006), "a 100 BPM as batidas acompanham (" + got + ")");
        p.setBpm (120.0);

        // Move, add, remove
        check (W::moveMarker (*clip, 2, 2.5, folder) && near (W::getMarkers (*clip)[2].beat, 2.5, 1e-6), "arrastar marcador");
        check (! W::moveMarker (*clip, 2, 0.5, folder) || W::getMarkers (*clip)[2].beat > W::getMarkers (*clip)[1].beat, "marcador nao passa do vizinho");
        const int added = W::addMarker (*clip, 3.5, folder);
        check (added > 0 && W::getMarkers (*clip).size() == 6, "novo marcador");
        check (W::removeMarker (*clip, added, folder) && W::getMarkers (*clip).size() == 5, "tirar marcador");
        check (! W::removeMarker (*clip, 0, folder), "o primeiro fica");

        // Undo brings the earlier render back
        p.getEdit().getUndoManager().beginNewTransaction();
        W::moveMarker (*clip, 2, 2.0, folder);
        const auto beforeUndo = clip->getSourceFileReference().getFile();
        p.getEdit().getUndoManager().beginNewTransaction();
        W::moveMarker (*clip, 2, 2.25, folder);
        p.getEdit().getUndoManager().undo();
        check (clip->getSourceFileReference().getFile() == beforeUndo && near (W::getMarkers (*clip)[2].beat, 2.0, 1e-6), "desfazer volta o render anterior");

        W::revert (*clip);
        check (! W::isWarped (*clip) && clip->getSourceFileReference().getFile() == wav, "voltar ao original");

        // Warp to the grid: same as pinning by hand
        check (W::warpToGrid (*clip, 0.5, 1.0f, folder), "warp na grade");
        b = render();
        o = onsets (b);
        got = {};
        for (auto x : o) got << juce::String (x, 4) << " ";
        check (o.size() == 4 && near (o[1], 0.5, 0.004) && near (o[2], 1.0, 0.004) && near (o[3], 1.5, 0.004), "warp na grade alinha as batidas (" + got + ")");

        // Saved and opened again
        auto file = juce::File::createTempFile (".impdaw");
        check (p.saveAs (file).wasOk(), "salvar com warp");
        {
            imp::Project q (engine);
            check (q.load (file).wasOk(), "abrir com warp");
            te::WaveAudioClip* qc = nullptr;
            for (auto t : q.getTracks()) for (auto c : t->getClips()) if (auto w = dynamic_cast<te::WaveAudioClip*> (c)) qc = w;
            check (qc != nullptr && W::isWarped (*qc) && W::getMarkers (*qc).size() >= 4, "marcadores salvos");
        }
        W::revert (*clip);

        //==============================================================================
        // Clip envelopes: a fade written inside the clip moves with it
        auto tone = juce::File::createTempFile (".wav");
        writeWav (tone, 2.0, [] (double t) { return (float) (0.5 * std::sin (juce::MathConstants<double>::twoPi * 440.0 * t)); });
        auto padTrack = p.addAudioTrack ("Pad");
        auto pad = p.importAudio (*padTrack, tone, ts.toTime (te::BeatPosition::fromBeats (8.0)));
        check (pad != nullptr, "clipe do pad");
        if (pad == nullptr) return;
        imp::AudioClips::setFollowTempo (*pad, false);
        for (auto t : p.getTracks()) if (t != padTrack) t->setMute (true);

        auto targets = E::getTargets (*pad);
        check (targets.size() >= 2, "alvos: volume, pan e plugins (" + juce::String (targets.size()) + ")");
        auto vol = padTrack->getVolumePlugin() != nullptr ? padTrack->getVolumePlugin()->volParam.get() : nullptr;
        check (vol != nullptr && targets.contains (vol), "volume da faixa entre os alvos");
        if (vol == nullptr) return;
        check (! E::has (*pad, *vol) && E::getUsed (*pad).isEmpty(), "sem envelope");

        E::drawLine (*pad, *vol, 0.0, 1.0f, 2.0, 1.0f, nullptr);
        E::drawLine (*pad, *vol, 2.0, 1.0f, 2.001, 0.0f, nullptr);
        E::drawLine (*pad, *vol, 2.001, 0.0f, 4.0, 0.0f, nullptr);
        check (E::has (*pad, *vol) && E::getUsed (*pad).contains (vol), "envelope de volume no clipe");
        check (near (E::getValueAt (*pad, *vol, 1.0), 1.0, 1e-3) && near (E::getValueAt (*pad, *vol, 3.0), 0.0, 1e-3), "valores do envelope");

        auto level = [&] (const juce::AudioBuffer<float>& buf, double from, double to)
        {
            const int s0 = (int) (from * sr), s1 = std::min (buf.getNumSamples(), (int) (to * sr));
            return s1 > s0 ? buf.getRMSLevel (0, s0, s1 - s0) : 0.0f;
        };
        b = render();
        check (level (b, 4.1, 4.9) > 0.1f && level (b, 5.1, 5.9) < 0.01f, "envelope corta o som no meio do clipe ("
               + juce::String (level (b, 4.1, 4.9)) + ", " + juce::String (level (b, 5.1, 5.9)) + ")");

        // Move the clip 4 beats later: the envelope goes with it
        pad->setStart (ts.toTime (te::BeatPosition::fromBeats (12.0)), false, true);
        b = render();
        check (level (b, 6.1, 6.9) > 0.1f && level (b, 7.1, 7.9) < 0.01f, "envelope anda com o clipe");

        // Copy and paste keeps it
        auto cb = imp::ClipOps::copy ({ pad }, p.getTracks());
        auto pasted = imp::ClipOps::paste (cb, p.getEdit(), p.getTracks(), p.getTracks().indexOf (padTrack), 24.0);
        check (pasted.size() == 1 && E::has (*pasted[0], *vol), "copiar e colar leva o envelope");

        E::erase (*pad, *vol, 0.0, 10.0, nullptr);
        check (! E::has (*pad, *vol), "apagar o envelope");
        check (E::getName (*vol).isNotEmpty(), "nome do alvo");
        folder.deleteRecursively();
    }

    void testDrumsAndGroove (te::Engine& engine)
    {
        std::cout << "Bateria e groove: pads, choke, groove pool, ferramentas MIDI" << std::endl;
        namespace DP = imp::DrumPads;
        namespace G = imp::Grooves;
        namespace MT = imp::MidiTools;
        auto near = [] (double a, double b, double tol) { return std::abs (a - b) < tol; };

        imp::Project p (engine);
        p.createNew (false);
        p.setBpm (120.0);
        auto drums = p.addDrumTrack ("Bateria");
        check (drums != nullptr, "faixa de bateria");
        if (drums == nullptr) return;

        // Defaults: one-shot pads, hi-hats choke each other
        check (DP::getPad (*drums, 42).chokeGroup == 1 && DP::getPad (*drums, 46).chokeGroup == 1, "chimbal fechado e aberto no grupo de choke 1");
        check (DP::getPad (*drums, 36).chokeGroup == 0 && DP::getPad (*drums, 36).oneShot, "bumbo toca inteiro, sem choke");
        auto sampler = DP::getSampler (*drums);
        auto choke = DP::getChoke (*drums, false);
        check (choke != nullptr && sampler != nullptr && drums->pluginList.indexOf (choke) < drums->pluginList.indexOf (sampler), "choke antes do sampler");
        if (sampler == nullptr || choke == nullptr) return;
        check (sampler->isSoundOpenEnded (DP::findSound (*sampler, 36)) && ! sampler->isSoundOpenEnded (DP::findSound (*sampler, 46)),
               "sampler: bumbo até o fim, chimbal aberto parável");

        // Long test sounds on the hats: a 440 Hz tone and near silence
        auto tone = juce::File::createTempFile (".wav"), quiet = juce::File::createTempFile (".wav");
        writeWav (tone, 1.0, [] (double t) { return (float) (0.5 * std::sin (juce::MathConstants<double>::twoPi * 440.0 * t)); });
        writeWav (quiet, 0.2, [] (double) { return 0.0f; });
        check (DP::setSample (*drums, 46, tone) && DP::setSample (*drums, 42, quiet), "samples nos pads");
        check (DP::getPad (*drums, 46).file == tone && DP::getPad (*drums, 46).name == tone.getFileNameWithoutExtension(), "pad mostra o sample novo");

        te::StepClip* clip = nullptr;
        for (auto c : drums->getClips()) if (auto sc = dynamic_cast<te::StepClip*> (c)) clip = sc;
        check (clip != nullptr, "padrao de bateria");
        if (clip == nullptr) return;
        auto rowOf = [&] (int note) { for (int i = 0; i < clip->getChannels().size(); ++i) if (clip->getChannels()[i]->noteNumber.get() == note) return i; return -1; };
        check (clip->getChannels()[rowOf (46)]->name.get() == tone.getFileNameWithoutExtension(), "linha renomeada com o sample");

        double sr = 44100.0;
        auto render = [&] { juce::AudioBuffer<float> b; p.getEdit().getTransport().stop (false, true); imp::Export::renderToBuffer (p, false, false, b, sr); return b; };
        auto rms = [&] (const juce::AudioBuffer<float>& b, double from, double to)
        {
            const int s0 = (int) (from * sr), s1 = std::min (b.getNumSamples(), (int) (to * sr));
            return s1 > s0 ? b.getRMSLevel (0, s0, s1 - s0) : 0.0f;
        };
        auto onset = [&] (const juce::AudioBuffer<float>& b)
        {
            for (int i = 0; i < b.getNumSamples(); ++i)
                if (std::abs (b.getSample (0, i)) > 0.02f) return i / sr;
            return -1.0;
        };

        auto pattern = clip->getPattern (0);
        pattern.clear();
        pattern.setNote (rowOf (46), 0, true);
        auto b = render();
        check (rms (b, 0.5, 0.9) > 0.05f, "chimbal aberto toca inteiro, depois do passo (" + juce::String (rms (b, 0.5, 0.9)) + ")");

        pattern.setNote (rowOf (42), 4, true);   // closed hat at 0.5 s
        b = render();
        check (rms (b, 0.2, 0.45) > 0.05f && rms (b, 0.6, 0.95) < 0.005f, "chimbal fechado corta o aberto (" + juce::String (rms (b, 0.6, 0.95)) + ")");

        p.getEdit().getUndoManager().beginNewTransaction();
        DP::setChokeGroup (*drums, 46, 0);
        b = render();
        check (rms (b, 0.6, 0.95) > 0.05f, "sem choke o aberto continua");
        check (sampler->isSoundOpenEnded (DP::findSound (*sampler, 46)), "sem grupo volta a ser one-shot no sampler");

        DP::setOneShot (*drums, 46, false);
        b = render();
        check (rms (b, 0.25, 0.45) < 0.005f, "modo 'parar no fim do passo' corta o som");
        DP::setOneShot (*drums, 46, true);
        DP::setChokeGroup (*drums, 46, 1);
        check (DP::getPad (*drums, 46).chokeGroup == 1 && DP::getPad (*drums, 46).oneShot, "volta ao grupo 1, one-shot");

        DP::setTune (*drums, 46, 12);
        DP::setGain (*drums, 46, -6.0f, 0.5f);
        auto pad = DP::getPad (*drums, 46);
        check (pad.tuneSemitones == 12 && near (pad.gainDb, -6.0, 0.01) && near (pad.pan, 0.5, 0.01), "afinacao, volume e pan do pad");
        DP::setTune (*drums, 46, 0);
        DP::setGain (*drums, 46, 0.0f, 0.0f);

        // Add and remove a row
        const int rows = clip->getChannels().size(), sounds = sampler->getNumSounds();
        const int newNote = DP::addPad (*drums, tone);
        check (newNote >= 0 && clip->getChannels().size() == rows + 1 && sampler->getNumSounds() == sounds + 1, "+ Som cria linha e som (nota " + juce::String (newNote) + ")");
        check (rowOf (newNote) == rows && DP::getPad (*drums, newNote).oneShot, "linha nova no fim, one-shot");
        check (DP::removePad (*drums, newNote) && clip->getChannels().size() == rows && sampler->getNumSounds() == sounds, "remover linha");

        // Groove math
        const auto sw = G::swing (66, 4);
        check (near (sw.timing[1], 0.32, 1e-4), "swing 66% empurra a 2a semicolcheia 0,32 do passo");
        check (near (G::apply (sw, 0.25, 1.0f), 0.33, 1e-6) && near (G::apply (sw, 0.5, 1.0f), 0.5, 1e-6) && near (G::apply (sw, 0.25, 0.5f), 0.29, 1e-6),
               "groove move so as notas fora do tempo, na intensidade");
        check (G::getBuiltIn().size() >= 12 && G::find (p.getEdit(), "boombap").has_value(), "grooves prontos");

        // Groove on the drum pattern: the off sixteenth plays late
        pattern.clear();
        DP::setChokeGroup (*drums, 46, 0);
        pattern.setNote (rowOf (46), 1, true);   // 0.125 s straight
        b = render();
        check (near (onset (b), 0.125, 0.003), "sem groove: no passo (" + juce::String (onset (b), 4) + " s)");
        G::setClipGroove (*clip, "sw16-66");
        check (G::getClipGroove (*clip) == "sw16-66" && clip->getChannels()[0]->grooveTemplate.get() == G::templateName ("sw16-66"), "groove no padrao");
        b = render();
        check (near (onset (b), 0.125 + 0.32 * 0.125, 0.004), "com swing 66%: atrasado (" + juce::String (onset (b), 4) + " s)");
        G::setAmount (p.getEdit(), 0.5f);
        b = render();
        check (near (onset (b), 0.125 + 0.16 * 0.125, 0.004), "intensidade 50%: metade do atraso (" + juce::String (onset (b), 4) + " s)");
        check (G::countUses (p.getEdit())["sw16-66"] == 1, "pool conta os clipes de cada groove");
        G::setAmount (p.getEdit(), 1.0f);

        // MIDI clip: extract a feel, apply, fix it in the notes
        auto keys = p.addInstrumentTrack ("Teclado");
        auto mc = p.addMidiClip (*keys, te::BeatPosition(), te::BeatDuration::fromBeats (4.0));
        for (int i = 0; i < 16; ++i)
            mc->getSequence().addNote (60, te::BeatPosition::fromBeats (i * 0.25 + (i % 2 == 1 ? 0.05 : 0.0)), te::BeatDuration::fromBeats (0.1),
                                       i % 4 == 0 ? 110 : 70, 0, nullptr);
        auto extracted = G::extract (*mc, "Tocado");
        check (extracted.timing.size() == 16 && near (extracted.timing[1], 0.2, 1e-3) && near (extracted.timing[0], 0.0, 1e-3), "tirar groove: atraso de cada passo");
        check (extracted.accent[0] > 1.1f && extracted.accent[1] < 1.0f, "tirar groove: acentos");
        const auto id = G::addToSong (p.getEdit(), extracted);
        check (G::find (p.getEdit(), id).has_value(), "groove tirado fica na musica");

        auto straight = p.addMidiClip (*keys, te::BeatPosition::fromBeats (8.0), te::BeatDuration::fromBeats (4.0));
        straight->getSequence().addNote (64, te::BeatPosition::fromBeats (0.25), te::BeatDuration::fromBeats (0.2), 100, 0, nullptr);
        straight->getSequence().addNote (64, te::BeatPosition::fromBeats (0.5), te::BeatDuration::fromBeats (0.2), 100, 0, nullptr);
        G::setClipGroove (*straight, "sw16-66");
        check (straight->getGrooveTemplate() == G::templateName ("sw16-66") && near (straight->getGrooveStrength(), 1.0, 1e-6), "groove no clipe MIDI");
        G::commit (*straight, nullptr);
        auto& sn = straight->getSequence().getNotes();
        check (near (sn[0]->getStartBeat().inBeats(), 0.33, 1e-4) && near (sn[1]->getStartBeat().inBeats(), 0.5, 1e-4), "fixar move as notas como o groove toca");
        check (G::getClipGroove (*straight).isEmpty() && straight->getGrooveTemplate().isEmpty(), "fixar tira o groove do clipe");

        // Saved with the song
        auto file = juce::File::createTempFile (".impdaw");
        check (p.saveAs (file).wasOk(), "salvar com pads e groove");
        {
            imp::Project q (engine);
            check (q.load (file).wasOk(), "abrir com pads e groove");
            te::AudioTrack* qd = nullptr;
            for (auto t : q.getTracks()) if (imp::getTrackKind (*t) == imp::TrackKind::drums) qd = t;
            check (qd != nullptr && DP::getPad (*qd, 42).chokeGroup == 1 && DP::getPad (*qd, 46).chokeGroup == 0, "choke salvo");
            int chokes = 0;
            if (qd != nullptr) for (auto pl : qd->pluginList) if (dynamic_cast<imp::ChokePlugin*> (pl) != nullptr) ++chokes;
            check (chokes == 1, "um choke so depois de abrir");
            check (G::find (q.getEdit(), id).has_value() && G::countUses (q.getEdit())["sw16-66"] == 1, "groove pool salvo");
        }

        // MIDI tools
        auto ev = MT::euclid (3, 8, 0);
        check (ev == std::vector<bool> { true, false, false, true, false, false, true, false }, "euclidiano 3 em 8 (tresillo)");
        check (MT::euclid (5, 8, 1)[0] == MT::euclid (5, 8, 0)[7], "euclidiano gira");
        auto tc = p.addMidiClip (*keys, te::BeatPosition::fromBeats (16.0), te::BeatDuration::fromBeats (4.0));
        auto made = MT::generateEuclid (*tc, 38, 3, 8, 0, 0.25, 4.0, 100, nullptr);
        check (made.size() == 6 && tc->getSequence().getNumNotes() == 6, "ritmo euclidiano em 4 tempos: 6 notas");

        MT::MelodyOptions mo;
        mo.scale = { 9, 2 };   // A minor
        mo.seed = 42;
        mo.lengthBeats = 4.0;
        auto m1 = MT::generateMelody (*tc, mo, nullptr);
        juce::Array<int> first;
        for (auto n : m1) first.add (n->getNoteNumber());
        bool inScale = ! m1.isEmpty();
        for (auto n : m1) inScale = inScale && imp::Scales::contains (mo.scale, n->getNoteNumber()) && n->getStartBeat().inBeats() < 4.0;
        check (inScale, "melodia gerada na escala (" + juce::String (m1.size()) + " notas)");
        auto m2 = MT::generateMelody (*tc, mo, nullptr);
        juce::Array<int> second;
        for (auto n : m2) second.add (n->getNoteNumber());
        check (first == second && tc->getSequence().getNumNotes() == m2.size(), "mesma semente, mesma melodia (e substitui a anterior)");

        auto cc = p.addMidiClip (*keys, te::BeatPosition::fromBeats (24.0), te::BeatDuration::fromBeats (4.0));
        for (int pitch : { 60, 64, 67 })
            cc->getSequence().addNote (pitch, te::BeatPosition(), te::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
        MT::strum (*cc, {}, 0.0625, false, nullptr);
        auto byPitch = [&] (int pitch) { for (auto n : cc->getSequence().getNotes()) if (n->getNoteNumber() == pitch) return n; return (te::MidiNote*) nullptr; };
        check (near (byPitch (60)->getStartBeat().inBeats(), 0.0, 1e-6) && near (byPitch (64)->getStartBeat().inBeats(), 0.0625, 1e-6)
               && near (byPitch (67)->getStartBeat().inBeats(), 0.125, 1e-6) && near (byPitch (67)->getEndBeat().inBeats(), 1.0, 1e-6), "strum espalha o acorde e mantem o fim");
        for (auto n : cc->getSequence().getNotes()) n->setStartAndLength (te::BeatPosition(), te::BeatDuration::fromBeats (1.0), nullptr);
        auto arp = MT::arpeggiate (*cc, {}, 0.25, MT::ArpOrder::up, nullptr);
        check (arp.size() == 4 && cc->getSequence().getNumNotes() == 4 && arp[0]->getNoteNumber() == 60 && arp[3]->getNoteNumber() == 60, "arpejar: 4 notas por tempo, subindo");
        auto chopped = MT::chop (*cc, { arp[0] }, 2, nullptr);
        check (chopped.size() == 2 && cc->getSequence().getNumNotes() == 5 && near (chopped[1]->getStartBeat().inBeats(), 0.125, 1e-6), "picotar em 2");
        auto flams = MT::flam (*cc, { arp[1] }, 0.0625, nullptr);
        check (flams.size() == 1 && flams[0]->getVelocity() < arp[1]->getVelocity() && near (flams[0]->getStartBeat().inBeats(), 0.1875, 1e-6), "flam antes da nota, mais fraco");

        auto rc = p.addMidiClip (*keys, te::BeatPosition::fromBeats (32.0), te::BeatDuration::fromBeats (4.0));
        rc->getSequence().addNote (60, te::BeatPosition(), te::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
        rc->getSequence().addNote (67, te::BeatPosition::fromBeats (2.0), te::BeatDuration::fromBeats (0.5), 100, 0, nullptr);
        MT::reverse (*rc, {}, nullptr);
        auto rn = rc->getSequence().getNotes();
        te::MidiNote* n60 = nullptr; te::MidiNote* n67 = nullptr;
        for (auto n : rn) (n->getNoteNumber() == 60 ? n60 : n67) = n;
        check (n60 != nullptr && n67 != nullptr && near (n67->getStartBeat().inBeats(), 0.0, 1e-6) && near (n60->getStartBeat().inBeats(), 1.5, 1e-6), "de tras para frente");
        MT::mirror (*rc, {}, {}, nullptr);
        check (n60->getNoteNumber() == 67 && n67->getNoteNumber() == 60, "espelhar troca o grave e o agudo");
        MT::legato (*rc, {}, nullptr);
        check (near (n67->getEndBeat().inBeats(), 1.5, 1e-6), "legato estica ate a proxima");

        MT::randomiseVelocity (*cc, {}, 40, 50, 7, nullptr);
        bool velOk = true;
        for (auto n : cc->getSequence().getNotes()) velOk = velOk && n->getVelocity() >= 40 && n->getVelocity() <= 50;
        check (velOk, "velocity aleatoria na faixa");
        juce::Array<double> before;
        for (auto n : cc->getSequence().getNotes()) before.add (n->getStartBeat().inBeats());
        MT::humanise (*cc, {}, { 0.02, 10, 0.1, 3 }, nullptr);
        bool moved = false, bounded = true;
        for (int i = 0; i < cc->getSequence().getNotes().size(); ++i)
        {
            const double d = std::abs (cc->getSequence().getNotes()[i]->getStartBeat().inBeats() - before[i]);
            moved = moved || d > 1e-6;
            bounded = bounded && d <= 0.0201;
        }
        check (moved && bounded, "humanizar mexe pouco no tempo");
    }

    void testEditing (te::Engine& engine)
    {
        std::cout << "Edicao: varios clipes e notas, copiar, colar, renderizar" << std::endl;
        namespace CO = imp::ClipOps;
        imp::Project p (engine);
        p.createNew (false);
        p.setBpm (120.0);
        auto& edit = p.getEdit();
        auto& ts = edit.tempoSequence;
        auto beatOf = [&] (te::Clip* c) { return ts.toBeats (c->getPosition().getStart()).inBeats(); };
        auto lenOf = [&] (te::Clip* c) { return ts.toBeats (c->getPosition().getEnd()).inBeats() - beatOf (c); };
        auto near = [] (double a, double b) { return std::abs (a - b) < 1.0e-3; };

        auto synth = p.addInstrumentTrack ("Synth");
        auto drums = p.addDrumTrack ("Bateria");
        auto voice = p.addAudioTrack ("Voz");
        auto synth2 = p.addInstrumentTrack ("Synth 2");
        auto tracks = p.getTracks();
        const int iSynth = tracks.indexOf (synth), iVoice = tracks.indexOf (voice), iSynth2 = tracks.indexOf (synth2);

        for (auto c : CO::allClips (tracks)) c->removeFromParent();
        auto a = p.addMidiClip (*synth, te::BeatPosition::fromBeats (0.0), te::BeatDuration::fromBeats (4.0));
        auto b = p.addMidiClip (*synth, te::BeatPosition::fromBeats (8.0), te::BeatDuration::fromBeats (4.0));
        a->getSequence().addNote (60, te::BeatPosition(), te::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
        auto wavFile = juce::File::createTempFile (".wav");
        writeWav (wavFile, 2.0, [] (double t) { return (float) (0.4 * std::sin (juce::MathConstants<double>::twoPi * 220.0 * t)); });
        auto w = p.importAudio (*voice, wavFile, ts.toTime (te::BeatPosition::fromBeats (4.0)));
        check (a != nullptr && b != nullptr && w != nullptr, "dois clipes MIDI e um de audio");
        if (a == nullptr || b == nullptr || w == nullptr) return;
        w->setAutoTempo (false);

        // Span and lasso
        auto span = CO::getSpan ({ a, b, w });
        check (near (span.getStart(), 0.0) && near (span.getEnd(), 12.0), "extensao da selecao: 0 a 12 tempos");
        check (near (CO::getSpan ({ a }).getLength(), 4.0), "extensao de um clipe de 4 tempos");
        auto inArea = CO::clipsInArea (tracks, iSynth, iVoice, 3.0, 5.0);
        check (inArea.size() == 2 && inArea.contains (a) && inArea.contains (w), "laco pega os clipes que toca (" + juce::String (inArea.size()) + ")");
        check (CO::clipsInArea (tracks, iSynth, iSynth, 4.0, 8.0).isEmpty(), "laco no vazio entre clipes nao pega nada");
        check (CO::allClips (tracks).size() == 3, "selecionar tudo: 3 clipes");

        // Copy + paste at another place keeps the layout
        auto cb = CO::copy ({ a, w }, tracks);
        check (cb.items.size() == 2 && near (cb.lengthBeats, CO::getSpan ({ a, w }).getLength()) && cb.lengthBeats > 6.0, "copia dois clipes com a extensao deles (" + juce::String (cb.lengthBeats) + ")");
        check (cb.items[1].trackOffset == iVoice - iSynth && near (cb.items[1].beatOffset, 4.0), "copia guarda distancia de faixas e tempos");
        auto pasted = CO::paste (cb, edit, tracks, iSynth, 16.0);
        check (pasted.size() == 2, "colou os dois");
        if (pasted.size() == 2)
        {
            auto pm = dynamic_cast<te::MidiClip*> (pasted[0]);
            auto pw = dynamic_cast<te::WaveAudioClip*> (pasted[1]);
            check (pm != nullptr && pm->getTrack() == synth && near (beatOf (pm), 16.0) && near (lenOf (pm), 4.0), "MIDI colado no tempo 16 com 4 tempos");
            check (pm != nullptr && pm->getSequence().getNumNotes() == 1 && pm->itemID != a->itemID, "clipe colado tem as notas e um id novo");
            check (pw != nullptr && pw->getTrack() == voice && near (beatOf (pw), 20.0), "audio colado 4 tempos depois, na faixa de audio");
            check (pw != nullptr && pw->getSourceFileReference().getFile() == wavFile, "audio colado aponta para o mesmo arquivo");
        }

        // Kinds: an audio clip pasted starting on a MIDI track goes to the next audio track
        auto cbAudio = CO::copy ({ w }, tracks);
        auto onMidi = CO::paste (cbAudio, edit, tracks, iSynth, 32.0);
        check (onMidi.size() == 1 && onMidi[0]->getTrack() == voice, "audio colado numa faixa MIDI vai para a faixa de audio abaixo");
        auto noPlace = CO::paste (cbAudio, edit, tracks, iSynth2, 32.0);
        check (noPlace.isEmpty(), "sem faixa de audio abaixo: nao cola");
        for (auto c : onMidi) c->removeFromParent();

        // Duplicate a group: right after its end
        auto dups = CO::duplicate ({ a, b }, edit, tracks);
        check (dups.size() == 2 && near (beatOf (dups[0]), 12.0) && near (beatOf (dups[1]), 20.0), "duplicar o grupo poe a copia depois do fim (12 e 20)");

        // Moving a group together, between tracks of the same kind only
        auto origins = CO::snapshot ({ a, b }, tracks);
        CO::move (origins, tracks, 2.0, iSynth2 - iSynth);
        check (near (beatOf (a), 2.0) && near (beatOf (b), 10.0) && a->getTrack() == synth2 && b->getTrack() == synth2, "mover o grupo: +2 tempos e para outra faixa de instrumento");
        CO::move (origins, tracks, -5.0, 0);
        check (near (beatOf (a), 0.0) && near (beatOf (b), 8.0) && a->getTrack() == synth, "mover nao passa do comeco e volta a faixa");
        auto mixed = CO::snapshot ({ a, w }, tracks);
        CO::move (mixed, tracks, 0.0, 1);
        check (a->getTrack() == synth && w->getTrack() == voice, "grupo com audio e MIDI nao muda de faixa se algum nao cabe");

        // Delete
        const int before = CO::allClips (tracks).size();
        CO::remove (dups);
        check (CO::allClips (tracks).size() == before - 2, "apagar varios clipes");

        // Session clips are left out
        imp::Session::ensureSlots (edit);
        if (auto sc = imp::Session::createClip (p, *synth, 0))
            check (CO::arrangementOnly ({ sc, a }).size() == 1, "clipe da Session View fica fora da copia do arranjo");

        // Bounce to audio
        {
            juce::String why;
            auto bounced = CO::renderToAudio (p, { a }, &why);
            check (bounced != nullptr, "renderizar em audio: " + (bounced != nullptr ? juce::String ("ok") : why));
            if (bounced != nullptr)
            {
                auto t = dynamic_cast<te::AudioTrack*> (bounced->getTrack());
                auto nowTracks = p.getTracks();
                check (t != nullptr && imp::getTrackKind (*t) == imp::TrackKind::audio && nowTracks.indexOf (t) == nowTracks.indexOf (synth) + 1,
                       "faixa de audio nova logo abaixo da original");
                check (near (beatOf (bounced), 0.0) && bounced->getPosition().getLength().inSeconds() > 0.4, "audio no mesmo lugar do clipe");
                check (a->isMuted() && ! b->isMuted(), "clipe original fica mudo, os outros nao");
                juce::AudioBuffer<float> buf; double rate = 0;
                std::unique_ptr<juce::AudioFormatReader> r (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (bounced->getSourceFileReference().getFile()));
                float peak = 0.0f;
                if (r != nullptr)
                {
                    buf.setSize ((int) r->numChannels, (int) r->lengthInSamples);
                    r->read (&buf, 0, (int) r->lengthInSamples, 0, true, true);
                    peak = buf.getMagnitude (0, buf.getNumSamples());
                    rate = r->sampleRate;
                }
                check (peak > 0.01f && rate > 0, "o audio renderizado tem som (pico " + juce::String (peak, 3) + ")");
            }
            check (CO::renderToAudio (p, { a, w }, &why) == nullptr, "clipes de faixas diferentes: avisa");
        }

        // Notes
        namespace ME = imp::MidiEdit;
        auto m = p.addMidiClip (*synth2, te::BeatPosition::fromBeats (40.0), te::BeatDuration::fromBeats (8.0));
        auto& seq = m->getSequence();
        auto n1 = seq.addNote (60, te::BeatPosition::fromBeats (1.0), te::BeatDuration::fromBeats (1.0), 90, 0, nullptr);
        auto n2 = seq.addNote (64, te::BeatPosition::fromBeats (2.0), te::BeatDuration::fromBeats (0.5), 70, 0, nullptr);
        seq.addNote (72, te::BeatPosition::fromBeats (6.0), te::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
        imp::NoteExpression::drawLine (*m, *n2, imp::NoteExpression::Type::pitch, 0.0, 0.0, 0.5, 1.0, 0.125, nullptr);

        auto area = ME::notesInArea (*m, 0.5, 3.0, 59, 65);
        check (area.size() == 2 && area.contains (n1) && area.contains (n2), "laco no piano roll pega as notas da area");
        check (ME::notesInArea (*m, 0.5, 3.0, 61, 63).isEmpty(), "laco fora das alturas nao pega nada");

        auto ncb = ME::copyNotes ({ n1, n2 });
        check (ncb.notes.size() == 2 && near (ncb.lengthBeats, 1.5), "copiar notas: 2 notas, 1,5 tempo");
        auto newNotes = ME::pasteNotes (*m, ncb, 4.0, nullptr);
        check (newNotes.size() == 2 && seq.getNumNotes() == 5, "colar notas adiciona 2");
        if (newNotes.size() == 2)
        {
            check (near (newNotes[0]->getStartBeat().inBeats(), 4.0) && newNotes[0]->getNoteNumber() == 60 && newNotes[0]->getVelocity() == 90,
                   "primeira nota colada no tempo 4, mesma altura e velocity");
            check (near (newNotes[1]->getStartBeat().inBeats(), 5.0) && newNotes[1]->getNoteNumber() == 64 && near (newNotes[1]->getLengthBeats().inBeats(), 0.5),
                   "segunda nota mantem a distancia e o tamanho");
            check (imp::NoteExpression::hasExpression (*newNotes[1], imp::NoteExpression::Type::pitch), "nota colada leva o MPE junto");
        }
        auto dupNotes = ME::duplicateNotes (*m, { n1, n2 }, nullptr);
        check (dupNotes.size() == 2 && near (dupNotes[0]->getStartBeat().inBeats(), 2.5), "duplicar notas: logo depois da ultima (2,5)");

        wavFile.deleteFile();
    }

    void testRecordingSetup (te::Engine& engine)
    {
        std::cout << "Gravacao: entrada por faixa, varias faixas, monitorar, contagem" << std::endl;
        auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("imp-gravacao");
        tmp.deleteRecursively();
        tmp.createDirectory();
        auto projFile = tmp.getChildFile ("gravacao.impdaw");
        {
            imp::Project p (engine);
            p.createNew (false);
            p.setCountInBars (1);
            check (p.getCountInBars() == 1 && p.getEdit().getNumCountInBeats() == 4, "contagem de 1 compasso = 4 tempos em 4/4");
            p.setCountInBars (2);
            check (p.getCountInBars() == 2, "contagem de 2 compassos");

            auto a = p.addAudioTrack ("Voz");
            auto b = p.addAudioTrack ("Violao");
            check (p.getTrackMonitor (*a) == imp::Project::Monitor::automatic, "monitorar: automatico por padrao");
            p.setTrackMonitor (*b, imp::Project::Monitor::on);
            check (p.getTrackMonitor (*b) == imp::Project::Monitor::on, "monitorar sempre fica guardado");

            const auto inputs = p.getAudioInputNames();
            std::cout << "  entradas: " << inputs.joinIntoString (" | ") << std::endl;
            if (engine.getDeviceManager().deviceManager.getCurrentAudioDevice() != nullptr && inputs.size() >= 3)
            {
                int mono = 0, stereo = 0;
                for (auto& n : inputs) (n.contains ("+") ? stereo : mono)++;
                check (mono >= 2 && stereo >= 1, "cada canal sozinho e em pares estereo (" + juce::String (mono) + " mono, " + juce::String (stereo) + " estereo)");

                p.setTrackArmed (*a, true);
                p.setTrackArmed (*b, true);
                const auto inA = p.getTrackInput (*a), inB = p.getTrackInput (*b);
                check (p.isTrackArmed (*a) && p.isTrackArmed (*b) && p.getArmedTracks().size() == 2, "duas faixas armadas ao mesmo tempo");
                check (inA.isNotEmpty() && inB.isNotEmpty() && inA != inB && ! inA.contains ("+") && ! inB.contains ("+"),
                       "cada faixa pegou uma entrada mono diferente (" + inA + ", " + inB + ")");

                p.setTrackInput (*b, inputs[inputs.size() - 1]);
                check (p.getTrackInput (*b) == inputs[inputs.size() - 1] && p.isTrackArmed (*b), "trocar a entrada mantem a faixa armada");
                check (p.getTrackInput (*a) == inA, "a outra faixa continua com a entrada dela");

                // Recording both for real
                p.setCountInBars (0);
                p.setMetronome (false);
                auto& transport = p.getEdit().getTransport();
                auto wait = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
                transport.setPosition (te::TimePosition());
                wait (300);
                transport.record (false, true);
                wait (2000);
                transport.stop (false, false);
                wait (1500);
                check (a->getClips().size() == 1 && b->getClips().size() == 1, "as duas faixas gravaram ao mesmo tempo ("
                       + juce::String (a->getClips().size()) + ", " + juce::String (b->getClips().size()) + ")");
                if (a->getClips().size() == 1 && b->getClips().size() == 1)
                    check (a->getClips()[0]->getPosition().getLength().inSeconds() > 1.0
                           && dynamic_cast<te::WaveAudioClip*> (b->getClips()[0]) != nullptr, "gravacoes com o tamanho certo");
                p.setTrackArmed (*a, false);
                check (! p.isTrackArmed (*a) && p.isTrackArmed (*b), "desarmar uma nao desarma a outra");
                p.setTrackArmed (*b, false);
                p.setCountInBars (1);
            }
            else
            {
                std::cout << "  (sem interface de audio: gravacao em varias faixas nao testada)" << std::endl;
                p.setTrackInput (*a, "Entrada que nao existe");
            }
            check (p.saveAs (projFile).wasOk(), "salvar projeto com entradas");
        }
        {
            imp::Project q (engine);
            check (q.load (projFile).wasOk(), "abrir de novo");
            check (q.getCountInBars() >= 1, "a contagem continua escolhida (vale para o app)");
            q.setCountInBars (0);
            check (q.getCountInBars() == 0, "sem contagem");
            te::AudioTrack* violao = nullptr;
            for (auto t : q.getTracks()) if (t->getName() == "Violao") violao = t;
            check (violao != nullptr && q.getTrackMonitor (*violao) == imp::Project::Monitor::on, "o modo de monitorar fica salvo");
            if (violao != nullptr && ! q.getAudioInputNames().isEmpty())
                check (q.getTrackInput (*violao) == q.getAudioInputNames()[q.getAudioInputNames().size() - 1], "a entrada escolhida volta ao abrir");
        }
        tmp.deleteRecursively();
    }

    void testCollectFiles (te::Engine& engine)
    {
        std::cout << "Salvar com todos os sons" << std::endl;
        namespace PF = imp::ProjectFiles;
        auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("imp-juntar");
        root.deleteRecursively();
        auto outside = root.getChildFile ("Downloads");
        auto projDir = root.getChildFile ("Projeto");
        auto moved = root.getChildFile ("Outro computador");
        outside.createDirectory(); projDir.createDirectory(); moved.createDirectory();

        auto loop = outside.getChildFile ("loop.wav"), hit = outside.getChildFile ("som.wav");
        writeWav (loop, 1.0, [] (double t) { return (float) (0.3 * std::sin (juce::MathConstants<double>::twoPi * 330.0 * t)); });
        writeWav (hit, 0.5, [] (double t) { return (float) (0.5 * std::sin (juce::MathConstants<double>::twoPi * 440.0 * t)); });
        auto projFile = projDir.getChildFile ("musica.impdaw");
        {
            imp::Project p (engine);
            p.createNew (false);
            auto voice = p.addAudioTrack ("Loop");
            auto c1 = p.importAudio (*voice, loop, te::TimePosition());
            auto c2 = p.importAudio (*voice, loop, te::TimePosition::fromSeconds (2.0));
            auto smp = p.addSamplerTrack (hit, 60, "Sampler");
            check (c1 != nullptr && c2 != nullptr && smp != nullptr, "dois clipes do mesmo arquivo e um sampler, de fora");
            check (p.saveAs (projFile).wasOk(), "salvar");

            auto refs = PF::findReferences (p);
            int outsideCount = 0;
            for (auto& r : refs) if (! r.inProject && ! r.generated) ++outsideCount;
            check (outsideCount == 2, "acha os 2 arquivos de fora (" + juce::String (outsideCount) + ")");

            PF::Report report;
            check (PF::collectAndSave (p, report).wasOk(), "juntar e salvar");
            check (report.copied == 2 && report.missing.isEmpty(), "copiou 2 arquivos (um so para os dois clipes): " + juce::String (report.copied));
            for (auto& r : PF::findReferences (p))
                if (! r.generated)
                    check (r.inProject && r.exists, "agora dentro da pasta do projeto: " + r.file.getFullPathName());

            PF::Report again;
            check (PF::collectAndSave (p, again).wasOk() && again.copied == 0, "juntar de novo nao copia nada");
        }

        // The folder goes to another computer; the originals are gone
        projFile.copyFileTo (moved.getChildFile (projFile.getFileName()));
        projDir.getChildFile (juce::String::fromUTF8 ("musica - áudio")).copyDirectoryTo (moved.getChildFile (juce::String::fromUTF8 ("musica - áudio")));
        outside.deleteRecursively();
        projDir.deleteRecursively();
        {
            imp::Project q (engine);
            check (q.load (moved.getChildFile ("musica.impdaw")).wasOk(), "abrir na pasta nova");
            int clipsOk = 0;
            te::AudioTrack* sampTrack = nullptr;
            for (auto t : q.getTracks())
            {
                for (auto c : t->getClips())
                    if (auto w = dynamic_cast<te::WaveAudioClip*> (c); w != nullptr && w->getSourceFileReference().getFile().existsAsFile())
                        ++clipsOk;
                if (t->getName() == "Sampler") sampTrack = t;
            }
            check (clipsOk == 2, "os clipes acham o audio na pasta nova (" + juce::String (clipsOk) + ")");
            auto sampler = sampTrack != nullptr ? imp::Project::getSampler (*sampTrack) : nullptr;
            check (sampler != nullptr && sampler->hasSound(), "o sampler acha o som na pasta nova");
        }
        root.deleteRecursively();
    }

    void testPluginGuard()
    {
        std::cout << "Plugins que derrubam o Imp" << std::endl;
        namespace PG = imp::PluginGuard;
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("imp-plugin-guard");
        dir.deleteRecursively();
        const auto oldFolder = PG::getFolder();
        PG::setFolder (dir);

        check (PG::shouldLoad ("VST3-Bom-1", "Bom"), "plugin normal carrega");
        PG::markLoaded ("VST3-Bom-1");
        check (PG::takeCrashedWhileLoading().isEmpty(), "carregou e saiu da lista: nada travou");

        PG::markLoading ({ "VST3-Ruim-2", "Ruim" });   // ...and Imp dies here
        auto crashed = PG::takeCrashedWhileLoading();
        check (crashed.size() == 1 && crashed[0].name == "Ruim", "na proxima abertura, sabe qual plugin derrubou o Imp");
        check (PG::isBlocked ("VST3-Ruim-2") && ! PG::shouldLoad ("VST3-Ruim-2", "Ruim"), "esse plugin fica desligado");
        check (PG::takeCrashedWhileLoading().isEmpty(), "o aviso aparece uma vez so");
        PG::unblock ("VST3-Ruim-2");
        check (! PG::isBlocked ("VST3-Ruim-2") && PG::getBlocked().isEmpty(), "ligar de novo tira da lista");
        PG::markLoaded ("VST3-Ruim-2");

        PG::setSafeMode (true);
        check (! PG::shouldLoad ("VST3-Bom-1", "Bom"), "modo seguro: nenhum plugin de terceiros carrega");
        PG::setSafeMode (false);
        check (PG::shouldLoad ("VST3-Bom-1", "Bom"), "fora do modo seguro carrega de novo");
        PG::markLoaded ("VST3-Bom-1");

        PG::setFolder (oldFolder);
        dir.deleteRecursively();
    }

    void runTests (te::Engine& engine)
    {
        auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("imp_tests");
        tmp.deleteRecursively();
        tmp.createDirectory();

        std::cout << "Kit de bateria" << std::endl;
        {
            auto sounds = imp::DrumKit::getOrCreate (tmp.getChildFile ("kit"));
            check (sounds.size() == 8, "8 sons no kit");
            for (auto& s : sounds)
                check (s.file.getSize() > 1000, "arquivo do kit nao vazio: " + s.name);
        }

        std::cout << "Projeto de demonstracao" << std::endl;
        imp::Project project (engine);
        project.createNew (true);
        auto tracks = project.getTracks();
        check (tracks.size() == 3, "3 faixas no demo (bateria, synth, retorno)");
        check (tracks.size() == 3 && imp::getTrackKind (*tracks[2]) == imp::TrackKind::returnBus, "faixa 3 e retorno");
        check (imp::getTrackKind (*tracks[0]) == imp::TrackKind::drums, "faixa 1 e bateria");
        check (imp::getTrackKind (*tracks[1]) == imp::TrackKind::instrument, "faixa 2 e instrumento");
        check (tracks[0]->pluginList.findFirstPluginOfType<te::SamplerPlugin>() != nullptr, "bateria tem sampler");
        check (tracks[1]->pluginList.findFirstPluginOfType<te::FourOscPlugin>() != nullptr, "synth tem 4OSC");

        auto step = dynamic_cast<te::StepClip*> (tracks[0]->getClips().getFirst());
        check (step != nullptr, "bateria tem step clip");
        if (step != nullptr)
        {
            check (step->getPattern (0).getNumNotes() == 16, "padrao de 16 passos");
            check (step->getPattern (0).getNote (0, 0), "bumbo no passo 1");
        }

        auto midi = dynamic_cast<te::MidiClip*> (tracks[1]->getClips().getFirst());
        check (midi != nullptr && midi->getSequence().getNumNotes() == 12, "12 notas no clipe MIDI");
        check (juce::approximatelyEqual (project.getBpm(), 120.0), "BPM 120");
        check (std::abs (project.getSongLength().inSeconds() - 8.0) < 0.01, "musica de 4 compassos = 8 s");

        std::cout << "Exportar WAV" << std::endl;
        {
            auto out = tmp.getChildFile ("demo.wav");
            auto res = project.exportWav (out);
            check (res.wasOk(), "export ok: " + res.getErrorMessage());
            auto stats = analyse (engine, out);
            check (stats.seconds >= 7.9, "export tem ~8 s ou mais (" + juce::String (stats.seconds) + ")");
            check (stats.rms > 0.01f, "export nao esta em silencio (rms " + juce::String (stats.rms) + ")");
            check (stats.peak <= 1.0f, "export sem clipping (pico " + juce::String (stats.peak) + ")");

            // The drums alone must make sound across the whole loop (step clip loops its 1-bar pattern)
            tracks[1]->setMute (true);
            auto drumsOnly = tmp.getChildFile ("drums.wav");
            check (project.exportWav (drumsOnly).wasOk(), "export bateria ok");
            check (analyse (engine, drumsOnly, 6.0, 7.9).rms > 0.005f, "bateria toca no compasso 4");
            tracks[1]->setMute (false);

            tracks[0]->setMute (true);
            auto synthOnly = tmp.getChildFile ("synth.wav");
            check (project.exportWav (synthOnly).wasOk(), "export synth ok");
            check (analyse (engine, synthOnly, 0.0, 7.0).rms > 0.005f, "synth faz som");

            // Return track: the reverb send leaves a tail after the last chord
            check (std::abs (project.getSendDb (*tracks[1], 0) + 12.0f) < 0.1f, "envio do synth para o reverb em -12 dB");
            check (project.getSendDb (*tracks[0], 0) <= imp::Project::sendOffDb, "bateria sem envio");
            project.setSendDb (*tracks[1], 0, 0.0f);
            project.exportWav (synthOnly);
            const auto wetTail = analyse (engine, synthOnly, 8.2, 9.9).rms;
            project.setSendDb (*tracks[1], 0, imp::Project::sendOffDb);
            project.exportWav (synthOnly);
            const auto dryTail = analyse (engine, synthOnly, 8.2, 9.9).rms;
            check (wetTail > dryTail * 2.0f, "reverb do retorno soa (cauda " + juce::String (wetTail, 4) + " vs " + juce::String (dryTail, 4) + ")");
            project.setSendDb (*tracks[1], 0, -12.0f);
            tracks[0]->setMute (false);

            // A second return gets bus B and sends on every track
            auto delay = project.addReturnTrack (te::DelayPlugin::xmlTypeName, "Delay");
            check (delay != nullptr && project.getReturnBus (*delay) == 1, "segundo retorno no bus B");
            check (project.getSend (*tracks[0], 1) != nullptr && project.getSend (*tracks[1], 1) != nullptr, "faixas ganham envio para o novo retorno");
            check (project.getUserPlugins (*tracks[1]).size() == 1, "envios nao aparecem como plugins");
            if (delay != nullptr) project.deleteTrack (*delay);
            check (project.getSend (*tracks[0], 1) == nullptr, "apagar retorno remove os envios");
            tracks = project.getTracks();
        }

        std::cout << "Exportar: formatos, stems e MIDI" << std::endl;
        {
            namespace ex = imp::Export;
            auto formats = ex::getAvailableFormats (engine);
            check (formats.contains (ex::Format::flac) && formats.contains (ex::Format::ogg) && formats.contains (ex::Format::midi), "FLAC, OGG e MIDI disponiveis");

            for (auto fmt : { ex::Format::flac, ex::Format::ogg, ex::Format::mp3 })
            {
                if (! formats.contains (fmt))
                {
                    std::cout << "  (" << ex::getFileExtension (fmt) << " indisponivel neste computador)" << std::endl;
                    continue;
                }
                ex::Settings s;
                s.format = fmt;
                juce::Array<juce::File> written;
                auto r = ex::render (project, tmp.getChildFile ("mix.xyz"), s, &written);
                check (r.wasOk(), "exportar " + ex::getFileExtension (fmt) + ": " + r.getErrorMessage());
                check (written.size() == 1 && written[0].hasFileExtension (ex::getFileExtension (fmt)), "extensao " + ex::getFileExtension (fmt));
                auto st = written.isEmpty() ? AudioStats() : analyse (engine, written[0]);
                check (st.seconds >= 7.9 && st.rms > 0.01f, ex::getFileExtension (fmt) + " tem som (" + juce::String (st.seconds, 2) + " s, rms " + juce::String (st.rms, 4) + ")");
            }

            {
                ex::Settings s;
                s.normalise = true;
                juce::Array<juce::File> written;
                check (ex::render (project, tmp.getChildFile ("normal.wav"), s, &written).wasOk(), "exportar normalizado");
                auto peak = written.isEmpty() ? 0.0f : analyse (engine, written[0]).peak;
                check (std::abs (juce::Decibels::gainToDecibels (peak) + 0.3f) < 0.1f, "normalizado a -0.3 dB (pico " + juce::String (juce::Decibels::gainToDecibels (peak), 2) + " dB)");
            }

            // Stems: one file per track plus the reverb return
            {
                auto stemTracks = ex::getStemTracks (project);
                check (stemTracks.size() == 3, "3 stems no demo (bateria, synth, reverb): " + juce::String (stemTracks.size()));

                ex::Settings s;
                s.stems = true;
                auto dir = tmp.getChildFile ("stems");
                juce::Array<juce::File> written;
                auto r = ex::render (project, dir, s, &written);
                check (r.wasOk(), "exportar stems: " + r.getErrorMessage());
                check (written.size() == 3, "3 arquivos de stem");
                check (dir.getChildFile ("01 Bateria.wav").existsAsFile(), "stem 01 Bateria.wav");
                check (! tracks[0]->isMuted (false) && ! tracks[1]->isMuted (false) && ! tracks[2]->isMuted (false), "mutes restaurados depois dos stems");

                if (written.size() == 3)
                {
                    auto drums = analyse (engine, written[0], 0.0, 7.9);
                    auto synth = analyse (engine, written[1], 0.0, 7.0);
                    auto synthTail = analyse (engine, written[1], 8.4, 9.9);
                    auto reverb = analyse (engine, written[2], 0.0, 9.9);
                    check (drums.rms > 0.01f, "stem da bateria tem som");
                    check (synth.rms > 0.005f, "stem do synth tem som");
                    check (reverb.rms > 0.0005f, "stem do reverb tem som (rms " + juce::String (reverb.rms, 5) + ")");
                    check (reverb.rms < synth.rms, "stem do reverb so tem o efeito (rms " + juce::String (reverb.rms, 5) + " vs synth " + juce::String (synth.rms, 5) + ")");
                    // the synth stem is dry: about the same with or without its reverb send
                    // (the oscillators' free phases make every render a little different)
                    project.setSendDb (*tracks[1], 0, imp::Project::sendOffDb);
                    juce::Array<juce::File> dry;
                    ex::render (project, tmp.getChildFile ("stems-seco"), s, &dry);
                    project.setSendDb (*tracks[1], 0, -12.0f);
                    check (dry.size() == 2, "sem envio, sem stem do reverb");
                    auto dryTail = dry.size() == 2 ? analyse (engine, dry[1], 8.4, 9.9).rms : -1.0f;
                    check (synthTail.rms < dryTail * 1.3f, "stem do synth e seco (cauda " + juce::String (synthTail.rms, 5) + " vs " + juce::String (dryTail, 5) + ")");
                    check (analyse (engine, written[2], 8.4, 9.9).rms > 0.0005f, "stem do reverb tem a cauda");
                }

                // A muted track is left out
                tracks[0]->setMute (true);
                check (ex::getStemTracks (project).size() == 2, "faixa muda nao vira stem");
                tracks[0]->setMute (false);

                // Without any send the return has nothing to export
                project.setSendDb (*tracks[1], 0, imp::Project::sendOffDb);
                check (ex::getStemTracks (project).size() == 2, "retorno sem envio nao vira stem");
                project.setSendDb (*tracks[1], 0, -12.0f);
            }

            // MIDI: one MIDI track per instrument/drum track
            {
                ex::Settings s;
                s.format = ex::Format::midi;
                juce::Array<juce::File> written;
                auto r = ex::render (project, tmp.getChildFile ("notas"), s, &written);
                check (r.wasOk(), "exportar MIDI: " + r.getErrorMessage());
                check (written.size() == 1 && written[0].hasFileExtension (".mid"), "arquivo .mid");

                juce::MidiFile mf;
                if (written.size() == 1)
                {
                    juce::FileInputStream in (written[0]);
                    mf.readFrom (in);
                }
                check (mf.getNumTracks() == 3, "MIDI com faixa de tempo + 2 faixas: " + juce::String (mf.getNumTracks()));

                if (mf.getNumTracks() == 3)
                {
                    auto countNotes = [] (const juce::MidiMessageSequence& seq, int& channel, juce::String& name, double& first)
                    {
                        int n = 0; first = -1;
                        for (auto e : seq)
                        {
                            if (e->message.isNoteOn()) { ++n; channel = e->message.getChannel(); if (first < 0) first = e->message.getTimeStamp(); }
                            if (e->message.isTrackNameEvent()) name = e->message.getTextFromTextMetaEvent();
                        }
                        return n;
                    };
                    int drumCh = 0, synthCh = 0; juce::String drumName, synthName; double drumFirst, synthFirst;
                    auto drumNotes = countNotes (*mf.getTrack (1), drumCh, drumName, drumFirst);
                    auto synthNotes = countNotes (*mf.getTrack (2), synthCh, synthName, synthFirst);
                    check (drumName == "Bateria" && synthName == tracks[1]->getName(), "nomes das faixas MIDI (" + drumName + ", " + synthName + ")");
                    check (drumNotes > 16 && drumCh == 10, "bateria no canal 10 (" + juce::String (drumNotes) + " notas, canal " + juce::String (drumCh) + ")");
                    check (synthNotes == 12 && synthCh == 1, "12 notas do synth no canal 1 (" + juce::String (synthNotes) + ", canal " + juce::String (synthCh) + ")");
                    check (std::abs (drumFirst) < 1.0, "primeira batida no tick 0 (" + juce::String (drumFirst) + ")");
                    check (mf.getTimeFormat() == 960, "960 ticks por seminima");

                    juce::MidiMessageSequence tempo;
                    mf.findAllTempoEvents (tempo);
                    check (tempo.getNumEvents() >= 1 && std::abs (tempo.getEventPointer (0)->message.getTempoSecondsPerQuarterNote() - 0.5) < 1e-6, "tempo 120 BPM no MIDI");
                }
            }
        }

        std::cout << "Sidechain e limiter" << std::endl;
        {
            imp::Project p (engine);
            p.createNew (false);
            p.setBpm (120.0);
            check (p.getMasterLimiter() != nullptr && p.getMasterLimiter()->isEnabled(), "projeto novo tem limiter ligado no master");

            // A loud sine (0 dBFS, +6 dB on the fader) and a click at 1.0 s
            auto loud = tmp.getChildFile ("alto.wav");
            writeWav (loud, 3.0, [] (double t) { return std::abs (t - 1.0) < 0.0002 ? 1.0f : (float) (0.9 * std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * t)); });
            auto a = p.addAudioTrack ("Alto");
            auto clip = p.importAudio (*a, loud, te::TimePosition());
            check (clip != nullptr, "importar o seno alto");
            a->getVolumePlugin()->setVolumeDb (6.0f);

            auto out = tmp.getChildFile ("limitado.wav");
            check (p.exportWav (out).wasOk(), "exportar com limiter");
            auto limited = analyse (engine, out);
            check (limited.peak <= juce::Decibels::decibelsToGain (-0.3f) + 0.002f, "limiter segura o pico em -0,3 dB (" + juce::String (juce::Decibels::gainToDecibels (limited.peak), 2) + " dB)");
            check (limited.rms > 0.3f, "som continua alto (rms " + juce::String (limited.rms, 3) + ")");

            p.setMasterLimiterEnabled (false);
            check (p.exportWav (out).wasOk(), "exportar sem limiter");
            check (analyse (engine, out).peak > 0.99f, "sem limiter o pico bate em 0 dB");
            p.setMasterLimiterEnabled (true);

            if (auto lim = dynamic_cast<imp::LimiterPlugin*> (p.getMasterLimiter()))
                check (juce::approximatelyEqual (lim->ceilingParam->getCurrentValue(), -0.3f), "teto padrao -0,3 dB");

            // The look-ahead delay is compensated: a lone click stays at 1.0 s
            p.deleteTrack (*a);
            auto clickFile = tmp.getChildFile ("clique.wav");
            writeWav (clickFile, 2.0, [] (double t) { return std::abs (t - 1.0) < 0.00002 ? 0.5f : 0.0f; });
            auto c = p.addAudioTrack ("Clique");
            p.importAudio (*c, clickFile, te::TimePosition());
            check (p.exportWav (out).wasOk(), "exportar clique");
            {
                std::unique_ptr<juce::AudioFormatReader> r (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (out));
                double clickAt = -1;
                if (r != nullptr)
                {
                    juce::AudioBuffer<float> buf ((int) r->numChannels, (int) r->lengthInSamples);
                    r->read (&buf, 0, buf.getNumSamples(), 0, true, true);
                    float best = 0;
                    for (int i = 0; i < buf.getNumSamples(); ++i)
                        if (std::abs (buf.getSample (0, i)) > best) { best = std::abs (buf.getSample (0, i)); clickAt = i / r->sampleRate; }
                }
                check (std::abs (clickAt - 1.0) < 0.0005, "atraso do limiter compensado (clique em " + juce::String (clickAt, 4) + " s)");
            }
            p.deleteTrack (*c);

            // Sidechain: bursts on "Bumbo" duck a steady tone on "Baixo"
            auto tone = tmp.getChildFile ("tom.wav");
            writeWav (tone, 4.0, [] (double t) { return (float) (0.3 * std::sin (2.0 * juce::MathConstants<double>::pi * 110.0 * t)); });
            auto bursts = tmp.getChildFile ("bumbo.wav");
            juce::Random rnd (1);
            writeWav (bursts, 4.0, [&rnd] (double t) { return std::fmod (t, 0.5) < 0.1 ? rnd.nextFloat() * 1.6f - 0.8f : 0.0f; });

            auto bass = p.addAudioTrack ("Baixo");
            auto kick = p.addAudioTrack ("Bumbo");
            p.importAudio (*bass, tone, te::TimePosition());
            p.importAudio (*kick, bursts, te::TimePosition());

            auto comp = p.addSidechainCompressor (*bass, *kick);
            check (comp != nullptr && p.getSidechainSource (*comp) == kick, "compressor com sidechain do bumbo");

            auto duckRatio = [&] (const juce::String& name)
            {
                imp::Export::Settings st;
                st.stems = true;
                juce::Array<juce::File> files;
                imp::Export::render (p, tmp.getChildFile (name), st, &files);
                if (files.isEmpty()) return -1.0f;
                float during = 0, between = 0;
                for (int k = 1; k < 6; ++k)
                {
                    during += analyse (engine, files[0], k * 0.5 + 0.02, k * 0.5 + 0.09).rms;
                    between += analyse (engine, files[0], k * 0.5 + 0.38, k * 0.5 + 0.48).rms;
                }
                return between > 0 ? during / between : -1.0f;
            };

            const float ducked = duckRatio ("sc1");
            check (ducked > 0 && ducked < 0.6f, "bumbo abaixa o baixo (" + juce::String (ducked, 3) + ")");

            if (comp != nullptr) p.setSidechainSource (*comp, nullptr);
            const float plain = duckRatio ("sc2");
            check (plain > 0.9f, "sem sidechain o baixo fica constante (" + juce::String (plain, 3) + ")");
            check (comp != nullptr && p.getSidechainSource (*comp) == nullptr, "sidechain desligado");
            if (comp != nullptr) p.setSidechainSource (*comp, kick);

            // Survives save and load
            auto f = tmp.getChildFile ("sidechain");
            check (p.saveAs (f).wasOk(), "salvar com sidechain");
            imp::Project loaded (engine);
            check (loaded.load (p.getFile()).wasOk(), "abrir com sidechain");
            auto lt = loaded.getTracks();
            te::Plugin* lcomp = nullptr;
            if (lt.size() == 2)
                for (auto pl : loaded.getUserPlugins (*lt[0]))
                    if (dynamic_cast<te::CompressorPlugin*> (pl)) lcomp = pl;
            check (lcomp != nullptr && lt.size() == 2 && loaded.getSidechainSource (*lcomp) == lt[1], "sidechain preservado");
            check (loaded.getMasterLimiter() != nullptr && loaded.getMasterLimiter()->isEnabled(), "limiter preservado");
        }

        std::cout << "Sampler de instrumento" << std::endl;
        {
            imp::Project p (engine);
            p.createNew (false);
            p.setBpm (120.0);
            p.setMasterLimiterEnabled (false);
            auto& um = p.getUndoManager();

            auto a4 = tmp.getChildFile ("la440.wav");
            writeWav (a4, 1.0, [] (double t) { return (float) (0.5 * std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * t)); });

            auto t = p.addSamplerTrack (a4, 69);
            auto sampler = t != nullptr ? imp::Project::getSampler (*t) : nullptr;
            check (sampler != nullptr && sampler->hasSound(), "faixa de sampler com o som carregado");
            check (t != nullptr && t->getName() == "la440", "faixa leva o nome do som");
            check (t != nullptr && imp::isMidiTrack (*t), "sampler toca pelo teclado (faixa MIDI)");

            // A4 at beat 0, A5 at beat 2 (1.0 s), E5 at beat 4 (2.0 s)
            auto clip = t != nullptr ? p.addMidiClip (*t, te::BeatPosition(), te::BeatDuration::fromBeats (8.0)) : nullptr;
            if (clip != nullptr)
            {
                clip->getSequence().addNote (69, te::BeatPosition::fromBeats (0.0), te::BeatDuration::fromBeats (1.0), 100, 0, &um);
                clip->getSequence().addNote (81, te::BeatPosition::fromBeats (2.0), te::BeatDuration::fromBeats (1.0), 100, 0, &um);
                clip->getSequence().addNote (76, te::BeatPosition::fromBeats (4.0), te::BeatDuration::fromBeats (1.0), 100, 0, &um);
            }

            auto out = tmp.getChildFile ("sampler.wav");
            check (p.exportWav (out).wasOk(), "exportar sampler");
            const auto f1 = zeroCrossingHz (engine, out, 0.1, 0.4);
            const auto f2 = zeroCrossingHz (engine, out, 1.1, 1.4);
            const auto f3 = zeroCrossingHz (engine, out, 2.1, 2.4);
            check (std::abs (f1 - 440.0) < 5.0, "nota raiz toca na altura original (" + juce::String (f1, 1) + " Hz)");
            check (std::abs (f2 - 880.0) < 8.0, "uma oitava acima dobra (" + juce::String (f2, 1) + " Hz)");
            check (std::abs (f3 - 659.3) < 7.0, "quinta acima (" + juce::String (f3, 1) + " Hz)");
            check (analyse (engine, out, 0.7, 0.95).rms < 0.01f, "solta a tecla e o som para (release curto)");

            // Release: a long one keeps sounding after the key goes up
            sampler->releaseParam->setParameter (800.0f, juce::sendNotification);
            p.exportWav (out);
            check (analyse (engine, out, 0.55, 0.7).rms > 0.02f, "release longo continua soando");
            sampler->releaseParam->setParameter (150.0f, juce::sendNotification);

            // Loop: a 0.2 s sound held for 0.5 s only keeps going when looped
            auto shortSound = tmp.getChildFile ("curto.wav");
            writeWav (shortSound, 0.2, [] (double t) { return (float) (0.5 * std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * t)); });
            sampler->loadSound (shortSound, 69);
            p.exportWav (out);
            check (analyse (engine, out, 0.3, 0.45).rms < 0.005f, "sem loop o som curto acaba");
            sampler->loopOn = true;
            p.exportWav (out);
            check (analyse (engine, out, 0.3, 0.45).rms > 0.1f, "com loop o som curto continua");
            sampler->loopOn = false;
            sampler->loadSound (a4, 69);

            // 808: mono with glide, the second (overlapping) note slides instead of restarting
            auto bass = p.add808Track();
            auto s808 = bass != nullptr ? imp::Project::getSampler (*bass) : nullptr;
            check (s808 != nullptr && s808->hasSound() && s808->voiceMode.get() == (int) imp::SamplerInstrument::VoiceMode::mono, "faixa 808 mono com som");
            t->setMute (true);
            if (auto c808 = bass != nullptr ? p.addMidiClip (*bass, te::BeatPosition(), te::BeatDuration::fromBeats (8.0)) : nullptr)
            {
                c808->getSequence().addNote (36, te::BeatPosition::fromBeats (0.0), te::BeatDuration::fromBeats (2.5), 110, 0, &um);   // C2 (65.4 Hz)
                c808->getSequence().addNote (43, te::BeatPosition::fromBeats (2.0), te::BeatDuration::fromBeats (2.0), 110, 0, &um);   // G2 (98 Hz)
            }
            auto out808 = tmp.getChildFile ("808.wav");
            check (p.exportWav (out808).wasOk(), "exportar 808");
            const auto low = zeroCrossingHz (engine, out808, 0.3, 0.9);
            const auto high = zeroCrossingHz (engine, out808, 1.4, 1.9);
            check (std::abs (low - 65.4) < 3.0, "808 em C2 (" + juce::String (low, 1) + " Hz)");
            check (std::abs (high - 98.0) < 4.0, "glide leva a G2 (" + juce::String (high, 1) + " Hz)");
            check (analyse (engine, out808, 1.0, 1.05).rms > 0.05f, "legato: o som nao recomeca do zero na troca");

            // Survives save and load
            auto f = tmp.getChildFile ("sampler-projeto");
            check (p.saveAs (f).wasOk(), "salvar com sampler");
            imp::Project loaded (engine);
            check (loaded.load (p.getFile()).wasOk(), "abrir com sampler");
            auto lt = loaded.getTracks();
            auto ls = lt.size() == 2 ? imp::Project::getSampler (*lt[0]) : nullptr;
            check (ls != nullptr && ls->hasSound() && ls->rootNote.get() == 69 && ls->getSoundFile() == a4, "som e nota raiz preservados");
            auto l808 = lt.size() == 2 ? imp::Project::getSampler (*lt[1]) : nullptr;
            check (l808 != nullptr && l808->voiceMode.get() == 1 && std::abs (l808->glideParam->getCurrentValue() - 60.0f) < 0.5f, "modo mono e glide preservados");
        }

        std::cout << "MIDI learn" << std::endl;
        {
            imp::Project p (engine);
            p.createNew (true);
            auto tracks = p.getTracks();
            auto synth = tracks[1]->pluginList.findFirstPluginOfType<te::FourOscPlugin>();
            auto& learn = p.getMidiLearn();
            auto cutoff = synth != nullptr ? synth->filterFreq.get() : nullptr;
            auto volume = tracks[0]->getVolumePlugin()->volParam;
            check (cutoff != nullptr, "parametro de filtro do synth");

            if (cutoff != nullptr)
            {
                learn.startLearning (*cutoff);
                check (learn.getLearningParameter() == cutoff, "aprendendo o filtro");
                learn.handleMidi (juce::MidiMessage::controllerEvent (1, 21, 64));
                int ch = 0, cc = 0;
                check (learn.getLearningParameter() == nullptr && learn.getMapping (*cutoff, ch, cc) && ch == 1 && cc == 21, "CC 21 mapeado no filtro");
                check (std::abs (cutoff->getCurrentNormalisedValue() - 64.0f / 127.0f) < 0.01f, "valor do knob vai para o filtro");
                learn.handleMidi (juce::MidiMessage::controllerEvent (1, 21, 127));
                check (std::abs (cutoff->getCurrentNormalisedValue() - 1.0f) < 0.001f, "knob no maximo");
                const float before = cutoff->getCurrentNormalisedValue();
                learn.handleMidi (juce::MidiMessage::controllerEvent (2, 21, 0));
                learn.handleMidi (juce::MidiMessage::controllerEvent (1, 22, 0));
                check (juce::approximatelyEqual (cutoff->getCurrentNormalisedValue(), before), "outro canal ou CC nao mexe");
            }

            learn.startLearning (*volume);
            learn.handleMidi (juce::MidiMessage::controllerEvent (1, 7, 0));
            check (tracks[0]->getVolumePlugin()->getVolumeDb() < -60.0f, "fader do controlador abaixa o volume da bateria");
            check (learn.getNumMappings() == 2, "2 mapeamentos");

            // The same controller learnt again moves to the new parameter
            learn.startLearning (*volume);
            learn.handleMidi (juce::MidiMessage::controllerEvent (1, 21, 100));
            check (learn.getNumMappings() == 1, "um CC controla um parametro so");

            auto f = tmp.getChildFile ("midilearn");
            check (p.saveAs (f).wasOk(), "salvar com MIDI learn");
            imp::Project loaded (engine);
            check (loaded.load (p.getFile()).wasOk(), "abrir com MIDI learn");
            auto lv = loaded.getTracks()[0]->getVolumePlugin();
            loaded.getMidiLearn().handleMidi (juce::MidiMessage::controllerEvent (1, 21, 127));
            check (lv->getVolumeDb() > 5.0f, "mapeamento preservado ao abrir (" + juce::String (lv->getVolumeDb(), 1) + " dB)");
            loaded.getMidiLearn().removeMapping (*lv->volParam);
            loaded.getMidiLearn().handleMidi (juce::MidiMessage::controllerEvent (1, 21, 0));
            check (lv->getVolumeDb() > 5.0f && loaded.getMidiLearn().getNumMappings() == 0, "remover mapeamento");
        }

        std::cout << "Grupos de faixas" << std::endl;
        {
            imp::Project p (engine);
            p.createNew (false);
            p.setMasterLimiterEnabled (false);
            auto sine = [&] (const juce::String& name, double hz)
            {
                auto f = tmp.getChildFile (name + ".wav");
                writeWav (f, 2.0, [hz] (double t) { return (float) (0.25 * std::sin (2.0 * juce::MathConstants<double>::pi * hz * t)); });
                auto t = p.addAudioTrack (name);
                p.importAudio (*t, f, te::TimePosition());
                return t;
            };
            auto a = sine ("Kick", 110.0), b = sine ("Caixa", 330.0), c = sine ("Baixo", 55.0);
            auto out = tmp.getChildFile ("grupo.wav");
            auto rmsNow = [&]
            {
                out.deleteFile();
                check (p.exportWav (out).wasOk(), "exportar com grupo");
                return analyse (engine, out, 0.2, 1.8).rms;
            };
            const float before = rmsNow();

            auto g = p.createGroup ({ b, a });
            check (g != nullptr && g->isSubmixFolder(), "grupo criado como bus (submix)");
            check (imp::Project::getGroup (*a) == g && imp::Project::getGroup (*b) == g && imp::Project::getGroup (*c) == nullptr, "faixas dentro do grupo");
            auto order = p.getTracks();
            check (order.size() == 3 && order[0] == a && order[1] == b && order[2] == c, "ordem das faixas mantida");
            auto mixer = p.getMixerTracks();
            check (mixer.size() == 4 && mixer[0] == g && mixer[1] == a, "mixer: grupo antes das faixas dele");
            check (g->getName() == "Grupo 1", "nome do grupo (" + g->getName() + ")");

            const float grouped = rmsNow();
            check (std::abs (grouped - before) < 0.01f * before + 0.001f, "agrupar nao muda o som (" + juce::String (before, 4) + " / " + juce::String (grouped, 4) + ")");

            g->setMute (true);
            const float groupMuted = rmsNow();
            g->setMute (false);
            a->setMute (true); b->setMute (true);
            const float tracksMuted = rmsNow();
            a->setMute (false); b->setMute (false);
            check (groupMuted > 0.01f && std::abs (groupMuted - tracksMuted) < 0.01f * tracksMuted + 0.001f,
                   "mudo no grupo cala as faixas dele (" + juce::String (groupMuted, 4) + " / " + juce::String (tracksMuted, 4) + ")");

            imp::Project::getVolumePlugin (*g)->setVolumeDb (-20.0f);
            const float quieter = rmsNow();
            check (quieter < grouped * 0.8f && quieter > groupMuted * 0.99f, "volume do grupo abaixa as faixas dele (" + juce::String (quieter, 4) + ")");
            imp::Project::getVolumePlugin (*g)->setVolumeDb (0.0f);

            check (p.addEffect (*g, te::ReverbPlugin::xmlTypeName) != nullptr && p.getUserPlugins (*g).size() == 1, "efeito no grupo");
            check (imp::Project::getLevelMeter (*g) != nullptr, "grupo tem medidor");

            p.moveToGroup (*c, g);
            check (imp::Project::getGroupTracks (*g).size() == 3 && p.getTracks().getLast() == c, "mover faixa para o grupo");
            p.moveToGroup (*c, nullptr);
            check (imp::Project::getGroup (*c) == nullptr && p.getTracks().size() == 3, "tirar faixa do grupo");

            // Stems still come out per track
            auto stemsDir = tmp.getChildFile ("stems-grupo");
            imp::Export::Settings st;
            st.stems = true;
            juce::Array<juce::File> written;
            check (imp::Export::render (p, stemsDir, st, &written).wasOk() && written.size() == 3, "stems com grupo (" + juce::String (written.size()) + ")");
            if (written.size() == 3)
                check (analyse (engine, written[0], 0.2, 1.8).rms > 0.05f, "stem de faixa do grupo tem som");

            auto f = tmp.getChildFile ("grupo.impdaw");
            check (p.saveAs (f).wasOk(), "salvar com grupo");
            imp::Project loaded (engine);
            check (loaded.load (f).wasOk() && loaded.getGroups().size() == 1, "abrir com grupo");
            if (loaded.getGroups().size() == 1)
            {
                auto lg = loaded.getGroups()[0];
                check (imp::Project::getGroupTracks (*lg).size() == 2 && loaded.getUserPlugins (*lg).size() == 1, "grupo preservado com faixas e efeito");
            }

            p.ungroup (*g);
            order = p.getTracks();
            check (p.getGroups().isEmpty() && order.size() == 3 && order[0] == a && order[1] == b && order[2] == c, "desfazer grupo devolve as faixas");
            check (imp::Project::getGroup (*a) == nullptr && std::abs (rmsNow() - before) < 0.01f * before + 0.001f, "som igual depois de desfazer");
        }

        std::cout << "Arpejador e acordes" << std::endl;
        {
            imp::Project p (engine);
            p.createNew (false);
            p.setBpm (120.0);
            auto t = p.addInstrumentTrack();
            auto chordFx = p.addEffect (*t, imp::ChordPlugin::xmlTypeName);
            auto arpFx = p.addEffect (*t, imp::ArpeggiatorPlugin::xmlTypeName);
            auto plugins = t->pluginList.getPlugins();
            check (plugins[0] == chordFx && plugins[1] == arpFx && dynamic_cast<te::FourOscPlugin*> (plugins[2].get()) != nullptr,
                   "efeitos MIDI entram antes do instrumento (acordes, arpejador, synth)");

            using CP = imp::ChordPlugin;
            check (CP::getChordNotes (60, CP::inKeyTriad, 0, false) == juce::Array<int> { 60, 64, 67 }, "C na escala de C = C maior");
            check (CP::getChordNotes (62, CP::inKeyTriad, 0, false) == juce::Array<int> { 62, 65, 69 }, "D na escala de C = Dm");
            check (CP::getChordNotes (71, CP::inKeyTriad, 0, false) == juce::Array<int> { 71, 74, 77 }, "B na escala de C = Bdim");
            check (CP::getChordNotes (61, CP::inKeyTriad, 0, false) == juce::Array<int> { 60, 64, 67 }, "nota fora da escala vai para a de baixo");
            check (CP::getChordNotes (57, CP::inKeyTriad, 9, true) == juce::Array<int> { 57, 60, 64 }, "A em La menor = Am");
            check (CP::getChordNotes (67, CP::inKeySeventh, 0, false) == juce::Array<int> { 67, 71, 74, 77 }, "G com 7a na escala = G7");
            check (CP::getChordNotes (60, CP::minor7, 0, false) == juce::Array<int> { 60, 63, 67, 70 }, "Cm7");
            check (CP::getChordNotes (40, CP::power, 0, false) == juce::Array<int> { 40, 47, 52 }, "power chord");

            // Feed the effects directly (standalone instances, outside the playing graph)
            static constexpr double rate = 44100.0;
            static constexpr int block = 512;
            struct Out { double time; juce::MidiMessage m; };
            auto run = [&] (te::Plugin& fx, double seconds, std::function<void (te::MidiMessageArray&, double)> input, bool playing)
            {
                std::vector<Out> out;
                fx.initialise ({ te::TimePosition(), rate, block });
                const int blocks = (int) std::ceil (seconds * rate / block);
                for (int b = 0; b < blocks; ++b)
                {
                    const double start = b * block / rate;
                    te::MidiMessageArray midi;
                    input (midi, start);
                    te::PluginRenderContext fc (nullptr, 0, block, &midi, 0.0,
                                                te::TimeRange (te::TimePosition::fromSeconds (start), te::TimeDuration::fromSeconds (block / rate)),
                                                playing, false, false, false);
                    fx.applyToBuffer (fc);
                    for (auto& m : midi)
                        out.push_back ({ start + m.getTimeStamp(), m });
                }
                return out;
            };

            // Arpeggiator: C E G held for 1 s at 1/16 (0.125 s at 120 BPM)
            auto arp = dynamic_cast<imp::ArpeggiatorPlugin*> (p.getEdit().getPluginCache().createNewPlugin (imp::ArpeggiatorPlugin::xmlTypeName, {}).get());
            check (arp != nullptr, "criar arpejador");
            if (arp != nullptr)
            {
                te::Plugin::Ptr keep (arp);
                auto chordInput = [] (te::MidiMessageArray& midi, double start)
                {
                    if (start == 0.0)
                        for (int n : { 67, 60, 64 })
                            midi.addMidiMessage (juce::MidiMessage::noteOn (1, n, 0.8f), 0.001, te::MPESourceID {});
                    if (start <= 1.0 && start + block / rate > 1.0)
                        for (int n : { 60, 64, 67 })
                            midi.addMidiMessage (juce::MidiMessage::noteOff (1, n), 1.0 - start, te::MPESourceID {});
                };
                auto out = run (*arp, 1.5, chordInput, false);
                juce::Array<int> notes; juce::Array<double> times; int ons = 0, offs = 0;
                notes.resize (0);
                for (auto& o : out)
                {
                    if (o.m.isNoteOn()) { notes.add (o.m.getNoteNumber()); times.add (o.time); ++ons; }
                    if (o.m.isNoteOff()) ++offs;
                }
                check (ons >= 8 && ons <= 9, "arpejador toca 1/16 por 1 s (" + juce::String (ons) + " notas)");
                check (notes.size() >= 6 && notes[0] == 60 && notes[1] == 64 && notes[2] == 67 && notes[3] == 60, "sobe C E G C (" + juce::String (notes[0]) + " " + juce::String (notes[1]) + " " + juce::String (notes[2]) + ")");
                bool spacing = times.size() > 3;
                for (int i = 2; i < times.size(); ++i)
                    spacing = spacing && std::abs ((times[i] - times[i - 1]) - 0.125) < 0.002;
                check (spacing, "passos de 0,125 s na grade");
                check (ons == offs, "toda nota do arpejo termina (" + juce::String (ons) + "/" + juce::String (offs) + ")");
                check (out.empty() || out.back().time < 1.01, "soltar o acorde para o arpejo");

                arp->modeParam->setParameter ((float) imp::ArpeggiatorPlugin::down, juce::sendNotification);
                arp->octavesParam->setParameter (2.0f, juce::sendNotification);
                arp->rateParam->setParameter (1.0f, juce::sendNotification);   // 1/8
                out = run (*arp, 1.5, chordInput, false);
                notes.clear();
                for (auto& o : out) if (o.m.isNoteOn()) notes.add (o.m.getNoteNumber());
                check (notes.size() >= 4 && notes.size() <= 5 && notes[0] == 79 && notes[1] == 76 && notes[2] == 72 && notes[3] == 67,
                       "desce em 2 oitavas a 1/8 (" + juce::String (notes.size()) + " notas)");

                // While the song plays, steps land on the beat grid of the song
                arp->rateParam->setParameter (3.0f, juce::sendNotification);
                arp->modeParam->setParameter (0.0f, juce::sendNotification);
                auto lateInput = [] (te::MidiMessageArray& midi, double start)
                {
                    if (start <= 0.05 && start + block / rate > 0.05)
                        midi.addMidiMessage (juce::MidiMessage::noteOn (1, 60, 0.8f), 0.05 - start, te::MPESourceID {});
                };
                out = run (*arp, 0.6, lateInput, true);
                times.clear();
                for (auto& o : out) if (o.m.isNoteOn()) times.add (o.time);
                check (times.size() >= 4 && std::abs (times[0] - 0.062) < 0.002 && std::abs (times[1] - 0.125) < 0.002 && std::abs (times[2] - 0.25) < 0.002,
                       "tocando: comeca na hora e segue a grade da musica");
            }

            auto chords = dynamic_cast<imp::ChordPlugin*> (p.getEdit().getPluginCache().createNewPlugin (imp::ChordPlugin::xmlTypeName, {}).get());
            check (chords != nullptr, "criar gerador de acordes");
            if (chords != nullptr)
            {
                te::Plugin::Ptr keep (chords);
                chords->strumParam->setParameter (20.0f, juce::sendNotification);
                auto out = run (*chords, 0.5, [] (te::MidiMessageArray& midi, double start)
                {
                    if (start == 0.0)  midi.addMidiMessage (juce::MidiMessage::noteOn (1, 62, 0.7f), 0.0, te::MPESourceID {});
                    if (start <= 0.3 && start + block / rate > 0.3) midi.addMidiMessage (juce::MidiMessage::noteOff (1, 62), 0.3 - start, te::MPESourceID {});
                }, false);
                juce::Array<int> on; juce::Array<double> onTimes; int offs = 0;
                for (auto& o : out)
                {
                    if (o.m.isNoteOn()) { on.add (o.m.getNoteNumber()); onTimes.add (o.time); }
                    if (o.m.isNoteOff()) ++offs;
                }
                check (on == juce::Array<int> { 62, 65, 69 } && offs == 3, "D vira Dm (3 notas, 3 note-offs)");
                check (onTimes.size() == 3 && std::abs (onTimes[1] - 0.02) < 0.001 && std::abs (onTimes[2] - 0.04) < 0.001, "dedilhado de 20 ms entre as notas");
            }

            // In a song: chords + arpeggiator + synth render to sound
            if (auto clip = p.addMidiClip (*t, te::BeatPosition(), te::BeatDuration::fromBeats (4.0)))
            {
                clip->getSequence().addNote (60, te::BeatPosition(), te::BeatDuration::fromBeats (4.0), 100, 0, nullptr);
                auto f = tmp.getChildFile ("arpejo.wav");
                check (p.exportWav (f).wasOk() && analyse (engine, f, 0.0, 2.0).rms > 0.01f, "musica com acordes + arpejador faz som");
            }
        }

        std::cout << "Recuperacao apos travar" << std::endl;
        {
            auto dir = tmp.getChildFile ("recuperacao");
            dir.deleteRecursively();
            imp::Project::setRecoveryDirectory (dir);

            juce::File recoveryFile;
            {
                imp::Project p (engine);
                p.createNew (false);
                check (! p.writeRecoveryCopy() && imp::Project::findRecoveryCopies().isEmpty(), "sem alteracoes, sem copia");

                auto projDir = tmp.getChildFile ("proj-recuperar");
                projDir.createDirectory();
                check (p.saveAs (projDir.getChildFile ("Minha musica.impdaw")).wasOk(), "salvar projeto");
                auto wav = projDir.getChildFile ("voz.wav");
                writeWav (wav, 1.0, [] (double t) { return (float) (0.3 * std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * t)); });
                auto a = p.addAudioTrack ("Voz");
                p.importAudio (*a, wav, te::TimePosition());
                p.addInstrumentTrack ("Teclado");
                check (p.writeRecoveryCopy() && p.getRecoveryFile().existsAsFile(), "copia escrita com alteracoes");
                check (! p.writeRecoveryCopy(), "nao reescreve sem mudanca nova");
                p.setBpm (97.0);
                check (p.writeRecoveryCopy(), "reescreve depois de mudar o BPM");
                check (p.getFile().existsAsFile() && p.getEdit().hasChangedSinceSaved(), "copia nao mexe no arquivo nem no estado de salvo");

                // Simulate a crash: keep the copy as the dead session would leave it
                recoveryFile = dir.getChildFile ("sessao-que-travou.impdaw");
                p.getRecoveryFile().copyFileTo (recoveryFile);
            }
            check (dir.findChildFiles (juce::File::findFiles, false, "*.impdaw").size() == 1, "fechar normalmente apaga a propria copia");

            auto copies = imp::Project::findRecoveryCopies();
            check (copies.size() == 1 && copies[0].name == "Minha musica" && copies[0].original.getFileName() == "Minha musica.impdaw",
                   "copia encontrada com nome e arquivo original");
            if (copies.size() == 1)
            {
                imp::Project r (engine);
                r.createNew (false);
                check (r.recover (copies[0]).wasOk(), "recuperar");
                auto tracks = r.getTracks();
                check (tracks.size() == 2 && tracks[0]->getName() == "Voz" && std::abs (r.getBpm() - 97.0) < 0.01, "faixas e BPM recuperados");
                auto clip = tracks.size() > 0 ? dynamic_cast<te::WaveAudioClip*> (tracks[0]->getClips().getFirst()) : nullptr;
                check (clip != nullptr && clip->getAudioFile().getFile().existsAsFile(), "audio da faixa continua encontrado");
                check (r.getFile().getFileName() == "Minha musica.impdaw" && r.getEdit().hasChangedSinceSaved(), "volta ao arquivo original, marcado como nao salvo");
                check (! recoveryFile.existsAsFile() && r.getRecoveryFile().existsAsFile(), "copia antiga trocada por uma nova ate salvar");
                check (r.save().wasOk() && ! r.getRecoveryFile().existsAsFile(), "salvar apaga a copia");
            }
            imp::Project::setRecoveryDirectory ({});
        }

        std::cout << "Edicao de clipes" << std::endl;
        {
            namespace CE = imp::ClipEdit;
            imp::Project p (engine);
            p.createNew (false);
            p.setMasterLimiterEnabled (false);
            auto wavA = tmp.getChildFile ("editA.wav"), wavB = tmp.getChildFile ("editB.wav");
            writeWav (wavA, 2.0, [] (double t) { return (float) (0.25 * std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * t)); });
            writeWav (wavB, 1.0, [] (double t) { return (float) (0.5 * std::sin (2.0 * juce::MathConstants<double>::pi * 330.0 * t)); });
            auto a = p.addAudioTrack ("Edicao");
            auto plain = [] (te::WaveAudioClip* c)
            {
                if (c == nullptr) return c;
                imp::AudioClips::setFollowTempo (*c, false);
                c->setEnd (c->getPosition().getStart() + te::TimeDuration::fromSeconds (c->getSourceLength().inSeconds()), false);
                return c;
            };

            // A warped clip (loops follow the tempo): split and join give the same clip back
            {
                auto loopFile = tmp.getChildFile ("editA_loop.wav");
                wavA.copyFileTo (loopFile);
                auto w = p.importAudio (*a, loopFile, te::TimePosition::fromSeconds (10.0));
                const double len = w->getPosition().getLength().inSeconds();
                auto wr = CE::split (*w, te::TimePosition::fromSeconds (10.0 + len / 2.0));
                auto j = wr != nullptr ? CE::join ({ w, wr }, p.getAudioFolder()) : nullptr;
                check (w->getAutoTempo() && wr != nullptr && j == w
                       && std::abs (w->getPosition().getLength().inSeconds() - len) < 0.001, "clipe com warp: dividir e juntar volta ao original (warp "
                       + juce::String ((int) w->getAutoTempo()) + ", direita " + juce::String ((int) (wr != nullptr)) + ", juntou " + juce::String ((int) (j == w))
                       + ", " + juce::String (len, 3) + " -> " + juce::String (w->getPosition().getLength().inSeconds(), 3) + ")");
                for (auto c : a->getClips())
                    c->removeFromParent();
            }

            auto clip = plain (p.importAudio (*a, wavA, te::TimePosition()));
            check (clip != nullptr && clip->getAutoCrossfade(), "clipe importado com crossfade automatico");

            auto out = tmp.getChildFile ("edicao.wav");
            auto render = [&] (double from, double to) { out.deleteFile(); p.exportWav (out); return analyse (engine, out, from, to); };
            const float before = render (0.1, 1.9).rms;

            auto right = CE::split (*clip, te::TimePosition::fromSeconds (1.0));
            check (right != nullptr && a->getClips().size() == 2, "dividir em 2 (" + juce::String (a->getClips().size()) + " clipes, direita " + juce::String (right != nullptr ? 1 : 0)
                   + ", clipe " + juce::String (clip->getPosition().getStart().inSeconds()) + "-" + juce::String (clip->getPosition().getEnd().inSeconds()) + ")");
            if (right != nullptr)
            {
                check (std::abs (right->getPosition().getOffset().inSeconds() - 1.0) < 0.001 && std::abs (clip->getPosition().getLength().inSeconds() - 1.0) < 0.001,
                       "parte da direita continua o audio de onde parou");
                const auto around = render (0.9, 1.1);
                const float afterSplit = render (0.1, 1.9).rms;
                check (std::abs (afterSplit - before) < 0.03f * before && around.rms > 0.1f, "som igual depois de dividir, sem buraco no corte ("
                       + juce::String (before, 4) + " / " + juce::String (afterSplit, 4) + ", corte " + juce::String (around.rms, 4) + ")");
                check (CE::canJoin ({ clip, right }) && CE::getNextClip (*clip) == right, "pedacos podem ser juntados");
                auto joined = CE::join ({ right, clip }, p.getAudioFolder());
                check (joined == clip && a->getClips().size() == 1 && std::abs (clip->getPosition().getLength().inSeconds() - 2.0) < 0.001
                       && clip->getOriginalFile() == wavA, "juntar pedacos do mesmo arquivo refaz o clipe original");
            }
            check (! CE::split (*clip, te::TimePosition::fromSeconds (3.0)), "dividir fora do clipe nao faz nada");

            // Different files: rendered into one
            auto other = plain (p.importAudio (*a, wavB, te::TimePosition::fromSeconds (2.5)));
            auto folder = tmp.getChildFile ("juntos");
            folder.deleteRecursively();
            auto joined = CE::join ({ clip, other }, folder);
            check (joined != nullptr && a->getClips().size() == 1, "juntar audios diferentes vira um clipe");
            if (auto w = dynamic_cast<te::WaveAudioClip*> (joined))
            {
                check (w->getOriginalFile().getParentDirectory() == folder && std::abs (w->getPosition().getLength().inSeconds() - 3.5) < 0.01,
                       "audio renderizado na pasta do projeto, 3,5 s");
                const float r1 = render (2.6, 3.4).rms, r2 = render (0.1, 1.9).rms, r3 = render (2.1, 2.4).rms;
                check (r1 > 0.2f && r2 > 0.08f && r3 < 0.01f, "os dois sons continuam, com o silencio entre eles ("
                       + juce::String (r1, 3) + " " + juce::String (r2, 3) + " " + juce::String (r3, 3) + ")");
                const float g = CE::normalise (*w);
                check (std::abs (g - (-0.3f - juce::Decibels::gainToDecibels (0.5f))) < 0.3f, "normalizar: pico de 0,5 vira -0,3 dB (+" + juce::String (g, 1) + " dB)");
            }

            // Overlapping audio crossfades by itself (plain clips, not following the tempo)
            auto b = p.addAudioTrack ("Crossfade");
            auto c1 = plain (p.importAudio (*b, wavA, te::TimePosition()));
            auto c2 = plain (p.importAudio (*b, wavB, te::TimePosition::fromSeconds (1.5)));
            juce::MessageManager::getInstance()->runDispatchLoopUntil (400);
            check (c1 != nullptr && c2 != nullptr && std::abs (c1->getFadeOut().inSeconds() - 0.5) < 0.01 && std::abs (c2->getFadeIn().inSeconds() - 0.5) < 0.01,
                   "clipes sobrepostos ganham crossfade de 0,5 s");

            // MIDI: split and join keep every note
            auto synth = p.addInstrumentTrack();
            auto mc = p.addMidiClip (*synth, te::BeatPosition(), te::BeatDuration::fromBeats (8.0));
            for (int i = 0; i < 8; ++i)
                mc->getSequence().addNote (60 + i, te::BeatPosition::fromBeats (i), te::BeatDuration::fromBeats (0.5), 100, 0, nullptr);
            auto mr = CE::split (*mc, p.getEdit().tempoSequence.toTime (te::BeatPosition::fromBeats (4.0)));
            auto mr2 = dynamic_cast<te::MidiClip*> (mr);
            check (mr2 != nullptr, "dividir clipe MIDI");
            if (mr2 != nullptr)
            {
                auto mj = dynamic_cast<te::MidiClip*> (CE::join ({ mc, mr2 }, folder));
                check (mj != nullptr && synth->getClips().size() == 1 && mj->getSequence().getNumNotes() == 8, "juntar MIDI mantem as 8 notas");
            }
        }

        std::cout << "Gravacao: punch, tomadas e comping" << std::endl;
        {
            namespace T = imp::Takes;
            using Mode = imp::Project::LoopRecordMode;
            {
                auto& dm = engine.getDeviceManager();
                bool found = false;
                for (auto& d : dm.getMidiInDevices())
                    found = found || d->getName() == imp::Project::onScreenKeyboardName;
                if (! found)
                    dm.createVirtualMidiDevice (imp::Project::onScreenKeyboardName);
            }
            imp::Project p (engine);
            p.createNew (false);
            p.setMasterLimiterEnabled (false);

            p.setLooping (true);
            p.setPunchInOut (true);
            check (p.isPunchInOut() && ! p.isLooping(), "ligar o punch desliga o loop");
            p.setLooping (true);
            check (p.isLooping() && ! p.isPunchInOut(), "ligar o loop desliga o punch");
            p.setLooping (false);

            auto allMerge = [&] (bool merge)
            {
                bool ok = engine.getDeviceManager().getMidiInDevices().size() > 0;
                for (auto& d : engine.getDeviceManager().getMidiInDevices())
                    ok = ok && d->mergeRecordings == merge && ! d->replaceExistingClips;
                return ok;
            };
            check (p.getLoopRecordMode() == Mode::takes && allMerge (false), "por padrao cada volta do loop vira uma tomada");
            p.setLoopRecordMode (Mode::overdub);
            check (p.getLoopRecordMode() == Mode::overdub && allMerge (true), "modo overdub soma as notas");
            p.setLoopRecordMode (Mode::takes);

            // MIDI takes: choosing one changes the notes; split pieces choose on their own (comping)
            auto synth = p.addInstrumentTrack();
            auto mc = p.addMidiClip (*synth, te::BeatPosition(), te::BeatDuration::fromBeats (8.0));
            for (int i = 0; i < 8; ++i)
                mc->getSequence().addNote (60, te::BeatPosition::fromBeats (i), te::BeatDuration::fromBeats (0.5), 100, 0, nullptr);
            check (T::getNumTakes (*mc) == 0 && T::getCurrentTake (*mc) == -1, "clipe sem tomadas");
            {
                juce::MidiMessageSequence seq;
                for (int i = 0; i < 8; ++i)
                {
                    const double t = p.getEdit().tempoSequence.toTime (te::BeatPosition::fromBeats (i)).inSeconds();
                    seq.addEvent (juce::MidiMessage::noteOn (1, 67, (juce::uint8) 100), t);
                    seq.addEvent (juce::MidiMessage::noteOff (1, 67), t + 0.2);
                }
                seq.updateMatchedPairs();
                mc->addTake (seq, te::MidiList::NoteAutomationType::none);
            }
            auto firstNote = [] (te::MidiClip& c) { auto& n = c.getSequence().getNotes(); return n.isEmpty() ? -1 : n.getFirst()->getNoteNumber(); };
            check (T::getNumTakes (*mc) == 2 && T::getCurrentTake (*mc) == 1 && firstNote (*mc) == 67, "nova tomada MIDI fica ativa");
            check (T::getTakeNames (*mc) == juce::StringArray ("Tomada 1", "Tomada 2"), "nomes das tomadas");
            check (T::setCurrentTake (*mc, 0) && firstNote (*mc) == 60, "escolher a tomada 1 volta as notas dela");
            check (! T::setCurrentTake (*mc, 5), "tomada que nao existe e recusada");
            auto right = dynamic_cast<te::MidiClip*> (imp::ClipEdit::split (*mc, p.getEdit().tempoSequence.toTime (te::BeatPosition::fromBeats (4.0))));
            check (right != nullptr && T::getNumTakes (*right) == 2, "pedaco dividido leva as tomadas");
            if (right != nullptr)
            {
                T::setCurrentTake (*right, 1);
                check (firstNote (*mc) == 60 && firstNote (*right) == 67, "comping: cada pedaco com a sua tomada");
                T::keepOnlyCurrentTake (*right);
                check (T::getNumTakes (*right) == 0 && firstNote (*right) == 67, "ficar so com a tomada atual");
            }

            // Audio takes are files: choosing one swaps the file the clip plays
            auto wavA = tmp.getChildFile ("takeA.wav"), wavB = tmp.getChildFile ("takeB.wav");
            writeWav (wavA, 2.0, [] (double t) { return (float) (0.2 * std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * t)); });
            writeWav (wavB, 2.0, [] (double t) { return (float) (0.6 * std::sin (2.0 * juce::MathConstants<double>::pi * 330.0 * t)); });
            auto a = p.addAudioTrack ("Voz");
            auto wc = p.importAudio (*a, wavA, te::TimePosition());
            check (wc != nullptr, "clipe de audio para as tomadas");
            if (wc != nullptr)
            {
                imp::AudioClips::setFollowTempo (*wc, false);
                wc->setEnd (te::TimePosition::fromSeconds (2.0), false);
                wc->addTake (wavA);
                wc->addTake (wavB);
                check (T::getNumTakes (*wc) == 2 && T::getCurrentTake (*wc) == 0, "duas tomadas de audio, a primeira tocando");

                auto out = tmp.getChildFile ("tomadas.wav");
                auto rms = [&] (double from, double to) { out.deleteFile(); p.exportWav (out); return analyse (engine, out, from, to).rms; };
                const float takeA = rms (0.2, 1.8);
                { juce::ReferenceCountedArray<te::Clip> justRecorded; justRecorded.add (wc); T::selectLastTakes (justRecorded); }
                const float takeB = rms (0.2, 1.8);
                check (T::getCurrentTake (*wc) == 1 && wc->getSourceFileReference().getFile() == wavB && takeB > 2.0f * takeA,
                       "depois de gravar fica a ultima tomada (" + juce::String (takeA, 3) + " -> " + juce::String (takeB, 3) + ")");

                auto wr = dynamic_cast<te::WaveAudioClip*> (imp::ClipEdit::split (*wc, te::TimePosition::fromSeconds (1.0)));
                check (wr != nullptr && T::getNumTakes (*wr) == 2 && T::getCurrentTake (*wr) == 1, "pedaco de audio leva as tomadas");
                if (wr != nullptr)
                {
                    T::setCurrentTake (*wr, 0);
                    const float left = rms (0.2, 0.8), rightRms = rms (1.2, 1.8);
                    check (left > 2.0f * rightRms && std::abs (wr->getPosition().getOffset().inSeconds() - 1.0) < 0.001,
                           "comping de audio: tomada 2 e depois tomada 1, no mesmo ponto (" + juce::String (left, 3) + " / " + juce::String (rightRms, 3) + ")");
                }
                check (T::getTakeNames (*wc).size() == 2, "nomes das tomadas de audio");

                // Saved and opened again (paths relative to the project file)
                auto dir = tmp.getChildFile ("Tomadas");
                dir.deleteRecursively();
                dir.createDirectory();
                auto projFile = dir.getChildFile ("tomadas.impdaw");
                check (p.saveAs (projFile).wasOk(), "salvar projeto com tomadas");
                imp::Project q (engine);
                check (q.load (projFile).wasOk(), "abrir projeto com tomadas");
                te::WaveAudioClip* first = nullptr;
                for (auto t : q.getTracks())
                    if (t->getName() == "Voz" && ! t->getClips().isEmpty())
                        first = dynamic_cast<te::WaveAudioClip*> (t->getClips().getFirst());
                check (first != nullptr && T::getNumTakes (*first) == 2 && T::getCurrentTake (*first) == 1
                       && T::setCurrentTake (*first, 0) && first->getSourceFileReference().getFile() == wavA,
                       "tomadas continuam la ao abrir o projeto");
                if (auto keep = juce::SystemStats::getEnvironmentVariable ("IMP_TEST_KEEP_DIR", {}); keep.isNotEmpty())
                    tmp.copyDirectoryTo (juce::File (keep));   // for looking at it in the app
            }

            // Recording over a loop for real (needs an audio thread)
            if (engine.getDeviceManager().deviceManager.getCurrentAudioDevice() != nullptr)
            {
                auto wait = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
                auto kb = p.getOnScreenKeyboardDevice();
                auto keys = p.addInstrumentTrack();
                p.refreshMidiInputs();
                p.routeMidiInputsTo (keys);
                p.setTrackArmed (*keys, true);
                p.setBpm (120.0);
                p.setLoopRangeBars (0, 2);   // 4 s
                p.setLooping (true);
                p.setMetronome (false);
                p.setCountInBars (0);
                auto& transport = p.getEdit().getTransport();
                transport.setPosition (te::TimePosition());
                wait (300);
                transport.record (false, true);
                const int notes[] = { 60, 64, 67 };
                for (int pass = 0; pass < 3; ++pass)
                {
                    wait (pass == 0 ? 1000 : 3500);
                    kb->keyboardState.noteOn (1, notes[pass], 0.8f);
                    wait (300);
                    kb->keyboardState.noteOff (1, notes[pass], 0.0f);
                }
                wait (3000);   // into the 4th pass
                transport.stop (false, false);
                wait (1500);

                auto recorded = dynamic_cast<te::MidiClip*> (keys->getClips().getFirst());
                const int n = recorded != nullptr ? T::getNumTakes (*recorded) : -1;
                check (keys->getClips().size() == 1 && n >= 3, "gravar 3 voltas no loop cria um clipe com tomadas (" + juce::String (n) + ")");
                if (recorded != nullptr && n >= 3)
                {
                    juce::Array<int> found;
                    for (int i = 0; i < n; ++i)
                    {
                        T::setCurrentTake (*recorded, i);
                        auto& seq = recorded->getSequence().getNotes();
                        found.add (seq.isEmpty() ? -1 : seq.getFirst()->getNoteNumber());
                    }
                    check (found.contains (60) && found.contains (64) && found.contains (67), "cada volta guardou a nota tocada nela");
                }
                p.setTrackArmed (*keys, false);
                p.setLooping (false);
            }
            else
            {
                std::cout << "  (sem dispositivo de audio: gravacao em loop ao vivo nao testada)" << std::endl;
            }
        }

        std::cout << "Piano roll: controles e swing" << std::endl;
        {
            namespace M = imp::MidiEdit;
            using CE = te::MidiControllerEvent;
            imp::Project p (engine);
            p.createNew (false);
            p.setBpm (120.0);
            p.setMasterLimiterEnabled (false);
            auto& um = p.getUndoManager();

            // Swing
            check (std::abs (M::swungGridPosition (0.27, 0.25, 0.5) - 0.25) < 1e-9, "sem swing a grade e reta");
            check (std::abs (M::swungGridPosition (0.27, 0.25, 2.0 / 3.0) - 1.0 / 3.0) < 1e-9
                   && std::abs (M::swungGridPosition (0.49, 0.25, 2.0 / 3.0) - 0.5) < 1e-9, "swing 66%: segunda semicolcheia vira tercina");
            auto synth = p.addInstrumentTrack();
            auto mc = p.addMidiClip (*synth, te::BeatPosition(), te::BeatDuration::fromBeats (4.0));
            const double played[] = { 0.02, 0.27, 0.49, 0.77, 1.1 };
            for (auto b : played)
                mc->getSequence().addNote (60, te::BeatPosition::fromBeats (b), te::BeatDuration::fromBeats (0.2), 100, 0, &um);
            M::QuantiseOptions o;
            o.swing = 0.66;
            M::quantise (*mc, o, &um);
            juce::Array<double> starts;
            for (auto n : mc->getSequence().getNotes()) starts.add (n->getStartBeat().inBeats());
            std::sort (starts.begin(), starts.end());
            check (std::abs (starts[0]) < 1e-6 && std::abs (starts[1] - 0.33) < 1e-6 && std::abs (starts[2] - 0.5) < 1e-6
                   && std::abs (starts[3] - 0.83) < 1e-6 && std::abs (starts[4] - 1.0) < 1e-6,
                   "quantizar com swing (" + juce::String (starts[1], 3) + ", " + juce::String (starts[3], 3) + ")");
            check (std::abs (mc->getSequence().getNotes()[0]->getLengthBeats().inBeats() - 0.25) < 1e-6, "tamanho vai para a grade");
            auto n0 = mc->getSequence().getNotes()[0];
            n0->setStartAndLength (te::BeatPosition::fromBeats (0.1), n0->getLengthBeats(), &um);
            o.swing = 0.5;
            o.strength = 0.5;
            M::quantise (*mc, o, &um);
            check (std::abs (n0->getStartBeat().inBeats() - 0.05) < 1e-6, "quantizar 50% anda metade do caminho");

            // Drawing controller lines
            check (M::getValueAt (*mc, CE::pitchWheelType, 1.0) == 8192 && M::getValueAt (*mc, 1, 1.0) == 0, "valores padrao (pitch no centro)");
            M::drawLine (*mc, CE::pitchWheelType, 1.0, 16383, 0.0, 8192, 1.0 / 16.0, &um);
            const auto ev = M::getEvents (*mc, CE::pitchWheelType);
            check (ev.size() == 17 && M::getValueAt (*mc, CE::pitchWheelType, 1.0) == 16383
                   && std::abs (M::getValueAt (*mc, CE::pitchWheelType, 0.5) - 12288) < 10, "linha de pitch bend (" + juce::String (ev.size()) + " pontos)");
            M::drawLine (*mc, CE::pitchWheelType, 0.25, 0, 0.75, 0, 1.0 / 16.0, &um);
            check (M::getValueAt (*mc, CE::pitchWheelType, 0.5) == 0 && M::getValueAt (*mc, CE::pitchWheelType, 1.0) == 16383, "desenhar por cima substitui so o trecho");
            M::erase (*mc, CE::pitchWheelType, 0.0, 4.0, &um);
            check (M::getEvents (*mc, CE::pitchWheelType).isEmpty(), "apagar a linha");
            check (M::fromNormalised (64, 0.7f) == (127 << 7) && M::fromNormalised (64, 0.3f) == 0 && M::fromNormalised (1, 1.0f) == (127 << 7)
                   && M::fromNormalised (CE::pitchWheelType, 0.505f) == 8192, "valores do mouse (pedal liga/desliga, centro do pitch)");
            check (M::describeValue (CE::pitchWheelType, 16383) == "+100%" && M::describeValue (10, 64 << 7) == "centro", "descricao dos valores");

            // They reach the instrument: the sampler bends and holds notes with the pedal
            auto a4 = tmp.getChildFile ("la440longo.wav");
            writeWav (a4, 4.0, [] (double t) { return (float) (0.5 * std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * t)); });
            auto t = p.addSamplerTrack (a4, 69);
            auto clip = t != nullptr ? p.addMidiClip (*t, te::BeatPosition(), te::BeatDuration::fromBeats (16.0)) : nullptr;
            check (clip != nullptr, "clipe para o sampler");
            if (clip != nullptr)
            {
                synth->setMute (true);
                clip->getSequence().addNote (69, te::BeatPosition(), te::BeatDuration::fromBeats (3.0), 100, 0, &um);
                M::drawLine (*clip, CE::pitchWheelType, 2.0, 16383, 2.0, 16383, 1.0 / 16.0, &um);   // jump up at 1.0 s
                M::drawLine (*clip, CE::pitchWheelType, 3.5, 8192, 3.5, 8192, 1.0 / 16.0, &um);
                clip->getSequence().addNote (69, te::BeatPosition::fromBeats (4.0), te::BeatDuration::fromBeats (0.5), 100, 0, &um);
                M::drawLine (*clip, 64, 3.9, 127 << 7, 3.9, 127 << 7, 1.0 / 16.0, &um);   // pedal down
                M::drawLine (*clip, 64, 7.0, 0, 7.0, 0, 1.0 / 16.0, &um);                 // up at 3.5 s

                auto out = tmp.getChildFile ("controles.wav");
                check (p.exportWav (out).wasOk(), "exportar com pitch bend e pedal");
                const auto before = zeroCrossingHz (engine, out, 0.2, 0.8);
                const auto bent = zeroCrossingHz (engine, out, 1.1, 1.4);
                check (std::abs (before - 440.0) < 5.0 && std::abs (bent - 493.9) < 6.0,
                       "pitch bend sobe 2 semitons (" + juce::String (before, 1) + " -> " + juce::String (bent, 1) + " Hz)");
                const float held = analyse (engine, out, 2.8, 3.3).rms, after = analyse (engine, out, 3.9, 4.2).rms;
                check (held > 0.1f && after < 0.01f, "pedal segura a nota e solta ao levantar (" + juce::String (held, 3) + " / " + juce::String (after, 4) + ")");
            }
        }

        std::cout << "Linha do tempo: compassos, andamento e marcadores" << std::endl;
        {
            namespace TL = imp::Timeline;
            imp::Project p (engine);
            p.createNew (false);
            p.setBpm (120.0);
            auto& edit = p.getEdit();

            check (TL::getBarStartBeat (edit, 2) == 8.0 && TL::getBarAt (edit, 9.0) == 2 && TL::getBeatsPerBar (edit, 0.0) == 4, "4/4: compasso 3 comeca no tempo 8");
            TL::setTimeSig (edit, 2, 3);   // from bar 3 on: 3/4
            check (TL::getTimeSigChanges (edit).size() == 2 && TL::getBeatsPerBar (edit, 9.0) == 3, "mudanca para 3/4 no compasso 3");
            check (TL::getBarStartBeat (edit, 3) == 11.0 && TL::getBarStartBeat (edit, 4) == 14.0 && TL::getBarAt (edit, 13.5) == 3,
                   "compassos de 3 tempos depois da mudanca (" + juce::String (TL::getBarStartBeat (edit, 4)) + ")");
            auto pos = TL::getPosition (edit, 12.25);
            check (pos.bar == 3 && pos.beat == 1 && pos.sixteenth == 1, "posicao 4.2.2 no 3/4");
            check (TL::snapToBar (edit, 12.0) == 11.0 && TL::snapToBar (edit, 13.0) == 14.0, "encaixar no compasso respeita o 3/4");
            TL::setTimeSig (edit, 2, 4);
            check (TL::getTimeSigChanges (edit).size() == 2 && TL::getBeatsPerBar (edit, 9.0) == 4, "mudar a formula que ja existe");
            TL::removeTimeSig (edit, 1);
            check (TL::getTimeSigChanges (edit).size() == 1 && TL::getBarStartBeat (edit, 4) == 16.0, "tirar a mudanca de formula");

            // Tempo changes: a jump to 60 BPM at bar 3 makes the rest take twice as long
            TL::setTempoChange (edit, 8.0, 60.0, false);
            auto& ts = edit.tempoSequence;
            check (TL::getTempoChanges (edit).size() == 2 && std::abs (ts.toTime (te::BeatPosition::fromBeats (12.0)).inSeconds() - 8.0) < 1.0e-6
                   && TL::getBpmAt (edit, 10.0) == 60.0 && TL::getBpmAt (edit, 2.0) == 120.0, "mudanca de andamento no compasso 3 (4 s + 4 s)");
            TL::setTempoChange (edit, 0.0, 120.0, true);   // ramp from 120 down to 60
            const double mid = TL::getBpmAt (edit, 4.0);
            check (TL::getTempoChanges (edit)[0].ramp && mid < 115.0 && mid > 65.0, "rampa de andamento (" + juce::String (mid, 1) + " BPM no meio)");
            TL::removeTempoChange (edit, 1);
            TL::removeTempoChange (edit, 0);
            check (TL::getTempoChanges (edit).size() == 1, "a primeira mudanca (inicio) fica");
            TL::setTempoChange (edit, 0.0, 120.0, false);

            // Markers
            check (TL::getMarkers (edit).empty() && TL::suggestMarkerName (edit) == "Intro", "sem marcadores, sugere Intro");
            auto verse = TL::addMarker (edit, 16.0, TL::suggestMarkerName (edit));
            TL::addMarker (edit, 0.0, "Intro");
            check (TL::suggestMarkerName (edit) == "Verso", "segunda sugestao");
            TL::renameMarker (edit, verse, "Verso");
            TL::addMarker (edit, 48.0, juce::String::fromUTF8 ("Refrão"));
            auto markers = TL::getMarkers (edit);
            check (markers.size() == 3 && markers[0].name == "Intro" && markers[1].name == "Verso" && markers[1].beat == 16.0, "marcadores em ordem");
            check (TL::getNextMarkerBeat (edit, 16.0) == 48.0 && TL::getPreviousMarkerBeat (edit, 20.0) == 16.0
                   && TL::getNextMarkerBeat (edit, 50.0) < 0.0, "ir para o proximo/anterior");
            check (TL::getSectionAt (edit, 20.0, 64.0) == juce::Range<double> (16.0, 48.0) && TL::getSectionAt (edit, 50.0, 64.0) == juce::Range<double> (48.0, 64.0),
                   "secao de um marcador ate o proximo");
            TL::moveMarker (edit, verse, 24.0);
            check (TL::getMarkers (edit)[1].beat == 24.0, "mover marcador");
            p.getUndoManager().beginNewTransaction();
            TL::removeMarker (edit, verse);
            check (TL::getMarkers (edit).size() == 2, "apagar marcador");
            p.getUndoManager().undo();
            check (TL::getMarkers (edit).size() == 3, "desfazer volta o marcador");

            auto dir = tmp.getChildFile ("linha");
            dir.createDirectory();
            auto file = dir.getChildFile ("linha.impdaw");
            TL::setTimeSig (edit, 4, 3);
            TL::setTempoChange (edit, 16.0, 90.0, false);
            check (p.saveAs (file).wasOk(), "salvar com marcadores e andamentos");
            imp::Project q (engine);
            check (q.load (file).wasOk() && TL::getMarkers (q.getEdit()).size() == 3 && TL::getTempoChanges (q.getEdit()).size() == 2
                   && TL::getTimeSigChanges (q.getEdit()).size() == 2 && TL::getBeatsPerBar (q.getEdit(), 17.0) == 3, "tudo volta ao abrir");
        }

        std::cout << "Congelar faixa" << std::endl;
        {
            imp::Project p (engine);
            p.createNew (false);
            p.setBpm (120.0);
            p.setMasterLimiterEnabled (false);
            for (auto t : p.getTracks())
                if (imp::getTrackKind (*t) != imp::TrackKind::returnBus) t->setMute (true);
            auto synth = p.addInstrumentTrack ("Congelar");
            synth->setMute (false);
            auto mc = p.addMidiClip (*synth, te::BeatPosition(), te::BeatDuration::fromBeats (8.0));
            for (int i = 0; i < 8; ++i)
                mc->getSequence().addNote (60 + (i % 3) * 4, te::BeatPosition::fromBeats (i), te::BeatDuration::fromBeats (0.8), 100, 0, nullptr);

            auto out = tmp.getChildFile ("congelar.wav");
            auto render = [&] { out.deleteFile(); p.exportWav (out); return analyse (engine, out, 0.1, 3.9).rms; };
            const float live = render();   // the synth has free-running phases, so renders differ a little (macOS ~8%)
            auto empty = p.addInstrumentTrack ("Vazia");
            check (p.setFrozen (*empty, true).failed() && ! p.isFrozen (*empty), "faixa sem clipes nao congela");
            check (p.setFrozen (*synth, true).wasOk() && p.isFrozen (*synth), "congelar faixa de instrumento");
            check (te::TemporaryFileManager::getFreezeFileForTrack (*synth).existsAsFile(), "arquivo congelado criado");
            bool instrumentOff = false;
            for (auto pl : synth->pluginList)
                if (dynamic_cast<te::FourOscPlugin*> (pl) != nullptr) instrumentOff = pl->isFrozen();
            check (instrumentOff, "sintetizador desligado (economiza CPU)");
            const float frozen = render();
            check (live > 0.01f && std::abs (frozen - live) < 0.15f * live, "congelada soa igual (" + juce::String (live, 4) + " / " + juce::String (frozen, 4) + ")");

            bool notified = false;
            p.onTrackUnfrozenByEdit = [&] (te::AudioTrack& t) { notified = &t == synth; };
            mc->getSequence().getNotes()[0]->setVelocity (60, nullptr);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
            check (! p.isFrozen (*synth) && notified, "editar uma nota descongela a faixa");
            bool back = false;
            for (auto pl : synth->pluginList)
                if (dynamic_cast<te::FourOscPlugin*> (pl) != nullptr) back = ! pl->isFrozen();
            check (back, "sintetizador volta a funcionar");
            check (p.setFrozen (*synth, true).wasOk() && p.setFrozen (*synth, false).wasOk() && ! p.isFrozen (*synth), "descongelar");
        }

        std::cout << "Atalhos configuraveis" << std::endl;
        {
            auto file = tmp.getChildFile ("atalhos.xml");
            file.deleteFile();
            using KP = juce::KeyPress;
            const auto cmdMod = juce::ModifierKeys::commandModifier;
            imp::Shortcuts sc (file);
            check (sc.getCommandFor (KP ('S')) == "split" && sc.getCommandFor (KP ('s', cmdMod, 0)) == "save"
                   && sc.getCommandFor (KP ('S', cmdMod | juce::ModifierKeys::shiftModifier, 0)) == "saveAs"
                   && sc.getCommandFor (KP (KP::spaceKey)) == "play" && sc.getCommandFor (KP ('q')).isEmpty(), "atalhos padrao");
            check (imp::Shortcuts::describe (KP (KP::spaceKey)) == juce::String::fromUTF8 ("Espaço") && imp::Shortcuts::describe (KP ('k')) == "K",
                   "nomes das teclas");
            juce::StringArray ids;
            for (auto& c : imp::Shortcuts::getCommands())
            {
                check (sc.findConflict (c.defaultKey, c.id).isEmpty(), "padrao sem conflito: " + c.id);
                ids.add (c.id);
            }
            const auto other = sc.setKey ("addMarker", KP ('m'));
            check (other == "metronome" && sc.getCommandFor (KP ('M')) == "addMarker" && ! sc.getKey ("metronome").isValid()
                   && sc.getCommandFor (KP ('K')).isEmpty(), "trocar o atalho tira de quem tinha");
            sc.setKey ("metronome", KP ('n'));
            check (! sc.isDefault ("metronome") && file.existsAsFile(), "escolhas salvas");
            imp::Shortcuts again (file);
            check (again.getCommandFor (KP ('M')) == "addMarker" && again.getCommandFor (KP ('N')) == "metronome", "atalhos voltam ao abrir o Imp");
            again.resetToDefaults();
            imp::Shortcuts third (file);
            check (third.getCommandFor (KP ('M')) == "metronome" && third.getCommandFor (KP ('K')) == "addMarker", "restaurar os padroes");
            sc.setKey ("split", KP ('s'));
            check (sc.isDefault ("split"), "voltar ao padrao nao guarda nada");
        }

        std::cout << "Afinador de voz" << std::endl;
        {
            namespace PD = imp::PitchDetect;
            const double sr = 44100.0;
            std::vector<float> frame (2048);
            for (double hzIn : { 110.0, 220.0, 440.0, 659.3 })
            {
                for (size_t i = 0; i < frame.size(); ++i)
                    frame[i] = (float) (0.5 * std::sin (2.0 * juce::MathConstants<double>::pi * hzIn * (double) i / sr)
                                        + 0.2 * std::sin (4.0 * juce::MathConstants<double>::pi * hzIn * (double) i / sr));
                const auto hz = PD::detect (frame.data(), (int) frame.size(), sr);
                check (std::abs (hz - hzIn) < hzIn * 0.005, "detecta " + juce::String (hzIn, 1) + " Hz (" + juce::String (hz, 1) + ")");
            }
            juce::Random rnd (7);
            for (auto& x : frame) x = rnd.nextFloat() * 2.0f - 1.0f;
            check (PD::detect (frame.data(), (int) frame.size(), sr) == 0.0f, "ruido nao tem nota");
            std::fill (frame.begin(), frame.end(), 0.0f);
            check (PD::detect (frame.data(), (int) frame.size(), sr) == 0.0f, "silencio nao tem nota");
            check (std::abs (PD::hzToMidi (440.0) - 69.0) < 1e-9 && std::abs (PD::midiToHz (81.0) - 880.0) < 1e-6, "Hz <-> MIDI");
            check (PD::getScaleNames().size() == 12, "12 escalas");
            check (PD::nearestInScale (69.4, 0, 0) == 69 && PD::nearestInScale (69.6, 0, 0) == 70, "cromatica: nota mais perto");
            check (PD::nearestInScale (69.6, 0, 1) == 69 && PD::nearestInScale (70.6, 0, 1) == 71, "do maior pula o La#");
            check (PD::nearestInScale (61.2, 2, 1) == 61, "re maior tem Do#");
            check (PD::nearestInScale (64.3, 9, 2) == 64 && (PD::nearestInScale (61.0, 9, 2) == 60 || PD::nearestInScale (61.0, 9, 2) == 62), "la menor");

            imp::Project p (engine);
            p.createNew (false);
            auto voice = p.addAudioTrack ("Voz");
            auto toneFile = tmp.getChildFile ("voz_455.wav");
            writeWav (toneFile, 3.0, [] (double t)
            {
                const double ph = 2.0 * juce::MathConstants<double>::pi * 455.0 * t;
                return (float) (0.4 * std::sin (ph) + 0.15 * std::sin (2 * ph) + 0.08 * std::sin (3 * ph));
            });
            auto clip = p.importAudio (*voice, toneFile, te::TimePosition());
            auto tuner = dynamic_cast<imp::VocalTunerPlugin*> (p.addEffect (*voice, imp::VocalTunerPlugin::xmlTypeName));
            check (clip != nullptr && tuner != nullptr, "afinador na faixa de voz");
            check (tuner != nullptr && tuner->getLatencySeconds() > 0.01 && tuner->getLatencySeconds() < 0.2, "latencia informada");
            if (clip != nullptr && tuner != nullptr)
            {
                auto out = tmp.getChildFile ("voz_afinada.wav");
                // Median pitch (YIN) of the render between 1 and 2.5 s
                auto renderHz = [&]
                {
                    p.exportWav (out);
                    std::unique_ptr<juce::AudioFormatReader> rd (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (out));
                    if (rd == nullptr) return 0.0;
                    juce::AudioBuffer<float> b (1, (int) (1.5 * rd->sampleRate));
                    rd->read (&b, 0, b.getNumSamples(), (juce::int64) rd->sampleRate, true, false);
                    std::vector<double> found;
                    for (int pos = 0; pos + 2048 <= b.getNumSamples(); pos += 1024)
                        if (auto hz = PD::detect (b.getReadPointer (0, pos), 2048, rd->sampleRate); hz > 0.0f)
                            found.push_back (hz);
                    if (found.empty()) return 0.0;
                    std::sort (found.begin(), found.end());
                    return found[found.size() / 2];
                };
                tuner->amountParam->setParameter (0.0f, juce::sendNotification);
                const auto dry = renderHz();
                check (std::abs (dry - 455.0) < 1.0, "sem correcao fica em 455 Hz (" + juce::String (dry, 1) + ")");

                tuner->amountParam->setParameter (1.0f, juce::sendNotification);
                tuner->speedParam->setParameter (0.0f, juce::sendNotification);
                tuner->scaleParam->setParameter (0.0f, juce::sendNotification);
                const auto chromatic = renderHz();
                check (std::abs (chromatic - 466.16) < 1.5, "cromatica leva 455 Hz para La# 466 (" + juce::String (chromatic, 1) + ")");

                tuner->scaleParam->setParameter (1.0f, juce::sendNotification);   // C major
                tuner->keyParam->setParameter (0.0f, juce::sendNotification);
                const auto major = renderHz();
                check (std::abs (major - 440.0) < 1.5, "do maior leva 455 Hz para La 440 (" + juce::String (major, 1) + ")");

                tuner->speedParam->setParameter (120.0f, juce::sendNotification);
                const auto slow = renderHz();
                check (std::abs (slow - 440.0) < 2.0, "correcao suave chega na nota (" + juce::String (slow, 1) + ")");

                tuner->amountParam->setParameter (0.5f, juce::sendNotification);
                const auto half = renderHz();
                check (std::abs (half - 447.4) < 1.5, "correcao 50% fica no meio (" + juce::String (half, 1) + ")");

                // Latency is compensated: the tone still starts at 0 s
                tuner->amountParam->setParameter (1.0f, juce::sendNotification);
                p.exportWav (out);
                check (analyse (engine, out, 0.0, 0.05).rms > 0.05f, "sem atraso no inicio");
                check (tuner->getTargetMidi() >= -1, "nota alvo para a tela");

                // A sliding, wobbly voice ends up on one steady note, without clicks
                tuner->speedParam->setParameter (0.0f, juce::sendNotification);
                auto slideFile = tmp.getChildFile ("voz_deslizando.wav");
                double phase = 0.0;
                writeWav (slideFile, 3.0, [&phase] (double t)
                {
                    const double hz = 428.0 + 12.0 * t + 4.0 * std::sin (2.0 * juce::MathConstants<double>::pi * 5.5 * t);
                    phase += 2.0 * juce::MathConstants<double>::pi * hz / 44100.0;
                    return (float) (0.4 * std::sin (phase) + 0.15 * std::sin (2 * phase) + 0.08 * std::sin (3 * phase));
                });
                clip->removeFromParent();
                clip = p.importAudio (*voice, slideFile, te::TimePosition());
                if (clip != nullptr && imp::AudioClips::isFollowingTempo (*clip))
                    imp::AudioClips::setFollowTempo (*clip, false);   // the wobble can look like a beat
                p.exportWav (out);
                std::unique_ptr<juce::AudioFormatReader> rd (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (out));
                std::unique_ptr<juce::AudioFormatReader> rdIn (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (slideFile));
                if (rd != nullptr && rdIn != nullptr)
                {
                    juce::AudioBuffer<float> b (1, (int) (2.6 * rd->sampleRate)), in (1, b.getNumSamples());
                    rd->read (&b, 0, b.getNumSamples(), (juce::int64) (0.2 * rd->sampleRate), true, false);
                    rdIn->read (&in, 0, in.getNumSamples(), (juce::int64) (0.2 * rd->sampleRate), true, false);
                    int onNote = 0, frames = 0;
                    for (int pos = 0; pos + 2048 <= b.getNumSamples(); pos += 512, ++frames)
                        if (std::abs (PD::detect (b.getReadPointer (0, pos), 2048, rd->sampleRate) - 440.0) < 3.0) ++onNote;
                    check (onNote > frames * 0.85, "voz deslizando fica no La (" + juce::String (onNote) + "/" + juce::String (frames) + ")");
                    auto maxStep = [] (const juce::AudioBuffer<float>& x)
                    {
                        float m = 0.0f;
                        for (int i = 1; i < x.getNumSamples(); ++i) m = std::max (m, std::abs (x.getSample (0, i) - x.getSample (0, i - 1)));
                        return m;
                    };
                    check (maxStep (b) < maxStep (in) * 1.3f, "sem estalos (" + juce::String (maxStep (b), 3) + " / " + juce::String (maxStep (in), 3) + ")");
                }
                tuner->speedParam->setParameter (120.0f, juce::sendNotification);
                if (auto keep = juce::SystemStats::getEnvironmentVariable ("IMP_TEST_KEEP_DIR", {}); keep.isNotEmpty())
                {
                    juce::File (keep).createDirectory();
                    slideFile.copyFileTo (juce::File (keep).getChildFile (slideFile.getFileName()));
                    p.saveAs (juce::File (keep).getChildFile ("afinador.impdaw"));
                }

                // Saved with the project
                auto state = tuner->state.createCopy();
                check ((int) state.getProperty ("scale") == 1 && std::abs ((float) state.getProperty ("speedMs") - 120.0f) < 0.01f, "ajustes salvos");
            }
        }

        std::cout << "Audio para MIDI" << std::endl;
        {
            namespace PD = imp::PitchDetect;
            namespace AM = imp::AudioToMidi;
            imp::Project p (engine);
            p.createNew (false);
            check (juce::approximatelyEqual (p.getBpm(), 120.0), "120 BPM");

            // A sung-like melody: C4 E4 G4 C5, half a second each with short gaps
            const int melody[] = { 60, 64, 67, 72 };
            auto melodyFile = tmp.getChildFile ("melodia.wav");
            double ph = 0.0;
            writeWav (melodyFile, 2.0, [&] (double t)
            {
                const int idx = std::min (3, (int) (t / 0.5));
                const double inNote = t - idx * 0.5;
                if (inNote > 0.45) return 0.0f;
                const double hz = PD::midiToHz (melody[idx]) * (1.0 + 0.003 * std::sin (2.0 * juce::MathConstants<double>::pi * 5.0 * t));
                ph += 2.0 * juce::MathConstants<double>::pi * hz / 44100.0;
                const double envl = std::min (1.0, inNote / 0.01) * std::min (1.0, (0.45 - inNote) / 0.02);
                return (float) (envl * (0.4 * std::sin (ph) + 0.2 * std::sin (2 * ph) + 0.1 * std::sin (3 * ph)));
            });
            auto voice = p.addAudioTrack ("Voz");
            auto clip = p.importAudio (*voice, melodyFile, te::TimePosition::fromSeconds (2.0));   // starts at beat 4
            if (clip != nullptr && imp::AudioClips::isFollowingTempo (*clip))
                imp::AudioClips::setFollowTempo (*clip, false);
            check (clip != nullptr, "melodia importada");
            if (clip != nullptr)
            {
                juce::AudioBuffer<float> rendered;
                double sr = 0;
                check (AM::renderClip (*clip, rendered, sr) && std::abs (rendered.getNumSamples() / sr - 2.0) < 0.05, "clipe renderizado como soa");

                const auto tracksBefore = p.getTracks().size();
                juce::String why;
                auto midi = AM::convert (p, *clip, AM::Mode::melody, &why);
                check (midi != nullptr, "melodia virou MIDI " + why);
                check (p.getTracks().size() == tracksBefore + 1 && midi != nullptr
                       && imp::getTrackKind (*dynamic_cast<te::AudioTrack*> (midi->getTrack())) == imp::TrackKind::instrument, "nova faixa de instrumento");
                if (midi != nullptr)
                {
                    check (std::abs (midi->getStartBeat().inBeats() - 4.0) < 0.01 && std::abs (midi->getLengthInBeats().inBeats() - 4.0) < 0.05, "clipe no mesmo lugar");
                    auto& seq = midi->getSequence();
                    check (seq.getNumNotes() == 4, "4 notas (" + juce::String (seq.getNumNotes()) + ")");
                    for (int i = 0; i < std::min (4, seq.getNumNotes()); ++i)
                    {
                        auto n = seq.getNotes()[i];
                        check (n->getNoteNumber() == melody[i], "nota " + juce::String (i + 1) + " = " + juce::String (n->getNoteNumber()));
                        check (std::abs (n->getStartBeat().inBeats() - i) < 0.1, "nota " + juce::String (i + 1) + " no tempo (" + juce::String (n->getStartBeat().inBeats(), 2) + ")");
                        check (std::abs (n->getLengthBeats().inBeats() - 0.9) < 0.15, "nota " + juce::String (i + 1) + " com a duracao certa (" + juce::String (n->getLengthBeats().inBeats(), 2) + ")");
                    }
                    // Transposed clip: the MIDI follows what you hear
                    imp::AudioClips::setTranspose (*clip, 2.0f);
                    if (auto up = AM::convert (p, *clip, AM::Mode::melody))
                    {
                        juce::Array<int> heard;   // the stretcher's first few ms may still be untransposed
                        for (auto n : up->getSequence().getNotes())
                            if (n->getLengthBeats().inBeats() > 0.5) heard.add (n->getNoteNumber());
                        check (heard == juce::Array<int> ({ 62, 66, 69, 74 }), "clipe transposto: MIDI transposto");
                    }
                    imp::AudioClips::setTranspose (*clip, 0.0f);
                }
            }

            // A beat made from the kit: kick, hat, snare, hat...
            auto kit = imp::DrumKit::getOrCreate (tmp.getChildFile ("kit"));
            auto loadKit = [&] (const juce::String& file)
            {
                juce::AudioBuffer<float> b;
                for (auto& k : kit)
                    if (k.file.getFileName() == file)
                        if (std::unique_ptr<juce::AudioFormatReader> r (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (k.file)); r != nullptr)
                        {
                            b.setSize (1, (int) r->lengthInSamples);
                            r->read (&b, 0, b.getNumSamples(), 0, true, false);
                        }
                return b;
            };
            const auto kickS = loadKit ("kick.wav"), snareS = loadKit ("snare.wav"), hatS = loadKit ("hat_closed.wav");
            struct Hit { double time; int note; };
            const std::vector<Hit> beat { { 0.0, 36 }, { 0.25, 42 }, { 0.5, 38 }, { 0.75, 42 }, { 1.0, 36 }, { 1.25, 36 }, { 1.5, 38 }, { 1.75, 42 } };
            juce::AudioBuffer<float> mix (1, (int) (2.2 * 44100));
            mix.clear();
            for (auto& h : beat)
            {
                auto& src = h.note == 36 ? kickS : (h.note == 38 ? snareS : hatS);
                const int at = (int) (h.time * 44100);
                const int n = std::min (src.getNumSamples(), mix.getNumSamples() - at);
                if (n > 0) mix.addFrom (0, at, src, 0, 0, std::min (n, (int) (0.24 * 44100)), 0.7f);
            }
            auto beatFile = tmp.getChildFile ("beatbox.wav");
            writeWav (beatFile, 2.2, [&mix] (double t) { return mix.getSample (0, std::min (mix.getNumSamples() - 1, (int) (t * 44100))); });
            auto drumsClip = p.importAudio (*voice, beatFile, te::TimePosition::fromSeconds (6.0));
            if (drumsClip != nullptr && imp::AudioClips::isFollowingTempo (*drumsClip))
                imp::AudioClips::setFollowTempo (*drumsClip, false);
            check (drumsClip != nullptr, "batida importada");
            if (drumsClip != nullptr)
            {
                juce::String why;
                auto midi = AM::convert (p, *drumsClip, AM::Mode::drums, &why);
                check (midi != nullptr, "batida virou MIDI " + why);
                if (midi != nullptr)
                {
                    auto track = dynamic_cast<te::AudioTrack*> (midi->getTrack());
                    check (track != nullptr && imp::getTrackKind (*track) == imp::TrackKind::drums && track->getClips().size() == 1, "nova faixa de bateria so com o clipe");
                    auto& seq = midi->getSequence();
                    check (seq.getNumNotes() == (int) beat.size(), "8 batidas (" + juce::String (seq.getNumNotes()) + ")");
                    int right = 0, onTime = 0;
                    for (int i = 0; i < std::min ((int) beat.size(), seq.getNumNotes()); ++i)
                    {
                        auto n = seq.getNotes()[i];
                        if (n->getNoteNumber() == beat[(size_t) i].note) ++right;
                        else std::cout << "    batida " << i << ": " << n->getNoteNumber() << " em vez de " << beat[(size_t) i].note << std::endl;
                        if (std::abs (n->getStartBeat().inBeats() - beat[(size_t) i].time * 2.0) < 0.05) ++onTime;
                    }
                    check (right == (int) beat.size(), "bumbo, caixa e chimbal reconhecidos (" + juce::String (right) + "/8)");
                    check (onTime == (int) beat.size(), "batidas no tempo (" + juce::String (onTime) + "/8)");
                    check (seq.getNumNotes() > 1 && seq.getNotes()[1]->getVelocity() < seq.getNotes()[0]->getVelocity(), "chimbal mais fraco que o bumbo");
                }
            }

            if (auto keep = juce::SystemStats::getEnvironmentVariable ("IMP_TEST_KEEP_DIR", {}); keep.isNotEmpty())
            {
                juce::File (keep).createDirectory();
                p.saveAs (juce::File (keep).getChildFile ("audio-midi.impdaw"));
            }

            // Silence gives a clear message and no track
            auto silent = tmp.getChildFile ("silencio.wav");
            writeWav (silent, 1.0, [] (double) { return 0.0f; });
            if (auto s = p.importAudio (*voice, silent, te::TimePosition::fromSeconds (12.0)))
            {
                const auto before = p.getTracks().size();
                juce::String why;
                check (AM::convert (p, *s, AM::Mode::melody, &why) == nullptr && why.isNotEmpty() && p.getTracks().size() == before, "silencio: nada criado");
            }
        }

        std::cout << "Edicao de audio por trecho" << std::endl;
        {
            namespace CE = imp::ClipEdit;
            // Tone (amplitude rising 0.2 -> 0.6) for 1 s, 1 s of silence, then a tone at 0.3
            auto src = tmp.getChildFile ("trechos.wav");
            writeWav (src, 3.0, [] (double t)
            {
                const double s = std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * t);
                if (t < 1.0) return (float) ((0.2 + 0.4 * t) * s);
                if (t < 2.0) return 0.0f;
                return (float) (0.3 * s);
            });
            struct Setup { std::unique_ptr<imp::Project> p; te::AudioTrack* track = nullptr; te::WaveAudioClip* clip = nullptr; };
            auto setup = [&]
            {
                Setup s;
                s.p = std::make_unique<imp::Project> (engine);
                s.p->createNew (false);
                s.p->setMasterLimiterEnabled (false);
                s.track = s.p->addAudioTrack ("Edicao");
                s.clip = s.p->importAudio (*s.track, src, te::TimePosition());
                if (s.clip != nullptr && imp::AudioClips::isFollowingTempo (*s.clip))
                    imp::AudioClips::setFollowTempo (*s.clip, false);
                return s;
            };
            auto clipsOf = [] (te::AudioTrack& t)
            {
                juce::Array<std::pair<double, double>> r;
                for (auto c : t.getClips()) r.add ({ c->getPosition().getStart().inSeconds(), c->getPosition().getEnd().inSeconds() });
                std::sort (r.begin(), r.end());
                return r;
            };
            auto near = [] (double a, double b) { return std::abs (a - b) < 0.002; };
            auto render = [&] (Setup& s)
            {
                juce::AudioBuffer<float> b;
                auto f = tmp.getChildFile ("trechos-render.wav");
                s.p->exportWav (f);
                if (std::unique_ptr<juce::AudioFormatReader> rd (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (f)); rd != nullptr)
                {
                    b.setSize (1, (int) rd->lengthInSamples);
                    rd->read (&b, 0, b.getNumSamples(), 0, true, false);
                }
                return b;
            };
            auto rms = [] (const juce::AudioBuffer<float>& b, double from, double to)
            {
                const int a = (int) (from * 44100), n = (int) ((to - from) * 44100);
                return a + n <= b.getNumSamples() ? b.getRMSLevel (0, a, n) : -1.0f;
            };
            auto range = [] (double a, double b) { return te::TimeRange (te::TimePosition::fromSeconds (a), te::TimePosition::fromSeconds (b)); };

            {
                auto s = setup();
                auto middle = s.clip != nullptr ? CE::isolate (*s.clip, range (0.5, 1.5)) : nullptr;
                auto c = clipsOf (*s.track);
                check (middle != nullptr && c.size() == 3 && near (c[1].first, 0.5) && near (c[1].second, 1.5)
                       && near (middle->getPosition().getStart().inSeconds(), 0.5), "isolar um trecho divide o clipe em 3");
            }
            {
                auto s = setup();
                auto after = s.clip != nullptr ? CE::removeRange (*s.clip, range (1.0, 2.0), true) : nullptr;
                auto c = clipsOf (*s.track);
                check (after != nullptr && c.size() == 2 && near (c[0].second, 1.0) && near (c[1].first, 1.0) && near (c[1].second, 2.0),
                       "cortar fecha o buraco");
                auto b = render (s);
                check (rms (b, 1.2, 1.8) > 0.15f && rms (b, 0.2, 0.8) > 0.1f, "depois do corte o som continua sem pausa");
            }
            {
                auto s = setup();
                if (s.clip != nullptr) CE::removeRange (*s.clip, range (0.25, 0.75), false);
                auto c = clipsOf (*s.track);
                check (c.size() == 2 && near (c[0].second, 0.25) && near (c[1].first, 0.75) && near (c[1].second, 3.0), "silenciar deixa o buraco");
                auto b = render (s);
                check (rms (b, 0.3, 0.7) < 0.001f && rms (b, 0.8, 0.95) > 0.2f, "o trecho silenciado fica mudo");
            }
            {
                auto s = setup();
                auto kept = s.clip != nullptr ? CE::keepRange (*s.clip, range (2.0, 3.0)) : nullptr;
                auto c = clipsOf (*s.track);
                check (kept != nullptr && c.size() == 1 && near (c[0].first, 2.0) && near (c[0].second, 3.0), "manter so a selecao");
            }
            {
                auto s = setup();
                auto piece = s.clip != nullptr ? CE::changeGainInRange (*s.clip, range (2.0, 3.0), -6.0f) : nullptr;
                auto b = render (s);
                // Tone at 0.3 vs the first tone at 0.4 (t = 0.5 s): -2.5 dB, plus the -6 dB
                const float relDb = juce::Decibels::gainToDecibels (rms (b, 2.2, 2.8) / rms (b, 0.45, 0.55));
                check (piece != nullptr && std::abs (piece->getGainDB() + 6.0f) < 0.01f
                       && std::abs (relDb - (juce::Decibels::gainToDecibels (0.3f / 0.4f) - 6.0f)) < 0.5f,
                       "ganho so no trecho");
            }
            {
                auto s = setup();
                auto piece = s.clip != nullptr ? CE::normaliseRange (*s.clip, range (2.0, 3.0)) : nullptr;
                juce::AudioBuffer<float> b;
                double sr = 0.0;
                if (piece != nullptr) imp::AudioToMidi::renderClip (*piece, b, sr, false);
                const float peak = b.getNumSamples() > 0 ? b.getMagnitude (0, b.getNumSamples()) : 0.0f;
                check (piece != nullptr && std::abs (juce::Decibels::gainToDecibels (peak) + 0.3f) < 0.3f, "normalizar o trecho (" + juce::String (juce::Decibels::gainToDecibels (peak), 2) + " dB)");
            }
            {
                auto s = setup();
                auto piece = s.clip != nullptr ? CE::reverseRange (*s.clip, range (0.0, 1.0)) : nullptr;
                auto b = render (s);
                check (piece != nullptr && piece->getIsReversed() && rms (b, 0.02, 0.12) > rms (b, 0.85, 0.95) * 1.5f
                       && rms (b, 2.2, 2.8) > 0.15f, "inverter so o trecho (comeca forte e enfraquece)");
            }
            {
                auto s = setup();
                juce::AudioBuffer<float> mono (1, 3 * 44100);
                for (int i = 0; i < mono.getNumSamples(); ++i)
                    mono.setSample (0, i, (i < 44100 || i >= 2 * 44100) ? 0.3f * (float) std::sin (i * 0.06) : 0.0f);
                auto sil = CE::findSilences (mono, 44100.0);
                check (sil.size() == 1 && std::abs (sil[0].getStart() - 1.0) < 0.02 && std::abs (sil[0].getEnd() - 2.0) < 0.02, "acha o silencio");
                const int removed = s.clip != nullptr ? CE::removeSilences (*s.clip) : 0;
                auto c = clipsOf (*s.track);
                check (removed == 1 && c.size() == 2 && c[0].second > 1.0 && c[0].second < 1.05 && c[1].first > 1.95 && c[1].first < 2.0,
                       "remover silencios corta so a parte quieta (" + juce::String (removed) + ")");
            }
            {
                auto s = setup();
                if (s.clip != nullptr)
                {
                    imp::AudioClips::setFollowTempo (*s.clip, true, 100.0);   // stretched: the source peak alone is not enough
                    imp::ClipEdit::normalise (*s.clip);
                    juce::AudioBuffer<float> b;
                    double sr = 0.0;
                    imp::AudioToMidi::renderClip (*s.clip, b, sr, false);
                    const float peak = b.getMagnitude (0, b.getNumSamples());
                    check (std::abs (juce::Decibels::gainToDecibels (peak) + 0.3f) < 0.5f, "normalizar clipe esticado (" + juce::String (juce::Decibels::gainToDecibels (peak), 2) + " dB)");
                }
            }
        }

        std::cout << "Esticar clipe" << std::endl;
        {
            auto src = tmp.getChildFile ("esticar.wav");
            writeWav (src, 2.0, [] (double t) { return (float) (0.4 * std::sin (2.0 * juce::MathConstants<double>::pi * (t < 1.0 ? 440.0 : 660.0) * t)); });
            auto hzIn = [] (const juce::AudioBuffer<float>& b, double sr, double from, double to)
            {
                const int a = (int) (from * sr), e = std::min (b.getNumSamples(), (int) (to * sr));
                int crossings = 0;
                for (int i = a + 1; i < e; ++i)
                    if ((b.getSample (0, i - 1) < 0.0f) != (b.getSample (0, i) < 0.0f)) ++crossings;
                return e > a ? crossings / 2.0 / ((e - a) / sr) : 0.0;
            };
            imp::Project p (engine);
            p.createNew (false);
            p.setBpm (120.0);
            auto t = p.addAudioTrack ("Esticar");
            auto clip = p.importAudio (*t, src, te::TimePosition());
            if (clip != nullptr && imp::AudioClips::isFollowingTempo (*clip))
                imp::AudioClips::setFollowTempo (*clip, false);
            check (clip != nullptr, "clipe para esticar");
            if (clip != nullptr)
            {
                juce::AudioBuffer<float> b;
                double sr = 0.0;
                check (imp::AudioClips::stretchTo (*clip, te::TimeDuration::fromSeconds (3.0)) && std::abs (clip->getPosition().getLength().inSeconds() - 3.0) < 0.01,
                       "esticar para 3 s");
                imp::AudioToMidi::renderClip (*clip, b, sr);
                check (std::abs (b.getNumSamples() / sr - 3.0) < 0.05, "o som dura 3 s");
                const double a = hzIn (b, sr, 0.3, 1.2), c = hzIn (b, sr, 1.8, 2.7);
                check (std::abs (a - 440.0) < 8.0 && std::abs (c - 660.0) < 10.0, "esticado sem mudar a altura (" + juce::String (a, 0) + " / " + juce::String (c, 0) + " Hz)");

                check (imp::AudioClips::stretchTo (*clip, te::TimeDuration::fromSeconds (1.0)), "encolher para 1 s");
                imp::AudioToMidi::renderClip (*clip, b, sr);
                check (std::abs (b.getNumSamples() / sr - 1.0) < 0.05 && std::abs (hzIn (b, sr, 0.1, 0.4) - 440.0) < 10.0 && std::abs (hzIn (b, sr, 0.6, 0.9) - 660.0) < 12.0,
                       "encolhido sem mudar a altura");

                // A piece that starts in the middle of the file keeps playing from there
                imp::AudioClips::stretchTo (*clip, te::TimeDuration::fromSeconds (2.0));
                auto right = dynamic_cast<te::WaveAudioClip*> (imp::ClipEdit::split (*clip, te::TimePosition::fromSeconds (1.0)));
                check (right != nullptr && imp::AudioClips::stretchTo (*right, te::TimeDuration::fromSeconds (2.0)), "esticar um pedaco");
                if (right != nullptr)
                {
                    imp::AudioToMidi::renderClip (*right, b, sr);
                    const double hz = hzIn (b, sr, 0.2, 1.8);
                    check (std::abs (b.getNumSamples() / sr - 2.0) < 0.05 && std::abs (hz - 660.0) < 12.0, "pedaco esticado toca a parte certa (" + juce::String (hz, 0) + " Hz)");
                }
                auto loopClip = p.importAudio (*t, src, te::TimePosition::fromSeconds (10.0));
                if (loopClip != nullptr)
                {
                    imp::AudioClips::setLooping (*loopClip, true);
                    check (! imp::AudioClips::stretchTo (*loopClip, te::TimeDuration::fromSeconds (4.0)), "clipe em loop nao estica");
                }
            }
        }

        std::cout << "Quantizar audio" << std::endl;
        {
            namespace AQ = imp::AudioQuantize;
            // Hits a little off the beat (120 BPM: a beat every 0.5 s)
            const double hits[] = { 0.0, 0.53, 0.96, 1.56, 2.0, 2.47, 3.05, 3.5 };
            auto src = tmp.getChildFile ("fora-do-tempo.wav");
            writeWav (src, 4.0, [&hits] (double t)
            {
                float v = 0.0f;
                for (auto h : hits)
                    if (t >= h && t < h + 0.12)
                        v += (float) (0.7 * std::exp (-(t - h) * 40.0) * std::sin (2.0 * juce::MathConstants<double>::pi * 180.0 * (t - h)));
                return v;
            });
            imp::Project p (engine);
            p.createNew (false);
            p.setBpm (120.0);
            p.setMasterLimiterEnabled (false);
            auto t = p.addAudioTrack ("Quantizar");
            auto clip = p.importAudio (*t, src, te::TimePosition::fromSeconds (2.0));
            if (clip != nullptr && imp::AudioClips::isFollowingTempo (*clip))
                imp::AudioClips::setFollowTempo (*clip, false);
            check (clip != nullptr, "clipe fora do tempo");
            auto onsets = [&]
            {
                juce::Array<double> r;
                auto f = tmp.getChildFile ("quantizado.wav");
                p.exportWav (f);
                std::unique_ptr<juce::AudioFormatReader> rd (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (f));
                if (rd == nullptr) return r;
                juce::AudioBuffer<float> b (1, (int) rd->lengthInSamples);
                rd->read (&b, 0, b.getNumSamples(), 0, true, false);
                const double sr = rd->sampleRate;
                double last = -1.0;
                for (int i = 0; i < b.getNumSamples(); ++i)
                    if (std::abs (b.getSample (0, i)) > 0.05f && i / sr - last > 0.2)
                        r.add ((last = i / sr) - 2.0);   // relative to where the clip starts
                return r;
            };
            auto describe = [] (const juce::Array<double>& a) { juce::String s; for (auto x : a) s << juce::String (x, 3) << " "; return s.trim(); };
            if (clip != nullptr)
            {
                const auto found = AQ::findOnsets (*clip);
                bool foundAll = found.size() == 8;
                for (int i = 0; foundAll && i < 8; ++i) foundAll = std::abs (found[i] - hits[i]) < 0.005;
                check (foundAll, "acha o ataque das 8 batidas (" + describe (found) + ")");

                const auto before = onsets();
                p.getUndoManager().beginNewTransaction();
                auto pieces = AQ::quantize (*clip, 1.0);
                check (pieces.size() == 8 && t->getClips().size() == 8, "um pedaco por batida (" + juce::String (pieces.size()) + ")");
                auto on = onsets();
                int onGrid = 0;
                for (auto o : on) if (std::abs (o - std::round (o * 2.0) / 2.0) < 0.003) ++onGrid;
                check (on.size() == 8 && onGrid == 8, "batidas exatamente no tempo (" + describe (on) + ")");
                check (pieces.size() == 8 && std::abs (pieces.getLast()->getPosition().getEnd().inSeconds() - 6.0) < 0.06, "o fim continua no lugar");

                p.getUndoManager().beginNewTransaction();
                p.getUndoManager().undo();
                const auto back = onsets();
                check (t->getClips().size() == 1 && back.size() == 8 && std::abs (back[3] - before[3]) < 0.002, "desfazer volta ao clipe inteiro");

                auto whole = dynamic_cast<te::WaveAudioClip*> (t->getClips().getFirst());
                if (whole != nullptr)
                {
                    AQ::quantize (*whole, 1.0, 0.5f);
                    on = onsets();
                    check (on.size() == 8 && std::abs (on[3] - 1.53) < 0.003 && std::abs (on[6] - 3.025) < 0.003, "forca 50% leva metade do caminho (" + describe (on) + ")");
                }
            }

            // A clip that follows the project tempo: hits go to the grid of the song
            imp::Project p2 (engine);
            p2.createNew (false);
            p2.setBpm (100.0);
            auto t2 = p2.addAudioTrack ("Esticado");
            auto c2 = p2.importAudio (*t2, src, te::TimePosition());
            if (c2 != nullptr)
            {
                imp::AudioClips::setFollowTempo (*c2, true, 120.0);
                auto pieces = AQ::quantize (*c2, 1.0);
                int onGrid = 0;
                for (auto piece : pieces)
                {
                    const double beat = p2.getEdit().tempoSequence.toBeats (piece->getPosition().getStart()).inBeats();
                    if (std::abs (beat - std::round (beat)) < 0.01) ++onGrid;
                }
                check (pieces.size() == 8 && onGrid == 8, "clipe que segue o andamento: pedacos nas batidas do projeto (" + juce::String (onGrid) + ")");
            }
        }

        std::cout << "Modelos de projeto" << std::endl;
        {
            namespace T = imp::Templates;
            check (T::getAll().size() == 12, "12 modelos (5 beats, 5 musicas com voz, exemplo e vazio)");
            imp::Project p (engine);
            auto names = [&p]
            {
                juce::StringArray n;
                for (auto t : p.getTracks()) n.add (t->getName());
                return n;
            };
            auto notes = [] (te::AudioTrack& t)
            {
                int n = 0;
                for (auto c : t.getClips())
                    if (auto m = dynamic_cast<te::MidiClip*> (c)) n += m->getSequence().getNumNotes();
                return n;
            };

            T::create (p, T::Kind::beat);
            auto n = names();
            check (n == juce::StringArray { "Bateria", "808", "Pad", "Reverb" } && std::abs (p.getBpm() - 140.0) < 0.01, "beat: " + n.joinIntoString (", "));
            auto tracks = p.getTracks();
            check (tracks.size() == 4 && p.getDrumKit (*tracks[0]) == "808" && notes (*tracks[1]) == 12 && notes (*tracks[2]) >= 12 && p.getSendDb (*tracks[2], 0) > -20.0f, "beat: kit 808, baixo e pad com notas e reverb");
            check (! p.getEdit().hasChangedSinceSaved() && ! p.getUndoManager().canUndo(), "modelo comeca sem alteracoes");
            auto out = tmp.getChildFile ("modelo-beat.wav");
            check (p.exportWav (out).wasOk(), "beat exporta");
            if (std::unique_ptr<juce::AudioFormatReader> rd (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (out)); rd != nullptr)
            {
                juce::AudioBuffer<float> b (2, (int) rd->lengthInSamples);
                rd->read (&b, 0, b.getNumSamples(), 0, true, true);
                check (b.getRMSLevel (0, 0, b.getNumSamples()) > 0.02f, "beat tem som");
            }

            T::create (p, T::Kind::song);
            n = names();
            tracks = p.getTracks();
            check (n == juce::StringArray { "Bateria", "Piano", "Baixo", "Voz", "Reverb" } && std::abs (p.getBpm() - 100.0) < 0.01, "musica com voz: " + n.joinIntoString (", "));
            check (tracks.size() == 5 && p.getDrumKit (*tracks[0]) == "acustico" && notes (*tracks[1]) >= 12 && notes (*tracks[2]) == 12
                   && imp::getTrackKind (*tracks[3]) == imp::TrackKind::audio && p.getSendDb (*tracks[3], 0) > -20.0f,
                   "musica com voz: piano, baixo e voz com reverb");

            // Every style of beat and song: tracks with notes, the voice ready, and sound when exported
            for (auto& info : T::getAll())
            {
                if (info.kind != T::Kind::beat && info.kind != T::Kind::song) continue;
                T::create (p, info.kind, info.variant);
                tracks = p.getTracks();
                int withNotes = 0, voices = 0;
                for (auto t : tracks)
                {
                    if (notes (*t) > 0) ++withNotes;
                    if (imp::getTrackKind (*t) == imp::TrackKind::audio && t->getName() == "Voz")
                    {
                        ++voices;
                        bool chain = false;
                        for (auto pl : t->pluginList.getPlugins()) chain = chain || imp::VocalChains::isChainPlugin (*pl);
                        check (chain, info.name + ": voz com a cadeia pronta");
                    }
                }
                check (withNotes >= 2 && p.getReturnTracks().size() == 1 && p.getEdit().getUndoManager().getNumActionsInCurrentTransaction() == 0
                       && ! p.getEdit().hasChangedSinceSaved(), info.name + ": " + juce::String (tracks.size()) + " faixas, " + juce::String (withNotes) + " com notas");
                check ((info.kind == T::Kind::song) == (voices == 1), info.name + ": faixa de voz so nas musicas");
                {
                    // The loop is the four bars with the music (it was bars 2 to 5 before)
                    auto loop = p.getEdit().getTransport().getLoopRange();
                    auto& ts = p.getEdit().tempoSequence;
                    check (std::abs (ts.toBeats (loop.getStart()).inBeats()) < 0.01 && std::abs (ts.toBeats (loop.getEnd()).inBeats() - 16.0) < 0.01
                           && p.getEdit().getTransport().looping, info.name + ": loop nos compassos 1 a 4");
                }
                if (auto kit = tracks[0]->pluginList.findFirstPluginOfType<te::SamplerPlugin>())
                {
                    // The sounds really come from the template's kit (they stayed electronic before)
                    const auto kitId = p.getDrumKit (*tracks[0]);
                    const auto folder = juce::File (kit->getSoundMedia (0)).getParentDirectory().getFileName();
                    check (kitId == "eletronico" ? folder == "DrumKit" : folder == kitId, info.name + ": sons do kit " + kitId + " (" + folder + ")");
                }
                auto wav = tmp.getChildFile ("modelo-" + juce::String (info.variant) + ".wav");
                float rms = 0.0f, peak = 0.0f;
                if (p.exportWav (wav).wasOk())
                    if (std::unique_ptr<juce::AudioFormatReader> rd (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (wav)); rd != nullptr)
                    {
                        juce::AudioBuffer<float> b (2, (int) rd->lengthInSamples);
                        rd->read (&b, 0, b.getNumSamples(), 0, true, true);
                        rms = b.getRMSLevel (0, 0, b.getNumSamples());
                        peak = b.getMagnitude (0, b.getNumSamples());
                    }
                check (rms > 0.02f && peak <= 1.0f, info.name + " tem som (rms " + juce::String (rms, 3) + ", pico " + juce::String (peak, 2) + ")");
            }

            // The UI drops its views (which hold tracks) before the old Edit is deleted
            int released = 0;
            bool editAlive = false;
            juce::ReferenceCountedArray<te::Track> held;
            for (auto t : p.getTracks()) held.add (t);
            p.onEditAboutToChange = [&] { ++released; editAlive = ! te::getAllTracks (p.getEdit()).isEmpty(); held.clear(); };
            T::create (p, T::Kind::empty);
            p.onEditAboutToChange = nullptr;
            check (released == 1 && editAlive, "novo projeto avisa a tela antes de apagar o projeto anterior");
            check (p.getTracks().isEmpty(), "vazio nao tem faixas");
            T::create (p, T::Kind::example);
            check (p.getTracks().size() == 3, "exemplo e a demonstracao");
        }

        std::cout << "Editor de afinacao" << std::endl;
        {
            namespace PE = imp::PitchEdit;
            namespace PD = imp::PitchDetect;
            const double sr = 44100.0;
            // A sung line: a sharp C, an E after a short breath, a G with vibrato, a flat D
            struct Sung { double start, length, midi, vibrato; };
            const std::vector<Sung> line { { 0.20, 0.60, 60.3, 0.0 }, { 0.90, 0.50, 64.0, 0.0 }, { 1.45, 0.75, 67.0, 0.4 }, { 2.25, 0.55, 62.8, 0.0 } };
            const int n = (int) (3.0 * sr);
            juce::AudioBuffer<float> voice (1, n);
            voice.clear();
            {
                double phase = 0.0;
                for (int i = 0; i < n; ++i)
                {
                    const double t = i / sr;
                    for (auto& s : line)
                        if (t >= s.start && t < s.start + s.length)
                        {
                            const double midi = s.midi + s.vibrato * std::sin (2.0 * juce::MathConstants<double>::pi * 5.5 * (t - s.start));
                            phase += 2.0 * juce::MathConstants<double>::pi * PD::midiToHz (midi) / sr;
                            const double env = std::min ({ 1.0, (t - s.start) / 0.01, (s.start + s.length - t) / 0.01 });
                            voice.setSample (0, i, (float) (env * (0.4 * std::sin (phase) + 0.15 * std::sin (2 * phase) + 0.08 * std::sin (3 * phase))));
                        }
                }
            }

            auto a = PE::analyse (voice, sr);
            check (a.notes.size() == line.size(), "acha as 4 notas cantadas (" + juce::String ((int) a.notes.size()) + ")");
            if (a.notes.size() == line.size())
            {
                bool timesOk = true, pitchesOk = true;
                for (size_t k = 0; k < line.size(); ++k)
                {
                    timesOk = timesOk && std::abs (a.notes[k].start - line[k].start) < 0.03 && std::abs (a.notes[k].end - (line[k].start + line[k].length)) < 0.03;
                    pitchesOk = pitchesOk && std::abs (a.notes[k].centre - line[k].midi) < 0.1;
                }
                check (timesOk, "inicio e fim das notas");
                check (pitchesOk, "altura de cada nota (" + juce::String (a.notes[0].centre, 2) + ", " + juce::String (a.notes[2].centre, 2) + ", " + juce::String (a.notes[3].centre, 2) + ")");

                // Pitch of a stretch of audio: median and spread of YIN frames
                auto measure = [sr] (const juce::AudioBuffer<float>& b, double from, double to, double* spread = nullptr)
                {
                    std::vector<double> m;
                    for (int pos = (int) (from * sr); pos + 2048 <= (int) (to * sr); pos += 256)
                        if (auto hz = PD::detect (b.getReadPointer (0, pos), 2048, sr); hz > 0.0f)
                            m.push_back (PD::hzToMidi (hz));
                    if (m.empty()) return -1.0;
                    std::sort (m.begin(), m.end());
                    if (spread != nullptr) *spread = m.back() - m.front();
                    return m[m.size() / 2];
                };

                auto notes = a.notes;
                auto same = PE::render (voice, a, notes);
                float diff = 0.0f;
                for (int i = 0; i < n; ++i) diff = std::max (diff, std::abs (same.getSample (0, i) - voice.getSample (0, i)));
                check (diff < 1.0e-4f, "sem edicao o audio sai igual (" + juce::String (diff, 6) + ")");

                notes[1].shift = 2.0f;
                auto up = PE::render (voice, a, notes);
                const double e = measure (up, 0.97, 1.33), c = measure (up, 0.27, 0.73);
                check (std::abs (e - 66.0) < 0.1, "Mi movido 2 semitons vira Fa# (" + juce::String (e, 2) + ")");
                check (std::abs (c - 60.3) < 0.08, "as outras notas ficam como estavam (" + juce::String (c, 2) + ")");
                {
                    // Still starts on time: level in the first 30 ms of the note
                    const auto onset = up.getRMSLevel (0, (int) (0.91 * sr), (int) (0.03 * sr)), before = up.getRMSLevel (0, (int) (0.84 * sr), (int) (0.04 * sr));
                    check (onset > 0.1f && before < 0.02f, "a nota movida continua no mesmo lugar");
                }
                check (std::abs (PE::getEditedPitch (a, notes, a.frameAt (1.1)) - 66.0f) < 0.15f, "curva editada para a tela");

                // The level stays steady where the voice is shifted (no bumps where the reading head jumps)
                auto levelSwing = [sr] (const juce::AudioBuffer<float>& b, double from, double to)
                {
                    float lo = 1.0e9f, hi = -1.0e9f;
                    for (int pos = (int) (from * sr); pos + 1024 <= (int) (to * sr); pos += 256)
                    {
                        const float db = juce::Decibels::gainToDecibels (b.getRMSLevel (0, pos, 1024));
                        lo = std::min (lo, db); hi = std::max (hi, db);
                    }
                    return hi - lo;
                };
                auto down = a.notes;
                down[3].shift = -0.8f;
                auto lower = PE::render (voice, a, down);
                const float swingUp = levelSwing (up, 0.95, 1.35), swingDown = levelSwing (lower, 2.3, 2.75), swingIn = levelSwing (voice, 2.3, 2.75);
                check (swingUp < swingIn + 0.25f && swingDown < swingIn + 0.25f,
                       "nivel estavel na nota movida (" + juce::String (swingUp, 2) + " / " + juce::String (swingDown, 2) + " dB, original " + juce::String (swingIn, 2) + ")");

                double spreadBefore = 0.0, spreadAfter = 0.0;
                measure (voice, 1.55, 2.1, &spreadBefore);
                notes = a.notes;
                notes[2].flatten = 1.0f;
                auto flat = PE::render (voice, a, notes);
                const double g = measure (flat, 1.55, 2.1, &spreadAfter);
                check (spreadAfter < spreadBefore * 0.4 && std::abs (g - 67.0) < 0.1,
                       "achatar tira o vibrato (" + juce::String (spreadBefore, 2) + " -> " + juce::String (spreadAfter, 2) + ")");

                notes = a.notes;
                PE::correctToScale (notes, 0, 1, 1.0f, 0.0f);   // C major
                check (std::abs (notes[0].getEditedCentre() - 60.0) < 0.01 && std::abs (notes[3].getEditedCentre() - 62.0) < 0.01
                       && std::abs (notes[1].shift) < 0.1f, "corrigir na escala: Do e Re no lugar");
                juce::Array<int> only { 3 };
                notes = a.notes;
                PE::correctToScale (notes, 0, 1, 0.5f, 0.5f, &only);
                check (std::abs (notes[0].shift) < 0.001f && std::abs (notes[3].shift + 0.4f) < 0.01f && notes[3].flatten == 0.5f, "corrigir so a nota escolhida, pela metade");

                // On a clip: renders a new file, keeps the original, undo goes back
                imp::Project p (engine);
                p.createNew (false);
                auto track = p.addAudioTrack ("Voz");
                auto file = tmp.getChildFile ("linha_cantada.wav");
                writeWav (file, 3.0, [&voice, sr] (double t) { return voice.getSample (0, std::min (voice.getNumSamples() - 1, (int) std::lround (t * sr))); });
                auto clip = p.importAudio (*track, file, te::TimePosition());
                if (clip != nullptr && imp::AudioClips::isFollowingTempo (*clip))
                    imp::AudioClips::setFollowTempo (*clip, false);
                check (clip != nullptr && PE::canEdit (*clip), "clipe de voz pode ser editado");
                if (clip != nullptr)
                {
                    juce::AudioBuffer<float> original;
                    double rate = 0.0;
                    check (PE::loadOriginal (*clip, original, rate) && original.getNumSamples() == n, "le o arquivo original");
                    auto an = PE::analyse (original, rate);
                    auto edited = an.notes;
                    if (edited.size() > 1) edited[1].shift = 2.0f;
                    auto& um = p.getUndoManager();
                    um.beginNewTransaction();
                    check (PE::apply (*clip, original, an, edited, p.getAudioFolder()), "aplica a edicao");
                    const auto renderedFile = clip->getSourceFileReference().getFile();
                    check (renderedFile != file && renderedFile.existsAsFile() && file.existsAsFile() && PE::getOriginalFile (*clip) == file,
                           "toca um arquivo novo e guarda o original");
                    check (PE::hasEdits (*clip) && PE::getSavedNotes (*clip).size() == an.notes.size()
                           && std::abs (PE::getSavedNotes (*clip)[1].shift - 2.0f) < 0.001f, "notas salvas no clipe");

                    auto out = tmp.getChildFile ("afinacao.wav");
                    p.exportWav (out);
                    if (std::unique_ptr<juce::AudioFormatReader> rd (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (out)); rd != nullptr)
                    {
                        juce::AudioBuffer<float> b (1, (int) rd->lengthInSamples);
                        rd->read (&b, 0, b.getNumSamples(), 0, true, false);
                        const double m = measure (b, 0.97, 1.33);
                        check (std::abs (m - 66.0) < 0.1, "a exportacao sai afinada (" + juce::String (m, 2) + ")");
                    }

                    um.undo();
                    check (clip->getSourceFileReference().getFile() == file && ! PE::hasEdits (*clip), "desfazer volta ao original");
                    um.redo();
                    check (clip->getSourceFileReference().getFile() == renderedFile && PE::hasEdits (*clip), "refazer volta a edicao");

                    // Editing again starts from the original, not from the edited file
                    edited[1].shift = -1.0f;
                    um.beginNewTransaction();
                    PE::apply (*clip, original, an, edited, p.getAudioFolder());
                    check (PE::getOriginalFile (*clip) == file && clip->getSourceFileReference().getFile() != renderedFile, "editar de novo parte do original");

                    PE::revert (*clip);
                    check (clip->getSourceFileReference().getFile() == file && ! PE::hasEdits (*clip), "voltar ao original");

                    imp::AudioClips::setReversed (*clip, true);
                    juce::String why;
                    check (! PE::canEdit (*clip, &why) && why.isNotEmpty(), "clipe invertido nao pode ser editado");
                    imp::AudioClips::setReversed (*clip, false);
                }
            }
        }

        std::cout << "De-esser, gate e cadeias de voz" << std::endl;
        {
            imp::Project p (engine);
            p.createNew (false);
            static constexpr double rate = 44100.0;
            auto process = [&] (te::Plugin& fx, juce::AudioBuffer<float>& b, int block)
            {
                fx.initialise ({ te::TimePosition(), rate, block });
                for (int start = 0; start < b.getNumSamples(); start += block)
                {
                    const int n = std::min (block, b.getNumSamples() - start);
                    te::PluginRenderContext fc (&b, start, n, nullptr, 0.0,
                                                te::TimeRange (te::TimePosition::fromSeconds (start / rate), te::TimeDuration::fromSeconds (n / rate)),
                                                true, false, true, false);
                    fx.applyToBuffer (fc);
                }
            };
            auto level = [] (const juce::AudioBuffer<float>& b, double hz, double from, double len)
            {
                const int a = (int) (from * rate), n = (int) (len * rate);
                const double w = juce::MathConstants<double>::twoPi * hz / rate, k = 2.0 * std::cos (w);
                double s1 = 0, s2 = 0;
                for (int i = a; i < a + n; ++i) { const double s0 = b.getSample (0, i) + k * s1 - s2; s2 = s1; s1 = s0; }
                return std::sqrt (s1 * s1 + s2 * s2 - k * s1 * s2) * 2.0 / n;
            };
            auto dB = [] (double x) { return juce::Decibels::gainToDecibels ((float) x, -200.0f); };

            // A voice-like tone with a burst of hiss (10 kHz, well above the de-esser's split)
            auto makeSibilant = [] (float hissAmp)
            {
                juce::AudioBuffer<float> b (2, (int) (2.0 * rate));
                for (int i = 0; i < b.getNumSamples(); ++i)
                {
                    const double t = i / rate;
                    float x = 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * 300.0 * t);
                    if (t >= 0.6 && t < 0.9) x += hissAmp * (float) std::sin (juce::MathConstants<double>::twoPi * 10000.0 * t);
                    b.setSample (0, i, x);
                    b.setSample (1, i, x);
                }
                return b;
            };

            auto deessPlugin = p.getEdit().getPluginCache().createNewPlugin (imp::DeEsserPlugin::xmlTypeName, {});
            auto deess = dynamic_cast<imp::DeEsserPlugin*> (deessPlugin.get());
            check (deess != nullptr, "de-esser criado");
            if (deess != nullptr)
            {
                auto in = makeSibilant (0.3f), out = in;
                process (*deess, out, 512);
                const double hissCut = dB (level (out, 10000.0, 0.65, 0.2)) - dB (level (in, 10000.0, 0.65, 0.2));
                const double voiceDuring = dB (level (out, 300.0, 0.65, 0.2)) - dB (level (in, 300.0, 0.65, 0.2));
                const double voiceAfter = dB (level (out, 300.0, 1.3, 0.4)) - dB (level (in, 300.0, 1.3, 0.4));
                check (hissCut < -7.0 && hissCut > -11.0, "chiado forte abaixa ate o limite de 10 dB (" + juce::String (hissCut, 1) + " dB)");
                check (std::abs (voiceDuring) < 0.6 && std::abs (voiceAfter) < 0.3,
                       "o resto da voz fica igual (" + juce::String (voiceDuring, 2) + " / " + juce::String (voiceAfter, 2) + " dB)");
                check (deess->getReductionDb() >= 0.0f, "reducao para a tela");

                auto softIn = makeSibilant (0.01f), softOut = softIn;
                process (*deess, softOut, 512);
                const double softCut = dB (level (softOut, 10000.0, 0.65, 0.2)) - dB (level (softIn, 10000.0, 0.65, 0.2));
                check (std::abs (softCut) < 0.6, "chiado fraco (abaixo do limiar) nao muda (" + juce::String (softCut, 2) + " dB)");

                deess->listenParam->setParameter (1.0f, juce::sendNotification);
                auto listen = makeSibilant (0.3f);
                process (*deess, listen, 512);
                check (dB (level (listen, 300.0, 1.3, 0.4)) < -40.0 && level (listen, 10000.0, 0.65, 0.2) > 0.03,
                       "ouvir o chiado: so o que esta sendo tirado");
            }

            auto gatePlugin = p.getEdit().getPluginCache().createNewPlugin (imp::GatePlugin::xmlTypeName, {});
            auto gate = dynamic_cast<imp::GatePlugin*> (gatePlugin.get());
            check (gate != nullptr, "gate criado");
            if (gate != nullptr)
            {
                // Room noise at -60 dB, a sung phrase from 0.5 to 1.0 s
                juce::Random rnd (3);
                juce::AudioBuffer<float> in (2, (int) (2.0 * rate));
                for (int i = 0; i < in.getNumSamples(); ++i)
                {
                    const double t = i / rate;
                    float x = 0.001f * (rnd.nextFloat() * 2.0f - 1.0f);
                    if (t >= 0.5 && t < 1.0) x += 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * 300.0 * t);
                    in.setSample (0, i, x);
                    in.setSample (1, i, x);
                }
                auto out = in;
                process (*gate, out, 256);
                auto rms = [] (const juce::AudioBuffer<float>& b, double from, double len) { return b.getRMSLevel (0, (int) (from * rate), (int) (len * rate)); };
                const double before = dB (rms (out, 0.1, 0.3)) - dB (rms (in, 0.1, 0.3));
                const double after = dB (rms (out, 1.5, 0.4)) - dB (rms (in, 1.5, 0.4));
                const double during = dB (rms (out, 0.52, 0.45)) - dB (rms (in, 0.52, 0.45));
                check (before < -35.0 && after < -35.0, "gate corta o ruido da sala (" + juce::String (before, 1) + " / " + juce::String (after, 1) + " dB)");
                check (std::abs (during) < 0.3, "a frase passa inteira (" + juce::String (during, 2) + " dB)");
                check (dB (rms (out, 0.5, 0.005)) - dB (rms (in, 0.5, 0.005)) > -6.0, "abre rapido no inicio da frase");
                check (dB (rms (out, 1.0, 0.05)) - dB (rms (in, 1.0, 0.05)) > -30.0, "fecha suave depois da frase (sem corte seco)");
            }

            // Ready chains on a vocal track
            namespace VC = imp::VocalChains;
            check (VC::getNames().size() == 3, "3 cadeias de voz");
            auto voice = p.addAudioTrack ("Voz");
            auto chainCount = [&voice]
            {
                int n = 0;
                for (auto pl : voice->pluginList.getPlugins()) if (VC::isChainPlugin (*pl)) ++n;
                return n;
            };
            auto added = VC::apply (p, *voice, VC::Style::pop);
            check (added.size() == 4 && chainCount() == 4, "voz pop: gate, EQ, compressor e de-esser");
            check (dynamic_cast<imp::GatePlugin*> (added[0]) != nullptr && dynamic_cast<imp::DeEsserPlugin*> (added[3]) != nullptr
                   && voice->pluginList.indexOf (added[3]) < voice->pluginList.indexOf (imp::Project::getVolumePlugin (*voice)),
                   "na ordem certa, antes do volume");
            auto comp = dynamic_cast<te::CompressorPlugin*> (added[2]);
            check (comp != nullptr && std::abs (1.0f / comp->ratio.getCurrentValue() - 4.0f) < 0.05f, "compressor 4:1");
            check (p.getReturnTracks().size() == 1 && std::abs (p.getSendDb (*voice, 0) + 14.0f) < 0.1f, "reverb com envio de -14 dB");

            added = VC::apply (p, *voice, VC::Style::rap);
            check (added.size() == 5 && chainCount() == 5 && p.getReturnTracks().size() == 1, "voz rap troca a cadeia (com saturacao) sem outro reverb");
            p.addEffect (*voice, imp::SaturatorPlugin::xmlTypeName);   // the user's own effect
            VC::remove (p, *voice);
            check (chainCount() == 0 && voice->pluginList.findFirstPluginOfType<imp::SaturatorPlugin>() != nullptr, "tirar a cadeia deixa os efeitos do usuario");

            added = VC::apply (p, *voice, VC::Style::podcast);
            check (added.size() == 4, "podcast: sem reverb nem saturacao extra");
            auto file = tmp.getChildFile ("fala.wav");
            writeWav (file, 2.0, [] (double t) { return (float) (t > 0.3 && t < 1.6 ? 0.3 * std::sin (juce::MathConstants<double>::twoPi * 180.0 * t) : 0.0005 * std::sin (t * 9000.0)); });
            p.importAudio (*voice, file, te::TimePosition());
            auto out = tmp.getChildFile ("fala_cadeia.wav");
            check (p.exportWav (out).wasOk() && analyse (engine, out, 0.5, 0.8).rms > 0.05f, "exporta com a cadeia");
        }

        std::cout << "Loudness (LUFS)" << std::endl;
        {
            namespace L = imp::Loudness;
            auto tone = [] (double sr, double seconds, double hz, float amp, int chans, double silentAfter = 1.0e9)
            {
                juce::AudioBuffer<float> b (chans, (int) (seconds * sr));
                for (int i = 0; i < b.getNumSamples(); ++i)
                {
                    const float x = i / sr < silentAfter ? amp * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / sr) : 0.0f;
                    for (int c = 0; c < chans; ++c) b.setSample (c, i, x);
                }
                return b;
            };
            const float stereo = L::measureIntegrated (tone (44100.0, 10.0, 1000.0, 0.1f, 2), 44100.0);
            const float mono = L::measureIntegrated (tone (44100.0, 10.0, 1000.0, 0.1f, 1), 44100.0);
            const float at48 = L::measureIntegrated (tone (48000.0, 10.0, 1000.0, 0.1f, 2), 48000.0);
            check (std::abs (stereo + 20.0f) < 0.1f, "seno de 1 kHz a -20 dBFS em estereo = -20 LUFS (" + juce::String (stereo, 2) + ")");
            check (std::abs (mono + 23.01f) < 0.1f, "o mesmo em mono = -23 LUFS (" + juce::String (mono, 2) + ")");
            check (std::abs (at48 + 20.0f) < 0.1f, "igual em 48 kHz (" + juce::String (at48, 2) + ")");
            const float gated = L::measureIntegrated (tone (44100.0, 20.0, 1000.0, 0.1f, 2, 10.0), 44100.0);
            check (std::abs (gated + 20.0f) < 0.15f, "silencio nao puxa o integrado para baixo (" + juce::String (gated, 2) + ")");
            const float low = L::measureIntegrated (tone (44100.0, 10.0, 25.0, 0.1f, 2), 44100.0);
            check (low < -25.0f, "graves profundos pesam menos (curva K) (" + juce::String (low, 1) + ")");
            juce::AudioBuffer<float> silence (2, 44100);
            silence.clear();
            check (L::measureIntegrated (silence, 44100.0) <= -99.0f, "silencio total");

            L::Meter m;
            m.prepare (44100.0);
            auto b = tone (44100.0, 4.0, 1000.0, 0.1f, 2);
            m.process (b.getReadPointer (0), b.getReadPointer (1), b.getNumSamples());
            check (std::abs (m.getMomentary() + 20.0f) < 0.1f && std::abs (m.getShortTerm() + 20.0f) < 0.1f, "momentaneo e curto prazo");
            check (std::abs (m.getPeakDb() + 20.0f) < 0.05f && std::abs (m.getSecondsMeasured() - 4.0) < 0.15, "pico e tempo medido");
            check (L::getTargets().size() == 4 && L::getTargets()[0].lufs == -14.0f, "metas de loudness");

            imp::Project p (engine);
            p.createNew (true);
            auto lufs = p.getLoudnessMeter();
            check (lufs != nullptr && p.getEdit().getMasterPluginList().getPlugins().getLast() == lufs, "medidor no fim do master");
            if (auto master = p.getEdit().getMasterTrack())
                check (! p.getUserPlugins (*master).contains (lufs), "medidor nao aparece entre os efeitos");
            // Export aimed at a loudness, and one-click mastering
            {
                namespace M = imp::Mastering;
                namespace X = imp::Export;
                auto masterVol = p.getEdit().getMasterVolumePlugin();
                const float volBefore = masterVol->getVolumeDb();
                auto measureFile = [&engine] (const juce::File& f, float& peak)
                {
                    std::unique_ptr<juce::AudioFormatReader> rd (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (f));
                    if (rd == nullptr) return -100.0f;
                    juce::AudioBuffer<float> b ((int) rd->numChannels, (int) rd->lengthInSamples);
                    rd->read (&b, 0, b.getNumSamples(), 0, true, true);
                    peak = imp::Loudness::measurePeakDb (b);
                    return imp::Loudness::measureIntegrated (b, rd->sampleRate);
                };
                X::Settings s;
                s.loudnessTarget = -16.0f;
                auto out = tmp.getChildFile ("alvo.wav");
                float reported = -100.0f, peak = 0.0f;
                check (X::render (p, out, s, nullptr, &reported).wasOk(), "exporta mirando -16 LUFS");
                const float got = measureFile (out, peak);
                check (std::abs (got + 16.0f) < 0.5f && std::abs (reported - got) < 0.05f, "arquivo em -16 LUFS (" + juce::String (got, 2) + ")");
                check (std::abs (masterVol->getVolumeDb() - volBefore) < 0.001f, "volume do master volta ao que era");

                p.setMasterLimiterEnabled (false);
                s.loudnessTarget = -6.0f;
                X::render (p, out, s);
                const float unlimited = measureFile (out, peak);
                check (peak < 0.0f && unlimited < -6.5f, "sem limiter nao distorce (" + juce::String (unlimited, 1) + " LUFS, pico " + juce::String (peak, 2) + ")");
                p.setMasterLimiterEnabled (true);

                juce::AudioBuffer<float> mix;
                double sr = 0.0;
                check (X::renderToBuffer (p, false, true, mix, sr).wasOk() && mix.getNumSamples() > 0, "mix para analise");
                float lowDb = 0, highDb = 0;
                M::measureBalance (mix, sr, lowDb, highDb);
                check (std::isfinite (lowDb) && std::isfinite (highDb), "equilibrio de graves e agudos");

                M::Report rep;
                const auto& spotify = imp::Loudness::getTargets()[0];
                check (M::master (p, spotify, &rep).wasOk(), "masterizar");
                int chain = 0;
                for (auto pl : p.getEdit().getMasterPluginList().getPlugins()) if (M::isMasteringPlugin (*pl)) ++chain;
                check (M::isMastered (p) && chain == 2, "EQ e compressor no master");
                check (std::abs (rep.finalLufs + 14.0f) < 0.5f && rep.finalPeakDb <= -0.8f,
                       "chega em -14 LUFS sem passar do teto (" + juce::String (rep.finalLufs, 2) + " LUFS, pico " + juce::String (rep.finalPeakDb, 2) + ", mix " + juce::String (rep.mixLufs, 1) + ")");
                check (std::abs (rep.lowShelfDb) <= 3.0f && std::abs (rep.highShelfDb) <= 3.0f, "EQ suave");
                M::master (p, imp::Loudness::getTargets()[1], &rep);
                chain = 0;
                for (auto pl : p.getEdit().getMasterPluginList().getPlugins()) if (M::isMasteringPlugin (*pl)) ++chain;
                check (chain == 2 && std::abs (rep.finalLufs + 16.0f) < 0.5f, "de novo, com outra meta, troca a masterizacao (" + juce::String (rep.finalLufs, 2) + ")");
                M::remove (p);
                check (! M::isMastered (p) && dynamic_cast<imp::LimiterPlugin*> (p.getMasterLimiter())->gainParam->getCurrentValue() == 0.0f, "tirar a masterizacao");

                // Louder than the mix with the limiter on: the limiter is pushed, the peaks stay under the ceiling
                check (masterVol->getPanLaw() == te::PanLawLinear && std::abs (volBefore) < 0.001f, "fader do master em 0 dB, sem perda de pan law");
                auto lim = dynamic_cast<imp::LimiterPlugin*> (p.getMasterLimiter());
                const float limGain = lim->gainParam->getCurrentValue(), limCeiling = lim->ceilingParam->getCurrentValue(), faderNow = masterVol->getVolumeDb();
                s.loudnessTarget = -9.0f;
                s.loudnessCeilingDb = -0.5f;
                check (X::render (p, out, s, nullptr, &reported).wasOk(), "exporta mirando -9 LUFS");
                const float loud = measureFile (out, peak);
                check (std::abs (loud + 9.0f) < 0.7f && peak <= -0.4f,
                       "limiter empurrado: -9 LUFS e pico no teto (" + juce::String (loud, 2) + " LUFS, pico " + juce::String (peak, 2) + ")");
                check (lim->gainParam->getCurrentValue() == limGain && lim->ceilingParam->getCurrentValue() == limCeiling
                       && std::abs (masterVol->getVolumeDb() - faderNow) < 0.001f, "limiter e fader voltam ao que eram");

                // The live meter reads what the file will have
                if (engine.getDeviceManager().deviceManager.getCurrentAudioDevice() != nullptr)
                {
                    p.setLoopRangeBars (1, 2);   // 4 s at 120 BPM
                    p.setLooping (true);
                    juce::AudioBuffer<float> loopMix;
                    check (X::renderToBuffer (p, true, true, loopMix, sr).wasOk(), "render do loop");
                    const float rendered = imp::Loudness::measureIntegrated (loopMix, sr);
                    auto& transport = p.getEdit().getTransport();
                    transport.setPosition (te::TimePosition());
                    transport.play (false);
                    juce::MessageManager::getInstance()->runDispatchLoopUntil (8500);
                    transport.stop (false, false);
                    const float live = p.getLoudnessMeter()->getIntegrated() + masterVol->getVolumeDb();
                    check (std::abs (live - rendered) < 1.0f && p.getLoudnessMeter()->getSecondsMeasured() > 6.0,
                           "medidor ao vivo bate com o arquivo (" + juce::String (live, 2) + " x " + juce::String (rendered, 2) + " LUFS)");
                    p.setLooping (false);
                }
            }

        }

        std::cout << "Fatiar loops em pads" << std::endl;
        {
            namespace LS = imp::LoopSlicer;
            imp::Project p (engine);
            p.createNew (false);
            p.setBpm (120.0);
            p.setMasterLimiterEnabled (false);
            check (p.saveAs (tmp.getChildFile ("fatias.impdaw")).wasOk(), "salvar projeto das fatias");

            // One bar (2 s at 120 BPM) of kick, hat, snare... on eighth notes, made from the kit
            auto kit = imp::DrumKit::getOrCreate (tmp.getChildFile ("kit-fatias"));
            auto loadKit = [&] (const juce::String& name)
            {
                juce::AudioBuffer<float> b;
                for (auto& k : kit)
                    if (k.file.getFileName() == name)
                        if (std::unique_ptr<juce::AudioFormatReader> r (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (k.file)); r != nullptr)
                        {
                            b.setSize (1, (int) r->lengthInSamples);
                            r->read (&b, 0, b.getNumSamples(), 0, true, false);
                        }
                return b;
            };
            const auto kickS = loadKit ("kick.wav"), snareS = loadKit ("snare.wav"), hatS = loadKit ("hat_closed.wav");
            const int pattern[] = { 0, 2, 1, 2, 0, 0, 1, 2 };   // 0 kick, 1 snare, 2 hat
            juce::AudioBuffer<float> loop (1, 2 * 44100);
            loop.clear();
            for (int i = 0; i < 8; ++i)
            {
                auto& src = pattern[i] == 0 ? kickS : (pattern[i] == 1 ? snareS : hatS);
                const int at = i * 44100 / 4;
                loop.addFrom (0, at, src, 0, 0, std::min ({ src.getNumSamples(), loop.getNumSamples() - at, (int) (0.24 * 44100) }), 0.7f);
            }
            auto loopFile = tmp.getChildFile ("loop-fatiar.wav");
            writeWav (loopFile, 2.0, [&loop] (double t) { return loop.getSample (0, std::min (loop.getNumSamples() - 1, (int) (t * 44100))); });

            auto audioTrack = p.addAudioTrack ("Loop");
            auto clip = p.importAudio (*audioTrack, loopFile, te::TimePosition());
            if (clip != nullptr && imp::AudioClips::isFollowingTempo (*clip))
                imp::AudioClips::setFollowTempo (*clip, false);
            check (clip != nullptr, "loop importado");

            // Pure detection first
            const auto starts = LS::findTransients (loop, 44100.0);
            bool onGrid = starts.size() == 8;
            for (int i = 0; onGrid && i < 8; ++i)
                onGrid = std::abs (starts[i] - i * 0.25) < 0.02;
            check (onGrid, "8 fatias nas batidas (" + juce::String (starts.size()) + ")");
            check (LS::findTransients (loop, 44100.0, 4).size() == 4, "limite de fatias respeitado");

            // How the loop sounds in the song, before slicing
            auto readExport = [&] (const juce::File& f)
            {
                juce::AudioBuffer<float> b;
                p.exportWav (f);
                if (std::unique_ptr<juce::AudioFormatReader> rd (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (f)); rd != nullptr)
                {
                    b.setSize (2, (int) rd->lengthInSamples);
                    rd->read (&b, 0, b.getNumSamples(), 0, true, true);
                }
                return b;
            };
            const auto reference = readExport (tmp.getChildFile ("loop-inteiro.wav"));

            if (clip != nullptr)
            {
                juce::String why;
                auto midi = LS::slice (p, *clip, LS::Mode::transients, &why);
                check (midi != nullptr, "loop fatiado " + why);
                if (midi != nullptr)
                {
                    auto track = dynamic_cast<te::AudioTrack*> (midi->getTrack());
                    check (track != nullptr && imp::getTrackKind (*track) == imp::TrackKind::drums && track->getClips().size() == 1, "nova faixa de bateria com o clipe das fatias");
                    auto sampler = track != nullptr ? track->pluginList.findFirstPluginOfType<te::SamplerPlugin>() : nullptr;
                    check (sampler != nullptr && sampler->getNumSounds() == 8, "8 pads no sampler");
                    bool filesOk = sampler != nullptr;
                    for (int i = 0; sampler != nullptr && i < sampler->getNumSounds(); ++i)
                        filesOk = filesOk && juce::File (sampler->getSoundMedia (i)).existsAsFile() && sampler->getKeyNote (i) == LS::firstNote + i
                                  && juce::File (sampler->getSoundMedia (i)).isAChildOf (tmp);
                    check (filesOk, "um arquivo por fatia, ao lado do projeto, notas a partir de C1");

                    auto& seq = midi->getSequence();
                    int onTime = 0;
                    for (int i = 0; i < seq.getNumNotes(); ++i)
                        if (seq.getNotes()[i]->getNoteNumber() == LS::firstNote + i && std::abs (seq.getNotes()[i]->getStartBeat().inBeats() - i * 0.5) < 0.04) ++onTime;
                    check (seq.getNumNotes() == 8 && onTime == 8, "clipe toca as fatias em ordem, no tempo (" + juce::String (onTime) + "/8)");
                    check (clip->isMuted(), "clipe original fica mudo");
                    if (track != nullptr)
                    {
                        // A muted clip must not leak its first milliseconds into the export
                        track->setMute (true);
                        const auto muted = readExport (tmp.getChildFile ("so-original.wav"));
                        check (muted.getNumSamples() > 20000 && muted.getMagnitude (0, 20000) < 1.0e-4f, "clipe mudo nao vaza no comeco da exportacao");
                        track->setMute (false);
                        check (clip->isMuted() && ! clip->disabled.get(), "exportar devolve o clipe mudo como estava");
                    }

                    // Played back, the slices sound like the loop: same level in each eighth
                    const auto b = readExport (tmp.getChildFile ("fatias.wav"));
                    int similar = 0;
                    for (int i = 0; i < 8; ++i)
                    {
                        const int a = i * 44100 / 4, n = 44100 / 4;
                        if (a + n > b.getNumSamples() || a + n > reference.getNumSamples()) break;
                        bool same = true;
                        for (int c = 0; c < 2; ++c)
                        {
                            const float want = reference.getRMSLevel (c, a, n), got = b.getRMSLevel (c, a, n);
                            const float diff = juce::Decibels::gainToDecibels (got / std::max (1.0e-6f, want));
                            if (std::abs (diff) > 1.5f)
                            {
                                same = false;
                                std::cout << "    oitava " << i << " canal " << c << ": " << diff << " dB" << std::endl;
                            }
                        }
                        if (same) ++similar;
                    }
                    check (similar == 8, "as fatias soam como o loop (" + juce::String (similar) + "/8)");
                }

                p.getUndoManager().beginNewTransaction();
                clip->setMuted (false);
                auto grid = LS::slice (p, *clip, LS::Mode::sixteenths, &why);
                check (grid != nullptr && grid->getSequence().getNumNotes() == 16, "a cada 1/16: 16 fatias");
                if (grid != nullptr)
                    check (std::abs (grid->getSequence().getNotes()[5]->getStartBeat().inBeats() - 1.25) < 0.01, "fatias de 1/16 no lugar");
            }

            auto silent = tmp.getChildFile ("silencio-fatias.wav");
            writeWav (silent, 1.0, [] (double) { return 0.0f; });
            if (auto s = p.importAudio (*audioTrack, silent, te::TimePosition::fromSeconds (8.0)))
            {
                const auto before = p.getTracks().size();
                juce::String why;
                check (LS::slice (p, *s, LS::Mode::transients, &why) == nullptr && why.isNotEmpty() && p.getTracks().size() == before, "silencio: nada fatiado");
            }
        }

        std::cout << "Projeto do Imp LITE (web)" << std::endl;
        {
            // The web version writes only what it knows: the app fills in instruments, kit, faders and the reverb
            auto src = juce::File (IMP_SOURCE_DIR).getChildFile ("web/test/fixtures/lite.impdaw");
            auto f = tmp.getChildFile ("lite.impdaw");
            check (src.copyFileTo (f), "arquivo da versao web");
            imp::Project p (engine);
            check (p.load (f).wasOk(), "abre o projeto da web");
            auto tracks = p.getTracks();
            check (tracks.size() == 3 && p.getReturnTracks().size() == 1, "2 faixas e o retorno do reverb");
            if (tracks.size() == 3)
            {
                auto drums = tracks[0], synth = tracks[1];
                check (imp::getTrackKind (*drums) == imp::TrackKind::drums && imp::getTrackKind (*synth) == imp::TrackKind::instrument, "tipos das faixas");
                auto kit = drums->pluginList.findFirstPluginOfType<te::SamplerPlugin>();
                check (kit != nullptr && kit->getNumSounds() == 8, "bateria ganha o kit");
                check (synth->pluginList.findFirstPluginOfType<te::FourOscPlugin>() != nullptr, "instrumento ganha o sintetizador");
                check (drums->pluginList.findFirstPluginOfType<te::VolumeAndPanPlugin>() != nullptr
                       && synth->pluginList.findFirstPluginOfType<te::LevelMeterPlugin>() != nullptr, "fader e medidor");
                check (drums->pluginList.indexOf (kit) < drums->pluginList.indexOf (drums->pluginList.findFirstPluginOfType<te::VolumeAndPanPlugin>()), "kit antes do fader");
                check (drums->pluginList.findFirstPluginOfType<imp::ChokePlugin>() != nullptr, "kit da web ganha o choke dos chimbais");
                auto step = dynamic_cast<te::StepClip*> (drums->getClips().getFirst());
                check (step != nullptr && step->getPattern (0).getNote (0, 0) && step->getPattern (0).getNote (0, 4)
                       && ! step->getPattern (0).getNote (0, 1) && step->getPattern (0).getNote (3, 2)
                       && step->getPattern (0).getNote (1, 4) && ! step->getPattern (0).getNote (1, 8), "padrao de bateria (caixa no 2 e no 4)");
                auto mc = dynamic_cast<te::MidiClip*> (synth->getClips().getFirst());
                check (mc != nullptr && mc->getSequence().getNumNotes() == 12, "12 notas do sintetizador");
                check (std::abs (p.getSendDb (*synth, 0) + 10.0f) < 0.1f && p.getSendDb (*drums, 0) < -90.0f, "envio do reverb que a web escolheu");
                check (! synth->state.hasProperty ("impReverbSend"), "o app passa a guardar o envio do jeito dele");
                check (juce::approximatelyEqual (p.getBpm(), 120.0), "120 BPM");
                auto out = tmp.getChildFile ("lite.wav");
                check (p.exportWav (out).wasOk() && analyse (engine, out, 0.0, 4.0).rms > 0.02f, "toca no app");
                check (analyse (engine, out, 0.0, 0.1).peak > 0.1f, "bumbo no inicio");
                // Saved again by the app, it keeps working
                auto again = tmp.getChildFile ("lite2.impdaw");
                check (p.saveAs (again).wasOk(), "salvar pelo app");
                imp::Project q (engine);
                check (q.load (again).wasOk() && q.getTracks().size() == 3 && q.getReturnTracks().size() == 1
                       && q.getTracks()[0]->pluginList.findFirstPluginOfType<te::SamplerPlugin>()->getNumSounds() == 8, "reabre sem duplicar o kit nem o reverb");
            }
        }

        std::cout << "Modelo feito no Imp LITE" << std::endl;
        {
            // The web's sertanejo, mastered there: library instruments, acoustic kit, voice, sends and master
            auto f = tmp.getChildFile ("lite-template.impdaw");
            check (juce::File (IMP_SOURCE_DIR).getChildFile ("web/test/fixtures/lite-template.impdaw").copyFileTo (f), "arquivo do modelo da web");
            imp::Project p (engine);
            check (p.load (f).wasOk(), "abre o modelo da web");
            auto tracks = p.getTracks();
            juce::StringArray names;
            for (auto t : tracks) names.add (t->getName());
            check (names == juce::StringArray { "Bateria", juce::String::fromUTF8 ("Violão"), "Sanfona", "Baixo", "Voz", "Reverb" }, "faixas: " + names.joinIntoString (", "));
            if (tracks.size() == 6)
            {
                auto kit = tracks[0]->pluginList.findFirstPluginOfType<te::SamplerPlugin>();
                check (p.getDrumKit (*tracks[0]) == "acustico" && kit != nullptr
                       && juce::File (kit->getSoundMedia (0)).getParentDirectory().getFileName() == "acustico", "kit acustico");
                auto guitar = imp::Project::getSampler (*tracks[1]);
                check (guitar != nullptr && guitar->state["instrument"].toString() == "violao" && ! tracks[1]->state.hasProperty ("impInstrument"), "violao do Imp");
                check (imp::Project::getSampler (*tracks[3]) != nullptr && tracks[3]->pluginList.findFirstPluginOfType<te::FourOscPlugin>() == nullptr, "baixo do Imp, sem sintetizador");
                bool chain = false;
                for (auto pl : tracks[4]->pluginList.getPlugins()) chain = chain || imp::VocalChains::isChainPlugin (*pl);
                check (imp::getTrackKind (*tracks[4]) == imp::TrackKind::audio && chain, "voz com a cadeia pronta");
                check (std::abs (p.getSendDb (*tracks[1], 0) + 16.0f) < 0.1f && std::abs (p.getSendDb (*tracks[4], 0) + 11.0f) < 0.1f, "envios do reverb");
                auto limiter = dynamic_cast<imp::LimiterPlugin*> (p.getMasterLimiter());
                check (limiter != nullptr && std::abs (limiter->gainParam->getCurrentValue() - 6.0f) < 0.01f
                       && std::abs (limiter->ceilingParam->getCurrentValue() + 1.0f) < 0.01f, "limiter com o empurrao e o teto da web");
                check (imp::Mastering::isMastered (p) && ! p.getEdit().state.hasProperty ("impLiteMaster"), "master com o EQ e o compressor da web");
                auto& transport = p.getEdit().getTransport();
                check (transport.looping && std::abs (p.getEdit().tempoSequence.toBeats (transport.getLoopRange().getEnd()).inBeats() - 16.0) < 0.01, "loop nos 4 compassos");
                auto out = tmp.getChildFile ("lite-template.wav");
                const auto a = p.exportWav (out).wasOk() ? analyse (engine, out, 0.0, 6.0) : AudioStats {};
                check (a.rms > 0.05f && a.peak <= 0.9f, "toca no app (rms " + juce::String (a.rms, 3) + ", pico " + juce::String (a.peak, 2) + ")");
            }
        }

        std::cout << "Instrumentos do Imp" << std::endl;
        {
            namespace IL = imp::InstrumentLibrary;
            namespace PD = imp::PitchDetect;
            // Median pitch of a file between two times
            auto pitchOf = [&engine] (const juce::File& f, double from, double to, float minHz = 25.0f)
            {
                std::unique_ptr<juce::AudioFormatReader> rd (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (f));
                if (rd == nullptr) return 0.0;
                const int n = (int) ((to - from) * rd->sampleRate);
                juce::AudioBuffer<float> b (1, n);
                rd->read (&b, 0, n, (juce::int64) (from * rd->sampleRate), true, false);
                std::vector<double> found;
                const int frame = 4096;
                for (int pos = 0; pos + frame <= n; pos += 1024)
                    if (auto hz = PD::detect (b.getReadPointer (0, pos), frame, rd->sampleRate, minHz, 4500.0f, 0.2f); hz > 0.0f)
                        found.push_back (hz);
                if (found.empty()) return 0.0;
                std::sort (found.begin(), found.end());
                return found[found.size() / 2];
            };

            check (IL::getInstruments().size() >= 25 && IL::getCategories().size() == 6, "25 instrumentos em 6 categorias");
            auto dir = tmp.getChildFile ("instrumentos");
            for (auto& info : IL::getInstruments())
            {
                const auto t0 = juce::Time::getMillisecondCounterHiRes();
                auto xmlFile = IL::getOrCreate (info.id, dir);
                const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
                std::cout << "    " << info.id << ": " << juce::roundToInt (ms) << " ms" << std::endl;
                auto xml = juce::parseXML (xmlFile);
                check (xml != nullptr && xml->hasTagName ("IMPINSTRUMENT") && IL::getNameFor (xmlFile) == info.name, "instrumento escrito: " + info.id);
                if (xml == nullptr) continue;
                int zones = 0, inTune = 0, previousHigh = -1;
                bool covers = true;
                juce::StringArray off;
                for (auto* z : xml->getChildWithTagNameIterator ("ZONE"))
                {
                    ++zones;
                    covers = covers && z->getIntAttribute ("low") == previousHigh + 1;
                    previousHigh = z->getIntAttribute ("high");
                    const int root = z->getIntAttribute ("root");
                    const double want = PD::midiToHz (root);
                    const double got = pitchOf (xmlFile.getSiblingFile (z->getStringAttribute ("file")), 0.15, 0.6);
                    const double cents = got > 0 ? 1200.0 * std::log2 (got / want) : 9999.0;
                    if (std::abs (cents) < 15.0) ++inTune;
                    else off.add (juce::String (root) + ":" + juce::String (juce::roundToInt (cents)));
                }
                check (zones >= 10 && covers && previousHigh == 127, "zonas cobrem o teclado: " + info.id);
                check (inTune == zones, "zonas afinadas: " + info.id + " (" + off.joinIntoString (" ") + ")");
                check (IL::getOrCreate (info.id, dir) == xmlFile, "nao refaz o que ja existe");
            }

            // Strings loop without a jump
            if (auto xml = juce::parseXML (IL::getOrCreate ("cordas", dir)))
                if (auto* z = xml->getChildByName ("ZONE"))
                {
                    std::unique_ptr<juce::AudioFormatReader> rd (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (dir.getChildFile ("cordas").getChildFile (z->getStringAttribute ("file"))));
                    const int ls = z->getIntAttribute ("loopStart"), le = z->getIntAttribute ("loopEnd");
                    check (rd != nullptr && ls > 0 && le > ls, "cordas tem loop");
                    if (rd != nullptr && le > ls)
                    {
                        juce::AudioBuffer<float> b (1, (int) rd->lengthInSamples);
                        rd->read (&b, 0, b.getNumSamples(), 0, true, false);
                        float maxStep = 0.0f;
                        for (int i = ls; i < le; ++i) maxStep = std::max (maxStep, std::abs (b.getSample (0, i) - b.getSample (0, i - 1)));
                        const float jump = std::abs (b.getSample (0, ls) - b.getSample (0, le - 1));
                        check (jump <= maxStep * 1.05f, "loop das cordas sem estalo (" + juce::String (jump, 4) + " / " + juce::String (maxStep, 4) + ")");
                    }
                }

            // In the sampler
            imp::Project p (engine);
            p.createNew (false);
            p.setMasterLimiterEnabled (false);
            auto t = p.addSamplerTrack ({}, 60, "Piano");
            auto sampler = t != nullptr ? imp::Project::getSampler (*t) : nullptr;
            check (sampler != nullptr && sampler->loadInstrument ("piano") && sampler->isInstrument() && sampler->getInstrumentName() == "Piano", "sampler com o piano");
            if (sampler != nullptr && t != nullptr)
            {
                check (sampler->attackParam->getCurrentValue() < 5.0f && sampler->instrumentId.get() == "piano", "envelope e nome do instrumento");
                auto& um = p.getUndoManager();
                auto clip = p.addMidiClip (*t, te::BeatPosition(), te::BeatDuration::fromBeats (16.0));
                auto& seq = clip->getSequence();
                seq.addNote (60, te::BeatPosition::fromBeats (0.0), te::BeatDuration::fromBeats (3.0), 120, 0, &um);   // C4 loud
                seq.addNote (60, te::BeatPosition::fromBeats (4.0), te::BeatDuration::fromBeats (3.0), 30, 0, &um);    // C4 soft
                seq.addNote (62, te::BeatPosition::fromBeats (8.0), te::BeatDuration::fromBeats (3.0), 100, 0, &um);   // D4 (between zones)
                seq.addNote (33, te::BeatPosition::fromBeats (12.0), te::BeatDuration::fromBeats (3.0), 100, 0, &um);  // A1
                auto out = tmp.getChildFile ("piano.wav");
                check (p.exportWav (out).wasOk(), "exportar piano");
                const double c4 = pitchOf (out, 0.1, 1.0, 60.0f), d4 = pitchOf (out, 4.1, 5.0, 60.0f), a1 = pitchOf (out, 6.1, 7.2);
                check (std::abs (1200.0 * std::log2 (c4 / 261.63)) < 15.0, "piano: Do4 (" + juce::String (c4, 1) + " Hz)");
                check (std::abs (1200.0 * std::log2 (d4 / 293.66)) < 15.0, "piano: Re4 de outra zona (" + juce::String (d4, 1) + " Hz)");
                check (std::abs (1200.0 * std::log2 (a1 / 55.0)) < 20.0, "piano: La1 grave (" + juce::String (a1, 1) + " Hz)");
                const auto loud = analyse (engine, out, 0.0, 1.0), soft = analyse (engine, out, 2.0, 3.0);
                check (soft.rms < loud.rms * 0.5f, "nota fraca mais baixa");
                check (zeroCrossingHz (engine, out, 2.05, 2.3) <= zeroCrossingHz (engine, out, 0.05, 0.3) * 1.02, "nota fraca mais escura");

                // Strings hold while the key is down (loop)
                check (sampler->loadInstrument ("cordas") && sampler->attackParam->getCurrentValue() > 100.0f, "troca para cordas");
                seq.clear (&um);
                seq.addNote (57, te::BeatPosition(), te::BeatDuration::fromBeats (14.0), 100, 0, &um);   // 7 s
                check (p.exportWav (out).wasOk() && analyse (engine, out, 6.0, 6.8).rms > analyse (engine, out, 1.0, 2.0).rms * 0.5f, "cordas sustentam com o loop");
                const double a3 = pitchOf (out, 5.0, 6.5, 60.0f);
                check (std::abs (1200.0 * std::log2 (a3 / 220.0)) < 15.0, "cordas afinadas no loop (" + juce::String (a3, 1) + " Hz)");

                // Another computer: the instrument folder is missing, the name brings it back
                auto saved = tmp.getChildFile ("instrumento.impdaw");
                check (p.saveAs (saved).wasOk(), "salvar com instrumento");
                auto xmlText = saved.loadFileAsString().replace (IL::getDefaultDirectory().getFullPathName(), "/nao/existe");
                saved.replaceWithText (xmlText);
                imp::Project q (engine);
                check (q.load (saved).wasOk(), "abrir em outro computador");
                auto qs = q.getTracks().size() == 1 ? imp::Project::getSampler (*q.getTracks()[0]) : nullptr;
                check (qs != nullptr && qs->hasSound() && qs->isInstrument() && qs->getSoundFile().existsAsFile(), "instrumento refeito pelo nome");
            }
        }

        std::cout << "Kits de bateria" << std::endl;
        {
            auto dir = tmp.getChildFile ("kits");
            check (imp::DrumKit::getKitIds().size() == 4 && imp::DrumKit::getKitNames().size() == 4, "4 kits");
            for (auto& kit : imp::DrumKit::getKitIds())
            {
                auto sounds = imp::DrumKit::getOrCreate (dir, kit);
                check (sounds.size() == 8, "8 sons: " + kit);
                bool allSound = true;
                for (auto& snd : sounds) allSound = allSound && analyse (engine, snd.file).peak > 0.3f;
                check (allSound, "todos os sons tocam: " + kit);
                if (sounds.size() == 8)
                {
                    const auto kickHz = zeroCrossingHz (engine, sounds[0].file, 0.02, 0.1);
                    const auto hatHz = zeroCrossingHz (engine, sounds[3].file, 0.0, 0.04);
                    check (kickHz < 200.0 && hatHz > 2500.0, "bumbo grave e chimbal agudo: " + kit + " (" + juce::String (kickHz, 0) + " / " + juce::String (hatHz, 0) + " Hz)");
                    check (analyse (engine, sounds[4].file).seconds > analyse (engine, sounds[3].file).seconds, "chimbal aberto mais longo: " + kit);
                }
            }
            check (imp::DrumKit::getOrCreate (dir, "eletronico")[0].file.getParentDirectory() == dir, "kit eletronico no lugar de sempre");

            imp::Project p (engine);
            p.createNew (true);
            auto drums = p.getTracks()[0];
            check (p.getDrumKit (*drums) == "eletronico", "kit padrao");
            auto out = tmp.getChildFile ("kit.wav");
            p.exportWav (out);
            const auto before = analyse (engine, out, 0.0, 4.0);
            check (p.setDrumKit (*drums, "808") && p.getDrumKit (*drums) == "808", "trocar para o 808");
            auto sampler = drums->pluginList.findFirstPluginOfType<te::SamplerPlugin>();
            check (sampler != nullptr && juce::File (sampler->getSoundMedia (0)).getParentDirectory().getFileName() == "808", "sons do 808");
            p.exportWav (out);
            const auto after = analyse (engine, out, 0.0, 4.0);
            check (after.rms > 0.01f && std::abs (after.rms - before.rms) > 0.001f, "soa diferente (" + juce::String (before.rms, 3) + " -> " + juce::String (after.rms, 3) + ")");
            auto step = dynamic_cast<te::StepClip*> (drums->getClips().getFirst());
            check (step != nullptr && step->getPattern (0).getNote (0, 0), "padrao continua");
            check (! p.setDrumKit (*drums, "nao-existe") && ! p.setDrumKit (*p.getTracks()[1], "808"), "kit invalido ou faixa sem kit");
            auto saved = tmp.getChildFile ("kit808.impdaw");
            p.saveAs (saved);
            imp::Project q (engine);
            check (q.load (saved).wasOk() && q.getDrumKit (*q.getTracks()[0]) == "808", "kit salvo no projeto");
        }

        std::cout << "Saturacao e reverb" << std::endl;
        {
            imp::Project p (engine);
            p.createNew (false);
            static constexpr double rate = 44100.0;

            // Runs a stereo buffer through an effect in blocks of `block` samples
            auto process = [&] (te::Plugin& fx, juce::AudioBuffer<float>& b, int block)
            {
                fx.initialise ({ te::TimePosition(), rate, block });
                for (int start = 0; start < b.getNumSamples(); start += block)
                {
                    const int n = std::min (block, b.getNumSamples() - start);
                    te::PluginRenderContext fc (&b, start, n, nullptr, 0.0,
                                                te::TimeRange (te::TimePosition::fromSeconds (start / rate), te::TimeDuration::fromSeconds (n / rate)),
                                                true, false, true, false);
                    fx.applyToBuffer (fc);
                }
            };
            auto sine = [] (double hz, double seconds, float amp)
            {
                juce::AudioBuffer<float> b (2, (int) (seconds * rate));
                for (int i = 0; i < b.getNumSamples(); ++i)
                    b.setSample (0, i, amp * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / rate)),
                    b.setSample (1, i, b.getSample (0, i));
                return b;
            };
            // Amplitude of one frequency in [from, from+len) (Goertzel)
            auto level = [] (const juce::AudioBuffer<float>& b, int ch, double hz, int from, int len)
            {
                const double w = juce::MathConstants<double>::twoPi * hz / rate, k = 2.0 * std::cos (w);
                double s1 = 0, s2 = 0;
                for (int i = from; i < from + len; ++i) { const double s0 = b.getSample (ch, i) + k * s1 - s2; s2 = s1; s1 = s0; }
                return std::sqrt (s1 * s1 + s2 * s2 - k * s1 * s2) * 2.0 / len;
            };
            auto finite = [] (const juce::AudioBuffer<float>& b)
            {
                for (int c = 0; c < b.getNumChannels(); ++c)
                    for (int i = 0; i < b.getNumSamples(); ++i)
                        if (! std::isfinite (b.getSample (c, i))) return false;
                return true;
            };

            check (imp::getBuiltInEffects().size() > 0, "lista de efeitos");
            bool hasSat = false, hasRev = false;
            for (auto& e : imp::getBuiltInEffects())
            {
                hasSat = hasSat || e.xmlTypeName == imp::SaturatorPlugin::xmlTypeName;
                hasRev = hasRev || e.xmlTypeName == imp::ImpReverbPlugin::xmlTypeName;
            }
            check (hasSat && hasRev, "Saturacao e Reverb do Imp na lista de efeitos");

            using Sat = imp::SaturatorPlugin;
            bool bounded = true, monotonic = true;
            for (int t = 0; t < 4; ++t)
            {
                float prev = -10.0f;
                for (float x = -8.0f; x <= 8.0f; x += 0.01f)
                {
                    const float y = Sat::shape ((Sat::Type) t, x);
                    bounded = bounded && std::abs (y) < 1.6f;
                    monotonic = monotonic && y >= prev - 1e-6f;
                    prev = y;
                }
            }
            check (bounded && monotonic, "curvas de saturacao limitadas e monotonas");

            te::Plugin::Ptr satPtr = p.getEdit().getPluginCache().createNewPlugin (Sat::xmlTypeName, {});
            auto sat = dynamic_cast<Sat*> (satPtr.get());
            check (sat != nullptr, "criar saturacao");
            if (sat != nullptr)
            {
                sat->initialise ({ te::TimePosition(), rate, 512 });
                const int lat = juce::roundToInt (sat->getLatencySeconds() * rate);
                check (lat > 0 && lat < 200, "saturacao informa latencia (" + juce::String (lat) + " amostras)");

                // Mix 0: the dry signal, delayed by exactly the reported latency (odd block size on purpose)
                sat->mixParam->setParameter (0.0f, juce::sendNotification);
                auto in = sine (220.0, 0.5, 0.5f);
                auto b = in;
                process (*sat, b, 300);
                float err = 0.0f;
                for (int i = lat; i < b.getNumSamples(); ++i)
                    err = std::max (err, std::abs (b.getSample (0, i) - in.getSample (0, i - lat)));
                check (err < 1e-5f, "mistura 0 = sinal seco alinhado com a latencia");

                sat->mixParam->setParameter (1.0f, juce::sendNotification);
                sat->driveParam->setParameter (0.0f, juce::sendNotification);
                const auto names = Sat::getTypeNames();
                for (int t = 0; t < 4; ++t)
                {
                    sat->typeParam->setParameter ((float) t, juce::sendNotification);
                    sat->driveParam->setParameter (18.0f, juce::sendNotification);
                    b = in;
                    process (*sat, b, 512);
                    const int from = 4410, len = 17640;
                    const double f1 = level (b, 0, 220.0, from, len);
                    const double h2 = level (b, 0, 440.0, from, len), h3 = level (b, 0, 660.0, from, len);
                    const double ratio = (h2 + h3) / std::max (1e-9, f1);
                    check (finite (b) && ratio > 0.03, names[t] + " com drive 18 dB gera harmonicos (" + juce::String (ratio * 100.0, 1) + "%)");
                    check (f1 > 0.5 * 0.25 && f1 < 0.5 * 2.5, names[t] + ": nivel parecido com o da entrada (" + juce::String (f1, 2) + ")");
                }
                sat->typeParam->setParameter (1.0f, juce::sendNotification);   // tube: even harmonics
                b = in;
                process (*sat, b, 512);
                check (level (b, 0, 440.0, 4410, 17640) > 0.01, "valvula gera harmonicos pares");
            }

            using Rev = imp::ImpReverbPlugin;
            te::Plugin::Ptr revPtr = p.getEdit().getPluginCache().createNewPlugin (Rev::xmlTypeName, {});
            auto rev = dynamic_cast<Rev*> (revPtr.get());
            check (rev != nullptr, "criar reverb");
            if (rev != nullptr)
            {
                auto impulse = [] (double seconds)
                {
                    juce::AudioBuffer<float> b (2, (int) (seconds * rate));
                    b.clear();
                    b.setSample (0, 100, 1.0f);
                    b.setSample (1, 100, 1.0f);
                    return b;
                };
                auto rmsDb = [] (const juce::AudioBuffer<float>& b, double from, double to)
                {
                    const int a = (int) (from * rate), n = (int) ((to - from) * rate);
                    const float r = 0.5f * (b.getRMSLevel (0, a, n) + b.getRMSLevel (1, a, n));
                    return juce::Decibels::gainToDecibels (r, -200.0f);
                };

                rev->mixParam->setParameter (0.0f, juce::sendNotification);
                auto in = sine (330.0, 0.3, 0.4f);
                auto b = in;
                process (*rev, b, 512);
                float err = 0.0f;
                for (int i = 0; i < b.getNumSamples(); ++i)
                    err = std::max (err, std::abs (b.getSample (1, i) - in.getSample (1, i)));
                check (err < 1e-6f, "reverb com mistura 0 deixa o som intacto");

                rev->mixParam->setParameter (1.0f, juce::sendNotification);
                rev->predelayParam->setParameter (0.0f, juce::sendNotification);
                float drops[2] {};
                int k = 0;
                for (float decay : { 2.0f, 0.6f })
                {
                    rev->decayParam->setParameter (decay, juce::sendNotification);
                    b = impulse (3.0);
                    process (*rev, b, 512);
                    drops[k++] = rmsDb (b, 0.3, 0.4) - rmsDb (b, 0.8, 0.9);
                    check (std::abs (rev->getTailLength() - decay * 1.2 - 0.2) < 0.01, "cauda informada para decay " + juce::String (decay, 1) + " s");
                }
                // RT60 = 2 s -> 30 dB/s -> ~15 dB in 0.5 s; 0.6 s -> ~50 dB
                check (drops[0] > 9.0f && drops[0] < 22.0f, "decay 2 s cai ~15 dB em 0,5 s (" + juce::String (drops[0], 1) + ")");
                check (drops[1] > 35.0f, "decay 0,6 s cai bem mais rapido (" + juce::String (drops[1], 1) + ")");

                // Stereo: wide by default, mono with width 0
                rev->decayParam->setParameter (2.0f, juce::sendNotification);
                b = impulse (1.0);
                process (*rev, b, 512);
                double lr = 0, ll = 0, rr = 0;
                for (int i = 2000; i < b.getNumSamples(); ++i)
                {
                    const double l = b.getSample (0, i), r = b.getSample (1, i);
                    lr += l * r; ll += l * l; rr += r * r;
                }
                const double corr = lr / std::sqrt (ll * rr + 1e-20);
                check (std::abs (corr) < 0.6, "cauda estereo descorrelacionada (" + juce::String (corr, 2) + ")");
                rev->widthParam->setParameter (0.0f, juce::sendNotification);
                b = impulse (1.0);
                process (*rev, b, 512);
                float side = 0.0f;
                for (int i = 0; i < b.getNumSamples(); ++i)
                    side = std::max (side, std::abs (b.getSample (0, i) - b.getSample (1, i)));
                check (side < 1e-6f, "largura 0 = cauda mono");

                // Long decay and loud noise: no blow-up
                rev->widthParam->setParameter (1.0f, juce::sendNotification);
                rev->decayParam->setParameter (12.0f, juce::sendNotification);
                rev->sizeParam->setParameter (1.0f, juce::sendNotification);
                rev->dampParam->setParameter (0.0f, juce::sendNotification);
                juce::Random rnd (3);
                b.setSize (2, (int) (8.0 * rate));
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < b.getNumSamples(); ++i)
                        b.setSample (c, i, i < (int) (4.0 * rate) ? rnd.nextFloat() * 1.6f - 0.8f : 0.0f);
                process (*rev, b, 512);
                check (finite (b) && b.getMagnitude (0, b.getNumSamples()) < 4.0f, "decay 12 s com ruido alto nao explode (pico "
                       + juce::String (b.getMagnitude (0, b.getNumSamples()), 2) + ")");
            }

            {
                auto t = p.addAudioTrack ("EQ");
                auto eq = dynamic_cast<te::EqualiserPlugin*> (p.addEffect (*t, te::EqualiserPlugin::xmlTypeName));
                check (eq != nullptr && eq->loFreq->getCurrentValue() < eq->midFreq1->getCurrentValue()
                       && eq->midFreq1->getCurrentValue() < eq->midFreq2->getCurrentValue() && eq->midFreq2->getCurrentValue() < eq->hiFreq->getCurrentValue()
                       && eq->midFreq2->getCurrentValue() / eq->midFreq1->getCurrentValue() > 3.0f,
                       "equalizador novo com os quatro pontos espalhados");
                check (eq != nullptr && eq->loGain->getCurrentValue() == 0.0f && eq->midGain1->getCurrentValue() == 0.0f
                       && eq->midGain2->getCurrentValue() == 0.0f && eq->hiGain->getCurrentValue() == 0.0f, "equalizador novo comeca plano");
            }

            auto ret = p.addReturnTrack (Rev::xmlTypeName, "Reverb");
            Rev* retRev = nullptr;
            if (ret != nullptr)
                for (auto fx : ret->pluginList.getPlugins())
                    if (auto r = dynamic_cast<Rev*> (fx)) retRev = r;
            check (retRev != nullptr && retRev->mixParam->getCurrentValue() > 0.99f, "retorno de reverb fica 100% molhado");
        }

        std::cout << "Grooves, progressoes e loops" << std::endl;
        {
            namespace P = imp::Patterns;
            imp::Project p (engine);
            p.createNew (false);
            check (P::getDrumPatternNames().size() == 12, "12 grooves de bateria");

            auto drums = p.addDrumTrack();
            auto sc = drums != nullptr ? p.addStepClip (*drums, te::BeatPosition(), te::BeatDuration::fromBeats (4.0)) : nullptr;
            check (sc != nullptr, "clipe de bateria para o groove");
            if (sc != nullptr)
            {
                P::applyDrumPattern (*sc, 1);   // House
                auto pat = sc->getPattern (0);
                bool fourOnFloor = pat.getNumNotes() == 16;
                for (int st = 0; st < 16; ++st)
                    fourOnFloor = fourOnFloor && pat.getNote (0, st) == (st % 4 == 0);
                check (fourOnFloor, "House: bumbo em todo tempo");
                check (pat.getNote (4, 2) && ! pat.getNote (4, 0), "House: chimbal aberto no contratempo");
                check (pat.getVelocities (3)[0] < 100, "chimbal fechado mais suave (velocity " + juce::String (pat.getVelocities (3)[0]) + ")");
            }

            auto pcs = [] (const std::vector<int>& chord)
            {
                juce::Array<int> r;
                for (size_t i = 1; i < chord.size(); ++i) r.addIfNotAlreadyThere (chord[i] % 12);
                r.sort();
                return r;
            };
            auto pop = P::getProgressionChords (0, 0, true);
            check (pop.size() == 4 && pcs (pop[0]) == juce::Array<int> { 0, 4, 7 } && pcs (pop[1]) == juce::Array<int> { 2, 7, 11 }
                   && pcs (pop[2]) == juce::Array<int> { 0, 4, 9 } && pcs (pop[3]) == juce::Array<int> { 0, 5, 9 }, "Pop em C: C G Am F");
            check (pop[0][0] == 36 && pop[1][0] == 43 && pop[2][0] == 45 && pop[3][0] == 41, "baixo na fundamental");
            int maxMove = 0;
            for (size_t c = 1; c < pop.size(); ++c)
                for (size_t k = 1; k < 4; ++k)
                    maxMove = std::max (maxMove, std::abs (pop[c][k] - pop[c - 1][k]));
            check (maxMove <= 5, "vozes andam pouco entre acordes (max " + juce::String (maxMove) + " semitons)");
            auto dark = P::getProgressionChords (5, 9, false);   // i-VI-III-VII in A minor: Am F C G
            check (pcs ({ 0, dark[0][0], dark[0][1], dark[0][2] }) == juce::Array<int> { 0, 4, 9 } && pcs ({ 0, dark[1][0], dark[1][1], dark[1][2] }) == juce::Array<int> { 0, 5, 9 },
                   "Sombrio em Am: Am F ...");

            auto synth = p.addInstrumentTrack();
            if (auto clip = p.addMidiClip (*synth, te::BeatPosition(), te::BeatDuration::fromBeats (4.0)))
            {
                clip->getSequence().addNote (90, te::BeatPosition(), te::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
                P::writeProgression (*clip, 0, 7);   // Pop in G
                check (clip->getSequence().getNumNotes() == 16, "progressao escreve 4 acordes de 4 notas (" + juce::String (clip->getSequence().getNumNotes()) + ")");
                check (std::abs (clip->getLengthInBeats().inBeats() - 16.0) < 0.01, "clipe ajustado a 4 compassos");
                check (clip->getSequence().getNotes()[0]->getNoteNumber() % 12 == 7, "comeca em G");
            }

            auto lib = P::getOrCreateLoopLibrary (tmp.getChildFile ("sons"));
            auto drumLoops = lib.getChildFile ("Bateria").findChildFiles (juce::File::findFiles, false, "*.wav");
            auto drumMidi = lib.getChildFile ("Bateria").findChildFiles (juce::File::findFiles, false, "*.mid");
            auto chordMidi = lib.getChildFile ("Acordes").findChildFiles (juce::File::findFiles, false, "*.mid");
            check (drumLoops.size() == 12 && drumMidi.size() == 12 && chordMidi.size() == 8, "biblioteca de loops: 12 WAV + 12 MIDI de bateria, 8 de acordes");
            auto house = lib.getChildFile ("Bateria").getChildFile ("House 124 BPM.wav");
            auto stats = analyse (engine, house);
            check (std::abs (stats.seconds - 8 * 60.0 / 124.0) < 0.01 && stats.peak > 0.8f && stats.peak < 0.95f,
                   "loop House: 2 compassos a 124 BPM, normalizado (" + juce::String (stats.seconds, 3) + " s)");
            if (chordMidi.size() > 0)
                if (auto mc = p.importMidi (*synth, chordMidi[0], te::BeatPosition::fromBeats (32.0)))
                    check (mc->getSequence().getNumNotes() == 16, "loop de acordes importa");
            const auto modified = house.getLastModificationTime();
            P::getOrCreateLoopLibrary (tmp.getChildFile ("sons"));
            check (house.getLastModificationTime() == modified, "biblioteca nao e regravada toda vez");
        }

        std::cout << "Presets do sintetizador" << std::endl;
        {
            auto synth = tracks[1]->pluginList.findFirstPluginOfType<te::FourOscPlugin>();
            tracks[0]->setMute (true);
            for (int i = 0; i < imp::SynthPresets::getNames().size(); ++i)
            {
                imp::SynthPresets::apply (*synth, i);
                auto f = tmp.getChildFile ("preset" + juce::String (i) + ".wav");
                check (project.exportWav (f).wasOk(), "render preset " + juce::String (i));
                auto st = analyse (engine, f, 0.5, 7.0);
                check (st.rms > 0.003f && st.peak <= 1.0f, "preset " + imp::SynthPresets::getNames()[i] + " soa (rms " + juce::String (st.rms) + ", pico " + juce::String (st.peak) + ")");
            }
            imp::SynthPresets::apply (*synth, imp::SynthPresets::defaultPreset);
            tracks[0]->setMute (false);
        }

        std::cout << "Automacao" << std::endl;
        {
            auto synth = tracks[1];
            auto params = imp::Automation::getParameters (*synth);
            check (params.size() > 10, "parametros automatizaveis do synth");
            auto vol = imp::Automation::find (*synth, imp::Automation::getID (*params[0]));
            check (vol == params[0] && imp::Automation::getDisplayName (*vol) == "Volume", "achar parametro pelo id");

            const float full = vol->getCurrentValue();
            imp::Automation::addPoint (*vol, 0.0, full, nullptr);
            imp::Automation::addPoint (*vol, 7.9, full, nullptr);
            imp::Automation::addPoint (*vol, 8.0, 0.0f, nullptr);
            check (vol->getCurve().getNumPoints() == 3, "3 pontos");
            check (std::abs (imp::Automation::getPointBeat (*vol, 2) - 8.0) < 1e-6, "posicao do ponto em beats");
            check (imp::Automation::getValueAtBeat (*vol, 12.0) < 0.01f, "valor depois do ponto");

            tracks[0]->setMute (true);
            auto f = tmp.getChildFile ("auto.wav");
            check (project.exportWav (f).wasOk(), "render com automacao");
            auto loud = analyse (engine, f, 0.5, 3.5).rms, quiet = analyse (engine, f, 5.5, 7.5).rms;
            check (loud > 0.01f && quiet < loud * 0.05f, "automacao de volume funciona (" + juce::String (loud) + " -> " + juce::String (quiet) + ")");
            tracks[0]->setMute (false);

            auto idx = imp::Automation::movePoint (*vol, 2, 10.0, 0.0f, nullptr);
            check (std::abs (imp::Automation::getPointBeat (*vol, idx) - 10.0) < 1e-6, "mover ponto");
            imp::Automation::removePoint (*vol, idx, nullptr);
            check (vol->getCurve().getNumPoints() == 2, "apagar ponto");
            imp::Automation::addPoint (*vol, 8.0, 0.0f, nullptr);
        }

        std::cout << "Efeitos" << std::endl;
        {
            auto synth = tracks[1];
            auto before = project.getUserPlugins (*synth).size();
            auto reverb = project.addEffect (*synth, te::ReverbPlugin::xmlTypeName);
            check (reverb != nullptr, "reverb criado");
            auto plugins = synth->pluginList.getPlugins();
            check (plugins.indexOf (reverb) < plugins.indexOf (synth->getVolumePlugin()), "reverb antes do volume");
            check (project.getUserPlugins (*synth).size() == before + 1, "lista de plugins do usuario cresce");
            for (auto& e : imp::getBuiltInEffects())
                check (project.addEffect (*synth, e.xmlTypeName) != nullptr, "efeito interno: " + e.displayName);
        }

        std::cout << "Clipes" << std::endl;
        {
            auto synth = tracks[1];
            auto c = project.addDefaultClip (*synth, te::BeatPosition::fromBeats (16));
            check (dynamic_cast<te::MidiClip*> (c) != nullptr, "clipe padrao do instrumento e MIDI");
            auto dup = c != nullptr ? project.duplicateClip (*c) : nullptr;
            check (dup != nullptr, "duplicar clipe");
            if (dup != nullptr)
                check (std::abs (dup->getPosition().getStart().inSeconds() - c->getPosition().getEnd().inSeconds()) < 1e-6, "copia vem logo depois");
            check (std::abs (project.getSongLength().inSeconds() - 24.0) < 0.01, "musica cresce para 12 compassos");
            if (dup != nullptr) project.deleteClip (*dup);
            check (synth->getClips().size() == 2, "apagar clipe");
            check (juce::approximatelyEqual (project.snapBeat (te::BeatPosition::fromBeats (1.3), 0.25).inBeats(), 1.25), "snap 1/16");
        }

        std::cout << "Session View" << std::endl;
        {
            namespace S = imp::Session;
            auto& edit = project.getEdit();
            auto drums = tracks[0];
            auto synth = tracks[1];

            check (S::getNumScenes (edit) == S::defaultNumScenes, "8 cenas");
            check (drums->getClipSlotList().getClipSlots().size() == S::defaultNumScenes, "um slot por cena");
            check (S::getSceneName (edit, 0) == "Verso", "nome da cena 1");
            check (S::getSceneName (edit, 2) == "Cena 3", "nome padrao da cena");

            auto sm = dynamic_cast<te::MidiClip*> (S::getClip (*synth, 0));
            check (sm != nullptr && sm->getSequence().getNumNotes() == 12, "clipe MIDI na cena 1");
            check (sm != nullptr && sm->isLooping() && sm->getPosition().getStart() == te::TimePosition(), "clipe da sessao comeca em 0 e repete");
            auto sv = dynamic_cast<te::StepClip*> (S::getClip (*drums, 1));
            check (sv != nullptr && sv->getPattern (0).getNote (3, 5), "variacao da bateria na cena 2");
            check (S::getState (*S::getSlot (*synth, 0)) == S::SlotState::stopped, "slot com clipe parado");
            check (S::getState (*S::getSlot (*synth, 5)) == S::SlotState::empty, "slot vazio");

            auto nc = S::createClip (project, *synth, 2);
            check (dynamic_cast<te::MidiClip*> (nc) != nullptr && nc->getClipSlot() != nullptr, "novo clipe MIDI no slot");
            auto ns = S::createClip (project, *drums, 2);
            check (dynamic_cast<te::StepClip*> (ns) != nullptr, "novo padrao no slot");
            check (synth->getClips().size() == 2 && drums->getClips().size() == 1, "criar no slot nao mexe no arranjo");

            auto moved = S::moveClipToSlot (*nc, *synth, 3);
            check (moved != nullptr && S::getClip (*synth, 2) == nullptr && S::getClip (*synth, 3) == moved, "mover clipe entre slots");
            moved->removeFromParent();
            ns->removeFromParent();

            auto copy = S::copyClipToFirstFreeSlot (*synth->getClips().getFirst());
            check (copy != nullptr && S::getClip (*synth, 2) == copy, "copiar do arranjo para o primeiro slot livre");
            copy->removeFromParent();

            auto end = S::getArrangementEnd (edit);
            check (juce::approximatelyEqual (end.inBeats(), 32.0), "fim do arranjo no compasso 8");
            auto len = S::copySceneToArrangement (edit, 1, end);
            check (juce::approximatelyEqual (len.inBeats(), 16.0), "cena tem 4 compassos");
            auto placed = drums->getClips().getLast();
            check (drums->getClips().size() == 2 && juce::approximatelyEqual (placed->getEditBeatRange().getStart().inBeats(), 32.0)
                   && juce::approximatelyEqual (placed->getEditBeatRange().getLength().inBeats(), 16.0), "cena copiada para o arranjo");
            placed->removeFromParent();
            synth->getClips().getLast()->removeFromParent();

            S::insertScene (edit, 1);
            check (S::getNumScenes (edit) == 9 && S::getSceneName (edit, 2) == juce::String::fromUTF8 ("Refr\xc3\xa3o"), "inserir cena");
            check (synth->getClipSlotList().getClipSlots().size() == 9 && S::getClip (*synth, 2) != nullptr, "slots acompanham a cena");
            S::deleteScene (edit, 1);
            check (S::getNumScenes (edit) == 8 && S::getClip (*synth, 1) != nullptr, "apagar cena");

            // Live launching needs an audio thread (see IMP_TEST_AUDIO in main)
            if (engine.getDeviceManager().deviceManager.getCurrentAudioDevice() != nullptr)
            {
                auto wait = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
                auto& transport = edit.getTransport();

                S::launchScene (edit, 0);
                wait (1000);
                check (transport.isPlaying(), "lancar cena inicia o transporte");
                check (S::getState (*S::getSlot (*synth, 0)) == S::SlotState::playing
                       && S::getState (*S::getSlot (*drums, 0)) == S::SlotState::playing, "cena 1 tocando");
                check (S::isTrackInSession (*synth), "faixa passa a tocar a sessao");
                check (S::getProgress (*S::getClip (*synth, 0)) > 0.05, "clipe avanca");

                S::launchClip (*S::getClip (*drums, 1));
                auto st = S::getState (*S::getSlot (*drums, 1));
                check (st == S::SlotState::queued, "clipe espera o proximo compasso");
                wait (2300);   // one bar at 120 BPM is 2 s
                check (S::getState (*S::getSlot (*drums, 1)) == S::SlotState::playing
                       && S::getState (*S::getSlot (*drums, 0)) == S::SlotState::stopped, "troca de clipe no compasso");

                S::stopTrack (*synth);
                wait (2300);
                check (S::getState (*S::getSlot (*synth, 0)) == S::SlotState::stopped, "parar faixa");

                S::backToArrangement (edit);
                wait (800);
                check (! S::isAnyTrackInSession (edit), "voltar ao arranjo");
                transport.stop (false, true);
                transport.setPosition (te::TimePosition());
            }
            else
            {
                std::cout << "  (sem dispositivo de audio: lancamento ao vivo nao testado)" << std::endl;
            }

            S::setQuantisation (edit, te::LaunchQType::half);
            check (S::getQuantisation (edit) == te::LaunchQType::half, "quantizacao do lancamento");
            S::setQuantisation (edit, te::LaunchQType::bar);
        }

        std::cout << "Audio: andamento, transpor, ganho" << std::endl;
        {
            namespace A = imp::AudioClips;
            // A 100 BPM click loop, 2 bars (4.8 s): a 1 kHz blip on every beat
            auto loopFile = tmp.getChildFile ("loop.wav");
            writeWav (loopFile, 4.8, [] (double t)
            {
                const double inBeat = std::fmod (t, 0.6);
                return inBeat < 0.02 ? 0.8f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 1000.0 * t) : 0.0f;
            });
            const double guessed = A::guessLoopBpm (engine, loopFile);
            check (std::abs (guessed - 100.0) < 1.0, "BPM do loop detectado (" + juce::String (guessed, 1) + ")");

            auto named = tmp.getChildFile ("groove_92bpm.wav");
            loopFile.copyFileTo (named);
            check (juce::approximatelyEqual (A::detectBpm (engine, named), 92.0), "BPM pelo nome do arquivo");

            imp::Project p (engine);
            p.createNew (false);
            p.setBpm (120.0);
            auto track = p.addAudioTrack();
            auto clip = p.importAudio (*track, loopFile, te::TimePosition());
            check (clip != nullptr && A::isFollowingTempo (*clip), "loop importado segue o andamento");
            if (clip != nullptr)
            {
                check (std::abs (A::getSourceBpm (*clip) - 100.0) < 1.0, "BPM de origem guardado");
                check (std::abs (clip->getPosition().getLength().inSeconds() - 4.0) < 0.02, "8 tempos a 120 BPM = 4 s");

                auto out = tmp.getChildFile ("warp.wav");
                p.setLoopRangeBars (0, 2);
                check (p.exportWav (out, true).wasOk(), "exportar loop esticado");
                // At 120 BPM the second blip lands at 0.5 s (it was at 0.6 s in the file)
                auto onBeat = analyse (engine, out, 0.49, 0.53);
                auto oldBeat = analyse (engine, out, 0.585, 0.625);
                check (onBeat.peak > 0.2f && oldBeat.peak < onBeat.peak * 0.3f, "batida cai no tempo do projeto");
                check (analyse (engine, out, 0.0, 0.03).peak > 0.2f, "sem atraso no inicio do clipe esticado");
                A::setQuality (*clip, A::Quality::light);
                p.exportWav (out, true);
                check (analyse (engine, out, 0.47, 0.53).peak > 0.2f, "qualidade leve (SoundTouch) tambem estica");
                A::setQuality (*clip, A::Quality::high);

                p.setBpm (60.0);
                check (std::abs (clip->getPosition().getLength().inSeconds() - 8.0) < 0.02, "mudar o BPM do projeto estica o loop junto");
                p.setBpm (120.0);
                A::setFollowTempo (*clip, false);
                check (! A::isFollowingTempo (*clip) && std::abs (clip->getPosition().getLength().inSeconds() - 4.8) < 0.02, "desligar volta ao tamanho original");

                A::setLooping (*clip, true);
                clip->setLength (te::TimeDuration::fromSeconds (9.6), true);
                check (A::isLooping (*clip), "loop ligado");
                check (p.exportWav (out, false).wasOk(), "exportar com repeticao");
                check (analyse (engine, out, 4.79, 4.83).peak > 0.2f, "audio repete depois do fim do arquivo");
                A::setFollowTempo (*clip, true, 100.0);
                A::setSourceBpm (*clip, 50.0);
                check (juce::approximatelyEqual (clip->getLoopLengthBeats().inBeats(), 4.0), "loop acompanha o BPM de origem");
                A::setLooping (*clip, false);
                A::setFollowTempo (*clip, false);
                clip->setLength (te::TimeDuration::fromSeconds (4.8), true);
            }

            // Transpose a 440 Hz tone up an octave
            auto toneFile = tmp.getChildFile ("tom.wav");
            writeWav (toneFile, 2.0, [] (double t) { return 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * t); });
            auto tone = p.importAudio (*track, toneFile, te::TimePosition::fromSeconds (10.0));
            check (tone != nullptr && ! A::isFollowingTempo (*tone), "tom importado (nao e loop)");
            if (tone != nullptr)
            {
                auto out = tmp.getChildFile ("tom_out.wav");
                clip->removeFromParent();
                tone->setStart (te::TimePosition(), false, true);
                A::setTranspose (*tone, 12.0f);
                check (p.exportWav (out).wasOk(), "exportar transposto");
                const double hz = zeroCrossingHz (engine, out, 0.5, 1.5);
                check (std::abs (hz - 880.0) < 15.0, "transpor +12 dobra a frequencia (" + juce::String (hz, 0) + " Hz)");
                check (std::abs (analyse (engine, out).seconds - 2.0) < 2.5, "tamanho mantido");

                A::setTranspose (*tone, 0.0f);
                p.exportWav (out);
                const auto loud = analyse (engine, out, 0.2, 1.8).rms;
                A::setGainDb (*tone, -12.0f);
                p.exportWav (out);
                const auto quiet = analyse (engine, out, 0.2, 1.8).rms;
                check (quiet < loud * 0.3f && quiet > loud * 0.2f, "ganho -12 dB");
            }
        }

        std::cout << "Importar MIDI" << std::endl;
        {
            juce::MidiMessageSequence seq;
            for (int i = 0; i < 6; ++i)   // six quarter notes at 480 ticks per beat
            {
                seq.addEvent (juce::MidiMessage::noteOn (1, 60 + i, (juce::uint8) 100), i * 480.0);
                seq.addEvent (juce::MidiMessage::noteOff (1, 60 + i), i * 480.0 + 240.0);
            }
            juce::MidiFile mf;
            mf.setTicksPerQuarterNote (480);
            mf.addTrack (seq);
            auto midiFile = tmp.getChildFile ("melodia.mid");
            {
                juce::FileOutputStream out (midiFile);
                mf.writeTo (out);
            }

            auto synth = tracks[1];
            auto mc = project.importMidi (*synth, midiFile, te::BeatPosition::fromBeats (64));
            check (mc != nullptr && mc->getSequence().getNumNotes() == 6, "MIDI importado com 6 notas");
            if (mc != nullptr)
            {
                check (juce::approximatelyEqual (mc->getLengthInBeats().inBeats(), 8.0), "clipe MIDI arredondado para 2 compassos");
                auto n = mc->getSequence().getNotes()[5];
                check (juce::approximatelyEqual (n->getStartBeat().inBeats(), 5.0) && juce::approximatelyEqual (n->getLengthBeats().inBeats(), 0.5), "tempo das notas preservado");
                mc->removeFromParent();
            }

            auto slotClip = imp::Session::importFileToSlot (project, *synth, 6, midiFile);
            check (dynamic_cast<te::MidiClip*> (slotClip) != nullptr && slotClip->getClipSlot() != nullptr, "MIDI direto num slot da sessao");
            check (synth->getClips().size() == 2, "importar para slot nao deixa clipe no arranjo");
            if (slotClip != nullptr) slotClip->removeFromParent();
        }

        std::cout << "Salvar e abrir" << std::endl;
        {
            project.setBpm (98.0);
            auto file = tmp.getChildFile ("musica");
            auto res = project.saveAs (file);
            check (res.wasOk(), "salvar: " + res.getErrorMessage());
            check (project.getFile().hasFileExtension (imp::Project::fileExtension), "extensao .impdaw");

            imp::Project loaded (engine);
            res = loaded.load (project.getFile());
            check (res.wasOk(), "abrir: " + res.getErrorMessage());
            auto lt = loaded.getTracks();
            check (lt.size() == 3, "3 faixas apos abrir");
            check (lt.size() == 3 && std::abs (loaded.getSendDb (*lt[1], 0) + 12.0f) < 0.1f, "envio preservado");
            if (lt.size() == 3)
            {
                check (imp::getTrackKind (*lt[0]) == imp::TrackKind::drums, "tipo de faixa preservado");
                check (lt[0]->getName() == "Bateria", "nome preservado");
                auto lm = dynamic_cast<te::MidiClip*> (lt[1]->getClips().getFirst());
                check (lm != nullptr && lm->getSequence().getNumNotes() == 12, "notas preservadas");
                auto ls = dynamic_cast<te::StepClip*> (lt[0]->getClips().getFirst());
                check (ls != nullptr && ls->getPattern (0).getNote (1, 4), "passos preservados");
                check (project.getUserPlugins (*lt[1]).size() == loaded.getUserPlugins (*lt[1]).size(), "plugins preservados");
            }
            check (juce::approximatelyEqual (loaded.getBpm(), 98.0), "BPM preservado");
            if (lt.size() == 3)
                check (imp::Automation::getParameters (*lt[1])[0]->getCurve().getNumPoints() == 3, "automacao preservada");
            check (imp::Session::getNumScenes (loaded.getEdit()) == 8 && imp::Session::getSceneName (loaded.getEdit(), 0) == "Verso", "cenas preservadas");
            if (lt.size() == 3)
                check (dynamic_cast<te::StepClip*> (imp::Session::getClip (*lt[0], 1)) != nullptr, "clipes da sessao preservados");
        }

        std::cout << "Faixas" << std::endl;
        {
            auto n = project.getTracks().size();
            auto a = project.addAudioTrack();
            check (a != nullptr && imp::getTrackKind (*a) == imp::TrackKind::audio, "faixa de audio");
            auto d = project.addDrumTrack();
            check (d != nullptr && d->getClips().size() == 1, "nova bateria ja tem padrao");
            check (project.getTracks().size() == n + 2, "contagem de faixas");
            check (d->getClipSlotList().getClipSlots().size() == imp::Session::getNumScenes (project.getEdit()), "faixa nova tem slots");
            project.deleteTrack (*a);
            check (project.getTracks().size() == n + 1, "apagar faixa");

            // import the exported demo as an audio clip
            auto audio = project.addAudioTrack();
            auto clip = project.importAudio (*audio, tmp.getChildFile ("demo.wav"), te::TimePosition());
            check (clip != nullptr, "importar wav");
        }

        tmp.deleteRecursively();
    }

    void testLiteFase1 (te::Engine&, const juce::File& tmp);
    void testLiteFase3 (te::Engine&, const juce::File& tmp);

    void testLiteRoadmap (te::Engine& engine)
    {
        auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("imp-lite-roadmap-tests");
        tmp.deleteRecursively();
        tmp.createDirectory();
        std::cout << "Roadmap feito no Imp LITE" << std::endl;
        {
            // The web's layers (wavetable, library piano, synth preset), LFO, macro, MPE, Session View and scale
            auto f = tmp.getChildFile ("lite-roadmap.impdaw");
            check (juce::File (IMP_SOURCE_DIR).getChildFile ("web/test/fixtures/lite-roadmap.impdaw").copyFileTo (f), "arquivo do roadmap da web");
            imp::Project p (engine);
            check (p.load (f).wasOk(), "abre o projeto da web");
            auto& edit = p.getEdit();
            auto tracks = p.getTracks();
            check (tracks.size() == 2, "2 faixas");
            const auto scale = imp::Scales::get (edit);
            check (scale.key == 2 && scale.scale == 1, "escala Ré maior");
            check (imp::Session::getQuantisation (edit) == te::LaunchQType::quarter, "lançar em 1/4");
            check (imp::Session::getSceneName (edit, 0) == "A" && imp::Session::getSceneName (edit, 1) == "B", "cenas A e B");
            if (tracks.size() == 2)
            {
                auto keys = tracks[0], drums = tracks[1];
                auto rack = keys->pluginList.findFirstPluginOfType<te::RackInstance>();
                auto type = rack != nullptr ? rack->type.get() : nullptr;
                check (type != nullptr && keys->pluginList.findFirstPluginOfType<te::FourOscPlugin>() == nullptr, "camadas no lugar do instrumento");
                if (type != nullptr)
                {
                    check (! type->state.hasProperty ("impLite"), "o app arruma as camadas da web");
                    auto chains = imp::Racks::getChains (*type);
                    check (chains.size() == 3, "3 camadas");
                    if (chains.size() == 3)
                    {
                        auto wt = chains[0].plugins.isEmpty() ? nullptr : dynamic_cast<imp::WavetableSynth*> (chains[0].plugins.getLast());
                        check (wt != nullptr && (bool) wt->state["mpe"], "wavetable em MPE");
                        auto piano = chains[1].plugins.isEmpty() ? nullptr : dynamic_cast<imp::SamplerInstrument*> (chains[1].plugins.getLast());
                        check (piano != nullptr && piano->isInstrument() && piano->instrumentId.get() == "piano", "piano do Imp carregado");
                        auto range = chains[1].getRange();
                        check (range != nullptr && range->passes (48, 100) && range->passes (96, 100) && ! range->passes (47, 100) && ! range->passes (97, 100), "faixa de teclas do piano");
                        auto pad = chains[2].plugins.isEmpty() ? nullptr : dynamic_cast<te::FourOscPlugin*> (chains[2].plugins.getLast());
                        check (pad != nullptr && pad->state["impPreset"].toString() == "Pad suave" && chains[2].muted, "4OSC com o preset, mudo");
                        check (chains[0].fader != nullptr && std::abs (chains[0].fader->panParam->getCurrentValue() + 0.3f) < 0.01f, "pan da camada");
                        auto macros = imp::Racks::getMacros (*type);
                        check (macros.size() == 8 && std::abs (macros[0]->getCurrentValue() - 0.25f) < 0.01f, "macro 1 em 25%");
                    }
                }
                auto lfos = imp::Modulation::getLfos (*keys);
                check (lfos.size() == 1 && (int) lfos[0]->rateType.get() == 4, "LFO da faixa");
                auto mc = dynamic_cast<te::MidiClip*> (keys->getClips().getFirst());
                check (mc != nullptr && mc->getMPEMode() && mc->getSequence().getNumNotes() == 2, "clipe MPE");
                check (imp::Session::getClip (*drums, 0) != nullptr && imp::Session::getClip (*drums, 1) != nullptr, "2 clipes na Session View");
                if (auto c = imp::Session::getClip (*drums, 1))
                {
                    auto fo = imp::Session::getFollow (*c);
                    check (fo.action == te::FollowAction::trackRoundRobin && fo.other == te::FollowAction::globalStop, "ações de seguimento da web");
                }
                auto out = tmp.getChildFile ("lite-roadmap.wav");
                const auto a = p.exportWav (out).wasOk() ? analyse (engine, out, 0.0, 2.4) : AudioStats {};
                check (a.rms > 0.01f, "as camadas tocam no app (rms " + juce::String (a.rms, 3) + ")");
            }
        }
        {
            // A voice recorded in the LITE: its Salvar gives a .zip (the project and "<nome> - áudio"), which the app opens
            auto zip = tmp.getChildFile ("lite-audio.zip");
            check (juce::File (IMP_SOURCE_DIR).getChildFile ("web/test/fixtures/lite-audio.zip").copyFileTo (zip), "zip com voz da web");
            juce::File f;
            check (imp::ProjectFiles::unpackZip (zip, f).wasOk(), "abre o zip");
            check (f == tmp.getChildFile ("lite-audio").getChildFile ("lite-audio.impdaw"), "projeto numa pasta ao lado do zip: " + f.getFullPathName());
            auto wavFile = tmp.getChildFile ("lite-audio").getChildFile (juce::String::fromUTF8 ("lite-audio - áudio")).getChildFile (juce::String::fromUTF8 ("Gravação 1 (abcd).wav"));
            check (wavFile.existsAsFile(), "o som com o nome acentuado");
            juce::File again;
            check (imp::ProjectFiles::unpackZip (zip, again).wasOk() && again.getParentDirectory() != f.getParentDirectory(), "abrir de novo nao mistura as pastas");
            juce::File none;
            check (imp::ProjectFiles::unpackZip (tmp.getChildFile ("nao-existe.zip"), none).failed(), "zip que nao existe");
            imp::Project p (engine);
            check (p.load (f).wasOk(), "abre o projeto com voz da web");
            te::AudioTrack* voz = nullptr;
            for (auto t : p.getTracks())
                if (t->getName() == "Voz") voz = t;
            auto clip = voz != nullptr ? dynamic_cast<te::WaveAudioClip*> (voz->getClips().getFirst()) : nullptr;
            check (clip != nullptr, "clipe de audio na faixa Voz");
            if (clip != nullptr)
            {
                check (clip->getSourceFileReference().getFile() == wavFile, "acha o som na pasta do zip: " + clip->getSourceFileReference().getFile().getFullPathName());
                check (std::abs (clip->getPosition().getStart().inSeconds() - 1.0) < 1e-6 && std::abs (clip->getPosition().getOffset().inSeconds() - 0.25) < 1e-6,
                       "comeca em 1 s, 0,25 s dentro do arquivo");
                check (std::abs (clip->getGainDB() + 6.0f) < 0.01f, "volume do clipe -6 dB");
                int chain = 0;
                for (auto pl : voz->pluginList.getPlugins())
                    if (pl->state.hasProperty ("impVocalChain")) ++chain;
                check (chain >= 4, "cadeia de voz pop na faixa (" + juce::String (chain) + " efeitos)");
                for (auto t : p.getTracks())
                    if (t != voz) t->setMute (true);   // the voice alone
                auto out = tmp.getChildFile ("lite-audio.wav");
                const bool ok = p.exportWav (out).wasOk();
                const auto before = ok ? analyse (engine, out, 0.1, 0.95) : AudioStats {};
                const auto during = ok ? analyse (engine, out, 1.05, 1.95) : AudioStats {};
                check (during.rms > 0.02f, "a voz toca no app (rms " + juce::String (during.rms, 3) + ")");
                check (before.rms < 0.002f, "e so entra no lugar dela, em 1 s (antes rms " + juce::String (before.rms, 4) + ")");
            }
        }
        testLiteFase1 (engine, tmp);
        testLiteFase3 (engine, tmp);
        tmp.deleteRecursively();
    }

    /** The LITE's pads, grooves and song groove (web/test/fixtures/lite-fase6.impdaw): the app plays them the same way. */
    /** The LITE's effect chains (web/test/fase6-fx.test.ts writes the fixtures): its own song and the
        app's song after going through the LITE. */
    void testLiteFase3 (te::Engine& engine, const juce::File& tmp)
    {
        std::cout << "Efeitos da LITE" << std::endl;
        auto value = [] (te::Plugin* fx, const char* id) { auto param = fx != nullptr ? fx->getAutomatableParameterByID (id) : nullptr; return param != nullptr ? param->getCurrentValue() : -999.0f; };
        auto types = [] (te::AudioTrack& t)
        {
            juce::StringArray s;
            for (auto fx : t.pluginList.getPlugins()) s.add (fx->getPluginType());
            return s.joinIntoString (" ");
        };

        // The LITE's own song
        {
            auto f = tmp.getChildFile ("lite-fx.impdaw");
            check (juce::File (IMP_SOURCE_DIR).getChildFile ("web/test/fixtures/lite-fx.impdaw").copyFileTo (f), "arquivo de efeitos da web");
            auto ir = tmp.getChildFile (juce::String::fromUTF8 ("lite-fx - áudio")).getChildFile ("sala (k3f9).wav");
            ir.getParentDirectory().createDirectory();
            writeWav (ir, 0.4, [] (double t) { return (float) (std::exp (-t * 10.0) * std::sin (t * 7000.0)); });
            imp::Project p (engine);
            check (p.load (f).wasOk(), "abre os efeitos da web");
            auto tracks = p.getTracks();
            check (tracks.size() == 2, "2 faixas");
            if (tracks.size() != 2) return;
            auto& voice = *tracks[0];
            auto& synth = *tracks[1];
            check (types (voice) == "impMultiband impTransient impLoFi impVocoder impUtility volume level", "cadeia da voz: " + types (voice));
            check (types (synth) == "4osc impAutoFilter impAutoPan impConvolution impConvolution volume level", "cadeia do synth: " + types (synth));
            auto vp = voice.pluginList.getPlugins();
            check (std::abs (value (vp[0].get(), "depth") - 0.7f) < 1e-5f && std::abs (value (vp[0].get(), "highGain") - 3.0f) < 1e-5f, "OTT com os valores da web");
            check (std::abs (value (vp[1].get(), "attack") + 0.4f) < 1e-5f && ! vp[2]->isEnabled(), "transientes; lo-fi desligado");
            auto vocoder = dynamic_cast<imp::VocoderPlugin*> (vp[3].get());
            check (vocoder != nullptr && p.getSidechainSource (*vocoder) == &synth && juce::roundToInt (value (vocoder, "carrier")) == 0
                   && std::abs (value (vocoder, "formant") - 0.5f) < 1e-5f, "vocoder fala com o synth (sidechain)");
            check (vocoder != nullptr && vocoder->getNumWires() == 4, "fios do sidechain como o app liga");
            check (std::abs (value (vp[4].get(), "width") - 1.4f) < 1e-5f && std::abs (value (vp[4].get(), "monoBelow") - 120.0f) < 1e-3f, "utilidade");
            auto sp = synth.pluginList.getPlugins();
            auto af = dynamic_cast<imp::AutoFilterPlugin*> (sp[1].get());
            check (af != nullptr && juce::roundToInt (af->typeParam->getCurrentValue()) == 1 && juce::roundToInt (value (af, "rate")) == 7
                   && std::abs (value (af, "cutoff") - 900.0f) < 1e-3f, "auto-filtro passa-alta 1/16");
            check (std::abs (value (sp[2].get(), "hz") - 4.5f) < 1e-4f && juce::roundToInt (value (sp[2].get(), "rate")) == 0, "auto-pan livre a 4,5 Hz");
            auto room = dynamic_cast<imp::ConvolutionReverbPlugin*> (sp[3].get());
            auto fileRoom = dynamic_cast<imp::ConvolutionReverbPlugin*> (sp[4].get());
            check (room != nullptr && room->getRoom() == 2 && std::abs (value (room, "mix") - 0.25f) < 1e-5f, "reverb na sala");
            check (fileRoom != nullptr && fileRoom->getRoom() == -1 && fileRoom->getIrFile() == ir && ! fileRoom->isIrFileMissing()
                   && std::abs (value (fileRoom, "predelay") - 30.0f) < 1e-4f, "reverb com o arquivo de IR salvo ao lado: " + (fileRoom != nullptr ? fileRoom->getIrFile().getFullPathName() : juce::String()));
        }

        // The app's song after a trip through the LITE: the same chains, values, automation and sidechain
        {
            auto f = tmp.getChildFile ("desktop-fx-volta.impdaw");
            check (juce::File (IMP_SOURCE_DIR).getChildFile ("web/test/fixtures/desktop-fx-volta.impdaw").copyFileTo (f), "arquivo do app de volta da web");
            imp::Project p (engine);
            check (p.load (f).wasOk(), "abre o arquivo que foi e voltou");
            auto tracks = p.getTracks();
            check (tracks.size() == 2, "2 faixas");
            if (tracks.size() != 2) return;
            auto& voice = *tracks[0];
            auto& synth = *tracks[1];
            check (types (voice) == "4bandEq impMultiband impTransient impLoFi impVocoder impUtility volume level", "cadeia da voz: " + types (voice));
            check (types (synth) == "impArp 4osc impAutoFilter impAutoPan impConvolution impConvolution volume level", "arpejador antes do synth: " + types (synth));
            auto vp = voice.pluginList.getPlugins();
            auto eq = dynamic_cast<te::EqualiserPlugin*> (vp[0].get());
            check (eq != nullptr && std::abs (eq->loFreqValue.get() - 80.0f) < 1e-3f && std::abs (eq->midFreqValue1.get() - 400.0f) < 1e-3f, "EQ (que a LITE não toca) inteiro");
            auto depth = vp[1]->getAutomatableParameterByID ("depth");
            check (depth != nullptr && depth->getCurve().getNumPoints() == 2 && std::abs (depth->getCurve().getPointValue (1) - 0.9f) < 1e-5f, "automação do OTT voltou");
            check (! vp[2]->isEnabled() && std::abs (value (vp[3].get(), "crackle") - 0.4f) < 1e-5f, "transientes desligado, lo-fi com vinil");
            auto vocoder = dynamic_cast<imp::VocoderPlugin*> (vp[4].get());
            check (vocoder != nullptr && p.getSidechainSource (*vocoder) == &synth && std::abs (value (vocoder, "formant") + 0.3f) < 1e-5f, "vocoder ainda fala com o synth");
            check (std::abs (value (vp[5].get(), "gain") - 2.5f) < 1e-5f && value (vp[5].get(), "width") == 0.0f, "utilidade");
            auto sp = synth.pluginList.getPlugins();
            auto room = dynamic_cast<imp::ConvolutionReverbPlugin*> (sp[4].get());
            auto fileRoom = dynamic_cast<imp::ConvolutionReverbPlugin*> (sp[5].get());
            check (room != nullptr && room->getRoom() == 4 && fileRoom != nullptr && fileRoom->getRoom() == -1
                   && fileRoom->state.getProperty ("irFile").toString() == "/tmp/imp-fase6/sala real.wav", "as duas salas (Igreja e o arquivo)");
        }
    }

    void testLiteFase1 (te::Engine& engine, const juce::File& tmp)
    {
        namespace DP = imp::DrumPads;
        namespace G = imp::Grooves;
        auto f = tmp.getChildFile ("lite-fase6.impdaw");
        check (juce::File (IMP_SOURCE_DIR).getChildFile ("web/test/fixtures/lite-fase6.impdaw").copyFileTo (f), "arquivo da fase 1 da web");
        // The pad's own sound, where the LITE's .zip puts it
        auto cowbell = tmp.getChildFile (juce::String::fromUTF8 ("lite-fase6 - áudio")).getChildFile ("cowbell (k3f9).wav");
        cowbell.getParentDirectory().createDirectory();
        writeWav (cowbell, 0.3, [] (double t) { return (float) (0.4 * std::sin (juce::MathConstants<double>::twoPi * 800.0 * t) * std::exp (-t * 12.0)); });

        imp::Project p (engine);
        check (p.load (f).wasOk(), "abre pads e grooves da web");
        auto tracks = p.getTracks();
        check (tracks.size() == 2, "2 faixas");
        if (tracks.size() != 2) return;
        auto drums = tracks[0], keys = tracks[1];
        check (! drums->state.getChildWithName ("IMPPADS").isValid() && (bool) drums->state.getProperty ("impPads"), "pads aplicados (IMPPADS sai do arquivo)");
        auto sampler = DP::getSampler (*drums);
        check (sampler != nullptr && sampler->getNumSounds() == 8, "8 sons no sampler (" + juce::String (sampler != nullptr ? sampler->getNumSounds() : 0) + ")");
        const auto snare = DP::getPad (*drums, 38);
        check (std::abs (snare.gainDb + 6.0f) < 0.01f && std::abs (snare.pan + 1.0f) < 0.01f && snare.tuneSemitones == -12, "caixa: -6 dB, toda à esquerda, uma oitava abaixo");
        check (! DP::getPad (*drums, 39).oneShot, "palmas param no fim do passo");
        check (DP::getPad (*drums, 45).chokeGroup == 3 && DP::getPad (*drums, 42).chokeGroup == 1 && DP::getPad (*drums, 46).chokeGroup == 1, "grupos de choke");
        const auto crash = DP::getPad (*drums, 49);
        check (crash.file.getFileName() == "crash.wav" && crash.file.getParentDirectory().getFileName() == "808" && crash.name == juce::String::fromUTF8 ("Prato (808)"),
               "prato do kit 808 num kit acústico: " + crash.file.getFullPathName());
        check (DP::getPad (*drums, 36).file.getParentDirectory().getFileName() == "acustico", "o resto é do kit acústico");
        const auto own = DP::getPad (*drums, 37);
        check (own.file == cowbell && own.name == "cowbell" && own.oneShot, "som do usuário no lugar do aro: " + own.file.getFullPathName());

        te::StepClip* beat = nullptr;
        for (auto c : drums->getClips()) if (auto sc = dynamic_cast<te::StepClip*> (c)) beat = sc;
        check (beat != nullptr && G::getClipGroove (*beat) == "sw16-66" && beat->getChannels()[0]->grooveTemplate.get() == G::templateName ("sw16-66")
               && std::abs (beat->getChannels()[0]->grooveStrength.get() - 0.5f) < 1e-4f, "padrão com swing 66%, intensidade 50%");
        check (std::abs (G::getAmount (p.getEdit()) - 0.5f) < 1e-4f, "intensidade dos grooves da música");
        const auto webGroove = G::find (p.getEdit(), "cweb001");
        check (webGroove.has_value() && webGroove->timing.size() == 16 && std::abs (webGroove->timing[1] - 0.24f) < 1e-4f, "groove tirado na web está na música");
        auto mc = dynamic_cast<te::MidiClip*> (keys->getClips().getFirst());
        check (mc != nullptr && mc->getGrooveTemplate() == G::templateName ("cweb001") && std::abs (mc->getGrooveStrength() - 0.5f) < 1e-4f,
               "clipe MIDI toca com o groove da web");
        check (! p.getEdit().getUndoManager().canUndo(), "abrir não deixa nada para desfazer");

        // Played: the snare (left only, an octave down) lands where the swing puts it, the closed
        // hi-hat cuts the open one
        keys->setMute (true);
        juce::AudioBuffer<float> b;
        p.getEdit().getTransport().stop (false, true);
        double sr = 44100.0;
        imp::Export::renderToBuffer (p, false, false, b, sr);
        auto rms = [&] (int ch, double from, double to)
        {
            const int s0 = (int) (from * sr), s1 = std::min (b.getNumSamples(), (int) (to * sr));
            return s1 > s0 && ch < b.getNumChannels() ? b.getRMSLevel (ch, s0, s1 - s0) : 0.0f;
        };
        double onset = -1.0;
        for (int i = (int) (1.0 * sr); i < b.getNumSamples() && onset < 0.0; ++i)
            if (std::abs (b.getSample (0, i)) > 0.01f) onset = i / sr;
        // beat 2.25 with 0.32 x 50% of a sixteenth late: 2.29 beats = 1.145 s
        check (std::abs (onset - 1.145) < 0.004, "caixa com swing a 50% em 1,145 s (" + juce::String (onset, 4) + ")");
        check (rms (0, 1.15, 1.4) > 0.01f && rms (1, 1.15, 1.4) < 0.001f, "caixa só na esquerda (" + juce::String (rms (0, 1.15, 1.4), 4) + " / " + juce::String (rms (1, 1.15, 1.4), 5) + ")");
        check (rms (0, 0.1, 0.45) > 0.01f && rms (0, 0.75, 0.98) < 0.003f, "chimbal fechado corta o aberto (" + juce::String (rms (0, 0.75, 0.98), 5) + ")");
    }

    void testRacks (te::Engine& engine)
    {
        std::cout << "Racks, macros e LFO" << std::endl;
        namespace R = imp::Racks;
        namespace M = imp::Modulation;
        auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("imp-rack-tests");
        tmp.deleteRecursively();
        tmp.createDirectory();

        imp::Project p (engine);
        double sr = 44100.0;
        auto render = [&] (juce::AudioBuffer<float>& b) { p.getEdit().getTransport().stop (false, true); imp::Export::renderToBuffer (p, false, false, b, sr); };
        auto rmsDb = [&] (const juce::AudioBuffer<float>& b, double from, double to)
        {
            const int a = juce::jlimit (0, b.getNumSamples(), (int) (from * sr)), z = juce::jlimit (0, b.getNumSamples(), (int) (to * sr));
            return z > a ? juce::Decibels::gainToDecibels (b.getRMSLevel (0, a, z - a), -120.0f) : -120.0f;
        };
        auto sine = [] (te::Plugin* plugin)
        {
            if (auto w = dynamic_cast<imp::WavetableSynth*> (plugin)) { w->applyPreset (0); w->set ("posA", 0.0f); }
        };

        // A sine A4 (beats 0-2) and A2 (beats 4-6) at 120 bpm
        p.createNew (false);
        p.setBpm (120.0);
        auto track = p.addWavetableTrack (0);
        te::Plugin::Ptr synth = track != nullptr ? track->pluginList.findFirstPluginOfType<imp::WavetableSynth>() : nullptr;
        check (synth != nullptr, "faixa com sintetizador");
        if (synth == nullptr) return;
        sine (synth.get());
        if (auto c = p.addMidiClip (*track, te::BeatPosition(), te::BeatDuration::fromBeats (8.0)))
        {
            c->getSequence().addNote (69, te::BeatPosition::fromBeats (0.0), te::BeatDuration::fromBeats (2.0), 100, 0, nullptr);
            c->getSequence().addNote (45, te::BeatPosition::fromBeats (4.0), te::BeatDuration::fromBeats (2.0), 100, 0, nullptr);
        }
        juce::AudioBuffer<float> ref, out;
        render (ref);
        const float high0 = rmsDb (ref, 0.2, 0.9), low0 = rmsDb (ref, 2.2, 2.9);
        check (high0 > -40.0f && low0 > -40.0f, "referencia soa (" + juce::String (high0, 1) + " / " + juce::String (low0, 1) + " dB)");

        // Wrapping the synth keeps its place and its sound
        const int slot = track->pluginList.indexOf (synth.get());
        auto rack = R::wrap (p, *synth);
        check (rack != nullptr && track->pluginList.indexOf (rack) == slot, "o rack fica no lugar do instrumento");
        if (rack == nullptr) return;
        te::RackType::Ptr type = rack->type;
        check (R::getKind (*type) == R::Kind::instrument && synth->isInRack(), "rack de instrumento com o synth dentro");
        auto chains = R::getChains (*type);
        check (chains.size() == 1 && chains[0].plugins.size() == 1 && chains[0].plugins[0] == synth.get() && chains[0].fader != nullptr,
               "uma cadeia: synth + volume");
        check (R::getMacros (*type).size() == R::numMacros && R::getMacros (*type)[0]->getCurrentValue() == 0.0f, "8 macros, em zero");
        render (out);
        check (std::abs (rmsDb (out, 0.2, 0.9) - high0) < 0.5f && std::abs (pitchAt (out, sr, 0.4) - 440.0f) < 3.0f,
               "dentro do rack soa igual (" + juce::String (rmsDb (out, 0.2, 0.9), 1) + " dB)");

        // A second chain plays along: layers add up
        const int layer = R::addChain (*type, "Camada");
        auto second = R::addPlugin (*type, layer, imp::WavetableSynth::xmlTypeName);
        sine (second);
        check (layer == 1 && second != nullptr && R::getChainOf (*second) == 1, "segunda cadeia com outro synth");
        render (out);
        const float layered = rmsDb (out, 0.2, 0.9) - high0;
        check (layered > 2.5f && layered < 6.5f, "duas camadas somam (+" + juce::String (layered, 1) + " dB)");

        R::setMuted (*type, 1, true);
        render (out);
        check (std::abs (rmsDb (out, 0.2, 0.9) - high0) < 0.5f, "cadeia muda sai da soma");
        R::setMuted (*type, 1, false);
        R::setSoloed (*type, 1, true);
        render (out);
        check (std::abs (rmsDb (out, 0.2, 0.9) - high0) < 0.5f && R::getChains (*type)[1].soloed, "solo deixa so uma cadeia");
        R::setSoloed (*type, 1, false);

        // Keyboard split: chain 1 from C4 up, chain 2 below it and 12 dB down
        R::setKeyRange (*type, 0, 60, 127);
        auto range = R::setKeyRange (*type, 1, 0, 59);
        chains = R::getChains (*type);
        check (range != nullptr && chains[1].getRange() == range && chains[1].plugins.size() == 2 && chains[0].getRange() != nullptr,
               "faixa de notas no comeco de cada cadeia");
        check (range != nullptr && range->passes (59, 100) && ! range->passes (60, 100), "C4 vai para a mao direita");
        chains[1].fader->setVolumeDb (-12.0f);
        render (out);
        {
            const float high = rmsDb (out, 0.2, 0.9), low = rmsDb (out, 2.2, 2.9);
            check (std::abs (high - high0) < 0.5f, "A4 so na cadeia de cima (" + juce::String (high - high0, 1) + " dB)");
            check (std::abs (low - (low0 - 12.0f)) < 1.0f, "A2 so na cadeia de baixo, 12 dB abaixo (" + juce::String (low - low0, 1) + " dB)");
            check (std::abs (pitchAt (out, sr, 2.4) - 110.0f) < 2.0f, "o A2 continua afinado");
        }
        if (range != nullptr)
        {
            range->transposeParam->setParameter (12.0f, juce::sendNotification);
            render (out);
            check (std::abs (pitchAt (out, sr, 2.4) - 220.0f) < 3.0f, "transpor a cadeia sobe uma oitava");
            range->transposeParam->setParameter (0.0f, juce::sendNotification);
            range->lowVelocityParam->setParameter (110.0f, juce::sendNotification);   // the notes have velocity 100
            render (out);
            check (rmsDb (out, 2.2, 2.9) < -70.0f, "camada de velocity: notas fracas nao passam");
            range->lowVelocityParam->setParameter (1.0f, juce::sendNotification);
        }

        // Macros: macro 1 raises chain 2 from silence to 0 dB
        auto macros = R::getMacros (*type);
        chains = R::getChains (*type);
        chains[1].fader->volParam->setParameter (0.0f, juce::sendNotification);
        const float unity = te::decibelsToVolumeFaderPosition (0.0f);
        check (M::link (*chains[1].fader->volParam, *macros[0], unity), "macro ligado ao volume da cadeia");
        check (M::getLinks (p.getEdit(), *macros[0]).size() == 1 && std::abs (M::getAmount (*chains[1].fader->volParam, *macros[0]) - unity) < 1.0e-4f,
               "o macro sabe o que move");
        macros[0]->setParameter (0.0f, juce::sendNotification);
        render (out);
        check (rmsDb (out, 2.2, 2.9) < -70.0f, "macro em zero: cadeia calada");
        macros[0]->setParameter (1.0f, juce::sendNotification);
        render (out);
        check (std::abs (rmsDb (out, 2.2, 2.9) - low0) < 1.0f, "macro no maximo: cadeia a 0 dB (" + juce::String (rmsDb (out, 2.2, 2.9) - low0, 1) + " dB)");
        check (M::describeParameter (*chains[1].fader->volParam).startsWith (chains[1].name), "nome do destino diz a cadeia");

        // Free LFO on the track volume: a square wave, 1/4, swings the level every eighth note
        auto volume = imp::Project::getVolumePlugin (*track);
        auto lfo = M::addLfo (*track);
        check (lfo != nullptr && M::getLfos (*track).size() == 1 && M::getLfoName (*track, *lfo) == "LFO 1", "LFO 1 na faixa");
        if (lfo != nullptr && volume != nullptr)
        {
            lfo->waveParam->setParameter ((float) te::LFOModifier::waveSquare, juce::sendNotification);
            lfo->rateTypeParam->setParameter ((float) te::ModifierCommon::quarter, juce::sendNotification);
            check (M::link (*volume->volParam, *lfo, 0.25f) && M::isLinked (*volume->volParam, *lfo), "LFO ligado ao volume");
            check (! M::link (*lfo->rateParam, *lfo, 0.5f), "o LFO nao modula a si mesmo");
            render (out);
            // quarter = 0.5 s at 120 bpm: high for 0.25 s, low for 0.25 s
            float minDb = 0.0f, maxDb = -200.0f;
            for (int i = 0; i < 4; ++i)   // the A4 lasts 1 s
            {
                const double t0 = i * 0.25 + 0.05;
                const float db = rmsDb (out, t0, t0 + 0.15);
                minDb = std::min (minDb, db);
                maxDb = std::max (maxDb, db);
            }
            check (maxDb - minDb > 6.0f, "o LFO faz o volume subir e descer (" + juce::String (maxDb - minDb, 1) + " dB)");
            const float swing = maxDb - minDb;

            // An LFO can reach inside a rack too
            M::unlink (*volume->volParam, *lfo);
            check (! M::isLinked (*volume->volParam, *lfo), "desligar o LFO");
            check (M::getParameters (*track).contains (chains[0].fader->volParam.get()) && M::getParameters (*track).contains (macros[0].get()),
                   "parametros dentro do rack aparecem como destino");
            check (! M::getParameters (*track).contains (rack->wetGain.get()), "ganhos internos do rack ficam de fora");
            M::link (*chains[0].fader->volParam, *lfo, 0.25f);
            render (out);
            float lo = 0.0f, hi = -200.0f;
            for (int i = 0; i < 3; ++i)
            {
                const double t0 = i * 0.25 + 0.05;
                lo = std::min (lo, rmsDb (out, t0, t0 + 0.15));
                hi = std::max (hi, rmsDb (out, t0, t0 + 0.15));
            }
            check (hi - lo > 6.0f, "LFO no volume de uma cadeia (" + juce::String (hi - lo, 1) + " dB)");
            juce::ignoreUnused (swing);

            // Save with the LFO running: the knob comes back where the user left it
            const float base = chains[0].fader->volParam->getCurrentExplicitValue();
            auto f = tmp.getChildFile ("rack.impdaw");
            check (p.saveAs (f).wasOk(), "salvar com rack e LFO");
            if (auto demo = juce::SystemStats::getEnvironmentVariable ("IMP_RACK_DEMO", {}); demo.isNotEmpty())
                f.copyFileTo (juce::File (demo));   // to look at in the app
            imp::Project q (engine);
            check (q.load (f).wasOk(), "abrir com rack e LFO");
            auto qt = q.getTracks()[0];
            auto qr = qt != nullptr ? qt->pluginList.findFirstPluginOfType<te::RackInstance>() : nullptr;
            check (qr != nullptr, "o rack volta");
            if (qr != nullptr)
            {
                auto qc = R::getChains (*qr->type);
                check (qc.size() == 2 && qc[0].name == chains[0].name && qc[1].name == "Camada" && qc[1].getRange() != nullptr
                       && juce::roundToInt (qc[1].getRange()->highParam->getCurrentValue()) == 59, "cadeias, nomes e faixas voltam");
                auto qm = R::getMacros (*qr->type);
                check (qm.size() == R::numMacros && qm[0]->getCurrentValue() == 1.0f
                       && std::abs (M::getAmount (*qc[1].fader->volParam, *qm[0]) - unity) < 1.0e-4f, "macros e ligacoes voltam");
                auto ql = M::getLfos (*qt);
                check (ql.size() == 1 && std::abs (M::getAmount (*qc[0].fader->volParam, *ql[0]) - 0.25f) < 1.0e-4f
                       && juce::roundToInt (ql[0]->waveParam->getCurrentValue()) == te::LFOModifier::waveSquare, "LFO e destino voltam");
                check (std::abs (qc[0].fader->volParam->getCurrentExplicitValue() - base) < 1.0e-3f,
                       "volume base volta igual, nao o valor modulado (" + juce::String (qc[0].fader->volParam->getCurrentExplicitValue(), 3) + " vs " + juce::String (base, 3) + ")");
                juce::AudioBuffer<float> again;
                q.getEdit().getTransport().stop (false, true);
                double sr2 = 0;
                imp::Export::renderToBuffer (q, false, false, again, sr2);
                check (std::abs (rmsDb (again, 2.2, 2.9) - rmsDb (out, 2.2, 2.9)) < 1.0f, "o projeto aberto soa igual");
            }

            M::removeLfo (*lfo);
            check (M::getLfos (*track).isEmpty() && chains[0].fader->volParam->getAssignments().isEmpty(), "apagar o LFO desfaz as ligacoes");
        }

        // Chains: removing renumbers, the rack goes away with its type
        R::removeChain (*type, 0);
        chains = R::getChains (*type);
        check (chains.size() == 1 && chains[0].name == "Camada" && chains[0].plugins.contains (second), "apagar a cadeia 1 deixa a outra");
        {
            auto movable = R::addPlugin (*type, 0, imp::SaturatorPlugin::xmlTypeName);
            chains = R::getChains (*type);
            check (chains[0].plugins.getLast() == movable, "efeito entra depois do instrumento");
            R::movePlugin (*movable, -1);
            chains = R::getChains (*type);
            check (chains[0].plugins.indexOf (movable) == 1, "mover o efeito na cadeia");
            R::removePlugin (*movable);
            check (R::getChains (*type)[0].plugins.size() == 2, "tirar o efeito da cadeia");
        }
        const int racksBefore = p.getEdit().getRackList().size();
        R::remove (*rack);
        check (track->pluginList.findFirstPluginOfType<te::RackInstance>() == nullptr && p.getEdit().getRackList().size() == racksBefore - 1,
               "apagar o rack apaga o tipo");

        // Objects of the old Edit must go before it does
        lfo = nullptr;
        type = nullptr;
        synth = nullptr;
        macros.clear();
        chains.clear();

        // Presets
        {
            p.createNew (false);
            auto t = p.addWavetableTrack (0);
            auto par = R::createPreset (p, *t, R::Preset::parallelCompression);
            check (par != nullptr && R::getKind (*par->type) == R::Kind::effect, "compressao paralela e um rack de efeitos");
            if (par != nullptr)
            {
                auto c = R::getChains (*par->type);
                check (c.size() == 2 && c[0].plugins.isEmpty() && c[1].plugins.size() == 1
                       && dynamic_cast<te::CompressorPlugin*> (c[1].plugins[0]) != nullptr, "seco + comprimido");
                auto m = R::getMacros (*par->type);
                check (m[0]->macroName.get() == "Comprimido" && M::isLinked (*c[1].fader->volParam, *m[0]), "macro Comprimido");
                check (t->pluginList.indexOf (par) == t->pluginList.indexOf (imp::Project::getVolumePlugin (*t)) - 1, "rack de efeitos antes do volume");
            }

            p.createNew (false);
            auto keys = p.addLibraryInstrumentTrack ("piano");
            auto split = keys != nullptr ? R::createPreset (p, *keys, R::Preset::keyboardSplit) : nullptr;
            check (split != nullptr, "divisao de teclado");
            if (split != nullptr)
            {
                auto c = R::getChains (*split->type);
                check (c.size() == 2 && c[0].getRange() != nullptr && c[1].getRange() != nullptr
                       && dynamic_cast<imp::SamplerInstrument*> (c[1].plugins.getLast()) != nullptr, "mao direita e mao esquerda com baixo");
                check (keys->pluginList.indexOf (split) == 0, "rack de instrumento no lugar do instrumento");
            }
            auto layers = p.addInstrumentTrack();
            auto lay = layers != nullptr ? R::createPreset (p, *layers, R::Preset::instrumentLayers) : nullptr;
            check (lay != nullptr && R::getChains (*lay->type).size() == 2, "camadas de instrumento");

            // Undo takes a new rack back out
            auto undoTrack = p.addInstrumentTrack();
            p.getEdit().getUndoManager().beginNewTransaction();
            R::createPreset (p, *undoTrack, R::Preset::emptyEffects);
            check (undoTrack->pluginList.findFirstPluginOfType<te::RackInstance>() != nullptr, "rack vazio");
            p.getEdit().getUndoManager().undo();
            check (undoTrack->pluginList.findFirstPluginOfType<te::RackInstance>() == nullptr, "desfazer tira o rack");
        }

        tmp.deleteRecursively();
    }


    /** The channel mask a WAVE_FORMAT_EXTENSIBLE file declares (0 when it has none). */
    static juce::uint32 readWavChannelMask (const juce::File& f)
    {
        juce::MemoryBlock data;
        if (! f.loadFileAsData (data) || data.getSize() < 64)
            return 0;
        auto* b = static_cast<const juce::uint8*> (data.getData());
        auto u32 = [b] (size_t at) { return (juce::uint32) b[at] | ((juce::uint32) b[at + 1] << 8) | ((juce::uint32) b[at + 2] << 16) | ((juce::uint32) b[at + 3] << 24); };
        for (size_t pos = 12; pos + 8 <= data.getSize();)
        {
            const auto size = u32 (pos + 4);
            if (std::memcmp (b + pos, "fmt ", 4) == 0)
                return (b[pos + 8] == 0xfe && b[pos + 9] == 0xff && size >= 24) ? u32 (pos + 8 + 20) : 0;
            pos += 8 + size + (size & 1);
        }
        return 0;
    }

    void testSurround (te::Engine& engine)
    {
        std::cout << "Surround e Atmos" << std::endl;
        namespace S = imp::Surround;
        using F = S::Format;
        auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("imp-surround-tests");
        tmp.deleteRecursively();
        tmp.createDirectory();

        // The panning law: a point lands on its speaker, the power always adds up to 1
        {
            float g[S::maxChannels];
            auto power = [&g] (F f) { float e = 0; for (int c = 0; c < S::getNumChannels (f); ++c) e += g[c] * g[c]; return e; };
            S::computeGains (F::s5_1, -1.0f, 1.0f, 0.0f, 0.0f, g);
            check (std::abs (g[0] - 1.0f) < 1.0e-4f, "5.1: frente esquerda so no L");
            S::computeGains (F::s5_1, 0.0f, 1.0f, 0.0f, 0.0f, g);
            check (std::abs (g[2] - 1.0f) < 1.0e-4f, "5.1: frente ao meio no centro");
            S::computeGains (F::s5_1, 1.0f, -1.0f, 0.0f, 0.0f, g);
            check (std::abs (g[5] - 1.0f) < 1.0e-4f, "5.1: atras a direita no Rs");
            S::computeGains (F::s7_1, 0.0f, 0.0f, 0.0f, 0.0f, g);
            check (std::abs (g[6] - 0.7071f) < 1.0e-3f && std::abs (g[7] - 0.7071f) < 1.0e-3f, "7.1: no meio da sala, entre as laterais");
            S::computeGains (F::s7_1_4, -1.0f, 1.0f, 1.0f, 0.0f, g);
            check (std::abs (g[8] - 1.0f) < 1.0e-4f, "7.1.4: no alto a frente esquerda, no Ltf");
            S::computeGains (F::s7_1_4, 0.0f, 0.0f, 0.0f, 1.0f, g);
            bool even = true;
            for (int c = 0; c < 12; ++c)
                even = even && (c == 3 ? g[c] == 0.0f : std::abs (g[c] - std::sqrt (1.0f / 11.0f)) < 1.0e-4f);
            check (even, "tamanho 100%: todas as caixas iguais, LFE fora");

            juce::Random rnd (7);
            float worst = 0.0f;
            bool lfeClean = true;
            for (auto f : { F::s5_1, F::s7_1, F::s7_1_4 })
                for (int i = 0; i < 300; ++i)
                {
                    S::computeGains (f, rnd.nextFloat() * 2.0f - 1.0f, rnd.nextFloat() * 2.0f - 1.0f, rnd.nextFloat(), rnd.nextFloat(), g);
                    worst = std::max (worst, std::abs (power (f) - 1.0f));
                    lfeClean = lfeClean && g[3] == 0.0f;
                }
            check (worst < 1.0e-4f && lfeClean, "potencia constante em qualquer posicao (erro " + juce::String (worst, 6) + ")");

            auto mask = [] (F f) { juce::uint32 m = 0; for (auto t : S::getChannelSet (f).getChannelTypes()) m |= 1u << ((int) t - 1); return m; };
            check (mask (F::s5_1) == 0x60F && mask (F::s7_1) == 0x63F && mask (F::s7_1_4) == 0x2D63F, "mascaras de canais do WAV");
            check (S::getLoudnessWeights (6) == std::vector<float> { 1, 1, 1, 0, 1.41f, 1.41f }
                   && S::getLoudnessWeights (8) == std::vector<float> { 1, 1, 1, 0, 1, 1, 1.41f, 1.41f }
                   && S::getLoudnessWeights (12)[8] == 1.0f, "pesos do BS.1770 (LFE fora, laterais +1,5 dB)");

            // Loudness of the same tone in L, in a side surround and in the LFE
            auto tone = [] (int channel)
            {
                juce::AudioBuffer<float> b (6, 44100 * 4);
                b.clear();
                for (int i = 0; i < b.getNumSamples(); ++i)
                    b.setSample (channel, i, 0.1f * std::sin (2.0f * juce::MathConstants<float>::pi * 1000.0f * (float) i / 44100.0f));
                return imp::Loudness::measureIntegrated (b, 44100.0);
            };
            const float front = tone (0), side = tone (4), sub = tone (3);
            check (std::abs (side - front - 1.49f) < 0.05f && sub <= -99.0f,
                   "loudness: lateral pesa +1,5 dB, LFE nao conta (" + juce::String (side - front, 2) + " dB)");
        }

        imp::Project p (engine);
        auto exportFile = [&] (const juce::String& name, imp::Export::Settings s, juce::AudioBuffer<float>& b, double& rate, float* lufs = nullptr)
        {
            auto f = tmp.getChildFile (name);
            auto r = imp::Export::render (p, f, s, nullptr, lufs);
            if (r.failed())
                return r;
            f = f.withFileExtension (imp::Export::getFileExtension (s.format));
            juce::AudioFormatManager fm;
            fm.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (f));
            if (reader == nullptr)
                return juce::Result::fail ("sem leitor");
            rate = reader->sampleRate;
            b.setSize ((int) reader->numChannels, (int) reader->lengthInSamples);
            reader->read (&b, 0, b.getNumSamples(), 0, true, true);
            return juce::Result::ok();
        };
        auto rmsDb = [] (const juce::AudioBuffer<float>& b, int ch, double rate, double from, double to)
        {
            if (ch >= b.getNumChannels()) return -200.0f;
            const int a = juce::jlimit (0, b.getNumSamples(), (int) (from * rate)), z = juce::jlimit (0, b.getNumSamples(), (int) (to * rate));
            return z > a ? juce::Decibels::gainToDecibels (b.getRMSLevel (ch, a, z - a), -200.0f) : -200.0f;
        };
        auto loudest = [&] (const juce::AudioBuffer<float>& b, double rate, double from, double to, float& level)
        {
            int best = -1; level = -200.0f; float second = -200.0f;
            for (int c = 0; c < b.getNumChannels(); ++c)
            {
                const float l = rmsDb (b, c, rate, from, to);
                if (l > level) { second = level; level = l; best = c; }
                else second = std::max (second, l);
            }
            level -= second;   // how far ahead of the next channel
            return best;
        };

        // A sine A4 for 2 s, then an A1 (55 Hz) for 1 s
        p.createNew (false);
        p.setBpm (120.0);
        auto track = p.addWavetableTrack (0);
        if (track == nullptr) { check (false, "faixa"); return; }
        if (auto w = track->pluginList.findFirstPluginOfType<imp::WavetableSynth>()) { w->applyPreset (0); w->set ("posA", 0.0f); }
        if (auto c = p.addMidiClip (*track, te::BeatPosition(), te::BeatDuration::fromBeats (8.0)))
        {
            c->getSequence().addNote (69, te::BeatPosition::fromBeats (0.0), te::BeatDuration::fromBeats (4.0), 100, 0, nullptr);
            c->getSequence().addNote (33, te::BeatPosition::fromBeats (4.0), te::BeatDuration::fromBeats (2.0), 100, 0, nullptr);
        }
        imp::Export::Settings wav;
        juce::AudioBuffer<float> ref, out;
        double rate = 44100.0;
        check (exportFile ("ref.wav", wav, ref, rate).wasOk() && ref.getNumChannels() == 2, "projeto estereo exporta 2 canais");
        const float refL = rmsDb (ref, 0, rate, 0.3, 1.7), refLow = rmsDb (ref, 0, rate, 2.2, 2.8);

        // Into 5.1: the track gets its panner, last; the master its monitor, last
        S::setFormat (p, F::s5_1);
        auto panner = S::getPanner (*track);
        check (S::getFormat (p.getEdit()) == F::s5_1 && panner != nullptr && panner->isEnabled()
               && track->pluginList.getPlugins().getLast() == panner, "5.1: panner no fim da faixa");
        auto monitor = S::getMonitorPlugin (p.getEdit());
        check (monitor != nullptr && monitor->isEnabled() && p.getEdit().getMasterPluginList().getPlugins().getLast() == monitor,
               "monitor no fim do master");
        check (! p.getUserPlugins (*track).contains (panner), "o panner nao aparece entre os efeitos");
        if (panner == nullptr || monitor == nullptr) return;

        // As placed by default (front, full width) it sounds like the stereo mix, in L and R
        check (exportFile ("front.wav", wav, out, rate).wasOk() && out.getNumChannels() == 6, "export 5.1 com 6 canais");
        check (readWavChannelMask (tmp.getChildFile ("front.wav")) == 0x60F, "WAV com mascara 5.1 (0x60F)");
        check (std::abs (rmsDb (out, 0, rate, 0.3, 1.7) - refL) < 0.3f && std::abs (rmsDb (out, 1, rate, 0.3, 1.7) - refL) < 0.3f
               && rmsDb (out, 2, rate, 0.3, 1.7) < -90.0f && rmsDb (out, 4, rate, 0.3, 1.7) < -90.0f && rmsDb (out, 3, rate, 0.3, 2.8) < -90.0f,
               "na posicao inicial so L e R, como no estereo (" + juce::String (rmsDb (out, 0, rate, 0.3, 1.7) - refL, 2) + " dB)");

        // Narrow and to the back right: all in Rs, as loud as both sides were together
        panner->widthParam->setParameter (0.0f, juce::sendNotification);
        panner->xParam->setParameter (1.0f, juce::sendNotification);
        panner->yParam->setParameter (-1.0f, juce::sendNotification);
        exportFile ("rear.wav", wav, out, rate);
        {
            float ahead = 0.0f;
            const int ch = loudest (out, rate, 0.3, 1.7, ahead);
            check (ch == 5 && ahead > 60.0f && std::abs (rmsDb (out, 5, rate, 0.3, 1.7) - (refL + 3.0f)) < 0.4f,
                   "atras a direita: tudo no Rs (" + juce::String (rmsDb (out, 5, rate, 0.3, 1.7) - refL, 2) + " dB sobre um lado)");
        }

        // LFE: the A1 goes to the sub, the A4 doesn't
        panner->lfeParam->setParameter (1.0f, juce::sendNotification);
        exportFile ("lfe.wav", wav, out, rate);
        {
            const float lowInSub = rmsDb (out, 3, rate, 2.2, 2.8), highInSub = rmsDb (out, 3, rate, 0.3, 1.7);
            check (std::abs (lowInSub - refLow) < 1.0f && highInSub < refL - 35.0f,
                   "LFE leva o grave (" + juce::String (lowInSub - refLow, 1) + " dB) e corta o A4 (" + juce::String (highInSub - refL, 1) + " dB)");
        }
        panner->lfeParam->setParameter (0.0f, juce::sendNotification);

        // Folded to two channels: the downmix, and headphones (right ear first and louder)
        {
            auto s = wav;
            s.speakers = imp::Export::Speakers::stereoDownmix;
            check (exportFile ("downmix.wav", s, out, rate).wasOk() && out.getNumChannels() == 2, "downmix estereo: 2 canais");
            check (std::abs (rmsDb (out, 1, rate, 0.3, 1.7) - (refL + 3.0f - 3.01f)) < 0.4f && rmsDb (out, 0, rate, 0.3, 1.7) < -90.0f,
                   "Rs entra no direito a -3 dB (" + juce::String (rmsDb (out, 1, rate, 0.3, 1.7) - refL, 2) + ")");
            s.speakers = imp::Export::Speakers::headphones;
            check (exportFile ("fones.wav", s, out, rate).wasOk() && out.getNumChannels() == 2, "fones: 2 canais");
            const float left = rmsDb (out, 0, rate, 0.3, 1.7), right = rmsDb (out, 1, rate, 0.3, 1.7);
            // Delay between the ears: the lag (within 1 ms) where left best matches right
            int bestLag = 0;
            double best = -1.0e9;
            const int from = (int) (0.5 * rate), len = (int) (0.5 * rate);
            for (int lag = -(int) (0.001 * rate); lag <= (int) (0.001 * rate); ++lag)
            {
                double sum = 0.0;
                for (int i = 0; i < len; ++i)
                    sum += out.getSample (1, from + i) * out.getSample (0, from + i + lag);
                if (sum > best) { best = sum; bestLag = lag; }
            }
            const double lagMs = 1000.0 * bestLag / rate;
            check (right > left + 1.0f && left > -60.0f && lagMs > 0.25 && lagMs < 0.8,
                   "fones: ouvido direito mais forte (" + juce::String (right - left, 1) + " dB) e antes (" + juce::String (lagMs, 2) + " ms)");
            check (monitor->getMode() == S::getMonitor (p.getEdit()), "o monitor volta ao modo de antes");
        }

        // 7.1.4: up on the ceiling, front left; 12 channels with their mask
        S::setFormat (p, F::s7_1_4);
        panner->xParam->setParameter (-1.0f, juce::sendNotification);
        panner->yParam->setParameter (1.0f, juce::sendNotification);
        panner->zParam->setParameter (1.0f, juce::sendNotification);
        check (exportFile ("atmos.wav", wav, out, rate).wasOk() && out.getNumChannels() == 12
               && readWavChannelMask (tmp.getChildFile ("atmos.wav")) == 0x2D63F, "7.1.4: 12 canais, mascara 0x2D63F");
        {
            float ahead = 0.0f;
            check (loudest (out, rate, 0.3, 1.7, ahead) == 8 && ahead > 60.0f, "no teto a frente esquerda: so no Ltf");
        }
        {
            auto s = wav;
            s.format = imp::Export::Format::flac;
            check (imp::Export::render (p, tmp.getChildFile ("x.flac"), s).failed(), "FLAC nao guarda 12 canais: avisa");
            s.speakers = imp::Export::Speakers::stereoDownmix;
            check (imp::Export::render (p, tmp.getChildFile ("x.flac"), s).wasOk(), "FLAC em estereo funciona");
        }

        // Loudness target with the limiter, linked over the 12 channels
        {
            p.setMasterLimiterEnabled (true);
            panner->sizeParam->setParameter (0.4f, juce::sendNotification);
            auto s = wav;
            s.loudnessTarget = -16.0f;
            s.loudnessCeilingDb = -1.0f;
            float lufs = -100.0f;
            check (exportFile ("loud.wav", s, out, rate, &lufs).wasOk(), "export com meta de loudness");
            const float measured = imp::Loudness::measureIntegrated (out, rate), peak = imp::Loudness::measurePeakDb (out);
            check (std::abs (measured + 16.0f) < 1.0f && std::abs (lufs - measured) < 0.05f && peak <= -0.9f,
                   "7.1.4 em -16 LUFS (" + juce::String (measured, 1) + ") com picos sob o teto (" + juce::String (peak, 2) + " dB)");

            // Masterizar: only the limiter in surround, and it counts as mastered
            imp::Mastering::Report rep;
            const auto& target = imp::Loudness::getTargets()[0];
            const bool mastered = imp::Mastering::master (p, target, &rep).wasOk();
            check (mastered && imp::Mastering::isMastered (p)
                   && p.getEdit().getMasterPluginList().findFirstPluginOfType<te::EqualiserPlugin>() == nullptr
                   && std::abs (rep.finalLufs - target.lufs) < 1.0f,
                   "masterizar em surround: so o limiter, " + juce::String (rep.finalLufs, 1) + " LUFS");
            imp::Mastering::remove (p);
            check (! imp::Mastering::isMastered (p), "tirar a masterizacao");
            panner->sizeParam->setParameter (0.0f, juce::sendNotification);
        }

        // Sends stay stereo (before the panner); a return fills the room
        auto ret = p.addReturnTrack (imp::ImpReverbPlugin::xmlTypeName, "Reverb");
        {
            auto send = p.getSend (*track, ret != nullptr ? p.getReturnBus (*ret) : 0);
            auto retPanner = ret != nullptr ? S::getPanner (*ret) : nullptr;
            check (send != nullptr && track->pluginList.indexOf (send) < track->pluginList.indexOf (panner)
                   && track->pluginList.getPlugins().getLast() == panner, "envio antes do panner");
            check (retPanner != nullptr && retPanner->sizeParam->getCurrentValue() > 0.4f && retPanner->isEnabled(),
                   "retorno com panner que enche a sala");
        }

        // Stems: one channel per speaker
        {
            auto s = wav;
            s.stems = true;
            juce::Array<juce::File> files;
            auto dir = tmp.getChildFile ("stems");
            check (imp::Export::render (p, dir, s, &files).wasOk() && ! files.isEmpty(), "stems em surround");
            juce::AudioFormatManager fm;
            fm.registerBasicFormats();
            bool all12 = ! files.isEmpty();
            for (auto& f : files)
            {
                std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (f));
                all12 = all12 && reader != nullptr && reader->numChannels == 12;
            }
            check (all12, "cada stem com 12 canais");
        }

        // Freezing keeps the panner live after the frozen part
        check (p.setFrozen (*track, true).wasOk() && panner->isEnabled(), "congelar em surround");
        exportFile ("frozen.wav", wav, out, rate);
        {
            float ahead = 0.0f;
            check (loudest (out, rate, 0.3, 1.7, ahead) == 8, "congelada continua no Ltf");
        }
        p.setFrozen (*track, false);

        // Live playback (with an audio device): the graph carries 12 channels to the monitor
        if (juce::SystemStats::getEnvironmentVariable ("IMP_TEST_AUDIO", {}).isNotEmpty())
        {
            auto& transport = p.getEdit().getTransport();
            transport.setPosition (te::TimePosition());
            for (int c = 0; c < 12; ++c) monitor->takePeak (c);
            transport.play (false);
            const auto until = juce::Time::getMillisecondCounter() + 1200;
            while (juce::Time::getMillisecondCounter() < until)
                juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
            transport.stop (false, true);
            const float ltf = monitor->takePeak (8), l = monitor->takePeak (0);
            check (ltf > 0.05f && l < ltf * 0.01f, "tocando: o som chega no Ltf (" + juce::String (ltf, 3) + ")");
        }

        // Saved and opened again: format, positions and how you listen
        S::setMonitor (p.getEdit(), S::Monitor::stereo);
        auto file = tmp.getChildFile ("surround.impdaw");
        check (p.saveAs (file).wasOk(), "salvar projeto surround");
        if (auto demo = juce::SystemStats::getEnvironmentVariable ("IMP_SURROUND_DEMO", {}); demo.isNotEmpty())
            file.copyFileTo (juce::File (demo));
        {
            imp::Project q (engine);
            check (q.load (file).wasOk(), "abrir projeto surround");
            {
                const auto until = juce::Time::getMillisecondCounter() + 1500;
                while (juce::Time::getMillisecondCounter() < until)
                    juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
                check (! q.getEdit().hasChangedSinceSaved(), "abrir nao marca o projeto como mudado");
            }
            auto qt = q.getTracks().isEmpty() ? nullptr : q.getTracks().getFirst();
            auto qp = qt != nullptr ? S::getPanner (*qt) : nullptr;
            auto qm = S::getMonitorPlugin (q.getEdit());
            check (S::getFormat (q.getEdit()) == F::s7_1_4 && qp != nullptr && qp->isEnabled() && qp->getFormat() == F::s7_1_4
                   && std::abs (qp->zParam->getCurrentValue() - 1.0f) < 1.0e-4f && std::abs (qp->xParam->getCurrentValue() + 1.0f) < 1.0e-4f,
                   "posicao e formato voltam");
            check (qm != nullptr && qm->getMode() == S::Monitor::stereo, "modo de escuta volta");
        }

        // Back to stereo: panners off (positions kept), stereo-only master effects come back
        imp::Mastering::applySettings (p, true, 1.0f, 1.0f, -20.0f, 0.0f, -1.0f);
        auto eq = p.getEdit().getMasterPluginList().findFirstPluginOfType<te::EqualiserPlugin>();
        S::setFormat (p, F::s5_1);
        check (eq != nullptr && ! eq->isEnabled() && S::isBypassedBySurround (*eq), "EQ do master (so estereo) fica desligado no surround");
        S::setFormat (p, F::stereo);
        check (eq != nullptr && eq->isEnabled() && ! S::isBypassedBySurround (*eq), "e volta ao voltar para estereo");
        check (! panner->isEnabled() && ! monitor->isEnabled() && std::abs (panner->zParam->getCurrentValue() - 1.0f) < 1.0e-4f,
               "estereo: panner desligado, posicao guardada");
        imp::Mastering::remove (p);
        const bool backOk = exportFile ("back.wav", wav, out, rate).wasOk();
        check (backOk && out.getNumChannels() == 2
               && std::abs (rmsDb (out, 0, rate, 0.3, 1.7) - refL) < 0.5f,
               "estereo de novo: 2 canais, mesmo som (" + juce::String (rmsDb (out, 0, rate, 0.3, 1.7) - refL, 2) + " dB)");

        // A track added in surround gets its panner straight away
        S::setFormat (p, F::s7_1);
        auto added = p.addAudioTrack();
        check (added != nullptr && S::getPanner (*added) != nullptr && S::getPanner (*added)->isEnabled(), "faixa nova ja vem com panner");

        // Undo puts the format back, and the graph follows it
        p.getEdit().getUndoManager().beginNewTransaction();
        S::setFormat (p, F::s5_1);
        p.getEdit().getUndoManager().undo();
        check (S::getFormat (p.getEdit()) == F::s7_1 && panner->getNumOutputChannelsGivenInputs (2) == 8, "desfazer volta o formato");

        panner = nullptr;
        monitor = nullptr;
        tmp.deleteRecursively();
    }

    /** The Dolby Atmos master: ADM BWF with one object per track side, read back. */
    void testAtmos (te::Engine& engine)
    {
        std::cout << "Master Dolby Atmos (ADM BWF)" << std::endl;
        namespace S = imp::Surround;
        namespace A = imp::Atmos;
        auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("imp-atmos-tests");
        tmp.deleteRecursively();
        tmp.createDirectory();

        check (A::formatTime (3725.123456) == "01:02:05.12346" && A::formatTime (0.0) == "00:00:00.00000", "tempo no formato do BS.2076");
        {
            const auto chna = A::buildChna (2);
            const auto* b = static_cast<const unsigned char*> (chna.getData());
            check (chna.getSize() == 4 + 2 * 40 && b[0] == 2 && b[2] == 2 && b[4] == 1
                   && juce::String (reinterpret_cast<const char*> (b + 6), 12) == "ATU_00000001"
                   && juce::String (reinterpret_cast<const char*> (b + 18), 14) == "AT_0003100b_01"
                   && juce::String (reinterpret_cast<const char*> (b + 32), 11) == "AP_0003100b"
                   && b[44] == 2, "chunk chna: 40 bytes por faixa");
        }

        imp::Project p (engine);
        p.createNew (false);
        p.setBpm (120.0);
        // A: an A4 in the first 2 s; B: an E5 from 2 s to 4 s
        auto a = p.addWavetableTrack (0, "Lead");
        auto b = p.addWavetableTrack (0, "Pad");
        if (a == nullptr || b == nullptr) { check (false, "faixas"); return; }
        for (auto t : { a, b })
            if (auto w = t->pluginList.findFirstPluginOfType<imp::WavetableSynth>()) { w->applyPreset (0); w->set ("posA", 0.0f); }
        if (auto c = p.addMidiClip (*a, te::BeatPosition(), te::BeatDuration::fromBeats (4.0)))
            c->getSequence().addNote (69, te::BeatPosition(), te::BeatDuration::fromBeats (4.0), 100, 0, nullptr);
        if (auto c = p.addMidiClip (*b, te::BeatPosition::fromBeats (4.0), te::BeatDuration::fromBeats (4.0)))
            c->getSequence().addNote (76, te::BeatPosition(), te::BeatDuration::fromBeats (4.0), 100, 0, nullptr);

        auto masterFile = tmp.getChildFile ("master.wav");
        check (A::exportMaster (p, masterFile).failed(), "em estereo o master Atmos pede um formato surround");

        // The stereo mix as reference, at the master's 48 kHz
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        auto readAll = [&fm] (const juce::File& f, juce::AudioBuffer<float>& buf, double& rate)
        {
            std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
            if (r == nullptr) return false;
            rate = r->sampleRate;
            buf.setSize ((int) r->numChannels, (int) r->lengthInSamples);
            r->read (&buf, 0, buf.getNumSamples(), 0, true, true);
            return true;
        };
        auto rmsDb = [] (const juce::AudioBuffer<float>& buf, int ch, double rate, double from, double to)
        {
            const int s0 = juce::jlimit (0, buf.getNumSamples(), (int) (from * rate)), s1 = juce::jlimit (0, buf.getNumSamples(), (int) (to * rate));
            return ch < buf.getNumChannels() && s1 > s0 ? juce::Decibels::gainToDecibels (buf.getRMSLevel (ch, s0, s1 - s0), -200.0f) : -200.0f;
        };
        juce::AudioBuffer<float> ref, out;
        double rate = 0.0;
        imp::Export::Settings wav;
        wav.sampleRate = 48000.0;
        const bool refOk = imp::Export::render (p, tmp.getChildFile ("ref.wav"), wav).wasOk() && readAll (tmp.getChildFile ("ref.wav"), ref, rate);
        check (refOk, "referencia estereo");
        const float refA = rmsDb (ref, 0, rate, 0.3, 1.7), refB = rmsDb (ref, 0, rate, 2.3, 3.7);

        // In 7.1.4: A narrowed to a point up front left on the ceiling; B half width, sweeping
        // from left to right over the first 2 s, with some size and a send to the LFE
        S::setFormat (p, S::Format::s7_1_4);
        auto pa = S::getPanner (*a), pb = S::getPanner (*b);
        if (pa == nullptr || pb == nullptr) { check (false, "panners"); return; }
        pa->widthParam->setParameter (0.0f, juce::sendNotification);
        pa->xParam->setParameter (-1.0f, juce::sendNotification);
        pa->zParam->setParameter (1.0f, juce::sendNotification);
        pb->widthParam->setParameter (0.25f, juce::sendNotification);
        pb->sizeParam->setParameter (0.3f, juce::sendNotification);
        imp::Automation::addPoint (*pb->xParam, 0.0, -0.5f, nullptr);
        imp::Automation::addPoint (*pb->xParam, 4.0, 0.5f, nullptr);
        auto file = tmp.getChildFile ("atmos.impdaw");
        check (p.saveAs (file).wasOk(), "salvar");

        A::Report report;
        auto result = A::exportMaster (p, masterFile, &report);
        check (result.wasOk() && report.numObjects == 3 && report.numTracks == 2 && ! report.lfeLeftOut && report.skipped.isEmpty(),
               "master Atmos: 2 faixas viram 3 objetos " + result.getErrorMessage());
        check (! p.getEdit().hasChangedSinceSaved() && pa->getNumOutputChannelsGivenInputs (2) == 12, "exportar nao muda o projeto e o panner volta");

        A::Contents c;
        check (A::read (masterFile, c).wasOk() && ! c.isBw64 && c.numChannels == 3 && c.sampleRate == 48000.0 && c.bitsPerSample == 24,
               "BWF de 48 kHz, 24 bits, um canal por objeto");
        const double length = (double) c.numFrames / 48000.0;
        check (length > 4.0 && length < 14.5, "dura a musica e a cauda (" + juce::String (length, 2) + " s)");
        check (c.chna.size() == 3 && c.chna[0].track == 1 && c.chna[0].uid == "ATU_00000001" && c.chna[0].trackFormat == "AT_0003100b_01"
               && c.chna[0].packFormat == "AP_0003100b" && c.chna[2].track == 3 && c.chna[2].packFormat == "AP_0003100d",
               "chna liga cada canal ao seu objeto");

        // The XML: every reference points to something that exists
        auto xml = juce::XmlDocument::parse (c.axml);
        check (xml != nullptr && xml->hasTagName ("ebuCoreMain"), "axml e XML valido");
        if (xml != nullptr)
        {
            juce::StringArray ids, refs;
            std::map<juce::String, int> count;
            std::function<void (const juce::XmlElement&)> walk = [&] (const juce::XmlElement& e)
            {
                ++count[e.getTagName()];
                for (int i = 0; i < e.getNumAttributes(); ++i)
                    if (e.getAttributeName (i).endsWith ("ID") || e.getAttributeName (i) == "UID")
                        ids.add (e.getAttributeValue (i));
                if (e.getTagName().endsWith ("IDRef"))
                    refs.add (e.getAllSubText().trim());
                for (auto* child : e.getChildIterator())
                    walk (*child);
            };
            walk (*xml);
            bool resolved = ! refs.isEmpty();
            for (auto& r : refs)
                resolved = resolved && ids.contains (r);
            check (resolved, "todas as " + juce::String (refs.size()) + " referencias do ADM existem");
            check (count["audioProgramme"] == 1 && count["audioContent"] == 2 && count["audioObject"] == 3 && count["audioPackFormat"] == 3
                   && count["audioChannelFormat"] == 3 && count["audioTrackUID"] == 3, "1 programa, 2 conteudos, 3 objetos");
            for (auto& uid : { "ATU_00000001", "ATU_00000003" })
                check (ids.contains (uid), juce::String ("UID ") + uid + " do chna esta no XML");

            auto channelFormat = [&] (int i)
            {
                for (auto* e : xml->getChildByName ("coreMetadata")->getChildByName ("format")->getChildByName ("audioFormatExtended")->getChildIterator())
                    if (e->hasTagName ("audioChannelFormat") && i-- == 0)
                        return e;
                return (juce::XmlElement*) nullptr;
            };
            auto position = [] (juce::XmlElement* block, const juce::String& axis)
            {
                for (auto* e : block->getChildWithTagNameIterator ("position"))
                    if (e->getStringAttribute ("coordinate") == axis)
                        return (float) e->getAllSubText().getDoubleValue();
                return -100.0f;
            };
            auto blocks = [] (juce::XmlElement* cf)
            {
                juce::Array<juce::XmlElement*> list;
                if (cf != nullptr)
                    for (auto* e : cf->getChildWithTagNameIterator ("audioBlockFormat"))
                        list.add (e);
                return list;
            };
            auto lead = blocks (channelFormat (0)), padLeft = blocks (channelFormat (1)), padRight = blocks (channelFormat (2));
            check (lead.size() == 1 && position (lead[0], "X") == -1.0f && position (lead[0], "Y") == 1.0f && position (lead[0], "Z") == 1.0f
                   && lead[0]->getChildByName ("width") == nullptr && lead[0]->getChildByName ("cartesian")->getAllSubText() == "1",
                   "faixa parada e estreita: 1 objeto, 1 bloco, no teto a frente esquerda");
            auto seconds = [] (juce::XmlElement* e, const char* attr)
            {
                auto t = juce::StringArray::fromTokens (e->getStringAttribute (attr), ":", {});
                return t.size() == 3 ? t[0].getDoubleValue() * 3600.0 + t[1].getDoubleValue() * 60.0 + t[2].getDoubleValue() : -1.0;
            };
            bool contiguous = ! padLeft.isEmpty();
            double at = 0.0;
            for (auto* e : padLeft)
            {
                contiguous = contiguous && std::abs (seconds (e, "rtime") - at) < 2.0e-5;
                at = seconds (e, "rtime") + seconds (e, "duration");
            }
            check (contiguous && std::abs (at - length) < 2.0e-4, "blocos em sequencia, cobrindo o arquivo todo");
            check (padLeft.size() > 150 && padLeft.size() < 230 && seconds (padLeft[1], "rtime") < 0.0201,
                   "posicao a cada 10 ms enquanto se move (" + juce::String (padLeft.size()) + " blocos)");
            check (std::abs (position (padLeft[0], "X") + 0.75f) < 0.01f && std::abs (position (padRight[0], "X") + 0.25f) < 0.01f
                   && std::abs (position (padLeft.getLast(), "X") - 0.25f) < 0.01f && std::abs (position (padRight.getLast(), "X") - 0.75f) < 0.01f,
                   "esquerdo e direito da faixa seguem a automacao");
            check (std::abs (padLeft[0]->getChildByName ("width")->getAllSubText().getFloatValue() - 0.3f) < 0.001f
                   && padLeft[0]->getChildByName ("depth") != nullptr && padLeft[0]->getChildByName ("height") != nullptr,
                   "tamanho vira width, depth e height iguais");
            check (padLeft[0]->getChildByName ("jumpPosition")->getStringAttribute ("interpolationLength") == "0"
                   && padLeft[1]->getChildByName ("jumpPosition")->getDoubleAttribute ("interpolationLength") > 0.005,
                   "jumpPosition: comeca no lugar, depois desliza 250 amostras");
        }

        // The audio: JUCE (like any WAV reader) opens it; each object carries its track
        check (readAll (masterFile, out, rate) && out.getNumChannels() == 3 && rate == 48000.0, "o arquivo abre como WAV comum");
        const float leadIn = rmsDb (out, 0, rate, 0.3, 1.7), leadOut = rmsDb (out, 0, rate, 2.3, 3.7);
        const float padIn = rmsDb (out, 1, rate, 2.3, 3.7), padOut = rmsDb (out, 1, rate, 0.3, 1.7);
        check (std::abs (leadIn - (refA + 3.0f)) < 0.5f && leadOut < -80.0f,
               "objeto do lead: a faixa somada em mono (" + juce::String (leadIn - refA, 2) + " dB sobre um lado)");
        check (std::abs (padIn - refB) < 0.5f && std::abs (rmsDb (out, 2, rate, 2.3, 3.7) - refB) < 0.5f && padOut < -80.0f,
               "objetos do pad: esquerdo e direito como no estereo (" + juce::String (padIn - refB, 2) + " dB)");

        // A send to the LFE can't go in objects: the report says so
        pb->lfeParam->setParameter (0.5f, juce::sendNotification);
        check (A::exportMaster (p, tmp.getChildFile ("lfe"), &report).wasOk()
               && report.lfeLeftOut && tmp.getChildFile ("lfe.wav").existsAsFile(), "avisa quando o LFE fica de fora");

        pa = nullptr;
        pb = nullptr;
        tmp.deleteRecursively();
    }

    /** A project with every feature of the 2026-12-07 roadmap, for the web LITE's tests. */
    /** Notes the web's MIDI tools test runs through the same tools (web/test/fase6.test.ts). */
    void addFixtureNotes (te::MidiClip& c, bool chords)
    {
        struct N { int p; double s, l; int v; };
        const std::vector<N> melody { { 60, 0.0, 0.5, 100 }, { 64, 0.5, 0.5, 90 }, { 67, 1.0, 0.5, 80 }, { 72, 1.5, 0.25, 110 }, { 65, 2.25, 0.5, 70 }, { 62, 3.0, 1.0, 95 } };
        const std::vector<N> triads { { 60, 0.0, 2.0, 100 }, { 64, 0.0, 2.0, 90 }, { 67, 0.0, 2.0, 80 }, { 62, 2.0, 2.0, 100 }, { 65, 2.0, 2.0, 90 }, { 69, 2.0, 2.0, 80 } };
        for (auto& n : chords ? triads : melody)
            c.getSequence().addNote (n.p, te::BeatPosition::fromBeats (n.s), te::BeatDuration::fromBeats (n.l), n.v, 0, nullptr);
    }

    /** web/test/fixtures/desktop-fase6.impdaw: drum pads, the groove pool and the MIDI tools'
        results with known seeds, for the Imp LITE to read and to match. */
    void writeFase6Fixture (te::Engine& engine, const juce::File& dest)
    {
        namespace DP = imp::DrumPads;
        namespace G = imp::Grooves;
        namespace MT = imp::MidiTools;
        imp::Project p (engine);
        p.createNew (false);
        p.setBpm (100.0);

        // Drums: 808 kit, pads with volume, pan, tuning, choke groups, a gated pad, a sound from
        // another kit and a row with a sound of the user's
        auto drums = p.addDrumTrack ("Bateria");
        p.setDrumKit (*drums, "808");
        DP::setGain (*drums, 38, -3.0f, 0.5f);
        DP::setTune (*drums, 38, 2);
        DP::setChokeGroup (*drums, 45, 2);
        DP::setChokeGroup (*drums, 49, 2);
        DP::setOneShot (*drums, 39, false);
        auto acoustic = imp::DrumKit::getOrCreate (imp::DrumKit::getDefaultDirectory(), "acustico");
        DP::setSample (*drums, 37, acoustic[1].file);   // the acoustic snare on the rim's pad
        auto own = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("imp-fase6").getChildFile ("cowbell.wav");
        own.getParentDirectory().createDirectory();
        writeWav (own, 0.3, [] (double t) { return (float) (0.4 * std::sin (juce::MathConstants<double>::twoPi * 800.0 * t) * std::exp (-t * 12.0)); });
        DP::addPad (*drums, own);
        te::StepClip* beat = nullptr;
        for (auto c : drums->getClips()) if (auto sc = dynamic_cast<te::StepClip*> (c)) beat = sc;
        if (beat != nullptr)
        {
            auto pattern = beat->getPattern (0);
            for (int s : { 0, 8 }) pattern.setNote (0, s, true);
            for (int s : { 4, 12 }) pattern.setNote (1, s, true);
            for (int s = 0; s < 16; s += 2) pattern.setNote (3, s, true);
            G::setClipGroove (*beat, "boombap");
        }

        // Grooves: a clip with swing, one extracted into the song, the song's amount
        auto keys = p.addInstrumentTrack ("Teclado");
        auto played = p.addMidiClip (*keys, te::BeatPosition(), te::BeatDuration::fromBeats (4.0));
        for (int i = 0; i < 16; ++i)
            played->getSequence().addNote (60 + i % 5, te::BeatPosition::fromBeats (i * 0.25 + (i % 2 == 1 ? 0.04 : 0.0)), te::BeatDuration::fromBeats (0.2),
                                           i % 4 == 0 ? 110 : 75, 0, nullptr);
        played->setName ("Tocado");
        G::addToSong (p.getEdit(), G::extract (*played, "Groove de Tocado"));
        G::setClipGroove (*played, "sw16-62");
        G::setAmount (p.getEdit(), 0.75f);

        // The MIDI tools, each on its own clip, with known seeds
        auto tools = p.addInstrumentTrack ("Ferramentas");
        double at = 0.0;
        auto clip = [&] (const juce::String& name, bool chords) -> te::MidiClip&
        {
            auto c = p.addMidiClip (*tools, te::BeatPosition::fromBeats (at), te::BeatDuration::fromBeats (4.0));
            at += 4.0;
            c->setName (name);
            if (chords) addFixtureNotes (*c, true);
            else if (! name.startsWith ("melodia") && ! name.startsWith ("euclid")) addFixtureNotes (*c, false);
            return *c;
        };
        MT::humanise (clip ("humanizar 7", false), {}, { 0.025, 12, 0.1, 7 }, nullptr);
        MT::humanise (clip ("humanizar grande", false), {}, { 0.045, 20, 0.18, (juce::int64) -6917529027641081853LL }, nullptr);
        MT::randomiseVelocity (clip ("velocity 9", false), {}, 60, 120, 9, nullptr);
        MT::vary (clip ("variar 11", false), {}, { 9, 2 }, 0.6, 0.25, 11, nullptr);
        MT::vary (clip ("variar 12", false), {}, { 0, 0 }, 1.0, 0.25, 12, nullptr);
        MT::MelodyOptions mo;
        mo.scale = { 9, 2 };
        mo.lengthBeats = 4.0;
        mo.seed = 5;
        MT::generateMelody (clip ("melodia 5", false), mo, nullptr);
        MT::generateEuclid (clip ("euclid 5 16", false), 38, 5, 16, 0, 0.25, 4.0, 100, nullptr);
        MT::strum (clip ("strum", true), {}, 0.0625, false, nullptr);
        MT::strum (clip ("strum baixo", true), {}, 0.0625, true, nullptr);
        MT::arpeggiate (clip ("arpejo", true), {}, 0.25, MT::ArpOrder::upDown, nullptr);
        MT::flam (clip ("flam", false), {}, 0.0625, nullptr);
        MT::chop (clip ("picotar 3", false), {}, 3, nullptr);
        MT::reverse (clip ("reverso", false), {}, nullptr);
        MT::mirror (clip ("espelho", false), {}, { 9, 2 }, nullptr);
        MT::legato (clip ("legato", false), {}, nullptr);

        std::cout << "fase 6 fixture: " << (p.saveAs (dest).wasOk() ? "ok" : "falhou") << std::endl;
    }

    /** The input the LITE's effect tests feed through the app's effects (web/test/fase6-fx.test.ts makes the same). */
    juce::AudioBuffer<float> fxTestInput (bool withSidechain)
    {
        constexpr double rate = 44100.0, twoPi = juce::MathConstants<double>::twoPi;
        juce::AudioBuffer<float> b (withSidechain ? 3 : 2, 44100);
        juce::Random rnd (5);
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const double t = i / rate, env = std::exp (-std::fmod (t, 0.25) * 8.0), sub = 0.05 * std::sin (twoPi * 55.0 * t);
            const double nl = rnd.nextFloat() * 2.0f - 1.0f, nr = rnd.nextFloat() * 2.0f - 1.0f;
            b.setSample (0, i, (float) (0.5 * std::sin (twoPi * 220.0 * t) * env + 0.15 * nl * env + sub));
            b.setSample (1, i, (float) (0.4 * std::sin (twoPi * 330.0 * t + 0.5) * env + 0.15 * nr * env + sub));
            if (withSidechain)
            {
                double c = 0.0;
                for (int k = 1; k <= 8; ++k) c += std::sin (twoPi * 110.0 * k * t) / k;
                b.setSample (2, i, (float) (0.3 * c));
            }
        }
        return b;
    }

    /** The app's Fase 3 effects on a known input (web/test/fixtures/desktop-fx.json) and a song with
        effect chains (desktop-fx.impdaw): the LITE plays and keeps both the same way. */
    void writeFase6EffectsFixture (te::Engine& engine, const juce::File& dir)
    {
        constexpr double rate = 44100.0;
        constexpr int block = 512, every = 128, window = 2048;
        imp::Project p (engine);
        p.createNew (false);
        p.setBpm (120.0);
        dir.createDirectory();

        auto num = [] (double v) { char buf[32]; std::snprintf (buf, sizeof (buf), "%.7g", v); return juce::String (buf); };
        juce::StringArray cases;
        auto run = [&] (const juce::String& name, const char* type, std::vector<std::pair<const char*, float>> params, bool side)
        {
            auto fx = p.getEdit().getPluginCache().createNewPlugin (type, {});
            juce::StringArray ps;
            for (auto& [id, v] : params)
            {
                if (auto param = fx->getAutomatableParameterByID (id)) param->setParameter (v, juce::sendNotificationSync);
                ps.add ("\"" + juce::String (id) + "\": " + num (v));
            }
            auto b = fxTestInput (side);
            fx->initialise ({ te::TimePosition(), rate, block });
            for (int start = 0; start < b.getNumSamples(); start += block)
            {
                const int n = std::min (block, b.getNumSamples() - start);
                te::PluginRenderContext fc (&b, start, n, nullptr, 0.0,
                                            te::TimeRange (te::TimePosition::fromSeconds (start / rate), te::TimeDuration::fromSeconds (n / rate)),
                                            true, false, true, false);
                fx->applyToBuffer (fc);
            }
            fx->deinitialise();
            juce::String json = "    { \"name\": \"" + name + "\", \"type\": \"" + type + "\", \"side\": " + (side ? "true" : "false")
                              + ", \"params\": { " + ps.joinIntoString (", ") + " }";
            for (int ch = 0; ch < 2; ++ch)
            {
                juce::StringArray v, r;
                for (int i = 0; i < b.getNumSamples(); i += every) v.add (num (b.getSample (ch, i)));
                for (int i = 0; i + window <= b.getNumSamples(); i += window) r.add (num (b.getRMSLevel (ch, i, window)));
                json << ",\n      \"" << (ch == 0 ? "L" : "R") << "\": [" << v.joinIntoString (",") << "]";
                json << ",\n      \"rms" << (ch == 0 ? "L" : "R") << "\": [" << r.joinIntoString (",") << "]";
            }
            cases.add (json + " }");
        };

        run ("utilidade", imp::UtilityPlugin::xmlTypeName, { { "gain", -3.0f }, { "balance", 0.3f }, { "width", 1.6f }, { "monoBelow", 150.0f }, { "phase", 2.0f }, { "channels", 3.0f } }, false);
        run ("transientes", imp::TransientPlugin::xmlTypeName, { { "attack", 0.8f }, { "sustain", -0.5f }, { "output", 1.0f } }, false);
        run ("ott", imp::MultibandPlugin::xmlTypeName, { { "depth", 1.0f }, { "time", 0.3f }, { "lowGain", 2.0f }, { "highGain", -1.0f }, { "input", 3.0f } }, false);
        run ("lo-fi", imp::LoFiPlugin::xmlTypeName, { { "crackle", 0.8f }, { "hiss", 0.3f }, { "bits", 8.0f }, { "rate", 11025.0f }, { "drive", 0.5f } }, false);
        run ("lo-fi limpo", imp::LoFiPlugin::xmlTypeName, { { "crackle", 0.0f }, { "hiss", 0.0f }, { "bits", 16.0f }, { "rate", 44100.0f }, { "tone", 1.0f }, { "wow", 0.5f } }, false);
        run ("auto-filtro", imp::AutoFilterPlugin::xmlTypeName, { { "cutoff", 600.0f }, { "resonance", 0.5f }, { "depth", 0.6f }, { "rate", 6.0f }, { "shape", 1.0f }, { "envelope", 0.3f }, { "mix", 0.9f } }, false);
        run ("auto-filtro livre", imp::AutoFilterPlugin::xmlTypeName, { { "type", 2.0f }, { "rate", 0.0f }, { "hz", 3.0f }, { "shape", 5.0f }, { "phase", 0.25f } }, false);
        run ("auto-pan", imp::AutoPanPlugin::xmlTypeName, { { "depth", 0.8f }, { "rate", 7.0f }, { "shape", 0.0f } }, false);
        run ("tremolo", imp::AutoPanPlugin::xmlTypeName, { { "mode", 1.0f }, { "rate", 5.0f }, { "shape", 5.0f }, { "depth", 1.0f } }, false);
        run ("vocoder serra", imp::VocoderPlugin::xmlTypeName, { { "note", 45.0f }, { "formant", 0.25f }, { "sibilance", 0.4f } }, false);
        run ("vocoder ruido", imp::VocoderPlugin::xmlTypeName, { { "carrier", 2.0f }, { "mix", 0.8f }, { "output", 2.0f } }, false);
        run ("vocoder faixa", imp::VocoderPlugin::xmlTypeName, { { "carrier", 0.0f }, { "release", 200.0f } }, true);
        run ("convolucao", imp::ConvolutionReverbPlugin::xmlTypeName, { { "predelay", 20.0f }, { "lowCut", 200.0f }, { "highCut", 8000.0f }, { "width", 1.5f }, { "mix", 0.5f } }, false);

        // The built-in rooms: their start and probes along the tail (made at 48 kHz)
        juce::StringArray rooms;
        for (int r = 0; r < imp::ConvolutionReverbPlugin::getRoomNames().size(); ++r)
        {
            auto ir = imp::ConvolutionReverbPlugin::makeRoom (r, 48000.0);
            juce::String json = "    { \"room\": " + juce::String (r) + ", \"length\": " + juce::String (ir.getNumSamples());
            for (int ch = 0; ch < 2; ++ch)
            {
                juce::StringArray head, probe;
                for (int i = 0; i < 48; ++i) head.add (num (ir.getSample (ch, i)));
                for (int i = 0; i < ir.getNumSamples(); i += 997) probe.add (num (ir.getSample (ch, i)));
                json << ", \"head" << ch << "\": [" << head.joinIntoString (",") << "], \"probe" << ch << "\": [" << probe.joinIntoString (",") << "]";
            }
            rooms.add (json + " }");
        }
        const juce::String text = "{\n  \"rate\": 44100, \"block\": " + juce::String (block) + ", \"bpm\": 120, \"every\": " + juce::String (every)
                                + ", \"window\": " + juce::String (window) + ",\n  \"cases\": [\n" + cases.joinIntoString (",\n")
                                + "\n  ],\n  \"rooms\": [\n" + rooms.joinIntoString (",\n") + "\n  ]\n}\n";
        std::cout << "fx json: " << (dir.getChildFile ("desktop-fx.json").replaceWithText (text) ? "ok" : "falhou") << std::endl;

        // A song with effect chains: the voice with an EQ (only the app plays it), OTT with automation, a
        // switched-off transient shaper, lo-fi and a vocoder talking with the synth; the synth with an
        // arpeggiator before it, auto-filter, tremolo and two convolution reverbs (a room, a file)
        auto set = [] (te::Plugin* fx, const char* id, float v) { if (fx != nullptr) if (auto param = fx->getAutomatableParameterByID (id)) param->setParameter (v, juce::sendNotificationSync); };
        auto voice = p.addAudioTrack ("Voz");
        auto synth = p.addInstrumentTrack ("Synth");
        p.addEffect (*voice, te::EqualiserPlugin::xmlTypeName);
        auto ott = p.addEffect (*voice, imp::MultibandPlugin::xmlTypeName);
        set (ott, "depth", 0.8f);
        set (ott, "lowSplit", 90.0f);
        if (ott != nullptr)
            if (auto param = ott->getAutomatableParameterByID ("depth"))
            {
                param->getCurve().addPoint (te::TimePosition(), 0.2f, 0.0f, nullptr);
                param->getCurve().addPoint (te::TimePosition::fromSeconds (4.0), 0.9f, 0.0f, nullptr);
            }
        auto transient = p.addEffect (*voice, imp::TransientPlugin::xmlTypeName);
        set (transient, "attack", 0.6f);
        if (transient != nullptr) transient->setEnabled (false);
        auto lofi = p.addEffect (*voice, imp::LoFiPlugin::xmlTypeName);
        set (lofi, "bits", 10.0f);
        set (lofi, "crackle", 0.4f);
        auto vocoder = p.addEffect (*voice, imp::VocoderPlugin::xmlTypeName);
        set (vocoder, "formant", -0.3f);
        if (vocoder != nullptr) p.setSidechainSource (*vocoder, synth);
        auto util = p.addEffect (*voice, imp::UtilityPlugin::xmlTypeName);
        set (util, "width", 0.0f);
        set (util, "gain", 2.5f);

        p.addEffect (*synth, imp::ArpeggiatorPlugin::xmlTypeName);
        auto af = p.addEffect (*synth, imp::AutoFilterPlugin::xmlTypeName);
        set (af, "rate", 6.0f);
        set (af, "shape", 1.0f);
        set (af, "cutoff", 1500.0f);
        auto trem = p.addEffect (*synth, imp::AutoPanPlugin::xmlTypeName);
        set (trem, "mode", 1.0f);
        auto room = dynamic_cast<imp::ConvolutionReverbPlugin*> (p.addEffect (*synth, imp::ConvolutionReverbPlugin::xmlTypeName));
        if (room != nullptr) { room->setRoom (4); set (room, "mix", 0.4f); }
        auto irFile = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("imp-fase6").getChildFile ("sala real.wav");
        irFile.getParentDirectory().createDirectory();
        writeWav (irFile, 0.5, [] (double t) { return (float) (std::exp (-t * 9.0) * std::sin (t * 9000.0)); });
        auto fileRoom = dynamic_cast<imp::ConvolutionReverbPlugin*> (p.addEffect (*synth, imp::ConvolutionReverbPlugin::xmlTypeName));
        if (fileRoom != nullptr) { fileRoom->setIrFile (irFile); set (fileRoom, "predelay", 0.0f); }
        if (auto c = p.addMidiClip (*synth, te::BeatPosition(), te::BeatDuration::fromBeats (4.0)))
            c->getSequence().addNote (57, te::BeatPosition(), te::BeatDuration::fromBeats (4.0), 100, 0, nullptr);
        std::cout << "fx song: " << (p.saveAs (dir.getChildFile ("desktop-fx.impdaw")).wasOk() ? "ok" : "falhou") << std::endl;
    }

    void writeRoadmapFixture (te::Engine& engine, const juce::File& dest)
    {
        namespace R = imp::Racks;
        namespace M = imp::Modulation;
        namespace NE = imp::NoteExpression;
        imp::Project p (engine);
        p.createNew (false);
        p.setBpm (110.0);
        imp::Scales::set (p.getEdit(), { 9, 2 }, nullptr);   // A minor

        // Wavetable lead with an MPE clip and an LFO on the cutoff
        auto lead = p.addWavetableTrack (5, "Lead");
        if (auto c = p.addMidiClip (*lead, te::BeatPosition(), te::BeatDuration::fromBeats (8.0)))
        {
            c->getSequence().addNote (69, te::BeatPosition(), te::BeatDuration::fromBeats (2.0), 100, 0, nullptr);
            c->getSequence().addNote (72, te::BeatPosition::fromBeats (2.0), te::BeatDuration::fromBeats (2.0), 90, 0, nullptr);
            NE::setClipMPE (*c, true, nullptr);
            auto n = c->getSequence().getNotes()[0];
            NE::drawLine (*c, *n, NE::Type::pitch, 1.0, 0.0f, 2.0, 2.0f, 0.5, nullptr);
            NE::drawLine (*c, *n, NE::Type::pressure, 0.0, 0.2f, 2.0, 0.9f, 1.0, nullptr);
            NE::drawLine (*c, *n, NE::Type::timbre, 0.0, 0.7f, 0.0, 0.7f, 1.0, nullptr);
        }
        if (auto w = lead->pluginList.findFirstPluginOfType<imp::WavetableSynth>())
        {
            auto lfo = M::addLfo (*lead);
            M::link (*w->cutoffParam, *lfo, 0.3f);
        }

        // Granular pad
        auto pad = p.addGranularTrack (1, "Nuvem");
        if (auto c = p.addMidiClip (*pad, te::BeatPosition(), te::BeatDuration::fromBeats (8.0)))
            c->getSequence().addNote (57, te::BeatPosition(), te::BeatDuration::fromBeats (8.0), 80, 0, nullptr);

        // Keyboard split rack with a macro on the second chain's volume
        auto keys = p.addInstrumentTrack ("Camadas");
        if (auto rack = R::createPreset (p, *keys, R::Preset::keyboardSplit))
        {
            auto chains = R::getChains (*rack->type);
            auto macros = R::getMacros (*rack->type);
            if (chains.size() > 1 && chains[1].fader != nullptr)
                M::link (*chains[1].fader->volParam, *macros[0], 0.5f);
        }
        if (auto c = p.addMidiClip (*keys, te::BeatPosition(), te::BeatDuration::fromBeats (4.0)))
        {
            c->getSequence().addNote (40, te::BeatPosition(), te::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
            c->getSequence().addNote (64, te::BeatPosition(), te::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
        }

        // Drums in the Session View: two scenes, follow actions
        auto drums = p.addDrumTrack ("Bateria");
        imp::Session::ensureSlots (p.getEdit(), 4);
        imp::Session::setSceneName (p.getEdit(), 0, "Verso");
        imp::Session::setSceneName (p.getEdit(), 1, juce::String::fromUTF8 ("Refrão"));
        imp::Session::setQuantisation (p.getEdit(), te::LaunchQType::half);
        if (auto a = imp::Session::createClip (p, *drums, 0))
            imp::Session::setFollow (*a, { te::FollowAction::trackNext, te::FollowAction::trackOther, 0.7, true, 2.0 });
        if (auto b = imp::Session::createClip (p, *drums, 1))
            imp::Session::setFollow (*b, { te::FollowAction::trackFirst, te::FollowAction::none, 1.0, false, 4.0 });
        imp::Session::createClip (p, *lead, 0);

        std::cout << "roadmap fixture: " << (p.saveAs (dest).wasOk() ? "ok" : "falhou") << std::endl;
    }

    //==============================================================================
    // Fase 0: updates from inside the app, crash reports

    // Packs `folder` (whose content is what the release has inside) as the CI does for `platform`
    bool packRelease (const juce::File& folder, const juce::File& archive, imp::Updater::Platform platform)
    {
        archive.deleteFile();
        if (platform == imp::Updater::Platform::windowsOS)
        {
            juce::ZipFile::Builder zip;
            for (auto& f : folder.findChildFiles (juce::File::findFiles, true))
                zip.addFile (f, 6, f.getRelativePathFrom (folder).replaceCharacter ('\\', '/'));
            juce::FileOutputStream out (archive);
            return out.openedOk() && zip.writeToStream (out, nullptr);
        }
        juce::ChildProcess p;
        juce::StringArray args;
        if (platform == imp::Updater::Platform::macOS)
            args = { "/usr/bin/ditto", "-c", "-k", "--keepParent", folder.getChildFile ("Imp.app").getFullPathName(), archive.getFullPathName() };
        else
            args = { "tar", "-czf", archive.getFullPathName(), "-C", folder.getFullPathName(), "Imp-Linux" };
        return p.start (args, 0) && p.waitForProcessToFinish (60000) && p.getExitCode() == 0 && archive.existsAsFile();
    }

    bool isExecutable (const juce::File& f)
    {
        std::error_code ec;
        auto perms = std::filesystem::status (f.getFullPathName().toStdString(), ec).permissions();
        return ! ec && (perms & std::filesystem::perms::owner_exec) != std::filesystem::perms::none;
    }

    void testUpdater (const juce::File& tmp)
    {
        std::cout << "Atualizacao dentro do app" << std::endl;
        namespace U = imp::Updater;
        check (U::compareVersions ("0.3.0", "0.2.0") > 0 && U::compareVersions ("v0.10.0", "0.9.9") > 0 && U::compareVersions ("0.2", "0.2.0") == 0
               && U::compareVersions ("0.3.0-beta", "0.3.0") < 0 && U::compareVersions ("0.2.1", "v0.2.1") == 0 && U::compareVersions ("1.0.0", "0.99.99") > 0,
               "versoes comparadas como numeros");

        // GitHub's answer (releases/latest)
        const juce::String json = R"({"tag_name":"v0.3.0","name":"Imp 0.3.0","draft":false,"prerelease":false,
            "html_url":"https://github.com/jpmvale/imp-daw/releases/tag/v0.3.0","body":"### Novidades\r\n- **Efeitos** na LITE\r\n",
            "assets":[{"name":"Imp-macOS.zip","size":100,"browser_download_url":"https://example.com/Imp-macOS.zip","digest":"sha256:ABCD"},
                      {"name":"Imp-Windows.zip","size":200,"browser_download_url":"https://example.com/Imp-Windows.zip"},
                      {"name":"Imp-Linux.tar.gz","size":300,"browser_download_url":"https://example.com/Imp-Linux.tar.gz","digest":null}]})";
        U::Release r;
        check (U::parseRelease (json, r) && r.version == "0.3.0" && r.assets.size() == 3 && r.notes.contains ("Efeitos") && ! r.notes.containsChar ('\r'),
               "le a resposta do GitHub");
        auto mac = U::findAsset (r, U::Platform::macOS), win = U::findAsset (r, U::Platform::windowsOS), lin = U::findAsset (r, U::Platform::linuxOS);
        check (mac != nullptr && mac->sha256 == "abcd" && win != nullptr && win->size == 200 && lin != nullptr && lin->sha256.isEmpty()
               && lin->url.toString (false) == "https://example.com/Imp-Linux.tar.gz", "o arquivo de cada sistema");
        U::Release ignored;
        check (! U::parseRelease (R"({"tag_name":"v9.0.0","draft":true})", ignored) && ! U::parseRelease ("<html>", ignored)
               && ! U::parseRelease (R"({"tag_name":"nightly"})", ignored), "rascunho e respostas estranhas nao contam");

        // When to offer it at start-up
        U::Settings s;
        const auto now = juce::Time::getCurrentTime();
        check (U::shouldOfferAtStart (r, "0.2.0", s, now) && ! U::shouldOfferAtStart (r, "0.3.0", s, now) && ! U::shouldOfferAtStart (r, "0.4.0", s, now),
               "oferece so versao mais nova");
        s.skipped = "0.3.0";
        check (! U::shouldOfferAtStart (r, "0.2.0", s, now), "pular esta versao");
        s.skipped = "0.2.5";
        s.lastOffered = "0.3.0";
        s.lastOfferedAt = now - juce::RelativeTime::hours (2);
        check (! U::shouldOfferAtStart (r, "0.2.0", s, now) && U::shouldOfferAtStart (r, "0.2.0", s, now + juce::RelativeTime::days (1)), "uma vez por dia");
        auto beta = r;
        beta.prerelease = true;
        check (! U::shouldOfferAtStart (beta, "0.2.0", s, now + juce::RelativeTime::days (1)), "pre-release nao aparece sozinha");
        s.checkOnStart = false;
        check (! U::shouldOfferAtStart (r, "0.2.0", s, now + juce::RelativeTime::days (1)), "desligado nao procura");
        U::setSettingsFile (tmp.getChildFile ("atualizacoes.xml"));
        U::saveSettings (s);
        auto loaded = U::loadSettings();
        check (! loaded.checkOnStart && loaded.skipped == "0.2.5" && loaded.lastOffered == "0.3.0"
               && std::abs ((loaded.lastOfferedAt - s.lastOfferedAt).inSeconds()) < 1.0, "guarda as escolhas");
        U::setSettingsFile ({});

        // Asking (a file stands for GitHub)
        auto answer = tmp.getChildFile ("latest.json");
        answer.replaceWithText (json);
        U::setLatestReleaseUrl (juce::URL (answer));
        U::Release fetched;
        check (U::fetchLatest (fetched, "0.2.0").wasOk() && fetched.version == "0.3.0", "pergunta a ultima versao");
        answer.replaceWithText ("{}");
        check (U::fetchLatest (fetched, "0.2.0").failed(), "resposta estranha vira erro");
        U::setLatestReleaseUrl ({});

        // Download: size and SHA-256 checked, nothing left when they don't match
        auto payload = tmp.getChildFile ("payload.bin");
        {
            juce::MemoryBlock data (300000);
            juce::Random rnd (7);
            for (size_t i = 0; i < data.getSize(); ++i)
                data[i] = (char) rnd.nextInt (256);
            payload.replaceWithData (data.getData(), data.getSize());
        }
        U::Asset asset;
        asset.name = "payload.bin";
        asset.url = juce::URL (payload);
        asset.size = payload.getSize();
        asset.sha256 = juce::SHA256 (payload).toHexString().toLowerCase();
        auto dest = tmp.getChildFile ("baixado").getChildFile ("payload.bin");
        float last = 0.0f;
        auto ok = U::download (asset, dest, [&last] (float p) { last = p; return true; });
        check (ok.wasOk() && dest.hasIdenticalContentTo (payload) && last > 0.99f, "baixa e confere o SHA-256: " + ok.getErrorMessage());
        auto wrongHash = asset;
        wrongHash.sha256 = juce::String::repeatedString ("0", 64);
        auto dest2 = tmp.getChildFile ("baixado").getChildFile ("errado.bin");
        check (U::download (wrongHash, dest2).failed() && ! dest2.exists() && ! dest2.getSiblingFile ("errado.bin.baixando").exists(), "SHA-256 errado: nada fica");
        auto wrongSize = asset;
        wrongSize.sha256 = {};
        wrongSize.size = 5;
        check (U::download (wrongSize, dest2).failed() && ! dest2.exists(), "tamanho errado: nada fica");
        check (U::download (asset, dest2, [] (float) { return false; }).failed() && ! dest2.exists(), "cancelar no meio");

        // Install on this system: a fake Imp replaced by a "new" one
        const auto platform = U::currentPlatform();
        auto installed = tmp.getChildFile ("instalado");
        auto pack = tmp.getChildFile ("pacote");
        installed.deleteRecursively();
        installed.createDirectory();
        auto binaryOf = [platform] (const juce::File& app)
        {
            return platform == U::Platform::macOS ? app.getChildFile ("Contents/MacOS/Imp") : app;
        };
        auto makeApp = [&] (const juce::File& app, const juce::String& text)
        {
            auto bin = binaryOf (app);
            bin.getParentDirectory().createDirectory();
            bin.replaceWithText (text);
            bin.setExecutePermission (true);
            if (platform == U::Platform::macOS)
                app.getChildFile ("Contents/Info.plist").replaceWithText ("<plist/>");
        };
        // A release with the Imp inside (or, withImp false, something else)
        auto packed = [&] (bool withImp, const juce::String& text)
        {
            pack.deleteRecursively();
            pack.createDirectory();
            auto top = platform == U::Platform::macOS ? pack.getChildFile ("Imp.app")
                     : platform == U::Platform::windowsOS ? pack : pack.getChildFile ("Imp-Linux");
            if (! withImp)
                top.getChildFile ("LEIA-ME.txt").replaceWithText (text);   // (a .app needs Contents/MacOS)
            else if (platform == U::Platform::macOS)
                makeApp (top, text);
            else
                makeApp (top.getChildFile (platform == U::Platform::windowsOS ? "Imp.exe" : "Imp"), text);
            auto archive = tmp.getChildFile (U::assetName (platform));
            return packRelease (pack, archive, platform) ? archive : juce::File();
        };
        const auto appName = platform == U::Platform::macOS ? "Imp.app" : (platform == U::Platform::windowsOS ? "Imp.exe" : "Imp");
        auto app = installed.getChildFile (appName);
        makeApp (app, "antigo");
        auto archive = packed (true, "novo");
        check (archive.existsAsFile(), "pacote de teste " + U::assetName (platform));
        auto installedOk = U::install (archive, app, platform);
        check (installedOk.wasOk() && binaryOf (app).loadFileAsString() == "novo", "troca o Imp pela versao nova: " + installedOk.getErrorMessage());
        check (binaryOf (U::backupOf (app, platform)).loadFileAsString() == "antigo", "o antigo fica ao lado ate a proxima abertura");
        if (platform != U::Platform::windowsOS)
            check (isExecutable (binaryOf (app)), "o Imp novo pode ser executado");
        check (! installed.getChildFile (".imp-atualizacao").exists(), "sem sobras do pacote");
        U::cleanUp (app);
        check (! U::backupOf (app, platform).exists() && binaryOf (app).loadFileAsString() == "novo", "a proxima abertura apaga o antigo e so ele");

        auto empty = packed (false, "nada");
        check (U::install (empty, app, platform).failed() && binaryOf (app).loadFileAsString() == "novo" && ! U::backupOf (app, platform).exists(),
               "pacote sem o Imp: nada muda");
       #if ! JUCE_WINDOWS
        auto again = packed (true, "mais novo");
        std::filesystem::permissions (installed.getFullPathName().toStdString(), std::filesystem::perms::owner_read | std::filesystem::perms::owner_exec);
        const bool canWrite = installed.getChildFile ("teste").create().wasOk();   // root writes anyway
        installed.getChildFile ("teste").deleteFile();
        auto denied = U::install (again, app, platform);
        std::filesystem::permissions (installed.getFullPathName().toStdString(), std::filesystem::perms::owner_all);
        if (! canWrite)
            check (denied.failed() && denied.getErrorMessage().contains ("site") && binaryOf (app).loadFileAsString() == "novo", "pasta sem permissao: avisa e nada muda");
       #endif

        // The new Imp starts on its own (and outlives this process)
        check (U::isRelaunch ("--imp-atualizado:1234 \"/tmp/a b.impdaw\"") && ! U::isRelaunch ("musica.impdaw")
               && U::withoutRelaunchFlag ("--imp-atualizado:1234 \"/tmp/a b.impdaw\"") == "\"/tmp/a b.impdaw\""
               && U::withoutRelaunchFlag ("--imp-atualizado:99").isEmpty() && U::withoutRelaunchFlag ("musica.impdaw") == "musica.impdaw",
               "linha de comando do Imp reaberto");
        auto touched = tmp.getChildFile ("reaberto.txt");
        touched.deleteFile();
        auto self = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
        check (imp::sandbox::launchDetached ({ self.getFullPathName().toStdString(), ("--imp-touch:" + touched.getFullPathName()).toStdString() }), "abre outro processo");
        for (int i = 0; i < 100 && ! touched.existsAsFile(); ++i)
            juce::Thread::sleep (100);
        check (touched.loadFileAsString().trim() == "ok", "o processo novo rodou");
    }

    void testCrashReports (const juce::File& tmp)
    {
        std::cout << "Relatorio de travamento" << std::endl;
        namespace C = imp::CrashReports;
        auto folder = tmp.getChildFile ("Travamentos");
        folder.deleteRecursively();
        C::setFolder (folder);
        const auto home = juce::File::getSpecialLocation (juce::File::userHomeDirectory).getFullPathName();
        auto text = C::makeReport ("0.3.0", "0: " + home + "/imp/Imp + 0x10\n1: main", juce::Time (2026, 11, 17, 12, 0, 0));
        check (text.startsWith ("Imp 0.3.0\n") && text.contains ("OS: ") && text.contains ("Stack:\n0: ~/imp/Imp") && ! text.contains (home),
               "relatorio sem a pasta da pessoa");
        check (C::pending().isEmpty() && C::shouldAsk(), "nada pendente no comeco");
        auto first = C::write ("0.3.0", "pilha 1");
        auto second = C::write ("0.3.0", "pilha 2");
        check (C::pending().size() == 2 && first != second && C::pending()[1] == second, "dois relatorios, em ordem");
        C::markAnswered (first);
        check (C::pending().size() == 1 && folder.getChildFile ("respondidos").getNumberOfChildFiles (juce::File::findFiles) == 1, "respondido sai da lista");

        bool cut = true;
        auto url = C::issueUrl (second.loadFileAsString(), cut);
        const auto body = url.getParameterValues()[url.getParameterNames().indexOf ("body")];
        const auto title = url.getParameterValues()[url.getParameterNames().indexOf ("title")];
        check (! cut && url.toString (false) == "https://github.com/jpmvale/imp-daw/issues/new" && body.contains ("pilha 2")
               && title.startsWith ("Travamento: Imp 0.3.0"), "issue no GitHub com o relatorio: " + title);
        juce::String big;
        for (int i = 0; i < 3000; ++i)
            big << i << ": imp::Funcao" << i << " + 0x1234\n";
        auto bigUrl = C::issueUrl (C::makeReport ("0.3.0", big), cut);
        const auto bigBody = bigUrl.getParameterValues()[bigUrl.getParameterNames().indexOf ("body")];
        check (cut && bigUrl.toString (true).length() <= 7500 && bigBody.contains ("0: imp::Funcao0 ") && ! bigBody.contains ("2999:"),
               "relatorio longo: vai o comeco da pilha");
        C::setShouldAsk (false);
        check (! C::shouldAsk(), "nao perguntar de novo");
        C::setShouldAsk (true);

        // A real crash, in another process
        auto crashFolder = tmp.getChildFile ("travamento-real");
        crashFolder.deleteRecursively();
        juce::ChildProcess child;
        auto self = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
        check (child.start (juce::StringArray { self.getFullPathName(), "--imp-crash-test:" + crashFolder.getFullPathName() }, 0), "processo que trava");
        child.waitForProcessToFinish (120000);
        C::setFolder (crashFolder);
        auto reports = C::pending();
        auto report = reports.isEmpty() ? juce::String() : reports[0].loadFileAsString();
        check (reports.size() == 1 && report.startsWith ("Imp teste-de-travamento") && report.fromFirstOccurrenceOf ("Stack:", false, false).trim().isNotEmpty(),
               "o travamento deixou o relatorio: " + report.substring (0, 400));
        C::setFolder ({});
    }

}

// A crash prints where it happened (the CI log is all there is to go on; Windows builds
// the tests with symbols for this)
static void testsCrashed (void*)
{
    std::cout.flush();
    std::fputs ("\n*** ImpTests caiu. Pilha:\n", stderr);
    std::fflush (stderr);
    std::cerr << juce::SystemStats::getStackBacktrace() << std::endl;
}

#if JUCE_WINDOWS
 // Below every test: windows.h defines macros such as "near"
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 // Sees a crash before anything else can (heap corruption never reaches the crash handler):
 // prints the code and where, then the stack when it is safe to walk it
 static LONG WINAPI testsException (EXCEPTION_POINTERS* ep)
 {
     const auto code = (unsigned long) ep->ExceptionRecord->ExceptionCode;
     const bool fatal = code == 0xC0000005 || code == 0xC0000374 || code == 0xC00000FD || code == 0xC0000409
                     || code == 0xC000001D || code == 0xC0000094 || code == 0xC0000096;
     static std::atomic<int> reported { 0 };
     if (! fatal || reported++ > 2)
         return EXCEPTION_CONTINUE_SEARCH;
     char module[MAX_PATH] = "?";
     HMODULE handle = nullptr;
     auto address = ep->ExceptionRecord->ExceptionAddress;
     if (GetModuleHandleExA (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR) address, &handle))
         GetModuleFileNameA (handle, module, MAX_PATH);
     std::fprintf (stderr, "\n*** excecao 0x%08lX em %s+0x%llx (thread %lu)\n", code, module,
                   (unsigned long long) ((const char*) address - (const char*) handle), (unsigned long) GetCurrentThreadId());
     std::fflush (stderr);
     if (code == 0xC0000005 || code == 0xC000001D || code == 0xC0000094 || code == 0xC0000096)
         std::cerr << juce::SystemStats::getStackBacktrace() << std::endl;
     return EXCEPTION_CONTINUE_SEARCH;
 }
#endif

int main (int argc, char** argv)
{
    // Started by the plugin sandbox test to host one plugin
    juce::String commandLine;
    for (int i = 1; i < argc; ++i)
        commandLine << (i > 1 ? " " : "") << argv[i];
    // The update test's "new Imp" (started detached): leaves a note and ends
    if (commandLine.startsWith ("--imp-touch:"))
    {
        juce::File (commandLine.fromFirstOccurrenceOf (":", false, false)).replaceWithText ("ok");
        return 0;
    }
    // The crash report test: crashes on purpose with the Imp's crash handler on
    if (commandLine.startsWith ("--imp-crash-test:"))
    {
       #if JUCE_WINDOWS
        SetErrorMode (SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);   // no "stopped working" window
       #endif
        imp::CrashReports::setFolder (juce::File (commandLine.fromFirstOccurrenceOf (":", false, false)));
        imp::CrashReports::install ("teste-de-travamento");
        volatile int* nowhere = nullptr;
        *nowhere = 1;
        return 0;
    }
    if (imp::PluginSandbox::isChildCommandLine (commandLine))
    {
        juce::ScopedJuceInitialiser_GUI init;
        imp::PluginSandbox::setChildLog (sandboxTestLog());
        // Not runDispatchLoop: on macOS it runs NSApp, which a program without
        // JUCEApplication doesn't have, so it returned at once and the child closed
        static std::atomic<bool> quit { false };
        if (imp::PluginSandbox::startChildIfRequested (commandLine, [] { quit = true; }))
            while (! quit.load())
                juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        imp::PluginSandbox::stopChild();
        return 0;
    }
    imp::PluginSandbox::setExecutable (juce::File::getSpecialLocation (juce::File::currentExecutableFile));
    juce::SystemStats::setApplicationCrashHandler (testsCrashed);
   #if JUCE_WINDOWS
    // abort() (pure virtual call, uncaught exception) isn't an SEH crash
    std::signal (SIGABRT, [] (int) { testsCrashed (nullptr); std::_Exit (3); });
    AddVectoredExceptionHandler (1, testsException);
   #endif

    juce::ScopedJuceInitialiser_GUI init;
    {
        auto behaviour = std::make_unique<imp::EngineBehaviour>();
        behaviour->headless = true;
        te::Engine engine ("ImpTests", std::move (behaviour), std::make_unique<imp::ImpEngineSettings>());
        imp::registerImpPlugins (engine);
        // With IMP_TEST_AUDIO=JACK (and a running `jackd -d dummy`) the engine gets a real
        // audio thread, so live playback such as the Session View can be checked too.
        if (auto type = juce::SystemStats::getEnvironmentVariable ("IMP_TEST_AUDIO", {}); type.isNotEmpty())
        {
            auto& dm = engine.getDeviceManager().deviceManager;
            dm.setCurrentAudioDeviceType (type, true);
            if (dm.getCurrentAudioDevice() == nullptr)   // saved settings from a run without the server
            {
                auto setup = dm.getAudioDeviceSetup();
                if (auto t = dm.getCurrentDeviceTypeObject())
                {
                    t->scanForDevices();
                    setup.outputDeviceName = t->getDeviceNames (false)[0];
                    setup.inputDeviceName = t->getDeviceNames (true)[0];
                }
                dm.setAudioDeviceSetup (setup, true);
            }
            std::cout << "Dispositivo de audio: " << (dm.getCurrentAudioDevice() != nullptr ? dm.getCurrentAudioDevice()->getName() : juce::String ("nenhum")) << std::endl;
        }

        if (auto f = juce::SystemStats::getEnvironmentVariable ("IMP_WRITE_ROADMAP_FIXTURE", {}); f.isNotEmpty())
            writeRoadmapFixture (engine, juce::File (f));
        else if (auto f6 = juce::SystemStats::getEnvironmentVariable ("IMP_WRITE_FASE6_FIXTURE", {}); f6.isNotEmpty())
            writeFase6Fixture (engine, juce::File (f6));
        else if (auto fx = juce::SystemStats::getEnvironmentVariable ("IMP_WRITE_FASE6_FX_FIXTURE", {}); fx.isNotEmpty())
            writeFase6EffectsFixture (engine, juce::File (fx));
        else if (juce::SystemStats::getEnvironmentVariable ("IMP_TEMPLATE_LEVELS", {}).isNotEmpty())
            printTemplateLevels (engine);
        else if (juce::SystemStats::getEnvironmentVariable ("IMP_TEST_ONLY", {}) == "stems")
            testStems (engine);
        else if (juce::SystemStats::getEnvironmentVariable ("IMP_TEST_ONLY", {}) == "synths")
            testSynths (engine);
        else if (juce::SystemStats::getEnvironmentVariable ("IMP_TEST_ONLY", {}) == "link")
            testLink (engine);
        else if (juce::SystemStats::getEnvironmentVariable ("IMP_TEST_ONLY", {}) == "pads")
            testPadControllers (engine);
        else if (juce::SystemStats::getEnvironmentVariable ("IMP_TEST_ONLY", {}) == "pianoroll")
            testPianoRollTools (engine);
        else if (juce::SystemStats::getEnvironmentVariable ("IMP_TEST_ONLY", {}) == "follow")
            testFollowActions (engine);
        else if (juce::SystemStats::getEnvironmentVariable ("IMP_TEST_ONLY", {}) == "notation")
            testNotation (engine);
        else if (juce::SystemStats::getEnvironmentVariable ("IMP_TEST_ONLY", {}) == "racks")
            testRacks (engine);
        else if (juce::SystemStats::getEnvironmentVariable ("IMP_TEST_ONLY", {}) == "surround")
            testSurround (engine);
        else if (juce::SystemStats::getEnvironmentVariable ("IMP_TEST_ONLY", {}) == "atmos")
            testAtmos (engine);
        else if (juce::SystemStats::getEnvironmentVariable ("IMP_TEST_ONLY", {}) == "lite")
            testLiteRoadmap (engine);
        else if (juce::SystemStats::getEnvironmentVariable ("IMP_TEST_ONLY", {}) == "editing")
            testEditing (engine);
        else if (juce::SystemStats::getEnvironmentVariable ("IMP_TEST_ONLY", {}) == "recording")
            testRecordingSetup (engine);
        else if (juce::SystemStats::getEnvironmentVariable ("IMP_TEST_ONLY", {}) == "collect")
            testCollectFiles (engine);
        else if (juce::SystemStats::getEnvironmentVariable ("IMP_TEST_ONLY", {}) == "plugins")
            testPluginGuard();
        else if (juce::SystemStats::getEnvironmentVariable ("IMP_TEST_ONLY", {}) == "groove")
            testDrumsAndGroove (engine);
        else if (juce::SystemStats::getEnvironmentVariable ("IMP_TEST_ONLY", {}) == "warp")
        {
            testTempoFollowTiming (engine);
            testWarpAndEnvelopes (engine);
            testTrackSpectrum (engine);
        }
        else if (juce::SystemStats::getEnvironmentVariable ("IMP_TEST_ONLY", {}) == "effects")
            testEffects (engine);
        else if (juce::SystemStats::getEnvironmentVariable ("IMP_TEST_ONLY", {}) == "undo")
            testUndoHistory (engine);
        else if (juce::SystemStats::getEnvironmentVariable ("IMP_TEST_ONLY", {}) == "cpu")
            testCpuAndPowerSaving (engine);
        else if (juce::SystemStats::getEnvironmentVariable ("IMP_TEST_ONLY", {}) == "big")
            testBigProject (engine);
        else if (juce::SystemStats::getEnvironmentVariable ("IMP_TEST_ONLY", {}) == "sandbox")
            testPluginSandbox (engine);
        else if (juce::SystemStats::getEnvironmentVariable ("IMP_TEST_ONLY", {}) == "language")
            testLanguage (engine);
        else if (juce::SystemStats::getEnvironmentVariable ("IMP_TEST_ONLY", {}) == "library")
            testSampleLibrary (engine);
        else if (juce::SystemStats::getEnvironmentVariable ("IMP_TEST_ONLY", {}) == "manual")
            testManual (engine);
        else if (juce::SystemStats::getEnvironmentVariable ("IMP_TEST_ONLY", {}) == "assistant")
            testAssistant (engine);
        else if (juce::SystemStats::getEnvironmentVariable ("IMP_TEST_ONLY", {}) == "update")
        {
            auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("imp-atualizacao-teste");
            tmp.deleteRecursively();
            tmp.createDirectory();
            testUpdater (tmp);
            testCrashReports (tmp);
            tmp.deleteRecursively();
        }
        else if (juce::SystemStats::getEnvironmentVariable ("IMP_TEST_ONLY", {}) == "reverse")
        {
            for (int round = 0; round < juce::SystemStats::getEnvironmentVariable ("IMP_TEST_ROUNDS", "1").getIntValue(); ++round)
                testReverseToggle (engine);
        }
        else
        {
            runTests (engine);
            testStems (engine);
            testSynths (engine);
            testLink (engine);
            testPadControllers (engine);
            testPianoRollTools (engine);
            testFollowActions (engine);
            testNotation (engine);
            testRacks (engine);
            testSurround (engine);
            testAtmos (engine);
            testLiteRoadmap (engine);
            testEditing (engine);
            testRecordingSetup (engine);
            testCollectFiles (engine);
            testPluginGuard();
            testDrumsAndGroove (engine);
            testTempoFollowTiming (engine);
            testWarpAndEnvelopes (engine);
            testTrackSpectrum (engine);
            testEffects (engine);
            testUndoHistory (engine);
            testCpuAndPowerSaving (engine);
            testBigProject (engine);
            testPluginSandbox (engine);
            testLanguage (engine);
            testSampleLibrary (engine);
            testManual (engine);
            testAssistant (engine);
            {
                auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("imp-atualizacao-teste");
                tmp.deleteRecursively();
                tmp.createDirectory();
                testUpdater (tmp);
                testCrashReports (tmp);
                tmp.deleteRecursively();
            }
            testReverseToggle (engine);
        }
    }
    std::cout << std::endl << (checks - failures) << "/" << checks << " verificacoes passaram" << std::endl;
    return failures == 0 ? 0 : 1;
}
