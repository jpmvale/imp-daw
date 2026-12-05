#pragma once
#include <JuceHeader.h>
#include "ui/AppState.h"
#include "ui/EditWatcher.h"

namespace imp
{
    /** Drum-machine style editor for a step clip: one row per kit sound, 16/32 steps. */
    class StepSequencerView : public juce::Component, private juce::ChangeListener, private juce::Timer
    {
    public:
        explicit StepSequencerView (AppState&);
        ~StepSequencerView() override;

        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

        void setClip (te::StepClip*);

    private:
        AppState& state;
        te::StepClip::Ptr clip;
        TreeWatcher watcher;
        juce::ComboBox stepsBox, kitBox;
        juce::TextButton clearButton { "Limpar" }, randomButton, newPatternButton, grooveButton { "Grooves" };
        juce::Label titleLabel, emptyLabel;
        bool paintValue = true;
        int lastPaintedChannel = -1, lastPaintedStep = -1;

        static constexpr int nameWidth = 150, rowHeight = 30, topBar = 36;
        juce::Rectangle<int> gridArea() const;
        bool cellAt (juce::Point<int>, int& channel, int& step) const;
        int currentStep() const;
        void previewChannel (int channel);
        void loadSample (int channel);
        te::SamplerPlugin* getSampler() const;

        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        void timerCallback() override;
    };
}
