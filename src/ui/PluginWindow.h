#pragma once
// Window that hosts a plugin's editor. Based on the PluginWindow example that ships
// with Tracktion Engine (GPLv3), simplified for Imp.
#include <JuceHeader.h>
#include "model/EngineBehaviour.h"
#include "model/PluginSandbox.h"

namespace imp
{
    class PluginWindow : public juce::DocumentWindow
    {
    public:
        explicit PluginWindow (te::Plugin& p)
            : DocumentWindow (p.getName(), juce::Colours::black, DocumentWindow::closeButton, true),
              plugin (p)
        {
            getConstrainer()->setMinimumOnscreenAmounts (0x10000, 50, 30, 50);
            setResizeLimits (100, 50, 4000, 4000);
            recreateEditor();
            setBoundsConstrained (getLocalBounds() + plugin.windowState->choosePositionForPluginWindow());
            setUsingNativeTitleBar (true);
            updateStoredBounds = true;
        }

        ~PluginWindow() override
        {
            updateStoredBounds = false;
            plugin.edit.flushPluginStateIfNeeded (plugin);
            setEditor (nullptr);
        }

        static std::unique_ptr<juce::Component> create (te::Plugin& plugin)
        {
            // An isolated plugin opens its editor in its own process
            if (auto s = dynamic_cast<SandboxedPlugin*> (&plugin))
            {
                s->showEditor();
                return nullptr;
            }

            if (auto ext = dynamic_cast<te::ExternalPlugin*> (&plugin))
                if (ext->getAudioPluginInstance() == nullptr)
                    return nullptr;

            auto w = std::make_unique<PluginWindow> (plugin);
            if (w->editor == nullptr)
                return {};

            w->setVisible (true);
            w->toFront (false);
            return w;
        }

        void recreateEditor()
        {
            setEditor (nullptr);
            setEditor (plugin.createEditor());
        }

        void recreateEditorAsync()
        {
            setEditor (nullptr);
            juce::Timer::callAfterDelay (50, [sp = juce::Component::SafePointer<PluginWindow> (this)]
            {
                if (sp != nullptr) sp->recreateEditor();
            });
        }

    private:
        te::Plugin& plugin;
        std::unique_ptr<te::Plugin::EditorComponent> editor;
        bool updateStoredBounds = false;

        void setEditor (std::unique_ptr<te::Plugin::EditorComponent> e)
        {
            JUCE_AUTORELEASEPOOL
            {
                setConstrainer (nullptr);
                editor.reset();
                if (e != nullptr)
                {
                    editor = std::move (e);
                    setContentNonOwned (editor.get(), true);
                }
                setResizable (editor == nullptr || editor->allowWindowResizing(), false);
                if (editor != nullptr && editor->allowWindowResizing())
                    setConstrainer (editor->getBoundsConstrainer());
            }
        }

        void moved() override
        {
            if (updateStoredBounds)
            {
                plugin.windowState->lastWindowBounds = getBounds();
                plugin.edit.pluginChanged (plugin);
            }
        }

        void closeButtonPressed() override { plugin.windowState->closeWindowExplicitly(); }
        float getDesktopScaleFactor() const override { return 1.0f; }
    };

    /** The app's Tracktion UI hooks: background jobs + plugin windows. */
    struct AppBehaviour : public EngineBehaviour
    {
        std::unique_ptr<juce::Component> createPluginWindow (te::PluginWindowState& pws) override
        {
            if (auto ws = dynamic_cast<te::Plugin::WindowState*> (&pws))
                return PluginWindow::create (ws->plugin);
            return {};
        }

        void recreatePluginWindowContentAsync (te::Plugin& p) override
        {
            if (auto w = dynamic_cast<PluginWindow*> (p.windowState->pluginWindow.get()))
                return w->recreateEditorAsync();
            EngineBehaviour::recreatePluginWindowContentAsync (p);
        }
    };
}
