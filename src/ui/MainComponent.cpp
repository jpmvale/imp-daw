#include "ui/MainComponent.h"
#include "model/CrashReports.h"
#include "model/Updater.h"
#include "ui/CpuMenu.h"
#include "model/Surround.h"
#include "model/AtmosExport.h"
#include "ui/PitchEditorView.h"
#include "ui/MasterView.h"
#include "ui/NotationView.h"
#include "model/Loudness.h"
#include "model/InstrumentLibrary.h"
#include "model/ImpEffects.h"
#include "ui/Theme.h"
#include "ui/Strings.h"
#include "model/Session.h"
#include "model/ClipEdit.h"
#include "model/ProjectFiles.h"
#include "model/PluginGuard.h"
#include "model/PluginSandbox.h"
#include "model/Timeline.h"
#include "ui/ShortcutEditor.h"
#include "model/Language.h"

namespace imp
{
MainComponent::MainComponent (te::Engine& e, Project& p) : engine (e), project (p)
{
    setWantsKeyboardFocus (true);
    PowerSaving::restore (engine);
    link = std::make_unique<LinkSync> (project);
    link->load (LinkSync::getDefaultSettingsFile());
    controllers = std::make_unique<ControllerHub> (project);

    project.onEditChanged = [this]
    {
        // Building the views touches the Edit (MIDI routing, slots): that is not a change of the user's
        const bool wasClean = ! project.getEdit().hasChangedSinceSaved();
        link->editChanged();
        controllers->editChanged();
        buildViews();
        if (wasClean)
            project.getEdit().resetChangedStatus();
    };
    project.onEditAboutToChange = [this]
    {
        releaseViews();
        link->editAboutToChange();
        controllers->editAboutToChange();
        if (assistant != nullptr)
            assistant->reset();   // another song: the conversation was about the old one
    };
    engine.getDeviceManager().addChangeListener (this);

    // Split between the arrangement (top) and the editors (bottom)
    layout.setItemLayout (0, 160, -1.0, -0.55);
    layout.setItemLayout (1, 6, 6, 6);
    layout.setItemLayout (2, 180, -1.0, -0.45);
    divider = std::make_unique<juce::StretchableLayoutResizerBar> (&layout, 1, false);
    addAndMakeVisible (*divider);

    browserVisible = engine.getPropertyStorage().getAppPrefsFolder().getChildFile ("browser-hidden.txt").loadFileAsString().trim() != "1";
    buildViews();
    setSize (1400, 880);

    // An isolated plugin that crashed or hung: say so once (the Imp keeps playing)
    pluginWatch.callback = []
    {
        auto reports = PluginSandbox::takeReports();
        if (reports.isEmpty() || juce::SystemStats::getEnvironmentVariable ("IMP_UI_SELFTEST", {}).isNotEmpty())
            return;
        juce::String text;
        for (auto& r : reports)
            text << r.plugin << (r.track.isNotEmpty() ? " (faixa "_t + r.track + ")" : juce::String()) << ": " << r.problem << "\n";
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
            reports.size() == 1 ? "Um plugin travou"_t : "Plugins travaram"_t,
            text + "\n" + "Ele rodava isolado, então só ele parou. O cartão do plugin (aba Instrumento e efeitos) tem o botão Recarregar."_t);
    };
    pluginWatch.startTimer (500);

    // Crash recovery: a copy every minute while unsaved; offer copies left by a session that crashed
    autosaveTimer.callback = [this] { project.writeRecoveryCopy(); };
    const int seconds = juce::SystemStats::getEnvironmentVariable ("IMP_AUTOSAVE_SECONDS", "60").getIntValue();
    autosaveTimer.startTimer (std::max (1, seconds) * 1000);
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)]
    {
        if (safe == nullptr || juce::SystemStats::getEnvironmentVariable ("IMP_UI_SELFTEST", {}).isNotEmpty()) return;
        if (auto& crashed = PluginGuard::crashedAtStartup(); ! crashed.isEmpty())
        {
            juce::StringArray names;
            for (auto& e : crashed) names.add (e.name);
            crashed.clear();
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Plugin desligado"_t,
                (names.size() == 1 ? "O plugin "_t + names[0] + " fez o Imp fechar enquanto carregava e foi desligado."_t
                                   : "Os plugins "_t + names.joinIntoString (", ") + " fizeram o Imp fechar enquanto carregavam e foram desligados."_t)
                + "\n\n" + "O resto do projeto abre normalmente. Para tentar de novo: Plugins > Plugins desligados."_t);
        }
        // After a crash: the song first (recovery), then the report
        auto afterRecovery = [safe] { if (safe != nullptr) safe->offerCrashReport(); };
        if (! safe->offerRecovery (afterRecovery))
        {
            if (! safe->project.hasFile() && safe->shouldShowWelcomeOnStartup())
                safe->showWelcome();
            afterRecovery();
        }
        if (juce::SystemStats::getEnvironmentVariable ("IMP_NO_UPDATE_CHECK", {}).isEmpty() && Updater::loadSettings().checkOnStart)
            safe->checkForUpdates (false);
    });
}

bool MainComponent::offerRecovery (std::function<void()> then)
{
    auto copies = Project::findRecoveryCopies();
    copies.removeIf ([this] (const Project::RecoveryCopy& c) { return c.copy == project.getRecoveryFile(); });
    if (copies.isEmpty())
        return false;

    auto rc = copies.getFirst();
    auto when = rc.time.formatted ("%d/%m %H:%M");
    auto text = "O Imp não fechou direito da última vez.\n\nHá alterações não salvas de \""_t
                + rc.name + "\" (de "_t + when + ").\nQuer recuperá-las?"_t;
    if (copies.size() > 1)
        text << "\n\n(Há mais "_t << (copies.size() - 1) << " cópia(s); elas aparecem na próxima vez.)"_t;

    text << "\n\n" << "Se um plugin fez o Imp fechar, recupere sem plugins de terceiros e ligue-os depois em Plugins."_t;
    auto w = std::make_shared<juce::AlertWindow> ("Recuperar trabalho"_t, text, juce::MessageBoxIconType::WarningIcon, this);
    w->addButton ("Recuperar"_t, 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Recuperar sem plugins"_t, 2);
    w->addButton ("Descartar"_t, 3);
    w->addButton ("Depois"_t, 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, rc, w, then] (int r)
    {
        struct Then { std::function<void()> f; ~Then() { if (f) juce::MessageManager::callAsync (f); } } after { then };
        // Buttons: 1 Recuperar, 2 sem plugins, 3 Descartar, 0 Depois
        if (r == 1 || r == 2)
        {
            auto open = [this, rc, safeMode = r == 2]
            {
                if (safeMode) PluginGuard::setSafeMode (true);
                auto result = project.recover (rc);
                if (result.failed())
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Imp", result.getErrorMessage());
                else if (safeMode)
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Modo seguro"_t,
                        "Projeto recuperado sem carregar plugins VST3/AU (eles continuam no projeto, desligados). "
                        "Salve o projeto e use Plugins > Ligar os plugins de terceiros."_t);
            };
            confirmDiscardChanges (open);
        }
        else if (r == 3)
        {
            rc.copy.deleteFile();
        }
    }));
    return true;
}

//==============================================================================
static juce::String appVersion()
{
    auto* app = juce::JUCEApplication::getInstance();
    return app != nullptr ? app->getApplicationVersion() : juce::String (ProjectInfo::versionString);
}

void MainComponent::showUpdateWindow()
{
    if (updateWindow == nullptr)
    {
        updateWindow = std::make_unique<UpdateWindow> (appVersion());
        auto& v = updateWindow->getView();
        v.onClose = [this] { if (updateWindow != nullptr) updateWindow->setVisible (false); };
        v.onRestart = [this] (const juce::File& app) { restartForUpdate (app); };
        updateWindow->centreAroundComponent (this, updateWindow->getWidth(), updateWindow->getHeight());
    }
    updateWindow->setVisible (true);
    updateWindow->toFront (true);
}

