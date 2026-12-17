#pragma once
#include <JuceHeader.h>
#include "ui/AppState.h"
#include "ui/EditWatcher.h"
#include "model/ClipEnvelopes.h"
#include "model/Language.h"

namespace imp
{
    class WarpView;

    /** Settings for the selected audio clip: follow the project tempo (time-stretch),
        source BPM, transpose, gain, fades, loop, reverse and stretch quality. */
    class AudioClipEditor : public juce::Component,
                            private juce::ChangeListener,
                            private juce::Timer
    {
    public:
        explicit AudioClipEditor (AppState&);
        ~AudioClipEditor() override;

        void paint (juce::Graphics&) override;
        void resized() override;
        void visibilityChanged() override;

    private:
        void timerCallback() override;
        void followSelection();
        AppState& state;
        te::WaveAudioClip::Ptr clip;
        TreeWatcher watcher;
        std::unique_ptr<te::SmartThumbnail> thumbnail;

        juce::Label titleLabel, emptyLabel, bpmLabel, transposeLabel, gainLabel, fadeInLabel, fadeOutLabel, qualityLabel, infoLabel;
        juce::ToggleButton followButton { "Seguir o andamento do projeto"_t },
                           loopButton { "Repetir (loop)"_t },
                           reverseButton { "Tocar ao contr\xc3\xa1rio"_t };
        juce::Slider bpmSlider, transposeSlider, gainSlider, fadeInSlider, fadeOutSlider;
        juce::TextButton detectButton, halfButton { "/2" }, doubleButton { "x2" };
        juce::ComboBox qualityBox;

        // Selection in the waveform (source seconds) and what can be done with it
        juce::Range<double> selection;
        double dragAnchor = -1.0;
        juce::Label selectionLabel;
        juce::TextButton cutButton { "Cortar"_t }, silenceButton { "Silenciar"_t }, keepButton { "Só a seleção"_t },
                         quieterButton { "-3 dB" }, louderButton { "+3 dB" }, normaliseButton { "Normalizar"_t },
                         reverseRangeButton { "Inverter"_t }, stripButton { "Remover silêncios"_t },
                         quantizeButton { "Quantizar áudio..."_t };
        juce::Array<juce::Component*> selectionControls();
        void applyToSelection (std::function<te::WaveAudioClip* (te::WaveAudioClip&, te::TimeRange)>);
        bool canSelect() const;
        double sourceTimeAt (float x) const;
        te::TimeRange selectionInEditTime() const;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;

        // Warp markers: the waveform becomes the marker editor
        std::unique_ptr<WarpView> warpView;
        juce::TextButton warpButton { "Warp" }, warpGridButton { "Warp na grade"_t }, warpRevertButton { "Desfazer warp"_t };
        bool warpMode = false;
        void setWarpMode (bool);

        // Clip envelope lane under the waveform
        juce::ComboBox envelopeBox;
        // Kept by identity: holding the parameters would keep them past their plugin
        juce::Array<ClipEnvelopes::Target> envelopeTargets;
        ClipEnvelopes::Target envelopeTarget;
        te::AutomatableParameter* getEnvelopeParam() const;
        bool envelopeOverWaveform() const;
        double lastEnvBeat = 0.0;
        float lastEnvValue = 0.0f;
        bool drawingEnvelope = false, erasingEnvelope = false;
        void refreshEnvelopeBox();
        juce::Rectangle<int> envelopeArea() const;
        double beatAtSource (double sourceSeconds) const;
        double sourceAtBeat (double beat) const;
        void paintEnvelope (juce::Graphics&);
        void drawEnvelopeTo (const juce::MouseEvent&);

        void setClip (te::WaveAudioClip*);
        void refresh();
        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        juce::Rectangle<int> waveformArea() const;
        friend class UiSelfTest;
    };
}
