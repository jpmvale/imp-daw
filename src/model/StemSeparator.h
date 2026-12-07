#pragma once
#include <JuceHeader.h>
#include <imp_demucs.h>

namespace imp
{
    namespace te = tracktion;
    class Project;

    /** Separating a song into stems (drums, bass, vocals and the rest) with Demucs, a neural
        network from Meta, run on the computer by demucs.cpp. The model (84 MB) is downloaded
        the first time. */
    namespace StemSeparator
    {
        enum Stem { drums = 0, bass, other, vocals, numStems };   // the model's order
        juce::String stemName (int stem);                         // "Bateria", "Baixo", "Outros", "Voz"

        constexpr double modelRate = 44100.0;
        constexpr int modelMegabytes = 84;
        juce::String modelFileName();
        juce::URL modelUrl();
        /** Where the model lives (IMP_DEMUCS_MODEL overrides it). */
        juce::File modelFile();
        bool isModelInstalled (const juce::File& = modelFile());

        /** progress gets 0..1; returning false cancels. */
        using Progress = std::function<bool (float)>;

        /** Downloads the model to modelFile(). Blocking: call it from a background thread. */
        bool downloadModel (const Progress&, juce::String* error = nullptr);

        /** One run of the network on stereo audio at 44.1 kHz: numStems stereo buffers.
            progress may throw to stop. */
        using Separate = std::function<std::vector<juce::AudioBuffer<float>> (const juce::AudioBuffer<float>&,
                                                                              const std::function<void (float)>& progress)>;

        /** How a long song is cut for the threads: one piece each (at least 10 s), with 1 s of
            overlap on each side that is crossfaded when the pieces are joined. */
        struct Piece { int start, end; };   // the piece's own part, without the overlap
        std::vector<Piece> planPieces (int numSamples, int threads, double sampleRate = modelRate);

        /** Separates the pieces in parallel and joins them. Empty result if cancelled or failed. */
        std::vector<juce::AudioBuffer<float>> separateInPieces (const juce::AudioBuffer<float>& audio, int threads,
                                                                const Separate&, const Progress&, juce::String* error = nullptr);

        /** The loaded model. */
        class Demucs
        {
        public:
            bool load (const juce::File& = modelFile(), juce::String* error = nullptr);
            bool isLoaded() const   { return model != nullptr; }
            /** Stereo audio at 44.1 kHz in, numStems stereo buffers out (empty if cancelled). */
            std::vector<juce::AudioBuffer<float>> separate (const juce::AudioBuffer<float>&, const Progress&,
                                                            juce::String* error = nullptr, int threads = 0);
            Separate separator() const;
        private:
            impdemucs::ModelPtr model;
        };

        /** A clip on its way to stems. prepare() and addTracks() run on the message thread,
            run() can go on a background thread. */
        struct Job
        {
            juce::String name;
            te::TimePosition start;
            juce::AudioBuffer<float> audio;   // the clip as it sounds, stereo
            double sampleRate = modelRate;
            juce::File folder;
            juce::Array<juce::File> files;    // one per stem that has sound, in stem order
            juce::Array<int> stems;           // which stem each file is
        };
        bool prepare (Project&, te::WaveAudioClip&, Job&, juce::String* error = nullptr);
        bool run (Job&, const Separate&, const Progress&, juce::String* error = nullptr, int threads = 0);

        /** New audio tracks with the stems, in a group under the clip's track; the clip is muted. */
        juce::Array<te::AudioTrack*> addTracks (Project&, te::WaveAudioClip&, const Job&);
    }
}
