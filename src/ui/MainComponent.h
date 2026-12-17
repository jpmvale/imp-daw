#pragma once
#include <JuceHeader.h>
#include "model/LinkSync.h"
#include "model/Controllers.h"
#include "model/Shortcuts.h"
#include "ui/AppState.h"
#include "model/Exporter.h"
#include "ui/TransportBar.h"
#include "ui/ArrangementView.h"
#include "model/ClipOps.h"
#include "ui/SessionView.h"
#include "ui/PianoRoll.h"
#include "ui/StepSequencerView.h"
#include "ui/AudioClipEditor.h"
#include "ui/BrowserPanel.h"
#include "ui/AssistantView.h"
#include "ui/MixerView.h"
#include "ui/DeviceChainView.h"
#include "ui/WelcomeScreen.h"
#include "ui/UndoHistoryPanel.h"
#include "ui/ManualView.h"
#include "ui/Tutorial.h"
#include "ui/UpdateView.h"

namespace imp
{
    class MainComponent : public juce::Component,
                          public juce::MenuBarModel,
                          public juce::DragAndDropContainer,
                          private juce::ChangeListener
    {
    public:
        MainComponent (te::Engine&, Project&);
        ~MainComponent() override;

        void paint (juce::Graphics&) override;
        void resized() override;
        bool keyPressed (const juce::KeyPress&) override;

        // Menu
        juce::StringArray getMenuBarNames() override;
        juce::PopupMenu getMenuForIndex (int, const juce::String&) override;
        void menuItemSelected (int, int) override {}

        /** Asks to save unsaved changes, then calls `then` unless the user cancelled. */
        void confirmDiscardChanges (std::function<void()> then);

        void newProject();
        void openProject();
        void openProjectFile (const juce::File&);
        void saveProject (std::function<void (bool)> done = nullptr);
        void saveProjectAs (std::function<void (bool)> done = nullptr);
        void exportAudio (bool loopOnly);
        void exportAtmos();
        void runExport (Export::Settings);
        void showAudioSettings();
        void showPluginScanner();
        void addTrackMenu();
        juce::PopupMenu libraryInstrumentsMenu();
        void importAudio();

    private:
        te::Engine& engine;
        Project& project;
        std::unique_ptr<LinkSync> link;     // outlives the views and follows the project's Edit
        std::unique_ptr<ControllerHub> controllers;   // Launchpads and Pushes
        std::unique_ptr<AppState> state;

        std::unique_ptr<TransportBar> transport;
        std::unique_ptr<ArrangementView> arrangement;
        std::unique_ptr<SessionView> session;
        std::unique_ptr<BrowserPanel> browser;
        bool browserVisible = true;
        std::unique_ptr<juce::TabbedComponent> tabs;
        std::unique_ptr<juce::MidiKeyboardComponent> keyboard;
        juce::MidiKeyboardState fallbackKeyboardState;
        juce::StretchableLayoutManager layout;
        std::unique_ptr<juce::StretchableLayoutResizerBar> divider;
        juce::TooltipWindow tooltips { this, 600 };
        std::shared_ptr<juce::FileChooser> chooser;
        Export::Settings lastExport;   // the export dialog remembers its choices

        PianoRoll* pianoRoll = nullptr;
        StepSequencerView* stepSeq = nullptr;
        enum Tab { pianoRollTab, stepSeqTab, audioTab, mixerTab, devicesTab, pitchTab, masterTab, scoreTab };

        /** Writes the crash-recovery copy every minute while there are unsaved changes. */
        struct LambdaTimer : juce::Timer
        {
            std::function<void()> callback;
            void timerCallback() override   { if (callback) callback(); }
        };
        LambdaTimer autosaveTimer, pluginWatch;
        bool offerRecovery (std::function<void()> then);   // true if a recovery copy was offered (then runs after the answer)

        std::unique_ptr<WelcomeScreen> welcome;
    public:
        void showWelcome();
        void hideWelcome();

        /** Ajuda > Manual (F1) and the guided tutorials (src/ui/Tutorials.cpp). */
        void showManual();
        void startTutorial (const juce::String& id);
        std::vector<Tutorial> getTutorials();
        TutorialOverlay* getTutorialOverlay() const   { return tutorial.get(); }
        /** Ajuda > Assistente de produção: chat with Claude that reads and changes the project. */
        void showAssistant();
        AssistantWindow* getAssistantWindow() const   { return assistantWindow.get(); }
        Assistant* getAssistant() const               { return assistant.get(); }
    private:
        std::unique_ptr<ManualWindow> manualWindow;
        std::unique_ptr<TutorialOverlay> tutorial;
        std::unique_ptr<Assistant> assistant;
        std::unique_ptr<AssistantWindow> assistantWindow;
    public:
        /** Ajuda > Procurar atualizações (manual) and the start-up check (quiet unless there is a
            newer version not skipped). */
        void checkForUpdates (bool manual);
        UpdateWindow* getUpdateWindow() const   { return updateWindow.get(); }
        /** After a crash: shows the report and asks whether to send it (GitHub, in the browser). */
        void offerCrashReport();
    private:
        std::unique_ptr<UpdateWindow> updateWindow;
        std::unique_ptr<UpdateCheck> updateCheck;
        void showUpdateWindow();
        void restartForUpdate (const juce::File& app);
        bool shouldShowWelcomeOnStartup() const;

        void buildViews();
        void releaseViews();
        void deleteSelection();
        void duplicateSelection();
        void copySelection (bool cut);
        void pasteClips();
        void selectAllClips();
        void bounceSelection();
        void collectAndSave();
        ClipOps::Clipboard clipClipboard;
        void splitSelection();
        void joinSelection();
        void addMarkerAtPlayhead();
        bool runCommand (const juce::String& id);
        void showShortcutEditor();
        void showUndoHistory();
        std::unique_ptr<UndoHistoryWindow> historyWindow;
        Shortcuts shortcuts;
        void updateMainView();
        void toggleBrowser();
        void addFileFromBrowser (const juce::File&);
        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        juce::File getDefaultProjectFolder() const;
        void addRecentFile (const juce::File&);
        juce::StringArray getRecentFiles() const;
        friend class UiSelfTest;
    };
}
