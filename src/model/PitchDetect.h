#pragma once
#include <JuceHeader.h>

namespace imp
{
    /** Finding the pitch of a single voice or instrument (YIN), and turning audio into notes. */
    namespace PitchDetect
    {
        /** YIN pitch of one frame. Needs at least 2 * sampleRate / minHz samples.
            Returns Hz, or 0 if the frame has no clear pitch (noise, silence, chords).
            workspace (optional, for the audio thread): at least sampleRate / minHz + 2 floats. */
        float detect (const float* samples, int numSamples, double sampleRate,
                      float minHz = 70.0f, float maxHz = 1000.0f, float threshold = 0.15f,
                      float* workspace = nullptr);

        double hzToMidi (double hz);
        double midiToHz (double midi);

        /** Scales for tuning: chromatic and the usual ones (index into getScaleNames()). */
        juce::StringArray getScaleNames();
        /** Nearest note of the scale (key 0 = C) to a fractional MIDI pitch. */
        int nearestInScale (double midi, int key, int scale);

        /** The pitch classes of a scale, from its root (0 = the root). */
        const std::vector<int>& getScaleSteps (int scale);

        struct Note { double start, length; int pitch; float velocity; };

        /** Melody: frames of pitch grouped into notes (monophonic audio: voice, bass, whistle...). */
        std::vector<Note> melodyToNotes (const juce::AudioBuffer<float>&, double sampleRate);

        /** Rhythm: the moments where sounds start (onsets), with how strong they are (0-1),
            and a guess of what they are: 0 = low (kick), 1 = middle (snare/clap), 2 = high (hi-hat). */
        struct Hit { double time; float strength; int kind; };
        std::vector<Hit> findHits (const juce::AudioBuffer<float>&, double sampleRate);
    }
}
