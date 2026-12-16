#pragma once
#include <JuceHeader.h>
#include "model/DrumKit.h"
#include "model/SamplerInstrument.h"
#include "model/MidiLearn.h"

namespace imp
{
    class LoudnessMeterPlugin;
    class UndoHistory;
    namespace te = tracktion;

    /** What a track is for. Stored on the track's state so it survives save/load. */
    enum class TrackKind { instrument, drums, audio, returnBus };

    TrackKind getTrackKind (const te::AudioTrack&);
    juce::String getTrackKindName (TrackKind);

    /** Instrument and drum tracks take MIDI (keyboard, MIDI clips); audio and return tracks don't. */
    bool isMidiTrack (const te::AudioTrack&);

    /** The built-in effects offered in the UI: display name + Tracktion type name. */
    struct EffectType { juce::String displayName, xmlTypeName, category; };
    /** The Imp's own effects, in menu order, each with the submenu it goes in. */
    const std::vector<EffectType>& getBuiltInEffects();

    /** Owns the Edit (the song) and implements every editing operation the UI uses,
        so the same logic can be exercised headlessly from the tests. */
    class Project
    {
    public:
        explicit Project (te::Engine&);
        ~Project();

        te::Engine& engine;

        te::Edit& getEdit() const noexcept           { jassert (edit != nullptr); return *edit; }
        te::TransportControl& getTransport() const   { return edit->getTransport(); }
        juce::UndoManager& getUndoManager() const     { return edit->getUndoManager(); }

        //==============================================================================
        // File handling
        void createNew (bool withDemoContent = true);
        juce::Result load (const juce::File&);
        juce::Result save();
        juce::Result saveAs (const juce::File&);
        juce::File getFile() const                    { return file; }
        bool hasFile() const                          { return file != juce::File(); }
        /** A new project nobody has touched yet (nothing to save when replacing it). */
        bool isUntouched() const                      { return ! hasFile() && ! recovered && ! edit->getUndoManager().canUndo(); }
        juce::String getName() const;

        /** Renders the whole song (or the loop range if loopOnly) to a WAV file. */
        juce::Result exportWav (const juce::File&, bool loopOnly = false);

        static constexpr const char* fileExtension = ".impdaw";

        //==============================================================================
        // Crash recovery: while there are unsaved changes, a copy is written every minute.
        // Saving, or closing without saving, removes it, so a copy left behind means Imp
        // did not close properly and the work can be recovered at the next start.
        struct RecoveryCopy
        {
            juce::File copy, original;   // original is empty for a project never saved
            juce::String name;
            juce::Time time;
        };
        static juce::File getRecoveryDirectory();
        static void setRecoveryDirectory (const juce::File&);   // tests
        /** Writes the copy if the project changed since the last one. Returns true if written. */
        bool writeRecoveryCopy();
        void clearRecoveryCopy();
        juce::File getRecoveryFile() const;
        static juce::Array<RecoveryCopy> findRecoveryCopies();
        /** Opens a copy (marked as changed, so it must be saved) and removes it from the folder. */
        juce::Result recover (const RecoveryCopy&);

        /** Called after a new Edit has been created/loaded, so UI can rebuild. */
        std::function<void()> onEditChanged;
        /** Called just before the current Edit is replaced: anything holding its objects must let go. */
        std::function<void()> onEditAboutToChange;

        //==============================================================================
        // Tracks
        te::AudioTrack* addInstrumentTrack (const juce::String& name = {});
        te::AudioTrack* addDrumTrack (const juce::String& name = {});
        te::AudioTrack* addAudioTrack (const juce::String& name = {});
        /** An instrument track that plays a sound across the keyboard (empty until a sound is loaded). */
        te::AudioTrack* addSamplerTrack (const juce::File& sound = {}, int rootNote = 60, const juce::String& name = {});
        /** A sampler track with the built-in 808 bass, mono with glide. */
        te::AudioTrack* add808Track (const juce::String& name = {});
        /** A track with Imp's wavetable synth, starting from one of its presets. */
        te::AudioTrack* addWavetableTrack (int preset = 1, const juce::String& name = {});
        /** A track with Imp's granular synth, starting from one of its presets. */
        te::AudioTrack* addGranularTrack (int preset = 0, const juce::String& name = {});
        /** Drum tracks: which built-in kit plays (DrumKit::getKitIds()). Swaps the sounds, keeps the patterns. */
        juce::String getDrumKit (te::AudioTrack&) const;
        bool setDrumKit (te::AudioTrack&, const juce::String& kitId);
        /** A sampler track with one of the built-in instruments (InstrumentLibrary id: "piano"...). */
        te::AudioTrack* addLibraryInstrumentTrack (const juce::String& id);
        static SamplerInstrument* getSampler (te::AudioTrack&);
        void deleteTrack (te::AudioTrack&);

