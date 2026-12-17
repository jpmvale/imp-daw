#pragma once
#include <JuceHeader.h>
#include "model/Language.h"

namespace imp
{
    namespace te = tracktion;

    /** An LFO that follows the song: when the transport plays, its phase comes from the beat
        position, so a 1/4 wobble always lands on the beat, even after jumping around.
        Stopped (or in "Livre"), it runs free at the rate in Hz. */
    struct TempoLfo
    {
        enum class Shape { sine = 0, triangle, sawUp, sawDown, square, random };

        static juce::StringArray getRateNames();    // "Livre", "4 compassos", ... "1/32", "1/8T", "1/8."
        static juce::StringArray getShapeNames();
        /** Length of one LFO cycle in beats for a rate index (0 for "Livre"). */
        static double getCycleBeats (int rateIndex, int beatsPerBar);
        /** -1..1 for a phase 0..1; the random shape uses the cycle number for a repeatable value. */
        static float shapeValue (Shape, double phase, juce::int64 cycle);

        void initialise (te::Edit&, double sampleRate);
        void reset();

        /** Call once per block; then next() gives the cycle position (0..1, plus whole cycles)
            for each sample. phaseOffset is in cycles (0..1). */
        void startBlock (const te::PluginRenderContext&, int rateIndex, float freeHz);
        double next();

    private:
        std::unique_ptr<te::tempo::Sequence::Position> tempoPosition;
        double sampleRate = 44100.0, position = 0.0, step = 0.0;
    };

    /** Lo-fi: everything that makes a sound older or cheaper. Bit depth and sample rate
        reduction (the bitcrusher), tape wow and flutter, hiss, vinyl crackle, a little drive
        and a tone knob. The wobble needs a short delay line, so the effect has a fixed 4 ms
        latency (reported, so the track stays in time). */
    class LoFiPlugin : public te::Plugin
    {
    public:
        LoFiPlugin (te::PluginCreationInfo);
        ~LoFiPlugin() override;

        static const char* getPluginName()                  { return "Lo-fi"; }
        static const char* xmlTypeName;

        juce::String getName() const override               { return "Lo-fi"; }
        juce::String getPluginType() override               { return xmlTypeName; }
        juce::String getShortName (int) override            { return "Lo-fi"; }
        juce::String getSelectableDescription() override    { return getName(); }

        void initialise (const te::PluginInitialisationInfo&) override;
        void deinitialise() override {}
        void reset() override;
        double getLatencySeconds() override                 { return latencySamples / sampleRate; }
        int getNumOutputChannelsGivenInputs (int) override  { return 2; }
        BusLayout getBusses() const override                { return BusLayout::singleStereoInOut(); }
        void applyToBuffer (const te::PluginRenderContext&) override;
        void restorePluginStateFromValueTree (const juce::ValueTree&) override;

        /** The wobble's centre delay (whole samples, about 4 ms): the latency. */
        int getLatencySamples() const                       { return latencySamples; }

        juce::CachedValue<float> bitsValue, rateValue, wowValue, flutterValue, hissValue, crackleValue,
                                 driveValue, toneValue, mixValue, outputValue;
        te::AutomatableParameter::Ptr bitsParam, rateParam, wowParam, flutterParam, hissParam, crackleParam,
                                      driveParam, toneParam, mixParam, outputParam;

    private:
        double sampleRate = 44100.0;
        juce::AudioBuffer<float> delayLine;
        int writePos = 0, latencySamples = 0;
        double wowPhase = 0.0, flutterPhase = 0.0, holdPhase = 1.0;
        float held[2] {}, toneState[2][2] {}, hissState[2] {}, crackle[2] {}, crackleDecay = 0.0f, drift = 0.0f, driftTarget = 0.0f;
        int driftCountdown = 0;
        juce::Random random { 1234 };

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LoFiPlugin)
    };

    /** Auto-filtro: a resonant filter whose cutoff moves with an LFO in time with the song
        (or freely in Hz) and with the input's own loudness (the "envelope", for funk wah). */
    class AutoFilterPlugin : public te::Plugin
    {
    public:
        AutoFilterPlugin (te::PluginCreationInfo);
        ~AutoFilterPlugin() override;

        static const char* getPluginName()                  { return "Auto-filtro"; }
        static const char* xmlTypeName;

        juce::String getName() const override               { return "Auto-filtro"_t; }
        juce::String getPluginType() override               { return xmlTypeName; }
        juce::String getShortName (int) override            { return "AutoF"; }
        juce::String getSelectableDescription() override    { return getName(); }

        void initialise (const te::PluginInitialisationInfo&) override;
        void deinitialise() override {}
        void reset() override;
        int getNumOutputChannelsGivenInputs (int) override  { return 2; }
        BusLayout getBusses() const override                { return BusLayout::singleStereoInOut(); }
        void applyToBuffer (const te::PluginRenderContext&) override;
        void restorePluginStateFromValueTree (const juce::ValueTree&) override;

        static juce::StringArray getTypeNames();   // Passa-baixa, Passa-alta, Passa-banda

        juce::CachedValue<float> typeValue, cutoffValue, resonanceValue, depthValue, rateValue, hzValue,
                                 shapeValue, phaseValue, envelopeValue, mixValue;
        te::AutomatableParameter::Ptr typeParam, cutoffParam, resonanceParam, depthParam, rateParam, hzParam,
                                      shapeParam, phaseParam, envelopeParam, mixParam;

        /** Cutoff in Hz right now (for the screen). */
        float getCurrentCutoff() const                      { return shownCutoff.load(); }

    private:
        TempoLfo lfo;
        juce::dsp::StateVariableTPTFilter<float> filter;
        double sampleRate = 44100.0;
        float envelope = 0.0f;
        std::atomic<float> shownCutoff { 1000.0f };

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AutoFilterPlugin)
    };

    /** Auto-pan e tremolo: the volume of each side follows an LFO in time with the song. In
        Pan mode the sides move in opposite directions (the sound goes left and right); in
        Tremolo both move together (the volume pulses). */
    class AutoPanPlugin : public te::Plugin
    {
    public:
        AutoPanPlugin (te::PluginCreationInfo);
        ~AutoPanPlugin() override;

        static const char* getPluginName()                  { return "Auto-pan e tremolo"; }
        static const char* xmlTypeName;

        juce::String getName() const override               { return "Auto-pan e tremolo"_t; }
        juce::String getPluginType() override               { return xmlTypeName; }
        juce::String getShortName (int) override            { return "AutoP"; }
        juce::String getSelectableDescription() override    { return getName(); }

        void initialise (const te::PluginInitialisationInfo&) override;
        void deinitialise() override {}
        void reset() override;
        int getNumOutputChannelsGivenInputs (int) override  { return 2; }
        BusLayout getBusses() const override                { return BusLayout::singleStereoInOut(); }
        void applyToBuffer (const te::PluginRenderContext&) override;
        void restorePluginStateFromValueTree (const juce::ValueTree&) override;

        enum class Mode { pan = 0, tremolo };

        juce::CachedValue<float> modeValue, depthValue, rateValue, hzValue, shapeValue, phaseValue;
        te::AutomatableParameter::Ptr modeParam, depthParam, rateParam, hzParam, shapeParam, phaseParam;

    private:
        TempoLfo lfo;
        double sampleRate = 44100.0;
        float gains[2] { 1.0f, 1.0f };

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AutoPanPlugin)
    };
}