void MainComponent::checkForUpdates (bool manual)
{
    const auto version = appVersion();
    if (manual)
    {
        showUpdateWindow();
        if (updateWindow->getView().isBusy())
            return;
        updateWindow->getView().showChecking();
    }
    else if (updateWindow != nullptr && updateWindow->isVisible())
    {
        return;
    }
    updateCheck = std::make_unique<UpdateCheck> (version, [this, manual, version] (juce::Result r, const Updater::Release& release)
    {
        updateCheck.reset();
        if (! manual)
        {
            // At start-up: only a newer version, once a day, and never in the way of an error
            auto settings = Updater::loadSettings();
            if (r.failed() || ! Updater::shouldOfferAtStart (release, version, settings))
                return;
            settings.lastOffered = release.version;
            settings.lastOfferedAt = juce::Time::getCurrentTime();
            Updater::saveSettings (settings);
            showUpdateWindow();
        }
        else if (updateWindow == nullptr || ! updateWindow->isVisible())
        {
            return;   // closed while asking
        }
        auto& v = updateWindow->getView();
        if (r.failed())
            v.showError (r.getErrorMessage());
        else if (Updater::compareVersions (release.version, version) > 0)
            v.showRelease (release);
        else
            v.showUpToDate (release);
    });
}

void MainComponent::restartForUpdate (const juce::File& app)
{
    confirmDiscardChanges ([this, app]
    {
        auto song = project.hasFile() ? project.getFile() : juce::File();
        if (! Updater::relaunch (app, song))
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Imp",
                "A versão nova está instalada, mas não deu para abri-la daqui. Feche o Imp e abra de novo."_t);
            return;
        }
        juce::JUCEApplication::quit();
    });
}

void MainComponent::offerCrashReport()
{
    auto reports = CrashReports::pending();
    if (reports.isEmpty())
        return;
    // Only the last crash is shown; the older ones go with it to "vistos"
    for (int i = 0; i < reports.size() - 1; ++i)
        CrashReports::markSeen (reports[i]);
    const auto text = reports.getLast().loadFileAsString();
    const auto file = CrashReports::markSeen (reports.getLast());
    if (! CrashReports::shouldShow() || file == juce::File())
        return;
    auto w = std::make_shared<juce::AlertWindow> ("O Imp fechou de repente"_t,
        "Da última vez o Imp fechou sem querer e guardou um relatório no seu computador. Ele diz onde isso aconteceu "
        "no código: a versão, o sistema e a pilha, sem suas músicas nem seus arquivos.\n\n"
        "Nada foi enviado. Se quiser ajudar a corrigir, mande o arquivo para quem cuida do Imp, por onde preferir."_t,
        juce::MessageBoxIconType::WarningIcon, this);
    auto where = std::make_shared<juce::Label> (juce::String(), "Arquivo:"_t + " " + file.getFullPathName());
    where->setFont (juce::FontOptions (13.0f));
    where->setMinimumHorizontalScale (1.0f);   // long paths wrap instead of shrinking
    where->setSize (560, 40);
    auto editor = std::make_shared<juce::TextEditor>();
    editor->setMultiLine (true, false);
    editor->setReadOnly (true);
    editor->setScrollbarsShown (true);
    editor->setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 12.0f, juce::Font::plain));
    editor->setText (text, false);
    editor->setSize (560, 200);
    auto dontShow = std::make_shared<juce::ToggleButton> ("Não mostrar de novo"_t);
    dontShow->setName ({});   // the alert would show the name as a title above it
    dontShow->setSize (560, 24);
    w->addCustomComponent (where.get());
    w->addCustomComponent (editor.get());
    w->addCustomComponent (dontShow.get());
    w->addButton ("Mostrar o arquivo"_t, 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Copiar o texto"_t, 2);
    w->addButton ("Fechar"_t, 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([w, where, editor, dontShow, file, text] (int r)
    {
        if (r == 1)
            file.revealToUser();
        else if (r == 2)
            juce::SystemClipboard::copyTextToClipboard (text);
        if (dontShow->getToggleState())
            CrashReports::setShouldShow (false);
    }));
}

//==============================================================================
static juce::File welcomePrefFile (te::Engine& engine)
{
    return engine.getPropertyStorage().getAppPrefsFolder().getChildFile ("welcome-hidden.txt");
}

bool MainComponent::shouldShowWelcomeOnStartup() const
{
    if (juce::SystemStats::getEnvironmentVariable ("IMP_NO_WELCOME", {}).isNotEmpty())
        return false;
    return welcomePrefFile (engine).loadFileAsString().trim() != "1";
}

void MainComponent::showWelcome()
{
    welcome = std::make_unique<WelcomeScreen> (getRecentFiles(), welcomePrefFile (engine).loadFileAsString().trim() != "1");
    welcome->onClose = [this] { hideWelcome(); };
    welcome->onTemplate = [this] (Templates::Kind kind, int variant)
    {
        hideWelcome();
        confirmDiscardChanges ([this, kind, variant]
        {
            juce::MouseCursor::showWaitCursor();   // the first time, the library instruments are made
            Templates::create (project, kind, variant);
            juce::MouseCursor::hideWaitCursor();
        });
    };
    welcome->onOpen = [this] { hideWelcome(); openProject(); };
    welcome->onLearn = [this] { startTutorial ("beat"); };
    welcome->onOpenRecent = [this] (const juce::File& f)
    {
        hideWelcome();
        confirmDiscardChanges ([this, f] { openProjectFile (f); });
    };
    welcome->onShowOnStartupChanged = [this] (bool show)
    {
        welcomePrefFile (engine).replaceWithText (show ? "0" : "1");
    };
    addAndMakeVisible (*welcome);
    welcome->setBounds (getLocalBounds());
    welcome->toFront (true);
    welcome->grabKeyboardFocus();
}

void MainComponent::hideWelcome()
{
    // Called from the screen's own callbacks: delete it after they return
    if (welcome == nullptr) return;
    welcome->setVisible (false);
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)]
    {
        if (safe != nullptr && safe->welcome != nullptr && ! safe->welcome->isVisible())
            safe->welcome.reset();
    });
}

MainComponent::~MainComponent()
{
    engine.getDeviceManager().removeChangeListener (this);
    project.onEditChanged = nullptr;
    project.onEditAboutToChange = nullptr;
    historyWindow = nullptr;
    manualWindow = nullptr;
    assistantWindow = nullptr;
    assistant = nullptr;
    releaseViews();
    state = nullptr;
    controllers = nullptr;
    link = nullptr;
}

void MainComponent::releaseViews()
{
    // Views keep pointers to the Edit's tracks and plugins: they go before the Edit does
    tutorial = nullptr;
    keyboard = nullptr;
    tabs = nullptr;
    browser = nullptr;
    session = nullptr;
    arrangement = nullptr;
    transport = nullptr;
    pianoRoll = nullptr;
    stepSeq = nullptr;
}

