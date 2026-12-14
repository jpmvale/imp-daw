#pragma once
#include <JuceHeader.h>
#include "ui/AppState.h"
#include "model/AudioWarp.h"

namespace imp
{
    /** Warp markers on an audio clip (Áudio tab, "Warp" on): the original audio laid out on
        the beat grid, one handle per marker. Drag a handle to move that moment of the audio
        to another beat (the audio between stretches to follow), double-click to add a marker,
        double-click a handle (or right-click it) to take it out. */
    class WarpView : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit WarpView (AppState&);
        ~WarpView() override;

        void setClip (te::WaveAudioClip*);
        /** Reads the markers again (after undo, or a change made elsewhere). */
        void syncFromClip();

        void paint (juce::Graphics&) override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;

        /** Applies the markers as they are here (renders the audio). */
        bool applyMarkers();

    private:
        AppState& state;
        te::WaveAudioClip::Ptr clip;
        std::unique_ptr<te::SmartThumbnail> thumbnail;
        juce::File thumbnailFile;
        AudioWarp::Markers markers;      // may hold markers not applied yet (a new one that hasn't moved)
        double bpm = 120.0;
        int hovered = -1, dragging = -1;
        double dragBeat = 0.0;

        double totalBeats() const;
        float xForBeat (double beat) const;
        double beatForX (float x) const;
        int markerAt (float x) const;
        AudioWarp::Markers shownMarkers() const;   // with the marker being dragged where the mouse is
        void removeMarker (int index);
        friend class UiSelfTest;
    };
}
