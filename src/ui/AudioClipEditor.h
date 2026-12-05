#pragma once
#include <JuceHeader.h>
#include "ui/AppState.h"
#include "ui/EditWatcher.h"

namespace imp
{
    /** Settings for the selected audio clip: follow the project tempo (time-stretch),
        source BPM, transpose, gain, fades, loop, reverse and stretch quality. */
    class AudioClipEditor : public juce::Component,
                            private juce::ChangeListener
    {
    public:
        explicit AudioClipEditor (AppState&);
        ~AudioClipEditor() override;

        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        AppState& state;
        te::WaveAudioClip::Ptr clip;
        TreeWatcher watcher;
        std::unique_ptr<te::SmartThumbnail> thumbnail;

        juce::Label titleLabel, emptyLabel, bpmLabel, transposeLabel, gainLabel, fadeInLabel, fadeOutLabel, qualityLabel, infoLabel;
        juce::ToggleButton followButton { "Seguir o andamento do projeto" },
                           loopButton { "Repetir (loop)" },
                           reverseButton { juce::String::fromUTF8 ("Tocar ao contr\xc3\xa1rio") };
        juce::Slider bpmSlider, transposeSlider, gainSlider, fadeInSlider, fadeOutSlider;
        juce::TextButton detectButton, halfButton { "/2" }, doubleButton { "x2" };
        juce::ComboBox qualityBox;

        void setClip (te::WaveAudioClip*);
        void refresh();
        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        juce::Rectangle<int> waveformArea() const;
    };
}
