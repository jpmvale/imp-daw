#pragma once
#include <JuceHeader.h>
#include "ui/UiTimer.h"
#include "ui/AppState.h"
#include "ui/EditWatcher.h"

namespace imp
{
    /** The grid of clip slots (tracks x scenes) plus scene buttons and stop buttons. */
    class SessionGrid : public juce::Component,
                        public juce::FileDragAndDropTarget,
                        public juce::DragAndDropTarget
    {
    public:
        explicit SessionGrid (AppState&);

        void paint (juce::Graphics&) override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;

        bool isInterestedInFileDrag (const juce::StringArray&) override;
        void filesDropped (const juce::StringArray&, int x, int y) override;
        bool isInterestedInDragSource (const SourceDetails&) override;
        void itemDropped (const SourceDetails&) override;

        /** Resizes to fit the current tracks and scenes. */
        void updateSize();

        static constexpr int headerHeight = 40, rowHeight = 42, stopRowHeight = 34,
                             columnWidth = 150, sceneColumnWidth = 150, launchWidth = 24;

    private:
        AppState& state;

        enum class Area { none, header, slot, scene, trackStop, stopAll };
        struct Hit { Area area = Area::none; int track = -1, scene = -1; bool onLaunch = false; };

        Hit hover, dragSource, dropTarget;
        bool dragging = false;

        juce::Array<te::AudioTrack*> tracks() const;
        Hit hitTest (juce::Point<int>) const;
        juce::Rectangle<int> cellBounds (int track, int scene) const;
        juce::Rectangle<int> sceneBounds (int scene) const;
        int scenesBottom() const;

        void paintHeader (juce::Graphics&, te::AudioTrack&, int index);
        void paintSlot (juce::Graphics&, te::AudioTrack&, int track, int scene);
        void paintScene (juce::Graphics&, int scene);
        void paintStopRow (juce::Graphics&);

        void showSlotMenu (te::AudioTrack&, int scene);
        juce::PopupMenu followMenu (te::Clip&);
        void showSceneMenu (int scene);
        void renameScene (int scene);
        void dropFiles (const juce::StringArray&, juce::Point<int>);
    };

    /** Session View: Ableton-style clip launching. */
    class SessionView : public juce::Component,
                        private juce::ChangeListener,
                        private UiTimer
    {
    public:
        explicit SessionView (AppState&);
        ~SessionView() override;

        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        AppState& state;
        SessionGrid grid;
        juce::Viewport viewport;
        juce::Label quantLabel, controllerLabel;
        juce::ComboBox quantBox;
        juce::TextButton addSceneButton, stopAllButton, backButton;
        TreeWatcher watcher;

        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        void timerCallback() override;
        void refreshControls();
    };
}
