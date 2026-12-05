#pragma once
#include <JuceHeader.h>
#include "ui/AppState.h"

namespace imp
{
    /** Play / stop / record, loop, metronome, tempo and the position display. */
    class TransportBar : public juce::Component, private juce::Timer
    {
    public:
        explicit TransportBar (AppState&);
        void resized() override;
        void paint (juce::Graphics&) override;
        void refresh();

        std::function<void()> onSettings;

    private:
        AppState& state;

        juce::TextButton toStartButton { "|<" },
                         playButton, stopButton, recordButton, recordMenuButton,
                         loopButton { "Loop" }, punchButton { "Punch" }, metronomeButton { juce::String::fromUTF8 ("Metr\xc3\xb4nomo") },
                         settingsButton { juce::String::fromUTF8 ("\xc3\x81udio/MIDI") },
                         arrangeViewButton { "Arranjo" }, sessionViewButton { juce::String::fromUTF8 ("Sess\xc3\xa3o") };
        juce::Slider bpmSlider;
        juce::Label bpmLabel, positionLabel, timeLabel, nameLabel;

        void timerCallback() override;
        void updateButtons();
        void showRecordMenu();
    };
}
