#pragma once
#include <JuceHeader.h>
#include "model/ImpSynth.h"

namespace imp
{
    /** Single cycles ("frames") of a waveform that the synth morphs through. Every frame is
        kept in band-limited copies, one per octave, so high notes don't alias. */
    class Wavetable
    {
    public:
        static constexpr int size = 2048;     // samples per cycle
        static constexpr int levels = 11;     // level L keeps harmonics up to 1024 >> L
        static constexpr int maxFrames = 64;

        juce::String name;
        int getNumFrames() const noexcept     { return frames; }

        /** bins[frame][k] = complex amplitude of harmonic k (0..size/2; 0 and size/2 are ignored). */
        static std::shared_ptr<const Wavetable> fromHarmonics (const juce::String& name,
                                                               const std::vector<std::vector<std::complex<float>>>& bins);
        /** One cycle per frame, any length each (resampled through the spectrum). */
        static std::shared_ptr<const Wavetable> fromCycles (const juce::String& name, const std::vector<std::vector<float>>& cycles);
        /** A WAV of frames of 2048 samples (the usual wavetable format), or one cycle of any length. */
        static std::shared_ptr<const Wavetable> fromFile (const juce::File&, juce::String* error = nullptr);

        /** The level for a frequency, in cycles per sample. */
        static int levelFor (double cyclesPerSample) noexcept
        {
            if (cyclesPerSample <= 0.0) return 0;
            const int l = (int) std::floor (10.0 - std::log2 (0.5 / cyclesPerSample)) + 1;
            return juce::jlimit (0, levels - 1, l);
        }

        /** One frame at one level: size + 1 samples (the last repeats the first). */
        const float* getFrame (int level, int frame) const noexcept
        {
            return data.data() + ((size_t) level * (size_t) frames + (size_t) frame) * (size + 1);
        }

        /** position in frames (0..frames-1), phase in cycles (0..1). */
        float read (int level, float position, double phase) const noexcept
        {
            const int f0 = juce::jlimit (0, frames - 1, (int) position);
            const int f1 = std::min (f0 + 1, frames - 1);
            const float t = juce::jlimit (0.0f, 1.0f, position - (float) f0);
            const double x = phase * size;
            const int i = (int) x;
            const float frac = (float) (x - i);
            const float* a = getFrame (level, f0);
            const float va = a[i] + (a[i + 1] - a[i]) * frac;
            if (t <= 0.0f || f1 == f0) return va;
            const float* b = getFrame (level, f1);
            const float vb = b[i] + (b[i + 1] - b[i]) * frac;
            return va + (vb - va) * t;
        }

    private:
        int frames = 0;
        std::vector<float> data;   // [level][frame][size + 1]
    };

    namespace Wavetables
    {
        struct Info { juce::String id, name; };
        /** Imp's own tables, made by the app: Básico, Pulso, Órgão, Vogais, Sync, FM, Digital, Ressonância. */
        const std::vector<Info>& getBuiltIn();
        /** A built-in table by id or a wavetable WAV by full path. Shared and cached; nullptr if it can't be read. */
        std::shared_ptr<const Wavetable> get (const juce::String& idOrPath);
        /** The name shown for an id or path. */
        juce::String getDisplayName (const juce::String& idOrPath);
    }

    /** Imp's wavetable synth: two oscillators that morph through their tables, unison with
        detune and stereo width, a resonant filter with its own envelope, and an LFO that
        sweeps the table position. */
    class WavetableSynth : public ImpSynth
    {
    public:
        WavetableSynth (te::PluginCreationInfo);
        ~WavetableSynth() override;

        static const char* getPluginName()                  { return "Wavetable"; }
        static const char* xmlTypeName;

        juce::String getName() const override               { return "Wavetable"; }
        juce::String getPluginType() override               { return xmlTypeName; }
        juce::String getShortName (int) override            { return "Wavetbl"; }
        juce::String getSelectableDescription() override    { return "Wavetable"; }

        void initialise (const te::PluginInitialisationInfo&) override;
        void restorePluginStateFromValueTree (const juce::ValueTree&) override;

        enum class FilterType { lowpass = 0, bandpass, highpass };
        static juce::StringArray getFilterNames();

        /** The tables now in use (for drawing). */
        std::shared_ptr<const Wavetable> getTable (int osc) const;

        juce::CachedValue<juce::String> tableA, tableB;
        juce::CachedValue<int> voiceMode, filterType;
        juce::CachedValue<float> posAValue, posBValue, levelAValue, levelBValue, semiBValue, unisonValue, detuneValue, widthValue,
                                 cutoffValue, resonanceValue, envAmountValue, fAttackValue, fDecayValue, fSustainValue, fReleaseValue,
                                 attackValue, decayValue, sustainValue, releaseValue, lfoRateValue, lfoAmountValue, glideValue, gainValue;

        te::AutomatableParameter::Ptr posAParam, posBParam, levelAParam, levelBParam, semiBParam, unisonParam, detuneParam, widthParam,
                                      cutoffParam, resonanceParam, envAmountParam, fAttackParam, fDecayParam, fSustainParam, fReleaseParam,
                                      attackParam, decayParam, sustainParam, releaseParam, lfoRateParam, lfoAmountParam, glideParam, gainParam;

        //==============================================================================
        struct Preset { juce::String name; std::function<void (WavetableSynth&)> apply; };
        static const std::vector<Preset>& getPresets();
        static juce::StringArray getPresetNames();
        void applyPreset (int index);
        /** Sets a parameter by its id ("posA", "cutoff"...), as a user would. */
        void set (const juce::String& paramId, float value);

    protected:
        bool isMono() const override                         { return voiceMode.get() == 1; }
        float getGlideMs() const override                    { return glideParam->getCurrentValue(); }
        juce::ADSR::Parameters getAmpEnvelope() const override;
        void voiceStarted (int index) override;
        void prepareBlock() override;
        void renderVoice (int index, float* left, float* right, int numSamples) override;
        void renderEnd (float*, float*, int numSamples) override;
        void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;

    private:
        std::map<juce::String, float> defaults;
        static constexpr int maxUnison = 7;
        struct VoiceState
        {
            double phaseA[maxUnison] {}, phaseB[maxUnison] {};
            float ic1[2] {}, ic2[2] {};   // filter state per channel
            juce::ADSR filterEnv;
            bool filterReleased = false;
        };
        VoiceState states[maxVoices];
        std::shared_ptr<const Wavetable> tables[2];
        juce::Random random;
        double lfoPhase = 0.0;

        struct Block   // parameters read once per block
        {
            float posA = 0, posB = 0, levelA = 1, levelB = 0, semiB = 0, detune = 0, width = 0, cutoff = 20000,
                  resonance = 0, envAmount = 0, gain = 1, lfoAmount = 0;
            double lfoInc = 0, ratioB = 1;
            int unison = 1, filter = 0;
            double detuneRatio[maxUnison] {};
            float panL[maxUnison] {}, panR[maxUnison] {};
        } block;

        void loadTables();
        juce::ADSR::Parameters getFilterEnvelope() const;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WavetableSynth)
    };
}
