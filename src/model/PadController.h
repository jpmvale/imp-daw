#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;
    class Project;

    /** A grid controller (Novation Launchpad X, Mini MK3, Pro MK3, Ableton Push 2 or 3) as
        the Session View's clip launcher: the 8x8 pads are the slots (a column per track, a
        row per scene), the side buttons launch scenes, the arrows move the 8x8 window,
        and the pads light up in each track's colour, green while playing, blinking while
        waiting for the bar. Written from the makers' published MIDI protocols. */
    class PadController
    {
    public:
        enum class Model { launchpadX, launchpadMiniMk3, launchpadProMk3, push2, push3 };

        /** The model behind a MIDI port name, if it is one (and the port is the one to use). */
        static std::optional<Model> detect (const juce::String& portName);
        static juce::String getModelName (Model);
        static bool isLaunchpad (Model m)   { return m != Model::push2 && m != Model::push3; }

        using Sender = std::function<void (const juce::MidiMessage&)>;
        PadController (Model, Project&, Sender);
        ~PadController();

        Model getModel() const              { return model; }

        /** Takes over the pads (programmer/user mode) and lights them. */
        void start();
        /** Turns the lights off and gives the controller back to its own mode. */
        void stop();
        /** A message from the controller (message thread). True if it was used. */
        bool handleIncoming (const juce::MidiMessage&);
        /** Sends the lights that changed. Call about 20 times a second, and after the Edit changes. */
        void refresh();
        /** Forget what was sent (the Edit was replaced, or the controller reconnected). */
        void invalidate();

        int getTrackOffset() const          { return trackOffset; }
        int getSceneOffset() const          { return sceneOffset; }

        /** Pad note for a column (0 = left) and row (0 = top). */
        int padNote (int column, int row) const;
        /** Column and row of a pad note, if it is a pad. */
        std::optional<std::pair<int, int>> padFromNote (int note) const;
        /** The button that launches the scene on a row (0 = top). */
        int sceneButton (int row) const;

        enum class Light { off, colour, dimColour, playing, queued, stopping };
        /** What a pad shows now (for tests and drawing). */
        Light getPadLight (int column, int row) const;

    private:
        Model model;
        Project& project;
        Sender send;
        int trackOffset = 0, sceneOffset = 0;
        bool running = false;

        struct Led { int kind = -1; juce::uint32 rgb = 0; bool operator== (const Led&) const = default; };
        std::map<int, Led> sentPads, sentButtons;   // what the controller shows now

        juce::Array<te::AudioTrack*> getColumns() const;
        void sendModeSysex (bool takeOver);
        void sendPushPalette();
        void setPad (int note, Light, juce::Colour);
        void setButton (int cc, Light, juce::Colour);
        void sendLed (bool isPad, int number, Light, juce::Colour);
        int paletteIndexFor (juce::Colour, bool dim) const;
        void scroll (int tracks, int scenes);
    };
}
