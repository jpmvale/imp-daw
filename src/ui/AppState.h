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
        class LinkSync* link = nullptr;   // Ableton Link (owned by the main window)
        class ControllerHub* controllers = nullptr;   // Launchpad / Push (owned by the main window)

        te::Edit& edit() const                   { return project.getEdit(); }

        te::AudioTrack* getSelectedTrack() const
        {
            return selectedTrack.isValid() ? te::findAudioTrackForID (edit(), selectedTrack) : nullptr;
        }

        te::Clip* getSelectedClip() const
        {
            return selectedClip.isValid() ? te::findClipForID (edit(), selectedClip) : nullptr;
        }

        /** A group (submix folder) picked in the mixer: its effects show in the device chain. */
        te::FolderTrack* getSelectedGroup() const
        {
            if (! selectedGroup.isValid()) return nullptr;
            return dynamic_cast<te::FolderTrack*> (te::findTrackForID (edit(), selectedGroup));
        }

        void selectGroup (te::FolderTrack* f)
        {
            auto id = f != nullptr ? f->itemID : te::EditItemID();
            if (id == selectedGroup && ! selectedTrack.isValid()) return;
            selectedGroup = id;
            selectedTrack = {};
            selectedClip = {};
            extraClips.clearQuick();
            sendChangeMessage();
        }

        /** The track whose plugins the device chain shows: the selected group, else the selected track. */
        te::Track* getChainTrack() const
        {
            if (auto g = getSelectedGroup()) return g;
            return getSelectedTrack();
        }

        void selectTrack (te::AudioTrack* t)
        {
            auto id = t != nullptr ? t->itemID : te::EditItemID();
            if (id == selectedTrack && ! selectedGroup.isValid()) return;
            selectedTrack = id;
            selectedGroup = {};
            if (t != nullptr && isMidiTrack (*t))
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
                        selectedGroup = {};
                        if (isMidiTrack (*t))
                            project.routeMidiInputsTo (t);
                    }

            selectedClip = id;
            extraClips.clearQuick();
            sendChangeMessage();
            if (onClipSelected) onClipSelected (c);
        }

        //==============================================================================
        // Several clips selected at once (lasso, Shift/Cmd click, select all).
        // The primary clip is the one the editors show; the others come along for
        // copy, delete, move and duplicate.

        /** Every selected clip, the primary first. */
        juce::Array<te::Clip*> getSelectedClips() const
        {
            juce::Array<te::Clip*> out;
            if (auto c = getSelectedClip()) out.add (c);
            for (auto& id : extraClips)
                if (auto c = te::findClipForID (edit(), id))
                    out.addIfNotAlreadyThere (c);
            return out;
        }

        bool isClipSelected (const te::Clip* c) const
        {
            return c != nullptr && (c->itemID == selectedClip || extraClips.contains (c->itemID));
        }

        /** Selects these clips; the primary (or the first) is the one the editors open. */
        void setSelectedClips (const juce::Array<te::Clip*>& clips, te::Clip* primary = nullptr)
        {
            if (primary == nullptr || ! clips.contains (primary))
                primary = clips.isEmpty() ? nullptr : clips.getFirst();
            const bool primaryChanged = (primary != nullptr ? primary->itemID : te::EditItemID()) != selectedClip;
            if (primaryChanged)
                selectClip (primary);
            extraClips.clearQuick();
            for (auto c : clips)
                if (c != nullptr && c != primary)
                    extraClips.addIfNotAlreadyThere (c->itemID);
            sendChangeMessage();
        }

        /** Shift / Cmd click: adds the clip or takes it out. */
        void toggleClipSelection (te::Clip* c)
        {
            if (c == nullptr) return;
            auto clips = getSelectedClips();
            if (clips.contains (c)) clips.removeFirstMatchingValue (c);
            else                    clips.add (c);
            setSelectedClips (clips, clips.contains (getSelectedClip()) ? getSelectedClip() : c);
        }

        void clearSelection()
        {
            selectedClip = {};
            extraClips.clearQuick();
            selectedTrack = {};
            selectedGroup = {};
            sendChangeMessage();
        }

        /** Called by the arrangement when the user double-clicks a clip (to open its editor). */
        std::function<void (te::Clip*)> onClipSelected, onClipOpened;
        /** Opens the tuning editor ("Afinação") for an audio clip. */
        std::function<void (te::Clip*)> onPitchEditorOpened;
        std::function<void (te::Clip*)> onScoreOpened;   // "Ver partitura"
        /** Runs an app command by its shortcut id ("copy", "paste", "bounce"...), for menus. */
        std::function<bool (const juce::String&)> runCommand;
        bool hasClipboard = false;   ///< whether clips were copied (for menus)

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
        te::EditItemID selectedTrack, selectedClip, selectedGroup;
        juce::Array<te::EditItemID> extraClips;
        bool sessionShowing = false;
    };
}
