#pragma once
#include <JuceHeader.h>
#include "ui/UiTimer.h"
#include "ui/AppState.h"
#include "ui/EditWatcher.h"
#include "model/Language.h"

namespace imp
{
    /** Drum-machine style editor for a step clip: one row per kit sound, 16/32 steps. */
    class StepSequencerView : public juce::Component, public juce::FileDragAndDropTarget, public juce::DragAndDropTarget,
                              private juce::ChangeListener, private UiTimer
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

        // Samples dropped on a row replace its sound; below the rows they make a new row
        bool isInterestedInFileDrag (const juce::StringArray&) override;
        void filesDropped (const juce::StringArray&, int x, int y) override;
        bool isInterestedInDragSource (const SourceDetails&) override;
        void itemDropped (const SourceDetails&) override;
        void itemDragEnter (const SourceDetails&) override;
        void itemDragMove (const SourceDetails&) override;
        void itemDragExit (const SourceDetails&) override;
        void fileDragMove (const juce::StringArray&, int, int) override;
        void fileDragExit (const juce::StringArray&) override;

    private:
        AppState& state;
        te::StepClip::Ptr clip;
        TreeWatcher watcher;
        juce::ComboBox stepsBox, kitBox;
        juce::TextButton clearButton { "Limpar"_t }, randomButton, newPatternButton, grooveButton { "Batidas"_t }, feelButton { "Groove" }, humanButton;
        juce::Label titleLabel, emptyLabel;
        bool paintValue = true;
        int lastPaintedChannel = -1, lastPaintedStep = -1;

        static constexpr int nameWidth = 150, maxRowHeight = 30, topBar = 36;
        int rowHeight() const;   ///< shrinks when added rows would not fit
        juce::Rectangle<int> gridArea() const;
        bool cellAt (juce::Point<int>, int& channel, int& step) const;
        int currentStep() const;
        void previewChannel (int channel);
        void loadSample (int channel);
        void addSampleRow();
        void showPadMenu (int channel);
        void dropSample (const juce::File&, int y);
        int rowAt (int y) const;     ///< channel under y, numChannels for the "+ Som" row, -1 above
        te::AudioTrack* getTrack() const;
        int dropRow = -2;            ///< row highlighted while dragging a sample (-2 = none)
        te::SamplerPlugin* getSampler() const;

        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        void timerCallback() override;
    };
}