        /** A return (aux) track: every other track gets a send to it, starting silent.
            effectXmlType is the effect placed on it (e.g. reverb), or empty for none. */
        te::AudioTrack* addReturnTrack (const juce::String& effectXmlType, const juce::String& name = {});
        juce::Array<te::AudioTrack*> getReturnTracks() const;
        int getReturnBus (te::AudioTrack&) const;                       // -1 if not a return track
        te::AuxSendPlugin* getSend (te::AudioTrack&, int bus) const;
        float getSendDb (te::AudioTrack&, int bus) const;               // -100 when off
        void setSendDb (te::AudioTrack&, int bus, float db);
        static constexpr float sendOffDb = -100.0f;
        juce::Array<te::AudioTrack*> getTracks() const;

        //==============================================================================
        // Groups: a folder whose tracks are summed into one bus (own volume, pan, effects)
        te::FolderTrack* createGroup (const juce::Array<te::AudioTrack*>&, const juce::String& name = {});
        /** Moves the tracks back out of the group and deletes the group (and its effects). */
        void ungroup (te::FolderTrack&);
        void moveToGroup (te::AudioTrack&, te::FolderTrack*);    // nullptr = out of any group
        juce::Array<te::FolderTrack*> getGroups() const;
        static te::FolderTrack* getGroup (const te::AudioTrack&);
        static juce::Array<te::AudioTrack*> getGroupTracks (te::FolderTrack&);
        /** Tracks and groups in mixer order (a group comes right before its tracks). */
        juce::Array<te::Track*> getMixerTracks() const;

        static te::VolumeAndPanPlugin* getVolumePlugin (te::Track&);
        static te::LevelMeterPlugin* getLevelMeter (te::Track&);

        //==============================================================================
        // Clips
        te::MidiClip* addMidiClip (te::AudioTrack&, te::BeatPosition start, te::BeatDuration length);
        te::StepClip* addStepClip (te::AudioTrack&, te::BeatPosition start, te::BeatDuration length);
        te::WaveAudioClip* importAudio (te::AudioTrack&, const juce::File&, te::TimePosition start);
        /** Reads a standard MIDI file (all its tracks merged) into a new MIDI clip. */
        te::MidiClip* importMidi (te::AudioTrack&, const juce::File&, te::BeatPosition start);
        te::Clip* addDefaultClip (te::AudioTrack&, te::BeatPosition start);
        te::Clip* duplicateClip (te::Clip&);
        /** Where audio Imp makes for the project goes (joined clips, frozen tracks):
            next to the project file, or in the app's folder while it is unsaved. */
        juce::File getAudioFolder() const;
        void deleteClip (te::Clip&);

        /** Moves the end of the song so it covers every clip plus one bar. */
        te::TimeDuration getSongLength() const;

        //==============================================================================
        // Effects / instruments
        te::Plugin* addEffect (te::Track&, const juce::String& xmlTypeName);
        static bool isMidiEffect (te::Plugin&);       // arpeggiator / chords: placed before the instrument
        juce::Array<te::Plugin*> getUserPlugins (te::Track&) const;   // instrument + effects (not volume/meter)

        /** Sidechain: the compressor reacts to another track (e.g. the kick ducks the bass).
            nullptr turns it back into a normal compressor. */
        void setSidechainSource (te::Plugin& compressor, te::AudioTrack* source);
        te::AudioTrack* getSidechainSource (te::Plugin&) const;
        /** Adds a compressor set up for ducking (fast attack, high ratio) fed by source. */
        te::Plugin* addSidechainCompressor (te::Track& target, te::AudioTrack& source);

        /** The limiter on the master bus (new projects start with it on). */
        te::Plugin* getMasterLimiter() const;
        LoudnessMeterPlugin* getLoudnessMeter() const;   // at the end of the master bus
        void setMasterLimiterEnabled (bool);

        //==============================================================================
        // Transport / tempo
        double getBpm() const;
        void setBpm (double);
        bool isMetronomeOn() const;
        void setMetronome (bool);
        bool isLooping() const;
        void setLooping (bool);
        void setLoopRangeBars (int startBar, int numBars);

