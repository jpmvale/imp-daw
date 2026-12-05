#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;
    class Project;

    /** MIDI learn: knobs and faders of a MIDI controller drive any parameter (plugin knobs,
        track volume and pan). The mappings live in the Edit's state, so they are saved with
        the project. Incoming CCs arrive on the MIDI thread and are applied on the message thread. */
    class MidiLearn : private juce::MidiInputCallback, private juce::AsyncUpdater
    {
    public:
        explicit MidiLearn (Project&);
        ~MidiLearn() override;

        /** The next CC that arrives gets mapped to this parameter. */
        void startLearning (te::AutomatableParameter&);
        void cancelLearning();
        te::AutomatableParameter* getLearningParameter() const    { return learning.get(); }

        /** Applies a message as if it came from a controller (message thread). */
        void handleMidi (const juce::MidiMessage&);

        bool getMapping (te::AutomatableParameter&, int& channel, int& controller) const;
        void removeMapping (te::AutomatableParameter&);
        void addMapping (te::AutomatableParameter&, int channel, int controller);
        int getNumMappings() const;

        /** Called after a mapping is learnt or removed. */
        std::function<void()> onChange;

    private:
        Project& project;
        te::AutomatableParameter::Ptr learning;
        juce::CriticalSection pendingLock;
        juce::Array<juce::MidiMessage> pending;

        juce::ValueTree getState (bool create) const;
        te::AutomatableParameter* findParameter (const juce::ValueTree& mapping) const;
        static juce::String getOwnerID (te::AutomatableParameter&);

        void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;
        void handleAsyncUpdate() override;

        JUCE_DECLARE_NON_COPYABLE (MidiLearn)
    };
}
