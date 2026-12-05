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

        // Selection in the waveform (source seconds) and what can be done with it
        juce::Range<double> selection;
        double dragAnchor = -1.0;
        juce::Label selectionLabel;
        juce::TextButton cutButton { "Cortar" }, silenceButton { "Silenciar" }, keepButton { juce::String::fromUTF8 ("Só a seleção") },
                         quieterButton { "-3 dB" }, louderButton { "+3 dB" }, normaliseButton { "Normalizar" },
                         reverseRangeButton { "Inverter" }, stripButton { juce::String::fromUTF8 ("Remover silêncios") },
                         quantizeButton { juce::String::fromUTF8 ("Quantizar áudio...") };
        juce::Array<juce::Component*> selectionControls();
        void applyToSelection (std::function<te::WaveAudioClip* (te::WaveAudioClip&, te::TimeRange)>);
        bool canSelect() const;
        double sourceTimeAt (float x) const;
        te::TimeRange selectionInEditTime() const;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;

        void setClip (te::WaveAudioClip*);
        void refresh();
        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        juce::Rectangle<int> waveformArea() const;
    };
}
