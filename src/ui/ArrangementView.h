#pragma once
#include <JuceHeader.h>
#include "ui/UiTimer.h"
#include "ui/AppState.h"
#include "ui/EditWatcher.h"
#include "ui/MidiLearnUI.h"
#include "model/ClipOps.h"
#include "model/Language.h"

namespace imp
{
    class ArrangementView;

    /** Name, mute / solo / arm and kind of one track, left of its lane. */
    class TrackHeader : public juce::Component
    {
    public:
        TrackHeader (AppState&, te::AudioTrack&);
        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override;
        void refresh();

        te::AudioTrack::Ptr track;

    private:
        AppState& state;
        juce::Label name;
        juce::TextButton muteButton { "M" }, soloButton { "S" }, armButton { "R" }, autoButton { "A" };
        LearnableSlider volume;
        juce::ComboBox paramBox;
        juce::TextButton clearAutoButton { "Limpar"_t };
        juce::TextButton inputButton;     // audio tracks: which input records here, and monitoring
        void showInputMenu();
        juce::Array<te::AutomatableParameter*> paramList;
        juce::String paramSignature;
        void fillParamBox();
        te::EditItemID groupID;      // the group this header was laid out for
        int leftInset() const;

        void showMenu();
    };

    /** The clips of every track on a timeline. Drawn directly for speed. */
    class TrackLanes : public juce::Component, public juce::FileDragAndDropTarget, public juce::DragAndDropTarget
    {
    public:
        TrackLanes (ArrangementView&);
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        void mouseMove (const juce::MouseEvent&) override;

        bool isInterestedInFileDrag (const juce::StringArray&) override;
        void filesDropped (const juce::StringArray&, int x, int y) override;
        bool isInterestedInDragSource (const SourceDetails&) override;
        void itemDropped (const SourceDetails&) override;

    private:
        ArrangementView& view;
        enum class DragMode { none, move, resizeEnd, resizeStart, automationPoint, fadeIn, fadeOut } dragMode = DragMode::none;
        te::AutomatableParameter::Ptr dragParam;
        int dragPointIndex = -1;

        /** If the point is in a visible automation lane, returns that track's parameter. */
        te::AutomatableParameter* automationAt (juce::Point<int>, juce::Rectangle<int>* laneBounds = nullptr) const;
        int automationPointAt (te::AutomatableParameter&, juce::Rectangle<int> lane, juce::Point<int>) const;
        float valueToY (te::AutomatableParameter&, float v, juce::Rectangle<int> lane) const;
        float yToValue (te::AutomatableParameter&, float y, juce::Rectangle<int> lane) const;
        void drawAutomation (juce::Graphics&, te::AudioTrack&, juce::Rectangle<int> lane);
        te::Clip::Ptr dragClip;
        std::vector<ClipOps::Origin> dragOrigins;   // every selected clip, when several move together

        // Lasso: dragging on empty space selects the clips it touches
        bool lassoActive = false, lassoPending = false;
        juce::Point<int> lassoStart, lassoEnd;
        juce::Array<te::Clip*> lassoBase;            // kept when Shift is held
        void updateLasso();
        te::ClipPosition dragStartPos;
        double dragStartBeat = 0.0, dragStartLenBeats = 0.0;
        int dragStartTrack = -1;

        te::Clip* clipAt (juce::Point<int>, DragMode* mode = nullptr) const;
        double dragStartFade = 0.0;
        void drawClip (juce::Graphics&, te::Clip&, juce::Rectangle<float>, juce::Colour, bool selected);
        void showClipMenu (te::Clip&);
        std::map<te::EditItemID, std::unique_ptr<te::SmartThumbnail>> thumbnails;
        std::map<te::EditItemID, juce::File> lastThumbnailFile;
        te::SmartThumbnail* getThumbnail (te::WaveAudioClip&);
    };

    /** Bar numbers, playhead and loop range. Click to move the playhead, drag to set the loop. */
    /** Bar numbers, loop/punch region, and on top a strip with section markers,
        tempo changes and time-signature changes. */
    class TimeRuler : public juce::Component
    {
    public:
        explicit TimeRuler (ArrangementView&);
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        void mouseMove (const juce::MouseEvent&) override;

        static constexpr int stripHeight = 18;

    private:
        ArrangementView& view;
        double loopDragStart = -1.0;
        enum class BadgeKind { marker, tempo, timeSig };
        struct Badge { juce::Rectangle<float> area; BadgeKind kind; int index; juce::ValueTree marker; };
        std::vector<Badge> badges;   // filled by paint
        juce::ValueTree draggingMarker;
        bool markerMoved = false;

        const Badge* badgeAt (juce::Point<float>) const;
        void showStripMenu (double beat);
        void showBadgeMenu (const Badge&);
        void askTempo (double beat, double current, bool ramp);
    };

    class ArrangementView : public juce::Component,
                            private UiTimer,
                            private juce::ChangeListener,
                            private juce::ScrollBar::Listener
    {
    public:
        explicit ArrangementView (AppState&);
        ~ArrangementView() override;

        void resized() override;
        void paint (juce::Graphics&) override;
        void paintOverChildren (juce::Graphics&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

        /** Rebuilds track headers after tracks are added/removed or a project is opened. */
        void rebuild();

        AppState& state;

        // Geometry helpers (lane coordinates)
        static constexpr int headerWidth = 210, rulerHeight = 46, trackHeight = 68, laneHeight = 72;
        double xToBeat (float x) const       { return scrollBeats + x / state.arrangePixelsPerBeat; }
        float beatToX (double beat) const    { return (float) ((beat - scrollBeats) * state.arrangePixelsPerBeat); }
        int trackIndexAtY (int y) const;
        int trackY (int index) const;
        int rowHeight (int index) const;
        int totalHeight() const;
        double getVisibleBeats() const;
        double getTotalBeats() const;
        juce::Array<te::AudioTrack*> getTracks() const { return state.project.getTracks(); }

        double timeToBeat (te::TimePosition t) const { return state.edit().tempoSequence.toBeats (t).inBeats(); }
        te::TimePosition beatToTime (double b) const { return state.edit().tempoSequence.toTime (te::BeatPosition::fromBeats (b)); }

        void setZoom (double pixelsPerBeat, float anchorX);
        void scrollToShowPlayhead();

        /** Zooms and scrolls so the selected clips fill the view (or the whole song with none). */
        void zoomToFit();

        std::function<void()> onAddTrackRequested;

    private:
        TimeRuler ruler { *this };
        TrackLanes lanes { *this };
        juce::OwnedArray<TrackHeader> headers;
        juce::ScrollBar hScroll { false }, vScroll { true };
        juce::TextButton addTrackButton { "+ Faixa"_t };
        juce::Slider zoomSlider;
        double scrollBeats = 0.0;
        int scrollY = 0;
        TreeWatcher watcher;
        int lastTrackCount = -1;
        bool followPlayhead = true;

        void timerCallback() override;
        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        void scrollBarMoved (juce::ScrollBar*, double) override;
        void updateScrollBars();
        void layoutHeaders();
        friend class TrackLanes;
        friend class TimeRuler;
        friend class UiSelfTest;
    };
}
