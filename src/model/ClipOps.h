#pragma once
#include <JuceHeader.h>
#include "model/Project.h"

namespace imp
{
    namespace te = tracktion;

    /** Working on several arrangement clips at once: copy, cut, paste, duplicate,
        move, delete, and finding the clips inside an area (the lasso).
        Track numbers are positions in Project::getTracks(); positions are song beats. */
    namespace ClipOps
    {
        /** Copied clips, independent of the project they came from. */
        struct Clipboard
        {
            struct Item
            {
                juce::ValueTree state;    ///< a copy of the clip, audio sources made absolute
                int trackOffset = 0;      ///< tracks below the first copied clip's track
                double beatOffset = 0.0;  ///< beats after the earliest copied clip
                double lengthBeats = 0.0;
                TrackKind kind = TrackKind::instrument;
            };
            std::vector<Item> items;
            double lengthBeats = 0.0;     ///< from the earliest start to the latest end
            int sourceFirstTrack = 0;     ///< the track of the first copied clip, when copied

            bool isEmpty() const          { return items.empty(); }
        };

        /** Earliest start and latest end of the clips, in beats. */
        juce::Range<double> getSpan (const juce::Array<te::Clip*>&);

        /** Arrangement clips only (Session View slots are left out). */
        juce::Array<te::Clip*> arrangementOnly (const juce::Array<te::Clip*>&);

        Clipboard copy (const juce::Array<te::Clip*>&, const juce::Array<te::AudioTrack*>& tracks);

        /** Puts the clipboard with its earliest clip at startBeat on track firstTrack. A clip whose
            track would be of another kind (audio on a MIDI track...) goes to the next suitable track
            below; with none it is skipped. Returns the new clips. */
        juce::Array<te::Clip*> paste (const Clipboard&, te::Edit&, const juce::Array<te::AudioTrack*>& tracks,
                                      int firstTrack, double startBeat);

        /** Where pasting starts: the preferred track (the selected one) when every clip fits there
            in its own kind of track, otherwise the tracks they were copied from. */
        int choosePasteTrack (const Clipboard&, const juce::Array<te::AudioTrack*>& tracks, int preferred);

        /** Copies of the clips right after the end of the selection, on the same tracks. */
        juce::Array<te::Clip*> duplicate (const juce::Array<te::Clip*>&, te::Edit&, const juce::Array<te::AudioTrack*>& tracks);

        void remove (const juce::Array<te::Clip*>&);

        /** Where each clip was when a drag began. */
        struct Origin { te::Clip::Ptr clip; double startBeat; int track; };
        std::vector<Origin> snapshot (const juce::Array<te::Clip*>&, const juce::Array<te::AudioTrack*>& tracks);

        /** Moves clips from where they were (snapshot) by beats and tracks, together. The beats are
            limited so no clip starts before 0; tracks only change when every clip lands on a track
            of its own kind. */
        void move (const std::vector<Origin>&, const juce::Array<te::AudioTrack*>& tracks, double deltaBeats, int deltaTracks);

        /** Clips touching the area: tracks firstTrack..lastTrack, beats from..to. */
        juce::Array<te::Clip*> clipsInArea (const juce::Array<te::AudioTrack*>& tracks, int firstTrack, int lastTrack,
                                            double fromBeat, double toBeat);

        /** Bounce: renders the clips (with the track's instrument and effects, all on one track) to a
            WAV in the project's audio folder and puts it on a new audio track right below, at the
            same place. The original clips are muted, not deleted. Returns the new clip, or nullptr
            with the reason in why. */
        te::WaveAudioClip* renderToAudio (Project&, const juce::Array<te::Clip*>&, juce::String* why = nullptr);

        /** Every arrangement clip of the tracks. */
        juce::Array<te::Clip*> allClips (const juce::Array<te::AudioTrack*>& tracks);
    }
}
