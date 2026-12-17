#pragma once
#include <JuceHeader.h>
#include <map>

namespace imp
{
    namespace te = tracktion;

    /** Names every undo step after what it changed ("Clipe movido", "3 notas apagadas",
        "Efeito: Reverb"...), so the history panel can list them, and jumps back or forward
        to any step.

        The Imp opens a transaction before each action without naming it. This watches the
        Edit's tree: what changes between two undo-manager notifications belongs to the
        transaction that is open, and the most important change names it. Steps named
        explicitly (beginNewTransaction ("...")) keep their name. */
    class UndoHistory : private juce::ValueTree::Listener,
                        private juce::ChangeListener
    {
    public:
        explicit UndoHistory (te::Edit&);
        ~UndoHistory() override;

        /** Every step, oldest first: the ones that can be undone, then the ones that can be
            redone. getCurrentIndex() is the last step in effect (-1 = nothing done yet). */
        juce::StringArray getSteps() const;
        int getCurrentIndex() const;

        /** Undoes or redoes until step index is the last one in effect (-1 = before the first). */
        void goTo (int index);

        /** Names the open transaction now instead of waiting for the undo manager's message
            (the tests change things and read the names in the same breath). */
        void flush();

        /** The name a step without a name gets. */
        static juce::String unnamed();

        /** Keeps what changed in steps that get no name (the interface test, to see why). */
        static void setLogging (bool shouldLog)   { logging = shouldLog; }
        juce::String getUnnamedChanges (int step) const;

    private:
        // In order of importance: the most important change in a step names it
        // (a tempo change moves every clip in time, so it outranks clip changes)
        enum class Kind { other, trackEdit, pluginParam, rename, marker, automation, steps, noteEdit,
                          clipEdit, clipResize, clipMove, noteRemoved, noteAdded, pluginRemoved, pluginAdded,
                          clipRemoved, clipAdded, tempo, timeSig, trackRemoved, trackAdded };

        static constexpr int numKinds = (int) Kind::trackAdded + 1;

        struct Event
        {
            Kind kind;
            juce::ValueTree tree;
            juce::String detail;
        };

        void record (Kind, const juce::ValueTree&, const juce::String& detail = {});
        void logChange (const juce::String&);
        void nameOpenTransaction (bool sameStepAsBefore);
        void startStep();
        void add (const Event&);
        static juce::String describe (Kind, int count, const Event& first);
        static juce::String pluginName (const juce::ValueTree& plugin);

        void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
        void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override;
        void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override;
        void changeListenerCallback (juce::ChangeBroadcaster*) override;

        static bool logging;
        std::map<int, juce::StringArray> otherChanges;   // by step index, when logging
        te::Edit& edit;
        juce::UndoManager& undoManager;
        juce::ValueTree root;

        // Changes not yet added to a step: the first action of a step changes the tree before the
        // undo manager opens the step. pendingStep is the undo depth that step will have.
        std::vector<Event> pending;
        int pendingStep = -1;

        // The step being named, as changes arrive (several actions in one step rename it each
        // time, so it has its name even if another step starts before the undo manager's message)
        struct Stats
        {
            juce::Array<juce::ValueTree> trees;   // distinct things changed (up to 1000)
            int more = 0;                         // beyond those
            Event first;
            bool any = false;
        };
        std::array<Stats, numKinds> stats;
        juce::StringArray addedClips, removedClips;   // a clip taken off one track and put on another moved
        int namedDepth = -1;
        const void* namedFirstAction = nullptr;
        int namedActions = 0;
        juce::String namedAs;
        bool explicitName = false;
        bool checkStep = true;   // the step may have changed since the last change seen

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UndoHistory)
    };
}
