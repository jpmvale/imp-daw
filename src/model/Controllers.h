#pragma once
#include <JuceHeader.h>
#include "model/PadController.h"

namespace imp
{
    class Project;

    /** Finds Launchpads and Pushes as they are plugged in and drives them as clip launchers.
        Their MIDI is kept away from the tracks (the pads launch clips instead of playing notes). */
    class ControllerHub : private juce::Timer, private juce::MidiInputCallback, private juce::AsyncUpdater
    {
    public:
        explicit ControllerHub (Project&);
        ~ControllerHub() override;

        /** Names of the controllers in use now ("Launchpad X"...). */
        juce::StringArray getConnectedNames() const;
        /** The 8x8 windows the controllers show: track and scene offsets. */
        juce::Array<juce::Point<int>> getWindows() const;
        std::function<void()> onDevicesChanged;

        void editAboutToChange();
        void editChanged();

        /** True for a MIDI port that belongs to a supported controller. */
        static bool isControllerPort (const juce::String& name)   { return PadController::detect (name).has_value(); }

    private:
        Project& project;
        struct Connection
        {
            juce::String inputId, outputId;
            std::unique_ptr<juce::MidiInput> input;
            std::unique_ptr<juce::MidiOutput> output;
            std::unique_ptr<PadController> pad;
        };
        std::vector<std::unique_ptr<Connection>> connections;
        int ticks = 0;
        bool paused = false;

        juce::CriticalSection pendingLock;
        std::vector<std::pair<juce::MidiInput*, juce::MidiMessage>> pending;

        void scan();
        void timerCallback() override;
        void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;
        void handleAsyncUpdate() override;
    };
}