        //==============================================================================
        // Recording
        /** Punch in/out: records only inside the region marked on the ruler (the loop range).
            Loop playback and punch use the same region, so turning one on turns the other off. */
        bool isPunchInOut() const;
        void setPunchInOut (bool);

        /** Freezing renders a track (instrument and effects) to audio and switches its plugins off
            to save CPU. Editing a clip on a frozen track unfreezes it again. */
        bool isFrozen (const te::AudioTrack&) const;
        juce::Result setFrozen (te::AudioTrack&, bool);
        /** Called after a track is unfrozen because one of its clips was edited. */
        std::function<void (te::AudioTrack&)> onTrackUnfrozenByEdit;

        /** What recording MIDI over a loop does with each pass: keep it as a new take
            (choose/comp later) or add the notes to what's already there. */
        enum class LoopRecordMode { takes, overdub };
        LoopRecordMode getLoopRecordMode() const;
        void setLoopRecordMode (LoopRecordMode);
        te::BeatPosition snapBeat (te::BeatPosition, double gridBeats) const;

        //==============================================================================
        // MIDI input
        /** Sends every MIDI input (hardware and on-screen keyboard) to this track. */
        void routeMidiInputsTo (te::AudioTrack*);
        te::AudioTrack* getMidiTargetTrack() const;
        /** Arms a track for recording. Any number of tracks can be armed and record together;
            an audio track without an input gets the first free one. */
        void setTrackArmed (te::AudioTrack&, bool);
        bool isTrackArmed (te::AudioTrack&) const;
        juce::Array<te::AudioTrack*> getArmedTracks() const;

        //==============================================================================
        // Audio inputs: each audio track records from its own input
        /** The audio interface's inputs: each channel alone ("mono") and in stereo pairs. */
        juce::StringArray getAudioInputNames() const;
        /** The input this audio track records from ("" = none). Kept in the project. */
        juce::String getTrackInput (const te::AudioTrack&) const;
        void setTrackInput (te::AudioTrack&, const juce::String& inputName);
        /** An input no other audio track is using (or the first one). */
        juce::String suggestInputFor (const te::AudioTrack&) const;
        /** Old name: gives the track an input (the stored one, or a free one). */
        void routeAudioInputTo (te::AudioTrack*);

        /** Hearing the input through the track: automatic = while armed (default), on = always, off. */
        enum class Monitor { automatic, on, off };
        Monitor getTrackMonitor (const te::AudioTrack&) const;
        void setTrackMonitor (te::AudioTrack&, Monitor);

        /** Count-in before recording starts: 0, 1 or 2 bars. An app setting (all projects). */
        int getCountInBars() const;
        void setCountInBars (int);

        /** Enables all MIDI inputs and re-routes them (call after devices change). */
        void refreshMidiInputs();

        static constexpr const char* onScreenKeyboardName = "Teclado do Imp";
        te::MidiInputDevice* getOnScreenKeyboardDevice() const;

        /** A level meter on the master bus (added to every Edit). */
        te::LevelMeterPlugin* getMasterMeter() const;

        /** Controller knobs/faders mapped to parameters (saved with the project). */
        MidiLearn& getMidiLearn()                     { return *midiLearn; }
        /** Names of the undo steps and jumping between them (the history panel). */
        UndoHistory& getUndoHistory()                 { return *undoHistory; }
        bool hasUndoHistory() const                   { return undoHistory != nullptr; }

    private:
        bool recovered = false;
        std::unique_ptr<te::Edit> edit;
        std::unique_ptr<MidiLearn> midiLearn;
        juce::File file;
        juce::String recoveryID { juce::Uuid().toString() };
        juce::int64 lastRecoveryHash = 0;
        te::EditItemID midiTargetID;
        int trackCounter = 0;

        struct RecordingListener;
        std::unique_ptr<RecordingListener> recordingListener;
        struct FreezeGuard;
        std::unique_ptr<FreezeGuard> freezeGuard;
        std::unique_ptr<UndoHistory> undoHistory;
        void applyLoopRecordMode();
        void restoreTrackInputs();

        void setEdit (std::unique_ptr<te::Edit>);
        void releaseEdit();   // stops it, tells the UI (onEditAboutToChange) and deletes it
        JUCE_DECLARE_WEAK_REFERENCEABLE (Project)
        void prepareEdit();
        void completeTracks();
        void addDrumKit (te::AudioTrack&, te::StepClip*);
        void addDemoContent();
        void ensureSends();
        juce::String nextTrackName (const juce::String& base);
        te::AudioTrack* insertTrack (const juce::String& name, TrackKind);
    };
}
