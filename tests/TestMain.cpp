// Headless tests for the Imp model layer: run with `ctest` or ./ImpTests
#include <JuceHeader.h>
#include "model/Project.h"
#include "model/EngineBehaviour.h"
#include "model/SynthPresets.h"
#include "model/Automation.h"

using namespace std::literals;
namespace te = tracktion;

namespace
{
    int failures = 0, checks = 0;

    void check (bool ok, const juce::String& what)
    {
        ++checks;
        if (! ok) { ++failures; std::cout << "  FALHOU: " << what << std::endl; }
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
        check (tracks.size() == 2, "2 faixas no demo");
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
            tracks[0]->setMute (false);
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
            check (lt.size() == 2, "2 faixas apos abrir");
            if (lt.size() == 2)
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
            if (lt.size() == 2)
                check (imp::Automation::getParameters (*lt[1])[0]->getCurve().getNumPoints() == 3, "automacao preservada");
        }

        std::cout << "Faixas" << std::endl;
        {
            auto n = project.getTracks().size();
            auto a = project.addAudioTrack();
            check (a != nullptr && imp::getTrackKind (*a) == imp::TrackKind::audio, "faixa de audio");
            auto d = project.addDrumTrack();
            check (d != nullptr && d->getClips().size() == 1, "nova bateria ja tem padrao");
            check (project.getTracks().size() == n + 2, "contagem de faixas");
            project.deleteTrack (*a);
            check (project.getTracks().size() == n + 1, "apagar faixa");

            // import the exported demo as an audio clip
            auto audio = project.addAudioTrack();
            auto clip = project.importAudio (*audio, tmp.getChildFile ("demo.wav"), te::TimePosition());
            check (clip != nullptr, "importar wav");
        }

        tmp.deleteRecursively();
    }
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    {
        auto behaviour = std::make_unique<imp::EngineBehaviour>();
        behaviour->headless = true;
        te::Engine engine ("ImpTests", std::move (behaviour), nullptr);
        runTests (engine);
    }
    std::cout << std::endl << (checks - failures) << "/" << checks << " verificacoes passaram" << std::endl;
    return failures == 0 ? 0 : 1;
}