void MainComponent::buildViews()
{
    releaseViews();

    state = std::make_unique<AppState> (project);
    state->link = link.get();
    state->controllers = controllers.get();

    transport = std::make_unique<TransportBar> (*state);
    transport->onSettings = [this] { showAudioSettings(); };
    addAndMakeVisible (*transport);

    arrangement = std::make_unique<ArrangementView> (*state);
    arrangement->onAddTrackRequested = [this] { addTrackMenu(); };
    addAndMakeVisible (*arrangement);

    browser = std::make_unique<BrowserPanel> (*state);
    browser->onFileChosen = [this] (const juce::File& f) { addFileFromBrowser (f); };
    addChildComponent (*browser);
    browser->setVisible (browserVisible);

    session = std::make_unique<SessionView> (*state);
    addChildComponent (*session);
    state->onViewChanged = [this] { updateMainView(); menuItemsChanged(); };

    tabs = std::make_unique<juce::TabbedComponent> (juce::TabbedButtonBar::TabsAtTop);
    tabs->setTabBarDepth (30);
    tabs->setOutline (0);
    auto pr = new PianoRoll (*state);
    auto ss = new StepSequencerView (*state);
    pianoRoll = pr;
    stepSeq = ss;
    tabs->addTab ("Piano roll", Colours::panel, pr, true);
    tabs->addTab ("Step sequencer", Colours::panel, ss, true);
    tabs->addTab ("Áudio"_t, Colours::panel, new AudioClipEditor (*state), true);
    tabs->addTab ("Mixer", Colours::panel, new MixerView (*state), true);
    tabs->addTab ("Instrumento e efeitos"_t, Colours::panel, new DeviceChainView (*state), true);
    tabs->addTab ("Afinação"_t, Colours::panel, new PitchEditorView (*state), true);
    tabs->addTab ("Master", Colours::panel, new MasterView (*state), true);
    tabs->addTab ("Partitura"_t, Colours::panel, new NotationView (*state), true);
    addAndMakeVisible (*tabs);

    auto* kbState = &fallbackKeyboardState;
    if (auto dev = project.getOnScreenKeyboardDevice())
        kbState = &dev->keyboardState;
    keyboard = std::make_unique<juce::MidiKeyboardComponent> (*kbState, juce::MidiKeyboardComponent::horizontalKeyboard);
    keyboard->setAvailableRange (24, 108);
    keyboard->setLowestVisibleKey (48);
    keyboard->setKeyWidth (22.0f);
    keyboard->setOctaveForMiddleC (4);
    addAndMakeVisible (*keyboard);

    state->onClipOpened = [this] (te::Clip* c)
    {
        state->selectClip (c);
        if (dynamic_cast<te::MidiClip*> (c) != nullptr)
        {
            if (tabs->getCurrentTabIndex() != scoreTab) tabs->setCurrentTabIndex (pianoRollTab);   // the score edits it too
        }
        else if (dynamic_cast<te::StepClip*> (c) != nullptr)      tabs->setCurrentTabIndex (stepSeqTab);
        else if (dynamic_cast<te::WaveAudioClip*> (c) != nullptr) tabs->setCurrentTabIndex (audioTab);
    };
    state->onPitchEditorOpened = [this] (te::Clip* c)
    {
        state->selectClip (c);
        tabs->setCurrentTabIndex (pitchTab);
    };
    state->runCommand = [this] (const juce::String& id) { return runCommand (id); };
    state->onScoreOpened = [this] (te::Clip* c)
    {
        state->selectClip (c);
        tabs->setCurrentTabIndex (scoreTab);
    };
    state->onClipSelected = [this] (te::Clip* c)
    {
        const int tab = tabs->getCurrentTabIndex();
        if (tab == pitchTab && dynamic_cast<te::WaveAudioClip*> (c) != nullptr) return;   // keep tuning the newly selected clip
        if (tab != pianoRollTab && tab != stepSeqTab && tab != audioTab) return;
        if (dynamic_cast<te::MidiClip*> (c) != nullptr)           tabs->setCurrentTabIndex (pianoRollTab);
        else if (dynamic_cast<te::StepClip*> (c) != nullptr)      tabs->setCurrentTabIndex (stepSeqTab);
        else if (dynamic_cast<te::WaveAudioClip*> (c) != nullptr) tabs->setCurrentTabIndex (audioTab);
    };

    // Start with the first track selected so the keyboard plays something
    for (auto t : project.getTracks())
        if (getTrackKind (*t) == TrackKind::instrument) { state->selectTrack (t); break; }

    if (auto clip = project.getTracks().isEmpty() ? nullptr : project.getTracks().getLast()->getClips().getFirst())
        if (dynamic_cast<te::MidiClip*> (clip) != nullptr)
            state->selectClip (clip);

    if (auto w = findParentComponentOfClass<juce::DocumentWindow>())
        w->setName ("Imp - " + project.getName());

    menuItemsChanged();
    resized();
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // MIDI devices plugged in or out: make sure they all reach the selected track
    juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<MainComponent> (this)]
    {
        if (sp != nullptr) sp->project.refreshMidiInputs();
    });
}

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);
}

void MainComponent::resized()
{
    if (welcome != nullptr) welcome->setBounds (getLocalBounds());
    if (tutorial != nullptr) tutorial->setBounds (getLocalBounds());
    if (transport == nullptr) return;
    auto r = getLocalBounds();
    transport->setBounds (r.removeFromTop (60));
    keyboard->setBounds (r.removeFromBottom (64));
    // Fill the width with the playable range (C1..C8 = 50 white keys)
    keyboard->setKeyWidth (std::max (14.0f, keyboard->getWidth() / 50.0f));

    if (browserVisible)
        browser->setBounds (r.removeFromLeft (230));

    juce::Component* mainView = state->isSessionShowing() ? (juce::Component*) session.get() : arrangement.get();
    juce::Component* comps[] = { mainView, divider.get(), tabs.get() };
    layout.layOutComponents (comps, 3, r.getX(), r.getY(), r.getWidth(), r.getHeight(), true, true);
}

void MainComponent::updateMainView()
{
    const bool showSession = state->isSessionShowing();
    session->setVisible (showSession);
    arrangement->setVisible (! showSession);
    resized();
}

//==============================================================================
void MainComponent::toggleBrowser()
{
    browserVisible = ! browserVisible;
    browser->setVisible (browserVisible);
    engine.getPropertyStorage().getAppPrefsFolder().getChildFile ("browser-hidden.txt").replaceWithText (browserVisible ? "0" : "1");
    resized();
    menuItemsChanged();
}

void MainComponent::addFileFromBrowser (const juce::File& f)
{
    if (f.hasFileExtension ("musicxml;mxl"))
    {
        NotationView::importScore (*state, f);
        return;
    }
    project.getUndoManager().beginNewTransaction();
    const bool midi = BrowserPanel::isMidiFile (f);
    auto track = state->getSelectedTrack();

    // An audio file on a sampler track becomes its sound
    if (! midi && track != nullptr)
        if (auto sampler = Project::getSampler (*track))
        {
            sampler->loadSound (f, sampler->rootNote.get());
            return;
        }

    if (track == nullptr || isMidiTrack (*track) != midi)
        track = midi ? project.addInstrumentTrack (f.getFileNameWithoutExtension())
                     : project.addAudioTrack (f.getFileNameWithoutExtension());
    if (track == nullptr)
        return;

    te::Clip* clip = nullptr;
    if (state->isSessionShowing())
    {
        Session::ensureSlots (project.getEdit());
        int scene = 0;
        while (Session::getClip (*track, scene) != nullptr) ++scene;
        clip = Session::importFileToSlot (project, *track, scene, f);
    }
    else
    {
        auto& ts = project.getEdit().tempoSequence;
        auto pos = project.getTransport().getPosition();
        clip = midi ? (te::Clip*) project.importMidi (*track, f, project.snapBeat (ts.toBeats (pos), 4.0))
                    : (te::Clip*) project.importAudio (*track, f, pos);
    }

    if (clip != nullptr)
        state->selectClip (clip);
}

void MainComponent::duplicateSelection()
{
    auto selected = state->getSelectedClips();
    if (selected.isEmpty()) return;
    project.getUndoManager().beginNewTransaction();

    auto c = selected.getFirst();
    if (c->getClipSlot() != nullptr)
    {
        if (auto d = Session::copyClipToFirstFreeSlot (*c)) state->selectClip (d);
        return;
    }
    auto copies = ClipOps::duplicate (selected, project.getEdit(), project.getTracks());
    state->setSelectedClips (copies);
}

void MainComponent::copySelection (bool cut)
{
    auto clips = ClipOps::arrangementOnly (state->getSelectedClips());
    if (clips.isEmpty()) return;
    clipClipboard = ClipOps::copy (clips, project.getTracks());
    state->hasClipboard = ! clipClipboard.isEmpty();
    if (cut)
    {
        project.getUndoManager().beginNewTransaction();
        state->selectClip (nullptr);
        ClipOps::remove (clips);
    }
}

void MainComponent::pasteClips()
{
    if (clipClipboard.isEmpty()) return;
    auto tracks = project.getTracks();
    const int first = ClipOps::choosePasteTrack (clipClipboard, tracks, tracks.indexOf (state->getSelectedTrack()));
    auto& edit = project.getEdit();
    const double beat = edit.tempoSequence.toBeats (project.getTransport().getPosition()).inBeats();

    project.getUndoManager().beginNewTransaction();
    auto added = ClipOps::paste (clipClipboard, edit, tracks, first, beat);
    if (added.isEmpty())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Colar"_t,
                                                "Não há faixa do tipo certo para colar estes clipes (áudio vai em faixa de áudio, MIDI em faixa de instrumento ou bateria)."_t);
        return;
    }
    state->setSelectedClips (added);
    // The playhead moves to the end of what was pasted, so pasting again continues the line
    project.getTransport().setPosition (edit.tempoSequence.toTime (te::BeatPosition::fromBeats (beat + clipClipboard.lengthBeats)));
}

