#include "ui/UiSelfTest.h"
#include "model/ClipOps.h"
#include "model/MidiEdit.h"
#include "model/ClipEnvelopes.h"
#include "model/AudioWarp.h"
#include "model/AudioClips.h"
#include "model/Spectrum.h"
#include "model/Exporter.h"
#include "model/MixEffects.h"
#include "model/ModEffects.h"
#include "model/ConvolutionReverb.h"
#include "model/Vocoder.h"
#include "ui/DeviceChainView.h"
#include "ui/AudioClipEditor.h"
#include "ui/WarpView.h"
#include "ui/UndoHistoryPanel.h"
#include "ui/CpuMenu.h"
#include "model/UndoHistory.h"
#include "model/PluginSandbox.h"
#include "model/SandboxOS.h"
#include "model/Language.h"
#include "model/Manual.h"
#include "model/Assistant.h"
#include "model/Updater.h"
#include "model/CrashReports.h"

namespace imp
{
namespace
{
    /** Interface text that still reads as Portuguese (run in another language). */
    bool looksPortuguese (const juce::String& text)
    {
        static const juce::String letters = juce::String::fromUTF8 ("ãõçáéíóúâêôàÃÕÇÁÉÍÓÚÂÊÔ");
        if (text.containsAnyOf (letters))
            return true;
        static const juce::StringArray words { "de", "da", "das", "dos", "para", "com", "sem", "uma", "faixa", "faixas", "clipe", "clipes",
                                               "nota", "notas", "efeito", "efeitos", "abrir", "salvar", "novo", "nova", "gravar", "tocar",
                                               "parar", "apagar", "ligar", "desligar", "mostrar", "arquivo", "projeto", "sons", "ou", "nos",
                                               "nas", "ao", "aos", "pelo", "pela", "mais", "menos", "aqui", "isso", "este", "esta", "ajuda",
                                               "exibir", "editar", "desfazer", "refazer", "nenhum", "nenhuma", "escolha", "batida", "bateria" };
        for (auto& w : juce::StringArray::fromTokens (text.toLowerCase(), " ,.:;()/[]+\n\"'?!", {}))
            if (words.contains (w))
                return true;
        return false;
    }

    /** A release package with a fake Imp inside ("novo"), packed as the CI packs this system's. */
    juce::File makeFakeRelease (const juce::File& folder)
    {
        const auto platform = Updater::currentPlatform();
        auto pack = folder.getChildFile ("pacote");
        pack.createDirectory();
        auto archive = folder.getChildFile (Updater::assetName (platform));
        juce::File binary = platform == Updater::Platform::macOS ? pack.getChildFile ("Imp.app/Contents/MacOS/Imp")
                          : platform == Updater::Platform::windowsOS ? pack.getChildFile ("Imp.exe") : pack.getChildFile ("Imp-Linux/Imp");
        binary.getParentDirectory().createDirectory();
        binary.replaceWithText ("novo");
        binary.setExecutePermission (true);
        if (platform == Updater::Platform::windowsOS)
        {
            juce::ZipFile::Builder zip;
            zip.addFile (binary, 6, "Imp.exe");
            juce::FileOutputStream out (archive);
            if (! out.openedOk() || ! zip.writeToStream (out, nullptr)) return {};
            return archive;
        }
        juce::StringArray args;
        if (platform == Updater::Platform::macOS)
            args = { "/usr/bin/ditto", "-c", "-k", "--keepParent", pack.getChildFile ("Imp.app").getFullPathName(), archive.getFullPathName() };
        else
            args = { "tar", "-czf", archive.getFullPathName(), "-C", pack.getFullPathName(), "Imp-Linux" };
        juce::ChildProcess p;
        if (! p.start (args, 0) || ! p.waitForProcessToFinish (60000) || p.getExitCode() != 0) return {};
        return archive;
    }

    /** The texts a component and its children show: labels, buttons, tooltips, lists. */
    void collectTexts (juce::Component& c, juce::StringArray& out, const juce::Component* skip)
    {
        if (&c == skip)
            return;
        if (auto l = dynamic_cast<juce::Label*> (&c))           out.add (l->getText());
        if (auto b = dynamic_cast<juce::Button*> (&c))          out.add (b->getButtonText());
        if (auto t = dynamic_cast<juce::TooltipClient*> (&c))   out.add (t->getTooltip());
        if (auto box = dynamic_cast<juce::ComboBox*> (&c))
        {
            out.add (box->getTextWhenNothingSelected());
            for (int i = 0; i < box->getNumItems(); ++i)
                out.add (box->getItemText (i));
        }
        for (auto child : c.getChildren())
            collectTexts (*child, out, skip);
    }

    void collectMenuTexts (const juce::PopupMenu& menu, juce::StringArray& out)
    {
        for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
        {
            out.add (it.getItem().text);
            if (auto sub = it.getItem().subMenu.get())
                collectMenuTexts (*sub, out);
        }
    }
}

bool UiSelfTest::isRequested()            { return getRequestedFolder() != juce::File(); }

juce::File UiSelfTest::getRequestedFolder()
{
    auto path = juce::SystemStats::getEnvironmentVariable ("IMP_UI_SELFTEST", {});
    if (path.isEmpty()) return {};
    return juce::File::getCurrentWorkingDirectory().getChildFile (path);
}

UiSelfTest::UiSelfTest (MainComponent& m, const juce::File& f) : main (m), folder (f)
{
    folder.createDirectory();
    started = juce::Time::getCurrentTime();
    UndoHistory::setLogging (true);
    build();
    startTimer (400);
}

UiSelfTest::~UiSelfTest()   { stopTimer(); }

void UiSelfTest::check (bool ok, const juce::String& what)
{
    ++checks;
    if (! ok) ++failures;
    const auto line = juce::String (ok ? "  ok: " : "  FALHOU: ") + what;
    log << line << "\n";
    std::cout << line << std::endl;
}

void UiSelfTest::snapshot (const juce::String& name)
{
    auto* top = main.getTopLevelComponent();
    auto image = top->createComponentSnapshot (top->getLocalBounds(), true, 1.0f);
    juce::PNGImageFormat png;
    auto file = folder.getChildFile (name + ".png");
    file.deleteFile();
    juce::FileOutputStream out (file);
    check (out.openedOk() && png.writeImageToStream (image, out), "tela " + name + " desenhada");
}

juce::MouseEvent UiSelfTest::mouse (juce::Component& c, juce::Point<float> pos, juce::Point<float> downPos,
                                    juce::ModifierKeys mods, bool dragged) const
{
    auto now = juce::Time::getCurrentTime();
    return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), pos, mods,
                             juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f, 0.0f,
                             &c, &c, now, downPos, now, 1, dragged);
}

void UiSelfTest::drag (juce::Component& c, juce::Point<float> from, juce::Point<float> to, juce::ModifierKeys mods)
{
    const auto buttons = mods.withFlags (juce::ModifierKeys::leftButtonModifier);
    c.mouseDown (mouse (c, from, from, buttons, false));
    for (int i = 1; i <= 8; ++i)
        c.mouseDrag (mouse (c, from + (to - from) * (float) i / 8.0f, from, buttons, true));
    c.mouseUp (mouse (c, to, from, mods, true));
}

juce::Array<te::Clip*> UiSelfTest::allClips() const   { return ClipOps::allClips (main.project.getTracks()); }
int UiSelfTest::countClips() const                      { return allClips().size(); }

