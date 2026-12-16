// "Imp Teste": a VST3 effect that exists only to test the plugin sandbox. It doubles the
// sound (gain x 4, gain starts at 0.5), adds 0.25 from each note-on, can write the song's
// tempo into the right channel, can move its own gain, and can crash or hang on purpose.
#include <juce_audio_processors/juce_audio_processors.h>

class ImpTestProcessor : public juce::AudioProcessor
{
public:
    ImpTestProcessor()
        : AudioProcessor (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo(), true)
                                           .withOutput ("Out", juce::AudioChannelSet::stereo(), true))
    {
        addParameter (gain = new juce::AudioParameterFloat (juce::ParameterID { "gain", 1 }, "Gain", 0.0f, 1.0f, 0.5f));
        addParameter (tempo = new juce::AudioParameterBool (juce::ParameterID { "tempo", 1 }, "Tempo", false));
        addParameter (automatic = new juce::AudioParameterBool (juce::ParameterID { "auto", 1 }, "Auto", false));
        addParameter (crash = new juce::AudioParameterBool (juce::ParameterID { "crash", 1 }, "Crash", false));
        addParameter (hang = new juce::AudioParameterBool (juce::ParameterID { "hang", 1 }, "Hang", false));
    }

    const juce::String getName() const override             { return "Imp Teste"; }
    bool acceptsMidi() const override                        { return true; }
    bool producesMidi() const override                       { return false; }
    double getTailLengthSeconds() const override             { return 0.0; }
    int getNumPrograms() override                            { return 1; }
    int getCurrentProgram() override                         { return 0; }
    void setCurrentProgram (int) override                    {}
    const juce::String getProgramName (int) override         { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    bool hasEditor() const override                          { return true; }
    juce::AudioProcessorEditor* createEditor() override      { return new juce::GenericAudioProcessorEditor (*this); }

    bool isBusesLayoutSupported (const BusesLayout& layout) const override
    {
        return layout.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
            && layout.getMainInputChannelSet() == juce::AudioChannelSet::stereo();
    }

    void prepareToPlay (double, int) override               { movedGain = false; }
    void releaseResources() override                         {}

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        if (*crash)
        {
            volatile int* nowhere = nullptr;
            *nowhere = 1;   // crashes on purpose
        }
        while (*hang)
            juce::Thread::sleep (5);   // never answers again

        if (*automatic && ! movedGain)
        {
            movedGain = true;
            gain->setValueNotifyingHost (0.9f);   // the plugin moves its own knob
        }

        buffer.applyGain (*gain * 4.0f);

        for (const auto m : midi)
            if (m.getMessage().isNoteOn())
                for (int c = 0; c < buffer.getNumChannels(); ++c)
                    for (int i = m.samplePosition; i < buffer.getNumSamples(); ++i)
                        buffer.addSample (c, i, 0.25f);

        if (*tempo && buffer.getNumChannels() > 1)
            if (auto head = getPlayHead())
                if (auto pos = head->getPosition())
                    if (auto bpm = pos->getBpm())
                        for (int i = 0; i < buffer.getNumSamples(); ++i)
                            buffer.setSample (1, i, (float) (*bpm / 1000.0));
    }

    void getStateInformation (juce::MemoryBlock& dest) override
    {
        juce::MemoryOutputStream out (dest, false);
        out.writeString ("imp-teste");
        out.writeFloat (gain->get());
    }

    void setStateInformation (const void* data, int size) override
    {
        juce::MemoryInputStream in (data, (size_t) size, false);
        if (in.readString() == "imp-teste")
            *gain = in.readFloat();
    }

private:
    juce::AudioParameterFloat* gain = nullptr;
    juce::AudioParameterBool* tempo = nullptr;
    juce::AudioParameterBool* automatic = nullptr;
    juce::AudioParameterBool* crash = nullptr;
    juce::AudioParameterBool* hang = nullptr;
    bool movedGain = false;
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ImpTestProcessor();
}
