#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;
    class Project;

    /** Ableton Link: plays in time with other apps and devices on the same network (Live,
        Bitwig, phone apps, other Imps), sharing tempo, beat and, if wanted, play/stop.
        Follows the project as it is replaced (new, open). The on/off choice is remembered. */
    class LinkSync : private te::AbletonLink::Listener
    {
    public:
        explicit LinkSync (Project&);
        ~LinkSync() override;

        bool isEnabled() const;
        void setEnabled (bool);
        bool isStartStopSync() const              { return startStopSync; }
        void setStartStopSync (bool);
        int getNumPeers() const;
        /** The Link session's tempo (what everyone plays), if connected. */
        std::optional<double> getSessionTempo() const;

        /** Changes the tempo for everyone in the session (or just here, if Link is off). */
        void setBpm (double);
        /** Starts or stops: with play/stop sync, the whole session does. */
        void setPlaying (bool);

        /** Call before the project's Edit is replaced, and after. */
        void editAboutToChange();
        void editChanged();

        std::function<void()> onChange;   // peers, tempo or play state changed (message thread)

        /** Where the on/off choice is kept (nothing is saved if empty: the tests). */
        juce::File settingsFile;
        /** Reads a saved choice (and remembers the file for later changes). */
        void load (const juce::File&);
        static juce::File getDefaultSettingsFile();

    private:
        Project& project;
        te::Edit* edit = nullptr;
        bool enabled = false, startStopSync = true;
        /** The session tempo when the project was replaced: the new project's Link starts with it
            so that, rejoining, it can't push its own tempo onto the others (with only one other
            peer, both sessions are new and Link picks one of them at random). */
        std::optional<double> tempoToRejoin;

        te::AbletonLink* getLink() const;
        void attach();
        void detach();
        void save() const;

        void linkRequestedStartStopChange (bool isPlaying) override;
        void linkRequestedTempoChange (double newBpm) override;
        void linkConnectionChanged() override;
        void linkRequestedPositionChange (te::BeatDuration adjustment) override;

        JUCE_DECLARE_NON_COPYABLE (LinkSync)
    };
}
