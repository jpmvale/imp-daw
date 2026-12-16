#pragma once
#include <JuceHeader.h>
#include "ui/UiTimer.h"
#include "ui/AppState.h"

namespace imp
{
    /** A button whose right-click opens a menu instead of clicking it. */
    struct MenuButton : public juce::TextButton
    {
        using juce::TextButton::TextButton;
        std::function<void()> onRightClick;
        void mouseDown (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu()) { if (onRightClick) onRightClick(); return; }
            juce::TextButton::mouseDown (e);
        }
        void mouseUp (const juce::MouseEvent& e) override    { if (! e.mods.isPopupMenu()) juce::TextButton::mouseUp (e); }
        void mouseDrag (const juce::MouseEvent& e) override  { if (! e.mods.isPopupMenu()) juce::TextButton::mouseDrag (e); }
    };

    /** Play / stop / record, loop, metronome, tempo and the position display. */
    class TransportBar : public juce::Component, private UiTimer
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
        MenuButton linkButton { "Link" };
        juce::TextButton cpuButton { "CPU" };
        int cpuTicks = 0;
        void updateCpuButton();
        juce::Slider bpmSlider;
        juce::Label bpmLabel, positionLabel, timeLabel, nameLabel;

        void timerCallback() override;
        void updateButtons();
        void showRecordMenu();
        void showLinkMenu();
        void updateLinkButton();
        friend class UiSelfTest;
    };
}
