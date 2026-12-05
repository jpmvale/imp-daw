#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;
    class Project;

    /** Session View (clip launcher): a grid of clip slots, one column per track and
        one row per scene. Clips placed in slots loop and are launched live, in sync
        with the tempo, independently of the arrangement.

        Everything here works on the Edit, so it is saved with the project. */
    namespace Session
    {
        constexpr int defaultNumScenes = 8;

        /** Makes sure the Edit has at least `minScenes` scenes and every track has a slot per scene. */
        void ensureSlots (te::Edit&, int minScenes = defaultNumScenes);

        int getNumScenes (te::Edit&);
        te::Scene* getScene (te::Edit&, int index);
        juce::String getSceneName (te::Edit&, int index);
        void setSceneName (te::Edit&, int index, const juce::String&);
        void insertScene (te::Edit&, int index);   // -1 appends
        void deleteScene (te::Edit&, int index);

        te::ClipSlot* getSlot (te::AudioTrack&, int sceneIndex);
        te::Clip* getClip (te::AudioTrack&, int sceneIndex);

        /** Creates an empty clip of the right kind for the track (MIDI or step pattern). */
        te::Clip* createClip (Project&, te::AudioTrack&, int sceneIndex);

        /** Copies any clip (from the arrangement or another slot) into a slot,
            replacing what was there. The copy starts at 0 and loops. */
        te::Clip* copyClipToSlot (te::Clip&, te::AudioTrack&, int sceneIndex);

        /** Imports an audio or MIDI file straight into a slot. */
        te::Clip* importFileToSlot (Project&, te::AudioTrack&, int sceneIndex, const juce::File&);

        /** Moves a slot clip to another slot (copy + delete). */
        te::Clip* moveClipToSlot (te::Clip&, te::AudioTrack&, int sceneIndex);

        /** Copies a clip into the first empty slot of its track (adding a scene if needed). */
        te::Clip* copyClipToFirstFreeSlot (te::Clip&);

        /** Copies every clip of a scene into the arrangement at `start`, looped to the
            length of the longest clip in the scene. Returns that length (0 if the scene is empty). */
        te::BeatDuration copySceneToArrangement (te::Edit&, int sceneIndex, te::BeatPosition start);

        /** The first bar line after the last clip in the arrangement. */
        te::BeatPosition getArrangementEnd (te::Edit&);

        //==============================================================================
        // Playback
        enum class SlotState { empty, stopped, queued, playing, stopping };
        SlotState getState (te::ClipSlot&);

        /** 0..1 position within the clip's loop while it plays. */
        double getProgress (te::Clip&);

        /** For a playing slot clip: the beat inside the clip's content (loop start + position). */
        std::optional<double> getContentBeat (te::Clip&);

        /** Launches a clip (stopping the others on its track), starting the transport if needed. */
        void launchClip (te::Clip&);
        void stopTrack (te::AudioTrack&);
        void launchScene (te::Edit&, int sceneIndex);
        void stopAll (te::Edit&);

        /** True if this track is playing its slots instead of the arrangement. */
        bool isTrackInSession (te::AudioTrack&);
        bool isAnyTrackInSession (te::Edit&);

        /** Stops every launched clip and makes all tracks play the arrangement again. */
        void backToArrangement (te::Edit&);

        //==============================================================================
        // Launch quantisation
        struct QuantisationOption { te::LaunchQType type; juce::String name; };
        const std::vector<QuantisationOption>& getQuantisationOptions();
        te::LaunchQType getQuantisation (te::Edit&);
        void setQuantisation (te::Edit&, te::LaunchQType);
    }
}
