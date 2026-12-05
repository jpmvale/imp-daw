#pragma once
#include <JuceHeader.h>
#include "model/Project.h"

namespace imp
{
    /** Shared UI state: the project, what is selected, and editor settings.
        Components listen to it (ChangeBroadcaster) to follow the selection. */
    class AppState : public juce::ChangeBroadcaster
    {
    public:
        explicit AppState (Project& p) : project (p) {}

        Project& project;

        te::Edit& edit() const                   { return project.getEdit(); }

        te::AudioTrack* getSelectedTrack() const
        {
            return selectedTrack.isValid() ? te::findAudioTrackForID (edit(), selectedTrack) : nullptr;
        }

        te::Clip* getSelectedClip() const
        {
            return selectedClip.isValid() ? te::findClipForID (edit(), selectedClip) : nullptr;
        }

        void selectTrack (te::AudioTrack* t)
        {
            auto id = t != nullptr ? t->itemID : te::EditItemID();
            if (id == selectedTrack) return;
            selectedTrack = id;
            if (t != nullptr && getTrackKind (*t) != TrackKind::audio)
                project.routeMidiInputsTo (t);
            sendChangeMessage();
        }

        void selectClip (te::Clip* c)
        {
            auto id = c != nullptr ? c->itemID : te::EditItemID();
            if (c != nullptr)
                if (auto t = dynamic_cast<te::AudioTrack*> (c->getTrack()))
                    if (t->itemID != selectedTrack)
                    {
                        selectedTrack = t->itemID;
                        if (getTrackKind (*t) != TrackKind::audio)
                            project.routeMidiInputsTo (t);
                    }

            selectedClip = id;
            sendChangeMessage();
            if (onClipSelected) onClipSelected (c);
        }

        void clearSelection()
        {
            selectedClip = {};
            selectedTrack = {};
            sendChangeMessage();
        }

        /** Called by the arrangement when the user double-clicks a clip (to open its editor). */
        std::function<void (te::Clip*)> onClipSelected, onClipOpened;

        /** Per-track automation lane: shown or not, and which parameter. */
        struct LaneInfo { bool visible = false; juce::String paramID; };
        std::map<te::EditItemID, LaneInfo> automationLanes;

        LaneInfo& lane (te::Track& t)       { return automationLanes[t.itemID]; }

        /** Which main view is showing: the arrangement or the Session View (clip launcher). */
        bool isSessionShowing() const           { return sessionShowing; }
        void showSession (bool shouldShow)
        {
            if (shouldShow == sessionShowing) return;
            sessionShowing = shouldShow;
            if (onViewChanged) onViewChanged();
            sendChangeMessage();
        }
        std::function<void()> onViewChanged;

        double arrangePixelsPerBeat = 24.0;
        double arrangeGridBeats = 1.0;

    private:
        te::EditItemID selectedTrack, selectedClip;
        bool sessionShowing = false;
    };
}