void UiSelfTest::build()
{
    auto& state = *main.state;
    auto& project = main.project;
    auto beatOf = [&project] (te::Clip* c) { return project.getEdit().tempoSequence.toBeats (c->getPosition().getStart()).inBeats(); };
    auto shared = std::make_shared<std::map<juce::String, double>>();   // values carried between steps

    const char* tabNames[] = { "1-piano-roll", "2-step-sequencer", "3-audio", "4-mixer", "5-instrumento", "6-afinacao", "7-master", "8-partitura" };
    for (int i = 0; i < 8; ++i)
        steps.push_back ({ juce::String ("aba ") + tabNames[i], [this, i, name = juce::String (tabNames[i])]
        {
            main.tabs->setCurrentTabIndex (i);
            snapshot (name);
        } });

    // The interface's language: the File menu offers each one; in another language no
    // Portuguese is left on the screens or in the menus (IMP_LANGUAGE=en in CI)
    steps.push_back ({ "idioma", [this, &state]
    {
        juce::StringArray languages;
        const auto fileMenu = main.getMenuForIndex (0, {});
        for (juce::PopupMenu::MenuItemIterator it (fileMenu); it.next();)
            if (it.getItem().text == juce::String::fromUTF8 ("Idioma / Language") && it.getItem().subMenu != nullptr)
                for (juce::PopupMenu::MenuItemIterator inner (*it.getItem().subMenu); inner.next();)
                    languages.add (inner.getItem().text);
        check (languages.contains (juce::String::fromUTF8 ("Português")) && languages.contains ("English"),
               "Arquivo > Idioma / Language oferece " + languages.joinIntoString (", "));
        if (Language::isSource())
            return;

        juce::StringArray texts;
        for (int i = 0; i < main.tabs->getNumTabs(); ++i)
        {
            main.tabs->setCurrentTabIndex (i);
            collectTexts (*main.getTopLevelComponent(), texts, main.browser.get());   // the browser shows file names
        }
        state.showSession (true);
        collectTexts (*main.getTopLevelComponent(), texts, main.browser.get());
        state.showSession (false);
        main.tabs->setCurrentTabIndex (MainComponent::pianoRollTab);
        const auto bar = main.getMenuBarNames();
        texts.addArray (bar);
        for (int i = 0; i < bar.size(); ++i)
            collectMenuTexts (main.getMenuForIndex (i, bar[i]), texts);
        texts.removeEmptyStrings();
        texts.removeDuplicates (false);

        juce::StringArray portuguese;
        for (auto& t : texts)
            if (looksPortuguese (t) && ! t.contains (juce::String::fromUTF8 ("Português")) && ! t.contains ("Idioma / Language"))
                portuguese.add ("\"" + t.replace ("\n", " ").substring (0, 80) + "\"");
        check (texts.size() > 200 && portuguese.isEmpty(), "interface em " + Language::getDisplayName (Language::getCurrent()) + ": "
               + juce::String (texts.size()) + " textos, " + juce::String (portuguese.size()) + " em portugues"
               + (portuguese.isEmpty() ? juce::String() : ": " + portuguese.joinIntoString (", ").substring (0, 1500)));
        snapshot ("24-idioma");
    } });

    steps.push_back ({ "laco", [this, &state, shared]
    {
        main.tabs->setCurrentTabIndex (MainComponent::pianoRollTab);
        state.showSession (false);
        auto& lanes = main.arrangement->lanes;
        (*shared)["clips"] = countClips();
        check (countClips() >= 2, "o projeto de exemplo tem clipes (" + juce::String (countClips()) + ")");
        // From empty space on the right to the top left: touches every clip
        drag (lanes, { (float) lanes.getWidth() - 4.0f, (float) lanes.getHeight() - 4.0f }, { 2.0f, 2.0f });
        check (state.getSelectedClips().size() == countClips(), "laco seleciona todos os clipes ("
               + juce::String (state.getSelectedClips().size()) + " de " + juce::String (countClips()) + ")");
        snapshot ("9-laco");
    } });

    steps.push_back ({ "copiar e colar", [this, &project, shared]
    {
        const int n = (int) (*shared)["clips"];
        main.runCommand ("copy");
        project.getTransport().setPosition (project.getEdit().tempoSequence.toTime (te::BeatPosition::fromBeats (64.0)));
        main.runCommand ("paste");
        check (countClips() == 2 * n, "Ctrl+V colou os clipes (" + juce::String (countClips()) + ")");
        main.runCommand ("undo");
        check (countClips() == n, "desfazer tira o que foi colado");
    } });

    steps.push_back ({ "duplicar", [this, shared]
    {
        const int n = (int) (*shared)["clips"];
        main.runCommand ("selectAll");
        main.runCommand ("duplicate");
        check (countClips() == 2 * n, "Ctrl+A e Ctrl+D duplicam tudo");
        main.runCommand ("undo");
        check (countClips() == n, "desfazer a duplicacao");
    } });

    steps.push_back ({ "arrastar o grupo", [this, &state, beatOf, shared]
    {
        main.runCommand ("selectAll");
        auto clips = allClips();
        std::vector<double> before;
        for (auto c : clips) before.push_back (beatOf (c));

        auto& view = *main.arrangement;
        auto first = clips.getFirst();
        const int track = main.project.getTracks().indexOf (dynamic_cast<te::AudioTrack*> (first->getTrack()));
        const float x = view.beatToX (beatOf (first) + 0.5);
        const float y = (float) view.trackY (track) + 40.0f;
        const float dx = (float) (4.0 * state.arrangePixelsPerBeat);
        drag (view.lanes, { x, y }, { x + dx, y });

        bool allMoved = true;
        for (size_t i = 0; i < before.size(); ++i)
            allMoved = allMoved && std::abs (beatOf (clips[(int) i]) - (before[i] + 4.0)) < 0.01;
        check (allMoved, "arrastar um clipe leva o grupo todo 4 tempos para a direita");
        main.runCommand ("undo");
        check (std::abs (beatOf (clips.getFirst()) - before[0]) < 0.01, "desfazer volta o grupo");
    } });

    steps.push_back ({ "zoom para caber", [this]
    {
        main.runCommand ("zoomFit");
        snapshot ("10-zoom-para-caber");
    } });

    steps.push_back ({ "notas no piano roll", [this, &state]
    {
        te::MidiClip* midi = nullptr;
        for (auto c : allClips())
            if (auto m = dynamic_cast<te::MidiClip*> (c); m != nullptr && m->getSequence().getNumNotes() > 0 && dynamic_cast<te::StepClip*> (c) == nullptr)
                midi = m;
        check (midi != nullptr, "achou um clipe MIDI com notas");
        if (midi == nullptr) return;

        state.selectClip (midi);
        if (state.onClipOpened) state.onClipOpened (midi);
        main.tabs->setCurrentTabIndex (MainComponent::pianoRollTab);
        // The piano roll takes the clip asynchronously (slower on Windows)
        waitBeforeNextStep ([this, midi] { return main.pianoRoll->getClip() == midi; }, 25);
    } });

    steps.push_back ({ "editar notas", [this]
    {
        auto& roll = *main.pianoRoll;
        auto midi = roll.getClip();
        if (midi == nullptr || midi != main.state->getSelectedClip())
        {
            auto describe = [] (te::Clip* c) { return c == nullptr ? juce::String ("nenhum")
                                                                    : c->getName() + " (" + c->itemID.toString() + (c->getTrack() == nullptr ? ", sem faixa)" : ")"); };
            std::cout << "  piano roll: " << describe (roll.clip.get()) << ", selecionado: " << describe (main.state->getSelectedClip())
                      << ", aba " << main.tabs->getCurrentTabIndex() << std::endl;
        }
        check (midi != nullptr && midi == main.state->getSelectedClip(), "o piano roll abriu o clipe");
        if (midi == nullptr) return;
        const int n = midi->getSequence().getNumNotes();
        auto& grid = roll.grid;
        grid.keyPressed (juce::KeyPress ('a', juce::ModifierKeys::commandModifier, 0));
        check (roll.getSelection().size() == n, "Ctrl+A seleciona as " + juce::String (n) + " notas");
        grid.keyPressed (juce::KeyPress ('d', juce::ModifierKeys::commandModifier, 0));
        check (midi->getSequence().getNumNotes() == 2 * n, "Ctrl+D duplica as notas");
        grid.keyPressed (juce::KeyPress (juce::KeyPress::upKey));
        snapshot ("11-piano-roll-notas");
        main.runCommand ("undo");
        main.runCommand ("undo");
        check (midi->getSequence().getNumNotes() == n, "desfazer volta as notas");
    } });

    steps.push_back ({ "renderizar em audio", [this, &state, &project]
    {
        te::MidiClip* midi = nullptr;
        for (auto c : allClips())
            if (auto m = dynamic_cast<te::MidiClip*> (c); m != nullptr && dynamic_cast<te::StepClip*> (c) == nullptr)
                midi = m;
        if (midi == nullptr) { check (false, "clipe MIDI para renderizar"); return; }
        const int tracks = project.getTracks().size();
        state.selectClip (midi);
        main.runCommand ("bounce");
        check (project.getTracks().size() == tracks + 1 && midi->isMuted(), "Ctrl+B pos o audio numa faixa nova");
        snapshot ("12-renderizado");
        main.runCommand ("undo");
    } });

    steps.push_back ({ "session view", [this, &state]
    {
        state.showSession (true);
        snapshot ("13-session-view");
        state.showSession (false);
    } });

    auto findMidi = [this]() -> te::MidiClip*
    {
        te::MidiClip* midi = nullptr;
        for (auto c : allClips())
            if (auto m = dynamic_cast<te::MidiClip*> (c); m != nullptr && m->getSequence().getNumNotes() > 0 && dynamic_cast<te::StepClip*> (c) == nullptr)
                midi = m;
        return midi;
    };

    steps.push_back ({ "abrir o clipe para o envelope", [this, &state, findMidi]
    {
        auto midi = findMidi();
        check (midi != nullptr, "clipe MIDI para o envelope");
        if (midi == nullptr) return;
        state.selectClip (midi);
        if (state.onClipOpened) state.onClipOpened (midi);
        main.tabs->setCurrentTabIndex (MainComponent::pianoRollTab);
        waitBeforeNextStep ([this, midi] { return main.pianoRoll->getClip() == midi; }, 25);
    } });

    steps.push_back ({ "envelope do clipe no piano roll", [this]
    {
        auto& roll = *main.pianoRoll;
        auto midi = roll.getClip();
        if (midi == nullptr) { check (false, "o piano roll abriu o clipe do envelope"); return; }
        roll.refreshLaneBox();
        roll.laneBox.setSelectedId (1000, juce::sendNotificationSync);   // the first envelope: the track volume
        auto param = roll.getEnvelopeParam();
        check (param != nullptr, "a faixa de baixo mostra um envelope do clipe");
        if (param == nullptr) return;
        auto& grid = roll.grid;
        const float laneTop = (float) grid.getHeight() - PianoRoll::velocityHeight;
        const float x1 = std::max (4.0f, roll.beatToX (0.0)), x2 = std::min ((float) grid.getWidth() - 4.0f, roll.beatToX (roll.clipLengthBeats()));
        drag (grid, { x1, laneTop + PianoRoll::velocityHeight - 10.0f }, { x2, laneTop + 12.0f });
        check (ClipEnvelopes::has (*midi, *param), "desenhar no piano roll cria o envelope");
        snapshot ("14-envelope-piano-roll");
        main.runCommand ("undo");
        check (! ClipEnvelopes::has (*midi, *param), "desfazer tira o envelope");
        roll.laneBox.setSelectedId (1, juce::sendNotificationSync);
    } });

    steps.push_back ({ "espectro da faixa", [this, &state, &project, findMidi]
    {
        auto midi = findMidi();
        auto track = midi != nullptr ? dynamic_cast<te::AudioTrack*> (midi->getTrack()) : nullptr;
        if (track == nullptr) { check (false, "faixa para o espectro"); return; }
        state.selectTrack (track);
        project.getEdit().getUndoManager().beginNewTransaction();
        auto eq = project.addEffect (*track, te::EqualiserPlugin::xmlTypeName);
        auto tap = eq != nullptr ? Spectrum::addAfter (*eq) : nullptr;
        check (tap != nullptr, "analisador logo depois do EQ");
        for (auto t : project.getTracks())
            if (t != track && isMidiTrack (*t))
            {
                if (auto other = dynamic_cast<SpectrumPlugin*> (project.addEffect (*t, SpectrumPlugin::xmlTypeName)); other != nullptr && tap != nullptr)
                    tap->compareTrack = t->itemID.toString();
                break;
            }
        project.getEdit().getUndoManager().beginNewTransaction();
        main.tabs->setCurrentTabIndex (MainComponent::devicesTab);

        // The song once through, offline, so the analysers have something to show without a sound card
        juce::AudioBuffer<float> buffer;
        double sampleRate = 44100.0;
        Export::renderToBuffer (project, false, false, buffer, sampleRate);
        check (tap != nullptr && tap->getWriteCount() > 0, "o analisador recebeu o som");
    } });

    steps.push_back ({ "espectro na tela", [this]
    {
        if (auto chain = dynamic_cast<DeviceChainView*> (main.tabs->getTabContentComponent (MainComponent::devicesTab)))
        {
            chain->rebuild();
            for (auto card : chain->cards)
                if (dynamic_cast<te::EqualiserPlugin*> (card->plugin.get()) != nullptr)
                    chain->viewport.setViewPosition (std::max (0, card->getX() - 8), 0);
        }
        snapshot ("15-espectro");
        main.runCommand ("undo");
    } });

    steps.push_back ({ "audio para o warp", [this, &state, &project, shared]
    {
        // Four clicks slightly off the beat at 120 BPM
        auto wav = folder.getChildFile ("warp-teste.wav");
        {
            juce::WavAudioFormat format;
            wav.deleteFile();
            std::unique_ptr<juce::OutputStream> out (wav.createOutputStream().release());
            auto writer = format.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (1).withBitsPerSample (16));
            juce::AudioBuffer<float> buf (1, 44100 * 2);
            buf.clear();
            for (double h : { 0.0, 0.53, 1.04, 1.47 })
                for (int i = 0; i < 1323; ++i)
                    buf.setSample (0, (int) (h * 44100.0) + i, (float) (0.8 * std::sin (juce::MathConstants<double>::twoPi * 1000.0 * i / 44100.0) * (1.0 - i / 1323.0)));
            if (writer != nullptr) writer->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples());
        }
        auto track = project.addAudioTrack ("Warp");
        auto clip = track != nullptr ? project.importAudio (*track, wav, te::TimePosition()) : nullptr;
        check (clip != nullptr, "clipe de audio para o warp");
        if (clip == nullptr) return;
        AudioClips::setFollowTempo (*clip, false);
        (*shared)["warpClip"] = (double) clip->itemID.getRawID();
        state.selectClip (clip);
        main.tabs->setCurrentTabIndex (MainComponent::audioTab);
        auto editor = dynamic_cast<AudioClipEditor*> (main.tabs->getTabContentComponent (MainComponent::audioTab));
        waitBeforeNextStep ([editor, clip] { return editor != nullptr && editor->clip.get() == clip; }, 25);
    } });

    steps.push_back ({ "marcadores de warp", [this, &state]
    {
        auto editor = dynamic_cast<AudioClipEditor*> (main.tabs->getTabContentComponent (MainComponent::audioTab));
        auto clip = editor != nullptr ? editor->clip : nullptr;
        juce::String what = "a aba Audio abriu o clipe";
        if (clip == nullptr)
        {
            // Say what is selected, to tell a missed selection from a lost one
            auto sel = state.getSelectedClip();
            what << " (selecionado: "
                 << (sel == nullptr ? juce::String ("nenhum") : sel->getName() + (dynamic_cast<te::WaveAudioClip*> (sel) != nullptr ? " (audio)" : " (nao e audio)"))
                 << ", aba " << main.tabs->getCurrentTabIndex() << ")";
        }
        check (clip != nullptr, what);
        if (clip == nullptr) return;
        editor->setWarpMode (true);
        auto& warp = *editor->warpView;
        check (warp.isVisible() && warp.markers.size() == 2, "modo warp com os marcadores do inicio e do fim");

        // A marker on the second click (source 0.53 s = beat 1.06), dragged onto beat 1
        const float at = warp.xForBeat (1.06);
        warp.mouseDoubleClick (mouse (warp, { at, 40.0f }, { at, 40.0f }, {}, false));
        check (warp.markers.size() == 3, "duplo clique cria um marcador");
        drag (warp, { at, 30.0f }, { warp.xForBeat (1.0), 30.0f });
        check (AudioWarp::isWarped (*clip) && AudioWarp::getMarkers (*clip).size() == 3, "arrastar o marcador faz o warp");
        // The original's waveform loads in the background
        waitBeforeNextStep ([editor] { return editor->warpView->thumbnail != nullptr && editor->warpView->thumbnail->isFullyLoaded(); }, 10);
    } });

    steps.push_back ({ "tela do warp", [this] { snapshot ("16-warp"); } });

    steps.push_back ({ "envelope do clipe de audio", [this]
    {
        auto editor = dynamic_cast<AudioClipEditor*> (main.tabs->getTabContentComponent (MainComponent::audioTab));
        auto clip = editor != nullptr ? editor->clip : nullptr;
        if (clip == nullptr) { check (false, "clipe de audio"); return; }
        editor->setWarpMode (false);
        editor->envelopeBox.setSelectedId (1000, juce::sendNotificationSync);
        auto lane = editor->envelopeArea();
        auto envelopeParam = editor->getEnvelopeParam();
        check (envelopeParam != nullptr && ! lane.isEmpty(), "faixa de envelope embaixo da forma de onda");
        if (envelopeParam == nullptr || lane.isEmpty()) return;
        drag (*editor, { (float) lane.getX() + 20.0f, (float) lane.getBottom() - 8.0f }, { (float) lane.getRight() - 40.0f, (float) lane.getY() + 10.0f });
        envelopeParam = editor->getEnvelopeParam();
        check (envelopeParam != nullptr && ClipEnvelopes::has (*clip, *envelopeParam), "desenhar cria o envelope do clipe de audio");
        snapshot ("17-envelope-audio");
    } });

    steps.push_back ({ "efeitos novos", [this, &state, &project, findMidi]
    {
        juce::PopupMenu menu;
        int categories = 0, effects = 0;
        addEffectsMenu (menu, [] (const juce::String&) {});
        for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
            if (auto sub = it.getItem().subMenu.get())
            {
                ++categories;
                for (juce::PopupMenu::MenuItemIterator inner (*sub); inner.next();) ++effects;
            }
        check (categories == 7 && effects == (int) getBuiltInEffects().size(),
               "menu de efeitos em 7 categorias (" + juce::String (categories) + ", " + juce::String (effects) + " efeitos)");

        auto midi = findMidi();
        auto track = midi != nullptr ? dynamic_cast<te::AudioTrack*> (midi->getTrack()) : nullptr;
        if (track == nullptr) { check (false, "faixa para os efeitos novos"); return; }
        state.selectTrack (track);
        project.getEdit().getUndoManager().beginNewTransaction();
        for (auto type : { UtilityPlugin::xmlTypeName, TransientPlugin::xmlTypeName, MultibandPlugin::xmlTypeName, LoFiPlugin::xmlTypeName,
                           AutoFilterPlugin::xmlTypeName, AutoPanPlugin::xmlTypeName, ConvolutionReverbPlugin::xmlTypeName, VocoderPlugin::xmlTypeName })
            project.addEffect (*track, type);
        project.getEdit().getUndoManager().beginNewTransaction();
        main.tabs->setCurrentTabIndex (MainComponent::devicesTab);

        auto chain = dynamic_cast<DeviceChainView*> (main.tabs->getTabContentComponent (MainComponent::devicesTab));
        if (chain == nullptr) { check (false, "aba de efeitos"); return; }
        chain->rebuild();
        int found = 0;
        PluginCard* convCard = nullptr;
        PluginCard* vocCard = nullptr;
        for (auto card : chain->cards)
        {
            const auto type = card->plugin->getPluginType();
            for (auto t : { UtilityPlugin::xmlTypeName, TransientPlugin::xmlTypeName, MultibandPlugin::xmlTypeName, LoFiPlugin::xmlTypeName,
                            AutoFilterPlugin::xmlTypeName, AutoPanPlugin::xmlTypeName, ConvolutionReverbPlugin::xmlTypeName, VocoderPlugin::xmlTypeName })
                if (type == t) ++found;
            if (type == ConvolutionReverbPlugin::xmlTypeName) convCard = card;
            if (type == VocoderPlugin::xmlTypeName) vocCard = card;
        }
        check (found == 8, "os 8 efeitos novos aparecem na cadeia (" + juce::String (found) + ")");
        check (convCard != nullptr && convCard->roomBox != nullptr && convCard->roomBox->getText() == "Sala"_t
               && ! convCard->knobs.isEmpty(), "reverb de convolucao mostra o espaco (Sala) e os botoes");
        check (vocCard != nullptr && vocCard->sidechainBox != nullptr && vocCard->sidechainBox->getNumItems() > 1,
               "vocoder mostra a lista de faixas portadoras");
        if (convCard != nullptr && convCard->roomBox != nullptr)
        {
            convCard->roomBox->setSelectedId (5, juce::sendNotificationSync);   // Igreja
            auto conv = dynamic_cast<ConvolutionReverbPlugin*> (convCard->plugin.get());
            check (conv != nullptr && conv->getRoom() == 4, "escolher Igreja na lista troca o espaco");
            chain->viewport.setViewPosition (std::max (0, convCard->getX() - 8), 0);
        }
        snapshot ("18-efeitos-novos");
        main.runCommand ("undo");
        main.runCommand ("undo");
    } });

    steps.push_back ({ "historico", [this, &project, findMidi]
    {
        main.runCommand ("history");
        auto* window = main.historyWindow.get();
        check (window != nullptr && window->isVisible(), "Editar > Historico abre a janela");
        if (window == nullptr) return;
        auto& panel = window->getPanel();
        panel.refresh();
        auto& history = project.getUndoHistory();
        const auto names = history.getSteps();
        const int effectsStep = names.indexOf ("% efeitos adicionados"_t.replace ("%", "8"));
        int unnamedSteps = 0;
        juce::StringArray unnamedChanges;
        for (int i = 0; i < names.size(); ++i)
            if (names[i] == UndoHistory::unnamed())
            {
                ++unnamedSteps;
                unnamedChanges.add (juce::String (i + 1) + ": " + history.getUnnamedChanges (i));
            }
        check (panel.getNumSteps() == names.size() && names.size() >= 5 && unnamedSteps * 2 < names.size(),
               "a lista tem os passos do teste com nomes (" + juce::String (names.size()) + " passos, " + juce::String (unnamedSteps) + " sem nome)"
               + " [" + unnamedChanges.joinIntoString (" | ") + "]");
        check (effectsStep > history.getCurrentIndex(), "os efeitos desfeitos aparecem adiante, para refazer");
        std::cout << "    passos: " << names.joinIntoString (" | ") << std::endl;

        // Clicking the step redoes up to it
        auto midi = findMidi();
        auto track = midi != nullptr ? dynamic_cast<te::AudioTrack*> (midi->getTrack()) : nullptr;
        const int pluginsBefore = track != nullptr ? track->pluginList.size() : 0;
        auto& list = panel.getList();
        auto clickRow = [this, &list] (int row)
        {
            list.scrollToEnsureRowIsOnscreen (row);
            const auto centre = list.getRowPosition (row, true).getCentre();
            auto* rc = list.getComponentAt (centre);
            if (rc == nullptr || rc == &list || list.getRowContainingPosition (centre.x, centre.y) != row)
                return false;
            const auto at = rc->getLocalPoint (&list, centre).toFloat();
            rc->mouseDown (mouse (*rc, at, at, juce::ModifierKeys::leftButtonModifier, false));
            rc->mouseUp (mouse (*rc, at, at, {}, false));
            return true;
        };
        const int before = history.getCurrentIndex();
        if (effectsStep >= 0 && clickRow (effectsStep + 1))
        {
            check (history.getCurrentIndex() == effectsStep && track != nullptr && track->pluginList.size() == pluginsBefore + 8,
                   "clicar no passo refaz ate ele (os 8 efeitos voltam)");
            check (panel.getCurrentRow() == effectsStep + 1, "o passo clicado fica marcado");
            auto image = window->createComponentSnapshot (window->getLocalBounds(), true, 1.0f);
            juce::PNGImageFormat png;
            auto file = folder.getChildFile ("19-historico.png");
            file.deleteFile();
            juce::FileOutputStream out (file);
            check (out.openedOk() && png.writeImageToStream (image, out), "tela 19-historico desenhada");
            out.flush();
            clickRow (before + 1);
            check (history.getCurrentIndex() == before && track->pluginList.size() == pluginsBefore, "clicar no passo de antes desfaz de novo");
        }
        else
            check (false, "linha do passo dos efeitos na lista (lista " + list.getBounds().toString() + ", janela " + window->getBounds().toString()
                          + ", linhas " + juce::String (list.getNumRowsOnScreen()) + ", passo " + juce::String (effectsStep) + ")");
        window->closeButtonPressed();
        check (! window->isVisible(), "fechar esconde a janela");
    } });

    steps.push_back ({ "cpu e modo economico", [this]
    {
        auto& tb = *main.transport;
        tb.updateCpuButton();
        check (tb.cpuButton.isVisible() && tb.cpuButton.getButtonText().startsWith ("CPU"), "o transporte mostra a CPU (" + tb.cpuButton.getButtonText() + ")");
        check (tb.cpuButton.getX() >= tb.sessionViewButton.getRight() && tb.settingsButton.getRight() <= tb.getWidth()
                && tb.cpuButton.getRight() <= tb.settingsButton.getX(),
               "a barra cabe na janela de " + juce::String (tb.getWidth()) + " px (Sessao termina em " + juce::String (tb.sessionViewButton.getRight())
               + ", CPU em " + juce::String (tb.cpuButton.getX()) + ")");
        setPowerSaving (main.engine, true);
        tb.updateCpuButton();
        check (PowerSaving::isOn() && tb.getTimerInterval() == 100, "modo economico: telas 10 vezes por segundo (" + juce::String (tb.getTimerInterval()) + " ms)");
        check (tb.cpuButton.getButtonText().endsWith ("eco"), "o botao avisa que esta no economico");
        main.tabs->setCurrentTabIndex (MainComponent::mixerTab);
        snapshot ("20-cpu-economico");
        setPowerSaving (main.engine, false);
        tb.updateCpuButton();
        check (! PowerSaving::isOn() && tb.getTimerInterval() == 33 && ! tb.cpuButton.getButtonText().endsWith ("eco"),
               "desligar volta a 30 por segundo");
    } });

    steps.push_back ({ "projeto grande", [this, &project, shared]
    {
        // 100 more tracks in one step (like opening a template or a big project): the views
        // must keep up, and drawing everything must stay quick
        auto now = [] { return juce::Time::getMillisecondCounterHiRes(); };
        auto& um = project.getUndoManager();
        const int before = project.getTracks().size();
        double t0 = now();
        um.beginNewTransaction();
        for (int i = 0; i < 100; ++i)
            if (auto t = project.addInstrumentTrack ("Grande " + juce::String (i + 1)))
                if (auto c = project.addMidiClip (*t, te::BeatPosition::fromBeats ((i % 8) * 4.0), te::BeatDuration::fromBeats (4.0)))
                    for (int n = 0; n < 8; ++n)
                        c->getSequence().addNote (60 + n, te::BeatPosition::fromBeats (n * 0.5), te::BeatDuration::fromBeats (0.5), 90, 0, &um);
        const double tAdd = now() - t0;
        t0 = now();
        for (int i = 0; i < 10; ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
        const double tSettle = now() - t0 - 200.0;
        check (project.getTracks().size() == before + 100, "100 faixas a mais (" + juce::String (project.getTracks().size()) + ")");

        auto* top = main.getTopLevelComponent();
        auto paintMs = [&]
        {
            const double start = now();
            juce::ignoreUnused (top->createComponentSnapshot (top->getLocalBounds(), true, 1.0f));
            return now() - start;
        };
        main.tabs->setCurrentTabIndex (MainComponent::mixerTab);
        const double tMixer = paintMs();
        main.tabs->setCurrentTabIndex (MainComponent::pianoRollTab);
        const double tArrange = paintMs();
        std::cout << "    criar 100 faixas: " << juce::roundToInt (tAdd) << " ms, telas se ajustando: " << juce::roundToInt (tSettle)
                  << " ms, desenhar com o mixer: " << juce::roundToInt (tMixer) << " ms, com o piano roll: " << juce::roundToInt (tArrange) << " ms" << std::endl;
        check (tAdd < 15000.0, "criar 100 faixas com a tela aberta leva " + juce::String (tAdd / 1000.0, 1) + " s");
        check (tMixer < 1500.0 && tArrange < 1500.0, "desenhar a janela com 100+ faixas: mixer " + juce::String (juce::roundToInt (tMixer)) + " ms, arranjo "
               + juce::String (juce::roundToInt (tArrange)) + " ms");
        main.tabs->setCurrentTabIndex (MainComponent::mixerTab);
        snapshot ("21-projeto-grande");
        main.tabs->setCurrentTabIndex (MainComponent::pianoRollTab);
        t0 = now();
        main.runCommand ("undo");
        for (int i = 0; i < 5; ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
        check (project.getTracks().size() == before, "desfazer tira as 100 faixas de uma vez (" + juce::String ((now() - t0) / 1000.0, 1) + " s)");
    } });

    // A third-party plugin in its own process: the test VST3 built next to the tests
    // (tests/TestPlugin). Its process is killed to see the Imp stay up and the card offer
    // to reload it. Skipped when the plugin isn't built.
    auto sandboxed = std::make_shared<te::Plugin::Ptr>();
    auto sandboxCard = [this, sandboxed]() -> PluginCard*
    {
        auto chain = dynamic_cast<DeviceChainView*> (main.tabs->getTabContentComponent (MainComponent::devicesTab));
        if (chain == nullptr)
            return nullptr;
        chain->rebuild();
        for (auto c : chain->cards)
            if (c->plugin == *sandboxed)
            {
                c->update();
                return c;
            }
        return nullptr;
    };

    steps.push_back ({ "plugin isolado", [this, &project, &state, sandboxed]
    {
        juce::File vst3;
        for (auto dir = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
             dir.getParentDirectory() != dir && vst3 == juce::File(); dir = dir.getParentDirectory())
            if (auto artefacts = dir.getChildFile ("ImpTestPlugin_artefacts"); artefacts.isDirectory())
                for (auto& f : artefacts.findChildFiles (juce::File::findFilesAndDirectories, true, "Imp Teste.vst3"))
                    if (vst3 == juce::File() || f.getFullPathName().length() < vst3.getFullPathName().length())
                        vst3 = f;
        if (! vst3.exists())
        {
            std::cout << "    (plugin de teste nao compilado: passo pulado)" << std::endl;
            return;
        }
        juce::VST3PluginFormat format;
        juce::OwnedArray<juce::PluginDescription> found;
        format.findAllTypesForFile (found, vst3.getFullPathName());
        if (found.isEmpty()) { check (false, "plugin de teste lido: " + vst3.getFullPathName()); return; }

        auto track = project.addAudioTrack ("Isolado");
        if (track == nullptr) { check (false, "faixa para o plugin isolado"); return; }
        state.selectTrack (track);
        project.getEdit().getUndoManager().beginNewTransaction();
        auto plugin = PluginSandbox::createPlugin (project.getEdit(), *found[0]);
        check (dynamic_cast<SandboxedPlugin*> (plugin.get()) != nullptr, "plugins de terceiros novos rodam isolados");
        track->pluginList.insertPlugin (plugin, 0, nullptr);
        *sandboxed = plugin;
        main.tabs->setCurrentTabIndex (MainComponent::devicesTab);
        waitBeforeNextStep ([sandboxed]
        {
            auto s = dynamic_cast<SandboxedPlugin*> (sandboxed->get());
            return s == nullptr || s->getStatus() != SandboxedPlugin::Status::starting;
        }, 75);
    } });

    steps.push_back ({ "plugin isolado no cartao", [this, sandboxed, sandboxCard]
    {
        auto s = dynamic_cast<SandboxedPlugin*> (sandboxed->get());
        if (s == nullptr)
            return;
        check (s->getStatus() == SandboxedPlugin::Status::running, "o plugin abriu num processo do Imp " + s->getProblem());
        check (s->getProcessId() > 0 && s->getProcessId() != sandbox::currentProcessId(), "processo separado (pid " + juce::String (s->getProcessId()) + ")");
        auto card = sandboxCard();
        check (card != nullptr && card->knobs.size() >= 5 && card->editorButton.isVisible(),
               "o cartao mostra os botoes do plugin (" + juce::String (card != nullptr ? card->knobs.size() : 0) + ") e Abrir");
        snapshot ("22-plugin-isolado");
        // Its process dies, as if the plugin crashed
        sandbox::killProcess (s->getProcessId());
        waitBeforeNextStep ([s] { return s->getStatus() != SandboxedPlugin::Status::running; }, 25);
    } });

    steps.push_back ({ "plugin isolado travou", [this, sandboxed, sandboxCard]
    {
        auto s = dynamic_cast<SandboxedPlugin*> (sandboxed->get());
        if (s == nullptr)
            return;
        check (s->getStatus() == SandboxedPlugin::Status::crashed, "o Imp continua e sabe que o plugin travou");
        auto card = sandboxCard();
        check (card != nullptr && card->reloadButton != nullptr && card->reloadButton->isVisible()
               && card->reloadButton->getBottom() <= card->getHeight(), "o cartao diz o que houve e mostra Recarregar");
        snapshot ("23-plugin-travou");
        if (card != nullptr && card->reloadButton != nullptr)
            card->reloadButton->onClick();
        waitBeforeNextStep ([s] { return s->getStatus() != SandboxedPlugin::Status::starting; }, 75);
    } });

    steps.push_back ({ "plugin isolado recarregado", [this, &project, sandboxed, sandboxCard]
    {
        auto s = dynamic_cast<SandboxedPlugin*> (sandboxed->get());
        if (s == nullptr)
            return;
        check (s->getStatus() == SandboxedPlugin::Status::running, "Recarregar abre o plugin de novo " + s->getProblem());
        auto card = sandboxCard();
        check (card != nullptr && ! card->reloadButton->isVisible() && ! card->knobs.isEmpty() && card->knobs[0]->isVisible(),
               "o cartao volta ao normal");
        project.getEdit().getUndoManager().beginNewTransaction();
        if (auto t = dynamic_cast<te::AudioTrack*> (s->getOwnerTrack()))
            project.deleteTrack (*t);
        *sandboxed = nullptr;
    } });

    // The sound library: the Imp's own sounds, search, category, kind, preview in tempo,
    // drag onto the arrangement (the loop follows the project's tempo)
    steps.push_back ({ "biblioteca", [this]
    {
        if (! main.browserVisible)
            main.toggleBrowser();
        auto& b = *main.browser;
        b.showLibrary (true);
        check (b.libraryView->isVisible() && b.libraryTab.getToggleState(), "a aba Biblioteca abre");
        waitBeforeNextStep ([&b] { return ! b.library->isBusy() && b.library->getEntries().size() >= 150; }, 100);
    } });

    steps.push_back ({ "biblioteca: busca", [this, &state, shared]
    {
        auto& b = *main.browser;
        auto& v = *b.libraryView;
        const int total = b.library->getEntries().size();
        v.searchBox.setText ({}, false);
        v.update();
        check (total >= 150 && v.getResults().size() == total, "a biblioteca tem os sons do Imp: " + juce::String (total) + ", " + b.library->getStatus());

        auto results = [&v] (const juce::String& text, std::function<bool (const SampleLibrary::Entry&)> ok) -> juce::String
        {
            v.searchBox.setText (text, false);
            v.update();
            int bad = 0;
            for (auto& e : v.getResults())
                bad += ok (e) ? 0 : 1;
            return juce::String (v.getResults().size()) + (bad > 0 ? ", " + juce::String (bad) + " errados" : juce::String());
        };
        const auto kicks = results (Language::isSource() ? "bumbo" : "kick", [] (const SampleLibrary::Entry& e) { return e.category == "kick"; });
        check (kicks.getIntValue() >= 12 && ! kicks.contains ("errados"), "buscar bumbo mostra so bumbos: " + kicks);

        v.searchBox.setText ({}, false);
        int fxId = 0;
        for (size_t i = 0; i < SampleLibrary::getCategories().size(); ++i)
            if (SampleLibrary::getCategories()[i].id == "fx")
                fxId = (int) i + 2;
        v.categoryBox.setSelectedId (fxId, juce::sendNotificationSync);
        const auto fx = results ({}, [] (const SampleLibrary::Entry& e) { return e.category == "fx"; });
        check (fx.getIntValue() >= 12 && ! fx.contains ("errados"), "categoria FX: " + fx);
        v.categoryBox.setSelectedId (1, juce::sendNotificationSync);
        v.kindBox.setSelectedId (4, juce::sendNotificationSync);
        const auto midi = results ({}, [] (const SampleLibrary::Entry& e) { return e.kind == SampleLibrary::Kind::midi; });
        check (midi.getIntValue() >= 20 && ! midi.contains ("errados"), "so MIDI: " + midi);
        v.kindBox.setSelectedId (3, juce::sendNotificationSync);

        // A drum loop at 90 BPM: click to hear it at the project's tempo
        results ("90", [] (const SampleLibrary::Entry&) { return true; });
        check (! v.getResults().isEmpty() && std::abs (v.getResults()[0].bpm - 90.0) < 0.01 && v.getResults()[0].kind == SampleLibrary::Kind::loop,
               "'90' nos loops acha o loop a 90 BPM");
        if (v.getResults().isEmpty())
            return;
        auto pos = v.list.getRowPosition (0, true).getCentre();
        if (auto row = v.list.getComponentAt (pos))
        {
            const auto local = row->getLocalPoint (&v.list, pos).toFloat();
            row->mouseDown (mouse (*row, local, local, juce::ModifierKeys::leftButtonModifier, false));
            row->mouseUp (mouse (*row, local, local, {}, false));
        }
        check (v.list.getSelectedRow() == 0, "clicar seleciona o som");
        (*shared)["loopSeconds"] = v.getResults()[0].seconds;
        (*shared)["projectBpm"] = state.edit().tempoSequence.getBpmAt (te::TimePosition());
        snapshot ("25-biblioteca");
        auto* browser = &b;
        waitBeforeNextStep ([browser] { return browser->isPreviewPlaying(); }, 25);
    } });

    steps.push_back ({ "biblioteca: previa e arrastar", [this, &project, shared]
    {
        auto& b = *main.browser;
        auto& v = *b.libraryView;
        const double expected = (*shared)["loopSeconds"] * 90.0 / (*shared)["projectBpm"];
        check (b.isPreviewPlaying() && std::abs (b.getPreviewLengthSeconds() - expected) < 0.1,
               "a previa toca o loop no andamento do projeto (" + juce::String (b.getPreviewLengthSeconds(), 2) + " s, esperado "
               + juce::String (expected, 2) + " s)");

        // Drag the loop below the last track: a new audio track with the loop, following the tempo
        juce::DragAndDropTarget::SourceDetails details (juce::var (BrowserPanel::dragDescription), &v.list, {});
        const auto file = BrowserPanel::getDraggedFile (details);
        check (! v.getResults().isEmpty() && file == v.getResults()[0].file, "arrastar leva o arquivo do som");
        auto& lanes = main.arrangement->lanes;
        details.localPosition = { 40, lanes.getHeight() - 4 };
        const int tracksBefore = project.getTracks().size();
        const int clipsBefore = countClips();
        check (lanes.isInterestedInDragSource (details), "o arranjo aceita o som da biblioteca");
        lanes.itemDropped (details);
        te::WaveAudioClip* dropped = nullptr;
        for (auto c : allClips())
            if (auto w = dynamic_cast<te::WaveAudioClip*> (c))
                if (w->getOriginalFile() == file)
                    dropped = w;
        check (countClips() == clipsBefore + 1 && dropped != nullptr && dropped->getAutoTempo()
                 && std::abs (AudioClips::getSourceBpm (*dropped) - 90.0) < 0.01,
               "o loop entra numa faixa nova e segue o andamento (" + juce::String (dropped != nullptr ? AudioClips::getSourceBpm (*dropped) : 0.0, 1) + " BPM)");
        project.getUndoManager().undo();
        check (countClips() == clipsBefore && project.getTracks().size() == tracksBefore, "desfazer tira o loop");

        // In another language the library speaks it too (names, categories, controls)
        if (! Language::isSource())
        {
            v.kindBox.setSelectedId (1, juce::sendNotificationSync);
            v.searchBox.setText ({}, false);
            v.update();
            juce::StringArray texts;
            collectTexts (b, texts, nullptr);
            texts.add (v.searchBox.getTextToShowWhenEmpty());
            for (auto& e : v.getResults())
                texts.add (e.getName() + " " + e.describe());
            texts.removeEmptyStrings();
            texts.removeDuplicates (false);
            juce::StringArray portuguese;
            for (auto& t : texts)
                if (looksPortuguese (t))
                    portuguese.add ("\"" + t + "\"");
            check (portuguese.isEmpty(), "biblioteca em " + Language::getDisplayName (Language::getCurrent()) + ": " + juce::String (texts.size())
                   + " textos, " + juce::String (portuguese.size()) + " em portugues" + (portuguese.isEmpty() ? juce::String() : ": " + portuguese.joinIntoString (", ").substring (0, 1500)));
        }
        v.kindBox.setSelectedId (1, juce::sendNotificationSync);
        v.searchBox.setText ({}, false);
        v.update();
        snapshot ("26-biblioteca-lista");
    } });

    // The manual (F1): chapters, search, and a tutorial started from it and followed to the end
    steps.push_back ({ "manual", [this]
    {
        main.runCommand ("manual");
        auto* w = main.manualWindow.get();
        check (w != nullptr && w->isVisible(), "F1 abre o manual");
        if (w == nullptr)
            return;
        auto& v = w->getView();
        v.searchBox.setText ({}, false);
        v.updateSearch();
        check (v.getNumListed() >= 12 && v.tutorialButtons.size() == 4, "o manual lista " + juce::String (v.getNumListed())
               + " capitulos e " + juce::String (v.tutorialButtons.size()) + " tutoriais");
        v.searchBox.setText (Language::isSource() ? "biblioteca" : "library", false);
        v.updateSearch();
        const auto& chapters = Manual::get();
        const auto shown = juce::isPositiveAndBelow (v.getChapterIndex(), (int) chapters.size()) ? chapters[(size_t) v.getChapterIndex()].title : juce::String();
        check (v.getNumListed() >= 1 && shown == (Language::isSource() ? juce::String ("Biblioteca de sons") : juce::String ("Sound library")),
               "buscar no manual abre o capitulo: " + shown);
        {
            auto image = w->getContentComponent()->createComponentSnapshot (w->getContentComponent()->getLocalBounds(), true, 1.0f);
            auto file = folder.getChildFile ("27-manual.png");
            file.deleteFile();
            juce::FileOutputStream out (file);
            juce::PNGImageFormat png;
            check (out.openedOk() && png.writeImageToStream (image, out), "tela 27-manual desenhada");
        }
        if (! Language::isSource())
        {
            juce::StringArray portuguese;
            for (auto& c : chapters)
            {
                if (looksPortuguese (c.title)) portuguese.add (c.title);
                for (auto& b : c.blocks)
                    if (looksPortuguese (Manual::plain (b.text).replace ("Idioma / Language", {})))
                        portuguese.add (Manual::plain (b.text).substring (0, 60));
            }
            for (auto* b : v.tutorialButtons)
                if (looksPortuguese (b->getButtonText()) || looksPortuguese (b->getTooltip()))
                    portuguese.add (b->getButtonText());
            check (portuguese.isEmpty(), "manual em " + Language::getDisplayName (Language::getCurrent()) + ": "
                   + juce::String (portuguese.size()) + " trechos em portugues" + (portuguese.isEmpty() ? juce::String() : ": " + portuguese.joinIntoString (" | ").substring (0, 800)));
        }
        v.searchBox.setText ({}, false);
        v.updateSearch();

        v.tutorialButtons[0]->onClick();
        auto* t = main.getTutorialOverlay();
        check (t != nullptr && t->isVisible() && ! w->isVisible() && t->getTutorial().id == "beat", "o tutorial da batida comeca e o manual sai da frente");
        check (t != nullptr && t->getStep() == 0 && t->getTargetArea() == main.getLocalArea (&main.arrangement->addTrackButton, main.arrangement->addTrackButton.getLocalBounds()),
               "o primeiro passo aponta + Faixa");
    } });

    auto tutorialStep = [this] (int expected, const juce::String& what, std::function<void()> action)
    {
        steps.push_back ({ "tutorial: " + what, [this, expected, what, action]
        {
            auto* t = main.getTutorialOverlay();
            check (t != nullptr && t->getStep() == expected, "tutorial no passo " + juce::String (expected + 1) + " (" + what + "): "
                   + (t != nullptr ? juce::String (t->getStep() + 1) + " " + t->getStepText().substring (0, 50) : juce::String ("fechado")));
            if (t == nullptr)
                return;
            if (! Language::isSource())
                check (! looksPortuguese (t->getStepText()), "passo em " + Language::getCurrent() + ": " + t->getStepText());
            action();
            waitBeforeNextStep ([this, expected] { auto* o = main.getTutorialOverlay(); return o == nullptr || o->getStep() > expected; }, 15);
        } });
    };
    tutorialStep (0, "faixa de bateria", [&project, &state]
    {
        project.getUndoManager().beginNewTransaction();
        state.selectTrack (project.addDrumTrack());
    });
    tutorialStep (1, "aba do step sequencer", [this] { main.tabs->setCurrentTabIndex (MainComponent::stepSeqTab); });
    tutorialStep (2, "passos", [this, &state]
    {
        auto track = state.getSelectedTrack();
        for (auto* c : track != nullptr ? track->getClips() : juce::Array<te::Clip*>())
            if (auto s = dynamic_cast<te::StepClip*> (c))
            {
                auto pattern = s->getPattern (0);
                for (int i = 0; i < 4; ++i)
                    pattern.setNote (0, i * 4 + 1, true);   // off the 1st step, in case the clip has a beat already
                break;
            }
    });
    tutorialStep (3, "play", [&project] { project.getTransport().play (false); });
    tutorialStep (4, "bpm", [&project, shared]
    {
        auto& tempo = *project.getEdit().tempoSequence.getTempo (0);
        (*shared)["bpm"] = tempo.getBpm();
        tempo.setBpm (tempo.getBpm() + 10.0);
    });
    steps.push_back ({ "tutorial: fim", [this, &project, &state, shared]
    {
        auto* t = main.getTutorialOverlay();
        check (t != nullptr && t->getStep() == t->getNumSteps() - 1 && t->bubble.nextButton.getButtonText() == "Terminar"_t,
               "o ultimo passo tem Terminar");
        snapshot ("28-tutorial");
        if (t != nullptr)
            t->bubble.nextButton.onClick();

        project.getTransport().stop (false, false);
        project.getEdit().tempoSequence.getTempo (0)->setBpm ((*shared)["bpm"]);
        if (auto track = state.getSelectedTrack(); track != nullptr && getTrackKind (*track) == TrackKind::drums)
        {
            project.deleteTrack (*track);
            // The step sequencer still shows the deleted track's clip until its watcher runs:
            // drawing it now used to crash (seen on CI after stopping the transport)
            if (main.stepSeq != nullptr)
                main.stepSeq->createComponentSnapshot (main.stepSeq->getLocalBounds(), true, 1.0f);
            check (true, "o step sequencer desenha mesmo com a faixa do clipe apagada");
        }
        if (main.manualWindow != nullptr)
            main.manualWindow->setVisible (false);
        waitBeforeNextStep ([this] { return main.getTutorialOverlay() == nullptr; }, 10);
    } });
    steps.push_back ({ "tutorial fechado", [this]
    {
        check (main.getTutorialOverlay() == nullptr, "Terminar fecha o tutorial");
    } });

    // The production assistant, with scripted answers (no network, no key of the user's)
    auto windowSnapshot = [this] (juce::Component* content, const juce::String& name)
    {
        if (content == nullptr)
            return;
        auto image = content->createComponentSnapshot (content->getLocalBounds(), true, 1.0f);
        auto file = folder.getChildFile (name + ".png");
        file.deleteFile();
        juce::FileOutputStream out (file);
        juce::PNGImageFormat png;
        check (out.openedOk() && png.writeImageToStream (image, out), "tela " + name + " desenhada");
    };
    steps.push_back ({ "assistente", [this, &project, shared, windowSnapshot]
    {
        Assistant::Settings::setFile (folder.getChildFile ("assistente-teste.xml"));
        Assistant::Settings::setApiKey ({});
        main.runCommand ("assistant");
        auto* w = main.assistantWindow.get();
        check (w != nullptr && w->isVisible(), "Cmd+Shift+A abre o assistente");
        if (w == nullptr || main.getAssistant() == nullptr)
            return;
        auto& v = w->getView();
        const bool envKey = juce::SystemStats::getEnvironmentVariable ("ANTHROPIC_API_KEY", {}).isNotEmpty();
        check (envKey || v.isShowingKeyPanel(), "sem chave, a janela pede a chave e explica o custo");
        check (v.examples.size() == 4 && v.examples[0]->isVisible(), "exemplos para comecar");
        windowSnapshot (w->getContentComponent(), "29-assistente");

        if (! Language::isSource())
        {
            juce::StringArray portuguese;
            std::function<void (juce::Component&)> scan = [&] (juce::Component& c)
            {
                juce::StringArray texts;
                if (auto l = dynamic_cast<juce::Label*> (&c))       texts.add (l->getText());
                if (auto b = dynamic_cast<juce::Button*> (&c))      texts.addArray ({ b->getButtonText(), b->getTooltip().startsWith ("http") ? juce::String() : b->getTooltip() });
                if (auto e = dynamic_cast<juce::TextEditor*> (&c))  texts.add (e->getTextToShowWhenEmpty());
                for (auto& t : texts)
                    if (looksPortuguese (t)) portuguese.add (t.substring (0, 60));
                for (auto* child : c.getChildren())
                    scan (*child);
            };
            scan (v);
            check (portuguese.isEmpty(), "assistente em " + Language::getCurrent() + ": "
                   + juce::String (portuguese.size()) + " textos em portugues" + (portuguese.isEmpty() ? juce::String() : ": " + portuguese.joinIntoString (" | ")));
        }

        v.showKeyPanel (true);
        v.keyBox.setText ("sk-ant-teste-interface", false);
        v.saveKeyButton.onClick();
        check (Assistant::Settings::getApiKey() == "sk-ant-teste-interface" && ! v.isShowingKeyPanel(), "salvar a chave fecha o painel");

        // The answer: tempo, a drum track and its beat, then a sentence
        auto count = std::make_shared<std::atomic<int>> (0);
        main.getAssistant()->setTransport ([count] (const Assistant::Request&)
        {
            Assistant::Response r;
            r.status = 200;
            r.body = (*count)++ == 0
              ? R"({"content":[{"type":"thinking","thinking":"","signature":"s"},)"
                R"({"type":"tool_use","id":"toolu_a","name":"set_tempo","input":{"bpm":90}},)"
                R"({"type":"tool_use","id":"toolu_b","name":"add_track","input":{"kind":"drums","name":"Beat 1"}},)"
                R"({"type":"tool_use","id":"toolu_c","name":"set_drum_pattern","input":{"track":"Beat 1","rows":{"kick":"x......x..x.....","snare":"....X.......X...","closed_hat":"x.x.x.x.x.x.x.xo"}}}],"stop_reason":"tool_use"})"
              : R"({"content":[{"type":"text","text":"Pronto: uma batida de **hip-hop a 90 BPM** na faixa Beat 1."}],"stop_reason":"end_turn"})";
            return r;
        });
        (*shared)["assistantTracks"] = te::getAudioTracks (project.getEdit()).size();
        (*shared)["assistantBpm"] = project.getBpm();
        project.getUndoManager().beginNewTransaction();
        v.examples[0]->onClick();
        check (main.getAssistant()->isBusy() && v.sendButton.getButtonText() == "Parar"_t, "enviando: o botao vira Parar");
        waitBeforeNextStep ([this] { return main.getAssistant() == nullptr || ! main.getAssistant()->isBusy(); }, 25);
    } });
    steps.push_back ({ "assistente: resposta", [this, &project, shared, windowSnapshot]
    {
        auto* a = main.getAssistant();
        auto* w = main.assistantWindow.get();
        if (a == nullptr || w == nullptr)
            return;
        auto tracks = te::getAudioTracks (project.getEdit());
        auto last = tracks.getLast();
        auto step = last != nullptr ? dynamic_cast<te::StepClip*> (last->getClips().getFirst()) : nullptr;
        check (! a->isBusy() && last != nullptr && last->getName() == "Beat 1" && step != nullptr && step->getPattern (0).getNote (0, 7)
               && std::abs (project.getBpm() - 90.0) < 0.01, "o assistente fez a batida: faixa, padrao e andamento");
        const auto& entries = a->getEntries();
        check (entries.size() == 5 && entries[1].type == Assistant::Entry::Type::action && entries[4].type == Assistant::Entry::Type::assistant,
               "a conversa mostra o pedido, as 3 mudancas e a resposta (" + juce::String ((int) entries.size()) + ")");
        if (! Language::isSource())
            for (size_t i = 1; i < std::min<size_t> (4, entries.size()); ++i)
                check (! looksPortuguese (entries[i].text), "mudanca em " + Language::getCurrent() + ": " + entries[i].text);
        check (w->getView().getTranscript().getHeight() > 150, "as bolhas da conversa tem altura");
        windowSnapshot (w->getContentComponent(), "30-assistente-conversa");

        project.getUndoManager().undo();
        check (te::getAudioTracks (project.getEdit()).size() == (int) (*shared)["assistantTracks"]
               && std::abs (project.getBpm() - (*shared)["assistantBpm"]) < 0.01, "um Ctrl+Z desfaz tudo o que o assistente fez");

        a->reset();
        check (a->getEntries().empty() && w->getView().examples[0]->isVisible(), "nova conversa volta aos exemplos");
        w->setVisible (false);
        Assistant::Settings::setApiKey ({});
        Assistant::Settings::setFile ({});
    } });

    // Updates from inside the app: a file stands for GitHub and a fake Imp gets replaced
    auto updateFolder = folder.getChildFile ("atualizacao");
    auto fakeApp = updateFolder.getChildFile ("instalado").getChildFile (Updater::currentPlatform() == Updater::Platform::macOS ? "Imp.app"
                                                                          : Updater::currentPlatform() == Updater::Platform::windowsOS ? "Imp.exe" : "Imp");
    auto fakeBinary = [fakeApp]
    {
        return Updater::currentPlatform() == Updater::Platform::macOS ? fakeApp.getChildFile ("Contents/MacOS/Imp") : fakeApp;
    };
    steps.push_back ({ "atualizacao", [this, updateFolder, fakeApp, fakeBinary]
    {
        updateFolder.deleteRecursively();
        updateFolder.createDirectory();
        Updater::setSettingsFile (updateFolder.getChildFile ("atualizacoes.xml"));
        auto archive = makeFakeRelease (updateFolder);
        check (archive.existsAsFile(), "pacote de teste para " + Updater::assetName (Updater::currentPlatform()));
        fakeBinary().getParentDirectory().createDirectory();
        fakeBinary().replaceWithText ("antigo");

        juce::DynamicObject::Ptr asset = new juce::DynamicObject();
        asset->setProperty ("name", archive.getFileName());
        asset->setProperty ("size", archive.getSize());
        asset->setProperty ("browser_download_url", juce::URL (archive).toString (false));
        asset->setProperty ("digest", "sha256:" + juce::SHA256 (archive).toHexString());
        juce::DynamicObject::Ptr release = new juce::DynamicObject();
        release->setProperty ("tag_name", "v99.0.0");
        release->setProperty ("name", "Imp 99.0.0");
        release->setProperty ("body", "### Novidades\n- **Efeitos** na LITE\n- Atualizar sem sair do app");
        release->setProperty ("html_url", "https://github.com/jpmvale/imp-daw/releases/tag/v99.0.0");
        release->setProperty ("assets", juce::Array<juce::var> { juce::var (asset.get()) });
        auto json = updateFolder.getChildFile ("latest.json");
        json.replaceWithText (juce::JSON::toString (juce::var (release.get())));
        Updater::setLatestReleaseUrl (juce::URL (json));

        main.checkForUpdates (true);
        auto* w = main.getUpdateWindow();
        check (w != nullptr && w->isVisible(), "Ajuda > Procurar atualizacoes abre a janela");
        waitBeforeNextStep ([this] { auto* uw = main.getUpdateWindow(); return uw != nullptr && uw->getView().getState() != UpdateView::State::checking; }, 100);
    } });
    steps.push_back ({ "atualizacao: versao nova", [this, fakeApp, windowSnapshot]
    {
        auto* w = main.getUpdateWindow();
        if (w == nullptr) return;
        auto& v = w->getView();
        check (v.getState() == UpdateView::State::available && v.title.getText().contains ("99.0.0"), "mostra a versao nova: " + v.title.getText() + " " + v.status.getText());
        check (v.notes.getText().contains ("Efeitos na LITE") && ! v.notes.getText().contains ("**") && v.updateButton.isVisible() && v.updateButton.isEnabled()
               && v.skipButton.isVisible(), "novidades e botoes");
        windowSnapshot (w->getContentComponent(), "31-atualizacao");
        if (! Language::isSource())
        {
            juce::StringArray texts, portuguese;
            collectTexts (v, texts, &v.notes);
            for (auto& t : texts)
                if (looksPortuguese (t)) portuguese.add (t.substring (0, 60));
            check (portuguese.isEmpty(), "atualizacao em " + Language::getCurrent() + ": " + portuguese.joinIntoString (" | "));
        }
        v.appToReplace = fakeApp;
        v.updateButton.triggerClick();
        waitBeforeNextStep ([this] { auto* uw = main.getUpdateWindow(); return uw != nullptr && ! uw->getView().isBusy()
                                                                              && uw->getView().getState() != UpdateView::State::available; }, 150);
    } });
    steps.push_back ({ "atualizacao: instalada", [this, updateFolder, fakeApp, fakeBinary]
    {
        auto* w = main.getUpdateWindow();
        if (w == nullptr) return;
        auto& v = w->getView();
        check (v.getState() == UpdateView::State::installed && fakeBinary().loadFileAsString() == "novo",
               "baixa, confere e troca o Imp: " + v.title.getText() + " " + v.status.getText());
        check (v.updateButton.isVisible() && v.updateButton.getButtonText() == "Reabrir agora"_t, "oferece reabrir");
        v.laterButton.onClick();
        check (! w->isVisible(), "Depois fecha a janela");

        // Pular esta versão: no question at start-up any more
        Updater::Release r;
        Updater::parseRelease (updateFolder.getChildFile ("latest.json").loadFileAsString(), r);
        v.showRelease (r);
        v.skipButton.onClick();
        check (Updater::loadSettings().skipped == "99.0.0" && ! Updater::shouldOfferAtStart (r, "0.1.0", Updater::loadSettings()), "pular esta versao");
        r.version = "0.0.1";
        v.showUpToDate (r);
        check (! v.updateButton.isVisible() && v.laterButton.getButtonText() == "Fechar"_t, "sem versao nova: so Fechar");
        Updater::cleanUp (fakeApp);
        Updater::setLatestReleaseUrl ({});
        Updater::setSettingsFile ({});
    } });

    // After a crash: the report and where it is (nothing is sent)
    steps.push_back ({ "travamento", [this, windowSnapshot]
    {
        auto crashes = folder.getChildFile ("travamentos");
        crashes.deleteRecursively();
        CrashReports::setFolder (crashes);
        CrashReports::write ("9.9.9", "0: imp::FuncaoQueTravou + 0x10");
        main.offerCrashReport();
        auto* alert = dynamic_cast<juce::AlertWindow*> (juce::Component::getCurrentlyModalComponent());
        check (alert != nullptr, "mostra o relatorio");
        if (alert == nullptr) return;
        juce::TextEditor* report = nullptr;
        juce::ToggleButton* dontShow = nullptr;
        juce::Label* where = nullptr;
        for (auto* c : alert->getChildren())
        {
            if (auto* e = dynamic_cast<juce::TextEditor*> (c)) report = e;
            if (auto* t = dynamic_cast<juce::ToggleButton*> (c)) dontShow = t;
            if (auto* l = dynamic_cast<juce::Label*> (c)) where = l;
        }
        auto seen = crashes.getChildFile ("vistos").findChildFiles (juce::File::findFiles, false, "travamento-*.txt");
        check (CrashReports::pending().isEmpty() && seen.size() == 1, "o relatorio fica guardado em vistos");
        check (report != nullptr && report->getText().contains ("imp::FuncaoQueTravou") && report->getText().startsWith ("Imp 9.9.9"), "mostra o texto do relatorio");
        check (seen.size() == 1 && where != nullptr && where->getText().endsWith (seen[0].getFullPathName()),
               "diz onde o arquivo esta: " + (where != nullptr ? where->getText() : juce::String()));
        for (auto* c : alert->getChildren())
            if (auto* b = dynamic_cast<juce::TextButton*> (c))
                check (! b->getButtonText().containsIgnoreCase ("GitHub") && ! b->getButtonText().containsIgnoreCase ("Enviar"), "nenhum botao envia: " + b->getButtonText());
        windowSnapshot (alert, "32-travamento");
        if (! Language::isSource())
        {
            juce::StringArray texts, portuguese;
            collectTexts (*alert, texts, report);
            texts.add (alert->getName());
            for (auto& t : texts)
                if (looksPortuguese (t)) portuguese.add (t.substring (0, 60));
            check (portuguese.isEmpty(), "travamento em " + Language::getCurrent() + ": " + portuguese.joinIntoString (" | "));
        }
        if (dontShow != nullptr)
            dontShow->setToggleState (true, juce::dontSendNotification);
        juce::SystemClipboard::copyTextToClipboard ({});
        alert->exitModalState (2);   // Copiar o texto
        waitBeforeNextStep ([] { return juce::Component::getCurrentlyModalComponent() == nullptr; }, 30);
    } });
    steps.push_back ({ "travamento: copiado", [this]
    {
        check (juce::SystemClipboard::getTextFromClipboard().contains ("imp::FuncaoQueTravou"), "Copiar o texto: o relatorio vai para a area de transferencia");
        check (! CrashReports::shouldShow(), "Nao mostrar de novo");
        CrashReports::setShouldShow (true);
        CrashReports::setFolder ({});
    } });

    steps.push_back ({ "fim", [this] { finish(); } });
}

void UiSelfTest::timerCallback()
{
    if ((juce::Time::getCurrentTime() - started).inSeconds() > 180.0)
    {
        check (false, "o teste de interface passou de 3 minutos");
        finish();
        return;
    }
    // Rendering runs a message loop while it works: the next step must wait for this one
    if (running || next >= steps.size())
        return;
    if (waitTicks > 0 && ! waitUntil())
    {
        --waitTicks;
        return;
    }
    waitTicks = 0;
    auto& step = steps[next++];
    std::cout << step.first << std::endl;
    const juce::ScopedValueSetter<bool> busy (running, true);
    step.second();
}

void UiSelfTest::waitBeforeNextStep (std::function<bool()> condition, int maxTicks)
{
    waitUntil = std::move (condition);
    waitTicks = maxTicks;
}

void UiSelfTest::finish()
{
    stopTimer();
    log << "\n" << (checks - failures) << "/" << checks << " verificacoes de interface passaram\n";
    std::cout << (checks - failures) << "/" << checks << " verificacoes de interface passaram" << std::endl;
    folder.getChildFile ("resultado.txt").replaceWithText (log);
    main.project.clearRecoveryCopy();
    juce::JUCEApplicationBase::getInstance()->setApplicationReturnValue (failures == 0 ? 0 : 1);
    juce::JUCEApplicationBase::quit();
}
}
