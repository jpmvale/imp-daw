#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;

    /** What Imp's own synths share: voices with an amp envelope, the sustain pedal, pitch
        bend, a mono mode with glide, and MPE (each note on its own channel with its own bend,
        pressure and timbre; on when the state's "mpe" property is set). A synth only renders
        its voices. */
    class ImpSynth : public te::Plugin
    {
    public:
        ImpSynth (te::PluginCreationInfo);

        bool isSynth() override                             { return true; }
        bool takesMidiInput() override                      { return true; }
        bool takesAudioInput() override                     { return false; }
        bool producesAudioWhenNoAudioInput() override       { return true; }
        int getNumOutputChannelsGivenInputs (int) override  { return 2; }
        BusLayout getBusses() const override                { return BusLayout::singleStereoInOut(); }

        void initialise (const te::PluginInitialisationInfo&) override;
        void deinitialise() override {}
        void reset() override;
        void applyToBuffer (const te::PluginRenderContext&) override;

        static constexpr int maxVoices = 16;
        static constexpr double bendSemitones = 2.0;
        static constexpr double mpeBendSemitones = 48.0;   ///< member channels (MPE default)

        struct Voice
        {
            int note = -1;
            int channel = 1;
            float velocity = 0.0f;
            bool held = false;
            bool sustained = false;      // key up while the sustain pedal is down
            juce::uint32 startedAt = 0;
            double semis = 60.0;         // current pitch (glides toward target)
            double target = 60.0;
            double glideStep = 0.0;      // semitones per sample, so the glide takes the glide time
            juce::ADSR amp;
            bool isActive() const        { return amp.isActive(); }
        };

        /** Number of voices sounding (for tests and meters). */
        int getNumActiveVoices() const;

        /** MPE: notes on channels 2-16 bend (48 semitones), press and slide on their own. */
        juce::CachedValue<bool> mpe;

    protected:
        /** Subclasses lock this while swapping tables or sounds the audio thread reads. */
        juce::CriticalSection lock;
        Voice voices[maxVoices];

        virtual bool isMono() const = 0;
        virtual float getGlideMs() const = 0;
        virtual juce::ADSR::Parameters getAmpEnvelope() const = 0;
        /** A voice (re)starts from silence: reset its oscillators, grains, filters. */
        virtual void voiceStarted (int index) = 0;
        /** Called once per block before the voices render. */
        virtual void prepareBlock() {}
        /** Adds one voice to left/right. Pitch: nextPitch(), level: the voice's amp envelope. */
        virtual void renderVoice (int index, float* left, float* right, int numSamples) = 0;
        /** Called after the voices: effects on the whole output (filter sweeps go per voice). */
        virtual void renderEnd (float*, float*, int) {}

        /** Advances the glide one sample and returns the pitch in semitones (MIDI note + bend). */
        double nextPitch (Voice& v) noexcept
        {
            if (v.semis < v.target)      v.semis = std::min (v.target, v.semis + v.glideStep);
            else if (v.semis > v.target) v.semis = std::max (v.target, v.semis - v.glideStep);
            return v.semis + bend + (mpeOn ? chanBend[v.channel] : 0.0);
        }

        /** MPE pressure (0..1) and timbre (CC74, 0..1, centre 0.5) of a voice's channel;
            0 and 0.5 when MPE is off. */
        float getPressure (const Voice& v) const noexcept  { return mpeOn ? chanPressure[v.channel] : 0.0f; }
        float getTimbre (const Voice& v) const noexcept    { return mpeOn ? chanTimbre[v.channel] : 0.5f; }
        bool isMPEActive() const noexcept                  { return mpeOn; }

    private:
        juce::Array<int> heldNotes;    // mono: keys still down, newest last
        juce::uint32 voiceCounter = 0;
        double bend = 0.0;             // semitones
        bool pedalDown = false;
        bool mpeOn = false;            // read once per block from mpe
        double chanBend[17] {};
        float chanPressure[17] {}, chanTimbre[17] {};

        void glideTo (Voice&, int note);
        void resetChannels();

        void startNote (int note, float velocity, int channel);
        void stopNote (int note, int channel);
        void releaseSustained();
        void allNotesOff();
        void render (juce::AudioBuffer<float>&, int start, int num);
    };
}