void MainComponent::selectAllClips()
{
    auto clips = ClipOps::allClips (project.getTracks());
    state->setSelectedClips (clips, clips.contains (state->getSelectedClip()) ? state->getSelectedClip() : nullptr);
}

void MainComponent::bounceSelection()
{
    auto clips = ClipOps::arrangementOnly (state->getSelectedClips());
    if (clips.isEmpty()) return;
    project.getUndoManager().beginNewTransaction();
    juce::String why;
    if (auto clip = ClipOps::renderToAudio (project, clips, &why))
        state->selectClip (clip);
    else
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Renderizar em áudio"_t, why);
}

void MainComponent::splitSelection()
{
    // The selected clip, or every clip under the playhead on the selected track
    const auto at = project.getTransport().getPosition();
    juce::Array<te::Clip*> clips;
    if (auto c = state->getSelectedClip(); c != nullptr && c->getClipSlot() == nullptr)
        clips.add (c);
    else if (auto t = state->getSelectedTrack())
        for (auto c2 : t->getClips())
            if (c2->getPosition().time.contains (at))
                clips.add (c2);

    if (clips.isEmpty()) return;
    project.getUndoManager().beginNewTransaction();
    te::Clip* right = nullptr;
    for (auto c : clips)
        if (auto r = ClipEdit::split (*c, at))
            right = r;
    if (right != nullptr)
        state->selectClip (right);
}

void MainComponent::joinSelection()
{
    auto c = state->getSelectedClip();
    if (c == nullptr || c->getClipSlot() != nullptr) return;
    auto next = ClipEdit::getNextClip (*c);
    if (next == nullptr || ! ClipEdit::canJoin ({ c, next })) return;
    project.getUndoManager().beginNewTransaction();
    if (auto j = ClipEdit::join ({ c, next }, project.getAudioFolder()))
        state->selectClip (j);
}

void MainComponent::addMarkerAtPlayhead()
{
    auto& edit = project.getEdit();
    const double beat = edit.tempoSequence.toBeats (project.getTransport().getPosition()).inBeats();
    project.getUndoManager().beginNewTransaction();
    Timeline::addMarker (edit, Timeline::snapToBar (edit, beat), Timeline::suggestMarkerName (edit));
}

void MainComponent::deleteSelection()
{
    auto clips = state->getSelectedClips();
    if (clips.isEmpty()) return;
    project.getUndoManager().beginNewTransaction();
    state->selectClip (nullptr);
    ClipOps::remove (clips);
}

bool MainComponent::keyPressed (const juce::KeyPress& k)
{
    const auto mods = k.getModifiers();
    const int code = k.getKeyCode();
    auto id = shortcuts.getCommandFor (k);

    // Usual alternatives that aren't listed as their own shortcut
    if (id.isEmpty() && code == juce::KeyPress::backspaceKey && ! mods.isAnyModifierKeyDown()) id = "delete";
    if (id.isEmpty() && mods.isCommandDown() && ! mods.isShiftDown() && (code == 'Y' || code == 'y')) id = "redo";

    return id.isNotEmpty() && runCommand (id);
}

bool MainComponent::runCommand (const juce::String& id)
{
    auto& t = project.getTransport();
    auto& edit = project.getEdit();
    auto jumpToMarker = [&] (bool next)
    {
        const double now = edit.tempoSequence.toBeats (t.getPosition()).inBeats();
        const double target = next ? Timeline::getNextMarkerBeat (edit, now)
                                   : Timeline::getPreviousMarkerBeat (edit, now - (t.isPlaying() ? 0.5 : 0.0));
        if (target >= 0.0) t.setPosition (edit.tempoSequence.toTime (te::BeatPosition::fromBeats (target)));
        else if (! next)   t.setPosition (te::TimePosition());
    };

    if (id == "play")
    {
        if (t.isPlaying()) { link->setPlaying (false); Session::stopAll (edit); }
        else               link->setPlaying (true);
    }
    else if (id == "toStart")    t.setPosition (te::TimePosition());
    else if (id == "record")     { if (t.isRecording()) t.stop (false, false); else t.record (false, true); }
    else if (id == "loop")       project.setLooping (! project.isLooping());
    else if (id == "punch")      project.setPunchInOut (! project.isPunchInOut());
    else if (id == "metronome")  project.setMetronome (! project.isMetronomeOn());
    else if (id == "addMarker")  addMarkerAtPlayhead();
    else if (id == "prevMarker") jumpToMarker (false);
    else if (id == "nextMarker") jumpToMarker (true);
    else if (id == "undo")       project.getUndoManager().undo();
    else if (id == "redo")       project.getUndoManager().redo();
    else if (id == "history")    showUndoHistory();
    else if (id == "manual")     showManual();
    else if (id == "assistant")  showAssistant();
    else if (id == "duplicate")  duplicateSelection();
    else if (id == "copy")       copySelection (false);
    else if (id == "cut")        copySelection (true);
    else if (id == "paste")      pasteClips();
    else if (id == "selectAll")  selectAllClips();
    else if (id == "bounce")     bounceSelection();
    else if (id == "zoomFit")    { if (arrangement != nullptr) arrangement->zoomToFit(); }
    else if (id == "split")      splitSelection();
    else if (id == "join")       joinSelection();
    else if (id == "delete")     deleteSelection();
    else if (id == "new")        newProject();
    else if (id == "open")       openProject();
    else if (id == "save")       saveProject();
    else if (id == "saveAs")     saveProjectAs();
    else if (id == "export")     exportAudio (false);
    else if (id == "addTrack")   addTrackMenu();
    else if (id == "browser")    toggleBrowser();
    else if (id == "session")    state->showSession (! state->isSessionShowing());
    else if (id.startsWith ("tab"))
    {
        const juce::StringArray tabIds { "tabPiano", "tabSteps", "tabAudio", "tabMixer", "tabDevices", "tabPitch", "tabMaster", "tabScore" };
        if (auto i = tabIds.indexOf (id); i >= 0) tabs->setCurrentTabIndex (i);
    }
    else return false;
    return true;
}

void MainComponent::showUndoHistory()
{
    if (historyWindow == nullptr)
    {
        historyWindow = std::make_unique<UndoHistoryWindow> (project);
        if (auto* top = getTopLevelComponent())
        {
            // Beside the main window's right edge, inside the screen
            auto area = top->getScreenBounds();
            auto bounds = historyWindow->getBounds().withPosition (area.getRight() - historyWindow->getWidth() - 24, area.getY() + 90);
            if (auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (area))
                bounds = bounds.constrainedWithin (display->userArea);
            historyWindow->setBounds (bounds);
        }
    }
    historyWindow->getPanel().refresh();
    historyWindow->setVisible (true);
    historyWindow->toFront (true);
}

void MainComponent::showShortcutEditor()
{
    juce::DialogWindow::LaunchOptions o;
    o.dialogTitle = "Atalhos do teclado"_t;
    o.dialogBackgroundColour = Colours::panel;
    o.content.setOwned (new ShortcutEditor (shortcuts));
    o.useNativeTitleBar = true;
    o.resizable = true;
    o.launchAsync();
}

//==============================================================================
juce::StringArray MainComponent::getMenuBarNames()
{
    return { "Arquivo"_t, "Editar"_t, "Exibir"_t, "Faixa"_t, "Plugins", "Ajuda"_t };
}

