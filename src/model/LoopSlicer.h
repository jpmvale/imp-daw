#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;
    class Project;

    /** Cutting an audio loop into slices that become pads of a sampler, on a new drum track,
        with a MIDI clip that plays them back in the original order (so it sounds the same
        until the notes are moved around). */
    namespace LoopSlicer
    {
        enum class Mode
        {
            transients,   // at each hit
            eighths,      // every 1/8 note
            sixteenths    // every 1/16 note
        };

        /** Slice starts (seconds) at the hits of a mono buffer: always one at 0, at most
            maxSlices, none closer than minGap seconds (the stronger hit wins). */
        juce::Array<double> findTransients (const juce::AudioBuffer<float>& mono, double sampleRate,
                                            int maxSlices = 32, double minGap = 0.06);

        /** First note of the pads; slice i plays on firstNote + i. */
        constexpr int firstNote = 36;
        constexpr int maxSlices = 32;

        /** Renders the clip as it sounds, writes one WAV per slice next to the project's audio,
            makes the drum track with the pads and the MIDI clip, and mutes the original clip.
            Returns the new MIDI clip, or nullptr (error says why). */
        te::MidiClip* slice (Project&, te::WaveAudioClip&, Mode, juce::String* error = nullptr);
    }
}
