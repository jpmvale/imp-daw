#include "ui/Translations.h"
#include <JuceHeader.h>
#include <BinaryData.h>
#include "model/Project.h"
#include "model/Language.h"
#include "model/LimiterPlugin.h"
#include "model/PluginSandbox.h"
#include "model/PluginGuard.h"
#include "model/CrashReports.h"
#include "model/Updater.h"
#include "ui/MainComponent.h"
#include "ui/UiSelfTest.h"
#include "ui/PluginWindow.h"
#include "ui/Theme.h"

namespace imp
{
class MainWindow : public juce::DocumentWindow
{
public:
    MainWindow (te::Engine& engine, Project& project)
        : DocumentWindow ("Imp", Colours::background, DocumentWindow::allButtons)
    {
        setUsingNativeTitleBar (true);
        // Taskbar/window icon on Windows and Linux (the Mac app bundle has its own .icns)
        setIcon (juce::ImageCache::getFromMemory (BinaryData::icon_png, BinaryData::icon_pngSize));
        main = new MainComponent (engine, project);
        setContentOwned (main, true);

       #if JUCE_MAC
        juce::MenuBarModel::setMacMainMenu (main);
       #else
        setMenuBar (main);
       #endif

        setResizable (true, true);
        setResizeLimits (900, 600, 10000, 10000);
        auto display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
        auto area = display != nullptr ? display->userBounds.toNearestInt() : juce::Rectangle<int> (0, 0, 1540, 1010);
        centreWithSize (std::min (1500, area.getWidth() - 40), std::min (950, area.getHeight() - 60));
        setVisible (true);
        setName ("Imp - " + project.getName());
        main->grabKeyboardFocus();
    }

    ~MainWindow() override
    {
       #if JUCE_MAC
        juce::MenuBarModel::setMacMainMenu (nullptr);
       #else
        setMenuBar (nullptr);
       #endif
    }

    void closeButtonPressed() override
    {
        juce::JUCEApplication::getInstance()->systemRequestedQuit();
    }

    MainComponent* main = nullptr;
};

class Application : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override    { return "Imp"; }
    const juce::String getApplicationVersion() override { return ProjectInfo::versionString; }
    bool moreThanOneInstanceAllowed() override
    {
        // Started by the Imp that just updated itself: it waits for that one to close, then
        // takes over as the only Imp
        if (imp::Updater::isRelaunch (getCommandLineParameters()))
        {
            imp::Updater::waitForPreviousInstance (getCommandLineParameters());
            return false;
        }
        // The plugin scanner and each isolated plugin run as another copy of Imp
        return getCommandLineParameters().contains ("PluginScan")
            || imp::PluginSandbox::isChildCommandLine (getCommandLineParameters());
    }

    void initialise (const juce::String& commandLine) override
    {
        // A plugin scan child process: scans what Imp asks and nothing else
        if (te::PluginManager::startChildProcessPluginScan (commandLine))
            return;
        // An isolated plugin: hosts one third-party plugin for the Imp that started it
        if (imp::PluginSandbox::startChildIfRequested (commandLine, [] { juce::JUCEApplication::quit(); }))
        {
            sandboxChild = true;
            return;
        }
        scanChild = false;

        // A crash from now on leaves a report, offered at the next start (nothing is sent alone)
        imp::CrashReports::install (getApplicationVersion());
        // What the last update left behind (the old app, the download)
        const bool updated = imp::Updater::isRelaunch (commandLine);
        imp::Updater::cleanUp();
        const auto arguments = imp::Updater::withoutRelaunchFlag (commandLine);

        // A plugin that crashed Imp while loading last time stays off from now on
        imp::PluginGuard::crashedAtStartup() = imp::PluginGuard::takeCrashedWhileLoading();

        // The interface's language (Portuguese, English, ...): fixed for this run
        imp::Language::initialise();
        juce::LookAndFeel::setDefaultLookAndFeel (&theme);
        imp::installTranslations();

        engine = std::make_unique<te::Engine> ("Imp", std::make_unique<AppBehaviour>(), std::make_unique<imp::ImpEngineSettings>());
        imp::registerImpPlugins (*engine);

        // The on-screen keyboard is a virtual MIDI input like any hardware keyboard
        auto& dm = engine->getDeviceManager();
        {
            bool found = false;
            for (auto& d : dm.getMidiInDevices())
                found = found || d->getName() == Project::onScreenKeyboardName;
            if (! found)
                dm.createVirtualMidiDevice (Project::onScreenKeyboardName);
        }

        project = std::make_unique<Project> (*engine);

        auto file = juce::File::getCurrentWorkingDirectory().getChildFile (arguments.unquoted().trim());
        if (arguments.isNotEmpty() && file.existsAsFile() && project->load (file).wasOk())
            {}
        else
            project->createNew (true);

        window = std::make_unique<MainWindow> (*engine, *project);

        if (updated)
            juce::MessageManager::callAsync ([version = getApplicationVersion()]
            {
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Imp atualizado"_t,
                                                        "Agora você está na versão "_t + version + ".");
            });

        if (imp::UiSelfTest::isRequested())
            selfTest = std::make_unique<imp::UiSelfTest> (*window->main, imp::UiSelfTest::getRequestedFolder());
    }

    void shutdown() override
    {
        if (scanChild)
        {
            imp::PluginSandbox::stopChild();
            return;
        }
        selfTest = nullptr;
        window = nullptr;
        project = nullptr;
        engine = nullptr;
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        juce::LocalisedStrings::setCurrentMappings (nullptr);
    }

    void systemRequestedQuit() override
    {
        if (sandboxChild)
            return;   // closes when the Imp that started it closes it
        if (window != nullptr && window->main != nullptr)
            window->main->confirmDiscardChanges ([] { juce::JUCEApplication::quit(); });
        else
            quit();
    }

    void anotherInstanceStarted (const juce::String& commandLine) override
    {
        auto f = juce::File (commandLine.unquoted().trim());
        if (f.existsAsFile() && window != nullptr && window->main != nullptr)
            window->main->confirmDiscardChanges ([this, f] { window->main->openProjectFile (f); });
    }

private:
    bool scanChild = true, sandboxChild = false;
    std::unique_ptr<imp::UiSelfTest> selfTest;
    Theme theme;
    std::unique_ptr<te::Engine> engine;
    std::unique_ptr<Project> project;
    std::unique_ptr<MainWindow> window;
};
}

START_JUCE_APPLICATION (imp::Application)