juce::PopupMenu MainComponent::getMenuForIndex (int index, const juce::String&)
{
    juce::PopupMenu m;
    const auto cmd = juce::ModifierKeys::commandModifier;
    auto item = [&m] (const juce::String& text, const juce::String& shortcut, std::function<void()> fn, bool enabled = true)
    {
        juce::PopupMenu::Item i (text);
        i.setAction (std::move (fn));
        i.setEnabled (enabled);
        if (shortcut.isNotEmpty()) i.shortcutKeyDescription = shortcut;
        m.addItem (i);
    };
    juce::ignoreUnused (cmd);

    if (index == 0)
    {
        item ("Novo projeto"_t, shortcuts.describe ("new"), [this] { newProject(); });
        item ("Abrir..."_t, shortcuts.describe ("open"), [this] { openProject(); });

        juce::PopupMenu recent;
        for (auto& f : getRecentFiles())
            recent.addItem (juce::File (f).getFileNameWithoutExtension(), [this, f] { confirmDiscardChanges ([this, f] { openProjectFile (juce::File (f)); }); });
        if (recent.getNumItems() > 0)
            m.addSubMenu ("Abrir recente"_t, recent);

        m.addSeparator();
        item ("Salvar"_t, shortcuts.describe ("save"), [this] { saveProject(); });
        item ("Salvar como..."_t, shortcuts.describe ("saveAs"), [this] { saveProjectAs(); });
        item ("Salvar com todos os sons..."_t, {}, [this] { collectAndSave(); });
        m.addSeparator();
        item ("Exportar (áudio, stems ou MIDI)..."_t, shortcuts.describe ("export"), [this] { exportAudio (false); });
        item ("Exportar só o trecho do loop..."_t, {}, [this] { exportAudio (true); });
        item ("Exportar master Dolby Atmos (ADM BWF)..."_t, {}, [this] { exportAtmos(); }, Surround::isOn (project.getEdit()));
        item ("Importar áudio ou MIDI..."_t, {}, [this] { importAudio(); });
        item ("Importar partitura (MusicXML)..."_t, {}, [this] { NotationView::chooseScoreToImport (*state, chooser); });
        m.addSeparator();
        item ("Configurações de áudio e MIDI..."_t, {}, [this] { showAudioSettings(); });
        {
            // Named in both languages, so whoever can't read the current one still finds it
            juce::PopupMenu languages;
            const auto preferred = Language::getPreferred();
            for (auto& code : Language::getAvailable())
                languages.addItem (Language::getDisplayName (code), true, code == preferred, [code]
                {
                    if (code == Language::getPreferred())
                        return;
                    Language::setPreferred (code);
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, juce::String::fromUTF8 ("Idioma / Language"),
                        juce::String::fromUTF8 ("O Imp vai abrir em ") + Language::getDisplayName (code)
                        + juce::String::fromUTF8 (" da próxima vez.\nThe Imp will open in ") + Language::getDisplayName (code) + " next time.");
                });
            m.addSubMenu (juce::String::fromUTF8 ("Idioma / Language"), languages);
        }
        {
            juce::PopupMenu::Item eco ("Modo econômico (buffer maior, menos CPU)"_t);
            eco.setTicked (PowerSaving::isOn());
            eco.setAction ([this] { setPowerSaving (engine, ! PowerSaving::isOn()); });
            m.addItem (eco);
        }
       #if ! JUCE_MAC
        m.addSeparator();
        item ("Sair"_t, {}, [] { juce::JUCEApplication::getInstance()->systemRequestedQuit(); });
       #endif
    }
    else if (index == 1)
    {
        auto& um = project.getUndoManager();
        item ("Desfazer"_t, shortcuts.describe ("undo"), [&um] { um.undo(); }, um.canUndo());
        item ("Refazer"_t, shortcuts.describe ("redo"), [&um] { um.redo(); }, um.canRedo());
        item ("Histórico de ações..."_t, shortcuts.describe ("history"), [this] { showUndoHistory(); });
        m.addSeparator();
        const bool hasClip = state->getSelectedClip() != nullptr;
        const int n = state->getSelectedClips().size();
        const auto clipsLabel = [n] (const juce::String& one, const juce::String& many)
        {
            return n > 1 ? many.replace ("%", juce::String (n)) : one;
        };
        item (clipsLabel ("Copiar clipe"_t, "Copiar % clipes"_t), shortcuts.describe ("copy"), [this] { copySelection (false); }, hasClip);
        item (clipsLabel ("Recortar clipe"_t, "Recortar % clipes"_t), shortcuts.describe ("cut"), [this] { copySelection (true); }, hasClip);
        item ("Colar na agulha"_t, shortcuts.describe ("paste"), [this] { pasteClips(); }, ! clipClipboard.isEmpty());
        item ("Selecionar todos os clipes"_t, shortcuts.describe ("selectAll"), [this] { selectAllClips(); });
        item (clipsLabel ("Duplicar clipe"_t, "Duplicar % clipes"_t), shortcuts.describe ("duplicate"), [this] { duplicateSelection(); }, hasClip);
        item ("Dividir na agulha"_t, shortcuts.describe ("split"), [this] { splitSelection(); }, hasClip || state->getSelectedTrack() != nullptr);
        item ("Juntar com o próximo clipe"_t, shortcuts.describe ("join"), [this] { joinSelection(); }, hasClip);
        item (clipsLabel ("Apagar clipe"_t, "Apagar % clipes"_t), shortcuts.describe ("delete"), [this] { deleteSelection(); }, hasClip);
        item ("Renderizar em áudio (nova faixa)"_t, shortcuts.describe ("bounce"), [this] { bounceSelection(); }, hasClip);
        m.addSeparator();
        item ("Adicionar marcador de seção na agulha"_t, shortcuts.describe ("addMarker"), [this] { addMarkerAtPlayhead(); });
        auto& t = project.getTransport();
        item ("Ir para o marcador anterior"_t, shortcuts.describe ("prevMarker"), [this, &t]
        {
            auto& edit = project.getEdit();
            const double b = Timeline::getPreviousMarkerBeat (edit, edit.tempoSequence.toBeats (t.getPosition()).inBeats());
            t.setPosition (b >= 0.0 ? edit.tempoSequence.toTime (te::BeatPosition::fromBeats (b)) : te::TimePosition());
        });
        item ("Ir para o próximo marcador"_t, shortcuts.describe ("nextMarker"), [this, &t]
        {
            auto& edit = project.getEdit();
            const double b = Timeline::getNextMarkerBeat (edit, edit.tempoSequence.toBeats (t.getPosition()).inBeats());
            if (b >= 0.0) t.setPosition (edit.tempoSequence.toTime (te::BeatPosition::fromBeats (b)));
        });
        m.addItem ("Dica: clique com o botão direito na faixa de cima da régua para mudar andamento e fórmula de compasso"_t, false, false, nullptr);
    }
    else if (index == 2)
    {
        const bool sessionShowing = state->isSessionShowing();
        juce::PopupMenu::Item a ("Arranjo (linha do tempo)"_t);
        a.setTicked (! sessionShowing); a.shortcutKeyDescription = shortcuts.describe ("session");
        a.setAction ([this] { state->showSession (false); });
        m.addItem (a);
        juce::PopupMenu::Item sv ("Session View (clipes e cenas)"_t);
        sv.setTicked (sessionShowing); sv.shortcutKeyDescription = shortcuts.describe ("session");
        sv.setAction ([this] { state->showSession (true); });
        m.addItem (sv);
        m.addSeparator();
        juce::PopupMenu::Item b ("Navegador de sons"_t);
        b.setTicked (browserVisible); b.shortcutKeyDescription = shortcuts.describe ("browser");
        b.setAction ([this] { toggleBrowser(); });
        m.addItem (b);
        item ("Zoom para caber (seleção ou música inteira)"_t, shortcuts.describe ("zoomFit"), [this] { runCommand ("zoomFit"); }, ! state->isSessionShowing());
        m.addSeparator();
        item ("Voltar ao arranjo (parar clipes da sessão)"_t, {}, [this] { Session::backToArrangement (project.getEdit()); },
              Session::isAnyTrackInSession (project.getEdit()));
    }
    else if (index == 3)
    {
        item ("Nova faixa de instrumento"_t, {}, [this] { project.getUndoManager().beginNewTransaction(); state->selectTrack (project.addInstrumentTrack()); });
        item ("Nova faixa de bateria"_t, {}, [this] { project.getUndoManager().beginNewTransaction(); state->selectTrack (project.addDrumTrack()); });
        item ("Nova faixa de sampler (um som no teclado)"_t, {}, [this] { project.getUndoManager().beginNewTransaction(); state->selectTrack (project.addSamplerTrack()); if (tabs != nullptr) tabs->setCurrentTabIndex (4); });
        item ("Nova faixa de baixo 808"_t, {}, [this] { project.getUndoManager().beginNewTransaction(); state->selectTrack (project.add808Track()); });
        m.addSubMenu ("Nova faixa com instrumento do Imp"_t, libraryInstrumentsMenu());
        item ("Nova faixa de áudio"_t, {}, [this] { project.getUndoManager().beginNewTransaction(); state->selectTrack (project.addAudioTrack()); });
        item ("Nova faixa de retorno (reverb)"_t, {}, [this] { project.getUndoManager().beginNewTransaction(); project.addReturnTrack (imp::ImpReverbPlugin::xmlTypeName, "Reverb"); });
        item ("Nova faixa de retorno (delay)"_t, {}, [this] { project.getUndoManager().beginNewTransaction(); project.addReturnTrack (te::DelayPlugin::xmlTypeName, "Delay"); });
        m.addSeparator();
        auto sel = state->getSelectedTrack();
        item ("Apagar faixa selecionada"_t, {}, [this]
        {
            if (auto t = state->getSelectedTrack()) { state->clearSelection(); project.deleteTrack (*t); }
        }, sel != nullptr);
    }
    else if (index == 4)
    {
        item ("Procurar plugins VST3/AU..."_t, {}, [this] { showPluginScanner(); });
        if (PluginGuard::isSafeMode())
            item ("Ligar os plugins de terceiros (sair do modo seguro)"_t, {}, [this]
            {
                PluginGuard::setSafeMode (false);
                for (auto p : te::getAllPlugins (project.getEdit(), true))
                {
                    if (auto ext = dynamic_cast<te::ExternalPlugin*> (p))
                        ext->forceFullReinitialise();
                    else if (auto s = dynamic_cast<SandboxedPlugin*> (p); s != nullptr && s->getStatus() == SandboxedPlugin::Status::off)
                        s->restart();
                }
            });
        m.addItem ("Rodar plugins novos isolados (se um travar, o Imp continua)"_t, true, PluginSandbox::isEnabled(),
                   [] { PluginSandbox::setEnabled (! PluginSandbox::isEnabled()); });
        {
            auto stopped = PluginSandbox::getStopped (project.getEdit());
            if (! stopped.isEmpty())
                item ("Recarregar plugins que travaram ("_t + juce::String (stopped.size()) + ")", {}, [this]
                {
                    for (auto s : PluginSandbox::getStopped (project.getEdit()))
                        s->restart();
                });
            int inside = 0, isolated = 0;
            for (auto p : te::getAllPlugins (project.getEdit(), false))
                if (p->getOwnerList() != nullptr)
                    (PluginSandbox::isIsolated (*p) ? isolated : inside) += PluginSandbox::isThirdParty (*p) ? 1 : 0;
            auto moveAll = [this] (bool isolate)
            {
                project.getUndoManager().beginNewTransaction();
                for (auto p : te::getAllPlugins (project.getEdit(), false))
                    if (PluginSandbox::isThirdParty (*p) && PluginSandbox::isIsolated (*p) != isolate && p->getOwnerList() != nullptr)
                        PluginSandbox::setIsolated (*p, isolate);
            };
            if (inside > 0)
                item ("Isolar os plugins deste projeto ("_t + juce::String (inside) + ")", {}, [moveAll] { moveAll (true); });
            if (isolated > 0)
                item ("Trazer os plugins isolados para dentro do Imp ("_t + juce::String (isolated) + ")", {}, [moveAll] { moveAll (false); });
        }
        juce::PopupMenu blocked;
        for (auto& e : PluginGuard::getBlocked())
            blocked.addItem ("Ligar de novo: "_t + e.name, [this, id = e.id]
            {
                PluginGuard::unblock (id);
                for (auto p : te::getAllPlugins (project.getEdit(), true))
                    if (auto ext = dynamic_cast<te::ExternalPlugin*> (p); ext != nullptr && ext->getIdentifierString() == id)
                        ext->forceFullReinitialise();
            });
        if (blocked.getNumItems() > 0)
            m.addSubMenu ("Plugins desligados (fizeram o Imp fechar)"_t, blocked);
        m.addSeparator();
        m.addItem ("Para usar: aba \"Instrumento e efeitos\" > + Efeito"_t, false, false, nullptr);
    }
    else if (index == 5)
    {
        item ("Manual"_t, shortcuts.describe ("manual"), [this] { showManual(); });
        item ("Assistente de produção (IA)..."_t, shortcuts.describe ("assistant"), [this] { showAssistant(); });
        juce::PopupMenu tours;
        for (auto& t : getTutorials())
            tours.addItem (t.title, [this, id = t.id] { startTutorial (id); });
        m.addSubMenu ("Tutoriais"_t, tours);
        m.addSeparator();
        item ("Tela de boas-vindas"_t, {}, [this] { showWelcome(); });
        item ("Atalhos do teclado (mudar)..."_t, {}, [this] { showShortcutEditor(); });
        item ("Dicas de uso"_t, {}, []
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Dicas"_t,
                "Linha do tempo: clique duplo numa faixa cria um clipe; arraste para mover, a borda direita para mudar o tamanho; Alt desliga o ímã.\n"
                  "Piano roll: clique cria nota, arraste move, borda direita muda a duração, clique direito ou duplo apaga.\n"
                  "Régua: clique move o cursor; arraste na faixa de cima marca o loop.\n"
                  "B: mostra/esconde o navegador de sons (clique ouve, arraste para uma faixa ou slot).\n"
                  "Tab: alterna entre o arranjo e a Session View. Na Session View, o triângulo toca o clipe, "
                  "clique duplo num slot vazio cria um clipe, arrastar move (Alt copia) e o botão da cena toca a linha inteira."_t);
        });
        item ("Procurar atualizações..."_t, {}, [this] { checkForUpdates (true); });
        m.addItem ("Mostrar o relatório depois de um travamento"_t, true, CrashReports::shouldShow(),
                   [] { CrashReports::setShouldShow (! CrashReports::shouldShow()); });
        item ("Abrir a pasta dos relatórios de travamento"_t, {}, []
        {
            auto folder = CrashReports::getFolder();
            folder.createDirectory();
            folder.startAsProcess();
        });
        item ("Sobre o Imp"_t, {}, []
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Imp",
                "Imp " + juce::JUCEApplication::getInstance()->getApplicationVersion()
                + "\nDAW de código aberto (AGPLv3).\nFeito com JUCE e Tracktion Engine."_t);
        });
    }
    return m;
}

