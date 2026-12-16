#pragma once
#include <JuceHeader.h>
#include <map>

namespace imp
{
    namespace te = tracktion;

    /** A third-party plugin (VST3/AU) that runs in its own process. If it crashes or hangs,
        only that process goes: the Imp keeps playing, the plugin goes quiet (its audio passes
        through) and its card offers to reload it.

        Audio, MIDI, the song position and parameter changes go through shared memory, one
        round trip per audio block: the audio thread wakes the plugin's process and waits for
        its answer. Loading, state and the editor go through a pipe. The plugin's editor opens
        in a window of its own process.

        The project stores the same properties as an in-process plugin (type "impSandbox"
        instead of "vst"), so a plugin moves in and out of isolation keeping its sound and its
        automation. */
    class SandboxedPlugin : public te::Plugin,
                            private juce::AsyncUpdater,
                            private juce::Timer
    {
    public:
        SandboxedPlugin (te::PluginCreationInfo);
        ~SandboxedPlugin() override;

        static const char* xmlTypeName;
        static const char* getPluginName()                  { return "Plugin isolado"; }
        /** The state of a new isolated plugin for a scanned description. */
        static juce::ValueTree create (const juce::PluginDescription&);

        juce::String getName() const override               { return desc.name; }
        juce::String getPluginType() override               { return xmlTypeName; }
        juce::String getShortName (int) override            { return desc.name; }
        juce::String getSelectableDescription() override    { return desc.name; }
        juce::String getVendor() override                   { return desc.manufacturerName; }

        bool isSynth() override                             { return desc.isInstrument; }
        bool takesMidiInput() override                      { return desc.isInstrument || acceptsMidi.load(); }
        bool producesAudioWhenNoAudioInput() override       { return true; }
        bool noTail() override                              { return false; }
        BusLayout getBusses() const override                { return BusLayout::singleStereoInOut(); }
        int getNumOutputChannelsGivenInputs (int) override  { return 2; }
        double getLatencySeconds() override;
        double getTailLength() const override               { return 2.0; }

        void initialise (const te::PluginInitialisationInfo&) override;
        void deinitialise() override {}
        void reset() override {}
        void applyToBuffer (const te::PluginRenderContext&) override;
        void flushPluginStateToValueTree() override;
        void restorePluginStateFromValueTree (const juce::ValueTree&) override;

        //==============================================================================
        enum class Status
        {
            starting,   // the process is opening the plugin
            running,
            crashed,    // the process died
            hung,       // the plugin stopped answering (its process was closed)
            failed,     // the plugin couldn't be opened
            off         // safe mode: not loaded on purpose
        };
        Status getStatus() const                            { return status.load(); }
        /** What went wrong, in words for the card ("" when running). */
        juce::String getProblem() const                     { return problem; }
        /** Starts a new process with the last saved state (after a crash or hang). */
        void restart();
        /** Pumps the message loop until the plugin is running or has failed (tests). */
        bool waitUntilStarted (int timeoutMs);

        void showEditor();
        void hideEditor();
        bool isEditorShowing() const                        { return editorShowing.load(); }

        const juce::PluginDescription& getDescription() const { return desc; }
        /** Asks the process for the plugin's state now (empty if it isn't running). */
        juce::MemoryBlock fetchState (int timeoutMs = 5000);
        /** Blocks that went out silent because the plugin answered late or not at all. */
        int getMissedBlocks() const                         { return missedBlocks.load(); }
        /** The plugin's process id (0 when none), for tests. */
        int getProcessId() const;

        /** Called when the status changes (message thread). */
        std::function<void()> onStatusChange;

        struct Process;   // the child process, its pipe and the shared memory

    private:
        juce::PluginDescription desc;
        juce::ReferenceCountedObjectPtr<Process> process;
        std::atomic<Status> status { Status::starting };
        std::atomic<bool> acceptsMidi { false }, editorShowing { false }, hangReported { false }, editorWanted { false };
        bool wasInEdit = false, closedOutOfEdit = false;   // message thread
        int ticksOutOfEdit = 0;
        std::atomic_flag processing = ATOMIC_FLAG_INIT;
        std::atomic<int> latencySamples { 0 }, missedBlocks { 0 };
        std::atomic<double> preparedRate { 0.0 };
        std::atomic<int> preparedBlock { 0 };
        juce::MemoryBlock savedState;   // what a new process starts with
        juce::String problem;
        double lastAnswerMs = 0.0;      // audio thread
        te::MPESourceID midiSourceID = te::createUniqueMPESourceID();
        std::array<std::array<bool, 128>, 16> activeNotes {};   // audio thread
        std::unique_ptr<te::tempo::Sequence::Position> position, loopStart, loopEnd;

        struct Param
        {
            te::AutomatableParameter::Ptr param;
            int index = 0;                      // in the plugin
            std::atomic<float> sent { -1.0f };  // last value the process has
            juce::String text;                  // the plugin's own text for textValue
            float textValue = -1.0f;
        };
        std::vector<std::unique_ptr<Param>> params;   // built once, on the message thread
        std::map<int, Param*> paramByIndex;
        std::atomic<int> numParamsReady { 0 };        // how many of them the audio thread uses

        void start();
        void loaded (const juce::ValueTree& reply);
        void setStatus (Status, const juce::String& why);
        void prepareIfNeeded (double rate, int blockSize);
        void syncParameters();
        void processDied();
        void handleAsyncMessage (const juce::ValueTree&);
        void handleAsyncUpdate() override;   // the audio thread found the plugin hung
        void timerCallback() override;       // notices a process that is gone
        void valueTreeParentChanged (juce::ValueTree&) override;
        bool processChunk (const te::PluginRenderContext&, int offset, int numSamples, bool firstChunk);
        juce::ValueTree createLoadMessage();

        friend struct Process;
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SandboxedPlugin)
    };

    namespace PluginSandbox
    {
        /** If this process was started to run a sandboxed plugin, starts doing so and returns
            true: the caller then runs the message loop, and quit is called when it should end. */
        bool startChildIfRequested (const juce::String& commandLine, std::function<void()> quit);
        bool isChildCommandLine (const juce::String& commandLine);
        /** Closes the plugin of a child process (from the app's shutdown). */
        void stopChild();
        /** Child processes write what they do to this file (tests, for diagnosing CI). */
        void setChildLog (const juce::File&);
        void childLog (const juce::String&);

        /** Whether new third-party plugins run in their own process (default on). Kept in
            Imp's settings folder. */
        bool isEnabled();
        void setEnabled (bool);
        void setSettingsFile (const juce::File&);   // tests

        /** The program started for each plugin: this app itself (tests start ImpTests). */
        void setExecutable (const juce::File&);
        juce::File getExecutable();

        /** A new plugin for a scanned description: isolated when enabled, else Tracktion's own. */
        te::Plugin::Ptr createPlugin (te::Edit&, const juce::PluginDescription&);
        /** Moves a third-party plugin into its own process or back into the Imp, keeping its
            settings, automation and place in the chain. Returns the new plugin. */
        te::Plugin::Ptr setIsolated (te::Plugin&, bool isolated);
        bool isThirdParty (const te::Plugin&);
        bool isIsolated (const te::Plugin&);
        /** Isolated plugins that crashed or hung, to reload them all. */
        juce::Array<SandboxedPlugin*> getStopped (te::Edit&);

        /** Plugins that crashed or hung since the last call, for telling the user once. */
        struct Report { juce::String plugin, track, problem; };
        juce::Array<Report> takeReports();
    }
}