//==============================================================================
juce::File MainComponent::getDefaultProjectFolder() const
{
    auto dir = juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Imp");
    dir.createDirectory();
    return dir;
}

void MainComponent::addRecentFile (const juce::File& f)
{
    auto list = getRecentFiles();
    list.removeString (f.getFullPathName());
    list.insert (0, f.getFullPathName());
    while (list.size() > 8) list.remove (list.size() - 1);
    engine.getPropertyStorage().getAppPrefsFolder().getChildFile ("recent.txt").replaceWithText (list.joinIntoString ("\n"));
}

juce::StringArray MainComponent::getRecentFiles() const
{
    juce::StringArray list;
    list.addLines (engine.getPropertyStorage().getAppPrefsFolder().getChildFile ("recent.txt").loadFileAsString());
    list.removeEmptyStrings();
    for (int i = list.size(); --i >= 0;)
        if (! juce::File (list[i]).existsAsFile()) list.remove (i);
    return list;
}

void MainComponent::confirmDiscardChanges (std::function<void()> then)
{
    if (! project.getEdit().hasChangedSinceSaved() || project.isUntouched())
        return then();

    auto opts = juce::MessageBoxOptions::makeOptionsYesNoCancel (juce::MessageBoxIconType::QuestionIcon,
        "Imp", "Salvar as alterações em \""_t + project.getName() + "\"?", "Salvar"_t, "Descartar"_t, "Cancelar"_t, this);
    juce::AlertWindow::showAsync (opts, [this, then] (int r)
    {
        if (r == 1) saveProject ([then] (bool ok) { if (ok) then(); });
        else if (r == 2) then();
    });
}

void MainComponent::newProject()
{
    showWelcome();
}

void MainComponent::openProject()
{
    confirmDiscardChanges ([this]
    {
        chooser = std::make_shared<juce::FileChooser> ("Abrir projeto"_t, getDefaultProjectFolder(), juce::String ("*") + Project::fileExtension + ";*.zip");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f.existsAsFile()) openProjectFile (f);
        });
    });
}

void MainComponent::openProjectFile (const juce::File& chosen)
{
    // A .zip from the Imp LITE (the project and its sounds): unpacked beside it, then opened
    auto f = chosen;
    if (chosen.hasFileExtension ("zip"))
    {
        auto unpacked = ProjectFiles::unpackZip (chosen, f);
        if (unpacked.failed())
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Imp", unpacked.getErrorMessage());
            return;
        }
    }
    auto r = project.load (f);
    if (r.failed())
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Imp", r.getErrorMessage());
    else
        addRecentFile (f);
}

void MainComponent::saveProject (std::function<void (bool)> done)
{
    if (! project.hasFile())
        return saveProjectAs (done);

    auto r = project.save();
    if (r.failed())
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Imp", r.getErrorMessage());
    else
        addRecentFile (project.getFile());
    if (done) done (r.wasOk());
}

void MainComponent::saveProjectAs (std::function<void (bool)> done)
{
    chooser = std::make_shared<juce::FileChooser> ("Salvar projeto"_t, getDefaultProjectFolder().getChildFile (project.getName() + Project::fileExtension),
                                                   juce::String ("*") + Project::fileExtension);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, done] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f == juce::File()) { if (done) done (false); return; }
        auto r = project.saveAs (f);
        if (r.failed())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Imp", r.getErrorMessage());
        else
        {
            addRecentFile (project.getFile());
            if (auto w = findParentComponentOfClass<juce::DocumentWindow>())
                w->setName ("Imp - " + project.getName());
        }
        if (done) done (r.wasOk());
    });
}

void MainComponent::collectAndSave()
{
    if (! project.hasFile())
    {
        saveProjectAs ([this] (bool ok) { if (ok) collectAndSave(); });
        return;
    }

    ProjectFiles::Report report;
    auto r = ProjectFiles::collectAndSave (project, report);
    juce::String message;
    if (r.failed())
        message = r.getErrorMessage();
    else
    {
        message = report.copied == 0 ? "Todos os sons já estavam na pasta do projeto."_t
                                     : juce::String (report.copied) + (report.copied == 1 ? " som foi copiado"_t : " sons foram copiados"_t)
                                       + " para \""_t + project.getAudioFolder().getFileName() + "\"."_u;
        message << "\n\n" << "Agora dá para mover ou enviar a pasta do projeto inteira (o arquivo "_t
                << project.getFile().getFileName() << " e a pasta de áudio) e ele abre com os sons em outro computador."_t;
        if (! report.missing.isEmpty())
            message << "\n\n" << "Não encontrei: "_t << report.missing.joinIntoString (", ");
    }
    juce::AlertWindow::showMessageBoxAsync (r.failed() || ! report.missing.isEmpty() ? juce::MessageBoxIconType::WarningIcon
                                                                                     : juce::MessageBoxIconType::InfoIcon,
                                            "Salvar com todos os sons"_t, message);
}

void MainComponent::exportAudio (bool loopOnly)
{
    auto formats = Export::getAvailableFormats (project.engine);
    auto w = std::make_shared<juce::AlertWindow> ("Exportar"_t, "", juce::MessageBoxIconType::NoIcon, this);

    w->addComboBox ("what", { "Música inteira"_t, "Só o trecho do loop"_t }, "O que"_t);
    w->addComboBox ("format", {}, "Formato"_t);
    w->addComboBox ("files", { "Um arquivo com a mixagem"_t, "Uma faixa por arquivo (stems)"_t }, "Arquivos"_t);

    auto whatBox = w->getComboBoxComponent ("what");
    auto formatBox = w->getComboBoxComponent ("format");
    auto filesBox = w->getComboBoxComponent ("files");

    for (int i = 0; i < formats.size(); ++i)
        formatBox->addItem (Export::getFormatName (formats[i]), i + 1);

    whatBox->setSelectedItemIndex (loopOnly || (lastExport.loopOnly && project.isLooping()) ? 1 : 0);
    whatBox->setItemEnabled (2, ! project.getTransport().getLoopRange().isEmpty());
    formatBox->setSelectedItemIndex (juce::jmax (0, formats.indexOf (lastExport.format)));
    filesBox->setSelectedItemIndex (lastExport.stems ? 1 : 0);

    // Final level: as mixed, peak-normalised, or aimed at a streaming loudness
    juce::StringArray levels { "Como está na mixagem"_t, "Normalizar o pico em -0,3 dB"_t };
    const auto& targets = Loudness::getTargets();
    int levelIndex = lastExport.normalise ? 1 : 0;
    for (size_t i = 0; i < targets.size(); ++i)
    {
        levels.add ("Meta de loudness: "_t + targets[i].name);
        if (lastExport.loudnessTarget < 0.0f && targets[i].lufs == lastExport.loudnessTarget
             && targets[i].ceilingDb == lastExport.loudnessCeilingDb)
            levelIndex = 2 + (int) i;
    }
    w->addComboBox ("level", levels, "Volume final"_t);
    auto levelBox = w->getComboBoxComponent ("level");
    levelBox->setSelectedItemIndex (levelIndex);
    levelBox->setTooltip ("Com uma meta, o Imp mede a música e ajusta o volume do master até ela chegar no loudness "
                          "que o serviço usa. Com o limiter ligado, os picos ficam abaixo do teto."_t);

    // Surround: one channel per speaker, or folded to two
    juce::ComboBox* speakersBox = nullptr;
    if (Surround::isOn (project.getEdit()))
    {
        w->addComboBox ("speakers", Export::getSpeakersNames (project.getEdit()), "Canais"_t);
        speakersBox = w->getComboBoxComponent ("speakers");
        speakersBox->setSelectedItemIndex ((int) lastExport.speakers);
        speakersBox->setTooltip ("Um canal por caixa vai para o estúdio, o cinema ou a entrega Dolby Atmos (WAV; FLAC até 7.1). "
                                 "Estéreo e fones dobram as caixas em dois canais. Stems saem sempre com um canal por caixa."_t);
    }

    // MIDI is always one file of notes: the other options don't apply
    auto updateEnabled = [formatBox, filesBox, levelBox, speakersBox, formats]
    {
        const bool midi = formats[formatBox->getSelectedItemIndex()] == Export::Format::midi;
        filesBox->setEnabled (! midi);
        levelBox->setEnabled (! midi && filesBox->getSelectedItemIndex() == 0);
        if (speakersBox != nullptr)
            speakersBox->setEnabled (! midi && filesBox->getSelectedItemIndex() == 0);
    };
    formatBox->onChange = updateEnabled;
    filesBox->onChange = updateEnabled;
    updateEnabled();

    w->addButton ("Exportar..."_t, 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancelar"_t, 0, juce::KeyPress (juce::KeyPress::escapeKey));

    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, formats] (int r)
    {
        if (r != 1)
            return;

        Export::Settings s;
        s.loopOnly = w->getComboBoxComponent ("what")->getSelectedItemIndex() == 1;
        s.format = formats[juce::jmax (0, w->getComboBoxComponent ("format")->getSelectedItemIndex())];
        s.stems = s.format != Export::Format::midi && w->getComboBoxComponent ("files")->getSelectedItemIndex() == 1;
        if (auto box = w->getComboBoxComponent ("speakers"))
            s.speakers = (Export::Speakers) juce::jmax (0, box->getSelectedItemIndex());
        const int level = w->getComboBoxComponent ("level")->getSelectedItemIndex();
        s.normalise = level == 1;
        if (level >= 2 && ! s.stems)
        {
            const auto& target = Loudness::getTargets()[(size_t) (level - 2)];
            s.loudnessTarget = target.lufs;
            s.loudnessCeilingDb = target.ceilingDb;
        }
        lastExport = s;

        // Let the dialog close before the file chooser opens
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this), s]
        {
            if (safe != nullptr)
                safe->runExport (s);
        });
    }));
}

void MainComponent::runExport (Export::Settings s)
{
    auto dir = juce::File::getSpecialLocation (juce::File::userMusicDirectory);
    const auto ext = Export::getFileExtension (s.format);
    const auto title = s.stems ? "Exportar stems (escolha o nome da pasta)"_t : "Exportar"_t;
    const auto suggested = project.getName() + (s.stems ? " - stems"_t : ext);

    chooser = std::make_shared<juce::FileChooser> (title, dir.getChildFile (suggested), s.stems ? juce::String() : "*" + ext);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | (s.stems ? 0 : juce::FileBrowserComponent::warnAboutOverwriting),
                          [this, s, ext] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f == juce::File()) return;

        // Stems go into a folder named after what was typed
        auto dest = s.stems ? f.getParentDirectory().getChildFile (f.getFileNameWithoutExtension()) : f.withFileExtension (ext);

        juce::Array<juce::File> written;
        float lufs = -100.0f;
        auto r = Export::render (project, dest, s, &written, &lufs);
        if (r.failed())
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Imp", r.getErrorMessage());
            return;
        }

        auto message = s.stems ? juce::String (written.size()) + " arquivos exportados para a pasta "_t + dest.getFullPathName()
                               : "Exportado para "_t + dest.getFullPathName();
        if (s.loudnessTarget < 0.0f && lufs > -99.0f)
            message << "\n\nLoudness integrado: "_t << juce::String (lufs, 1).replaceCharacter ('.', ',') << " LUFS";
        auto reveal = s.stems ? (written.isEmpty() ? dest : written.getFirst()) : dest;
        auto opts = juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::InfoIcon, "Imp", message,
                                                                   "OK", "Mostrar na pasta"_t, this);
        juce::AlertWindow::showAsync (opts, [reveal] (int r2) { if (r2 == 0) reveal.revealToUser(); });
    });
}

void MainComponent::exportAtmos()
{
    if (! Surround::isOn (project.getEdit()))
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Imp",
            "O master Dolby Atmos usa a posição de cada faixa na sala. Escolha um formato surround na aba Master primeiro "
            "(de preferência Imersivo 7.1.4) e posicione as faixas no cartão Surround."_t);
        return;
    }

    auto dir = juce::File::getSpecialLocation (juce::File::userMusicDirectory);
    chooser = std::make_shared<juce::FileChooser> ("Exportar master Dolby Atmos (ADM BWF)"_t, dir.getChildFile (project.getName() + " - Atmos.wav"), "*.wav");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f == juce::File()) return;
        auto dest = f.withFileExtension (".wav");

        Atmos::Report report;
        auto r = Atmos::exportMaster (project, dest, &report);
        if (r.failed())
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Imp", r.getErrorMessage());
            return;
        }

        auto message = "Master Atmos exportado para "_t + dest.getFullPathName() + "\n\n"
                     + juce::String (report.numTracks) + (report.numTracks == 1 ? " faixa virou "_t : " faixas viraram "_t)
                     + juce::String (report.numObjects) + (report.numObjects == 1 ? " objeto"_t : " objetos"_t)
                     + " com a posição de cada uma na sala (ADM BWF, 48 kHz, 24 bits). Abra no Dolby Atmos Renderer "
                       "ou envie para uma distribuidora que aceite Atmos."_t;
        if (report.lfeLeftOut)
            message << "\n\n" << "O envio para o LFE (subwoofer) não vai para o master: objetos não levam LFE. "
                                   "O grave continua no som das faixas."_t;
        if (! report.skipped.isEmpty())
            message << "\n\n" << "Ficaram de fora (o Atmos aceita até 118 objetos): "_t << report.skipped.joinIntoString (", ");
        auto opts = juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::InfoIcon, "Imp", message,
                                                                   "OK", "Mostrar na pasta"_t, this);
        juce::AlertWindow::showAsync (opts, [dest] (int r2) { if (r2 == 0) dest.revealToUser(); });
    });
}

void MainComponent::importAudio()
{
    chooser = std::make_shared<juce::FileChooser> ("Importar áudio ou MIDI"_t, juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                   "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3;*.mid;*.midi;*.musicxml;*.mxl");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
                          [this] (const juce::FileChooser& fc)
    {
        for (auto& f : fc.getResults())
            addFileFromBrowser (f);
    });
}

juce::PopupMenu MainComponent::libraryInstrumentsMenu()
{
    juce::PopupMenu sub;
    for (auto& category : InstrumentLibrary::getCategories())
    {
        juce::PopupMenu group;
        for (auto& info : InstrumentLibrary::getInstruments())
            if (info.category == category)
                group.addItem (info.name + "  -  " + info.description, [this, id = info.id]
                {
                    // The first time, the app makes the samples (about a second for the piano)
                    juce::MouseCursor::showWaitCursor();
                    project.getUndoManager().beginNewTransaction();
                    state->selectTrack (project.addLibraryInstrumentTrack (id));
                    juce::MouseCursor::hideWaitCursor();
                });
        sub.addSubMenu (category, group);
    }
    return sub;
}

void MainComponent::addTrackMenu()
{
    juce::PopupMenu m;
    m.addItem ("Instrumento (sintetizador)"_t, [this] { project.getUndoManager().beginNewTransaction(); state->selectTrack (project.addInstrumentTrack()); });
    m.addItem ("Bateria (step sequencer)"_t, [this] { project.getUndoManager().beginNewTransaction(); state->selectTrack (project.addDrumTrack()); });
    m.addItem ("Sampler (um som tocado no teclado)"_t, [this] { project.getUndoManager().beginNewTransaction(); state->selectTrack (project.addSamplerTrack()); if (tabs != nullptr) tabs->setCurrentTabIndex (4); });
    m.addItem ("Baixo 808 (com glide)"_t, [this] { project.getUndoManager().beginNewTransaction(); state->selectTrack (project.add808Track()); });
    m.addItem ("Wavetable (tabelas de onda que se transformam)"_t, [this] { project.getUndoManager().beginNewTransaction(); state->selectTrack (project.addWavetableTrack()); if (tabs != nullptr) tabs->setCurrentTabIndex (4); });
    m.addItem ("Granular (nuvem de grãos de um som)"_t, [this]
    {
        juce::MouseCursor::showWaitCursor();
        project.getUndoManager().beginNewTransaction();
        state->selectTrack (project.addGranularTrack());
        juce::MouseCursor::hideWaitCursor();
        if (tabs != nullptr) tabs->setCurrentTabIndex (4);
    });
    m.addSubMenu ("Instrumentos do Imp (piano, cordas...)"_t, libraryInstrumentsMenu());
    m.addItem ("Áudio (gravar ou importar)"_t, [this] { project.getUndoManager().beginNewTransaction(); state->selectTrack (project.addAudioTrack()); });
    m.addItem ("Retorno com reverb (envios no mixer)"_t, [this] { project.getUndoManager().beginNewTransaction(); project.addReturnTrack (imp::ImpReverbPlugin::xmlTypeName, "Reverb"); });
    m.addItem ("Retorno com delay (envios no mixer)"_t, [this] { project.getUndoManager().beginNewTransaction(); project.addReturnTrack (te::DelayPlugin::xmlTypeName, "Delay"); });
    m.showMenuAsync ({});
}

void MainComponent::showAudioSettings()
{
    juce::DialogWindow::LaunchOptions o;
    o.dialogTitle = "Áudio e MIDI"_t;
    o.dialogBackgroundColour = Colours::panel;
    auto selector = new juce::AudioDeviceSelectorComponent (engine.getDeviceManager().deviceManager, 0, 256, 1, 256, true, false, true, false);
    selector->setSize (520, 560);
    o.content.setOwned (selector);
    o.useNativeTitleBar = true;
    o.resizable = true;
    o.launchAsync();
}

void MainComponent::showPluginScanner()
{
    auto& pm = engine.getPluginManager();
    auto deadMansPedal = engine.getPropertyStorage().getAppPrefsFolder().getChildFile ("PluginScanCrash.txt");
    auto comp = new juce::PluginListComponent (pm.pluginFormatManager, pm.knownPluginList, deadMansPedal, nullptr, true);
    comp->setSize (700, 500);

    juce::DialogWindow::LaunchOptions o;
    o.dialogTitle = "Plugins VST3/AU"_t;
    o.dialogBackgroundColour = Colours::panel;
    o.content.setOwned (comp);
    o.useNativeTitleBar = true;
    o.resizable = true;
    o.launchAsync();
}
}
