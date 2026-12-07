#pragma once
#include "model/Project.h"

namespace imp
{
    /** Turning the song into files: the full mix, one file per track (stems) or MIDI.
        Everything runs synchronously on the message thread (the render shows a progress
        bar in the app and runs straight through in the tests). */
    namespace Export
    {
        enum class Format { wav, flac, ogg, mp3, midi };

        /** In a surround project: one channel per speaker, or folded to two channels. */
        enum class Speakers { asProject, stereoDownmix, headphones };

        struct Settings
        {
            Format format = Format::wav;
            bool loopOnly = false;      // only the loop range instead of the whole song
            bool stems = false;         // one file per track (return tracks included)
            bool normalise = false;     // peak-normalise each file to normaliseDb
            float normaliseDb = -0.3f;
            double sampleRate = 44100.0;
            bool masterPlugins = true;    // the master bus effects (stems never use them)

            /** Full mix only: the master volume is adjusted so the file lands on this integrated
                loudness (LUFS, e.g. -14). 0 = as mixed. Without the master limiter on, the peaks
                are kept under loudnessCeilingDb, which may leave the file a little quieter. */
            float loudnessTarget = 0.0f;
            float loudnessCeilingDb = -1.0f;

            /** Surround projects only (stereo projects always export stereo). Stems are always
                one channel per speaker. */
            Speakers speakers = Speakers::asProject;
        };

        /** Whether this format can hold the channels of that speaker layout (WAV all, FLAC up to 7.1). */
        bool canHoldSpeakers (Format, int numChannels);
        juce::StringArray getSpeakersNames (te::Edit&);

        /** The formats this build can write (MP3 only if an encoder is available). */
        juce::Array<Format> getAvailableFormats (te::Engine&);
        juce::String getFormatName (Format);
        juce::String getFileExtension (Format);   // with the dot

        /** The time range a render covers: the loop (if asked and set) or the whole song. */
        te::TimeRange getRange (Project&, bool loopOnly);

        /** Tracks that would produce a stem: tracks with clips, and return tracks that
            something sends to. */
        juce::Array<te::AudioTrack*> getStemTracks (Project&);

        /** Renders the song.
            Without stems, dest is the file to write (its extension is replaced by the format's).
            With stems, dest is a folder (created if needed) that gets "01 Name.wav" etc.
            MIDI always writes one file with one MIDI track per instrument/drum track.
            The files written are added to 'written' if given. */
        juce::Result render (Project&, const juce::File& dest, const Settings&, juce::Array<juce::File>* written = nullptr,
                             float* finalLufs = nullptr);

        /** One track (a return with the tracks sending to it) as a 32-bit float stereo WAV, before
            the master bus, over exactly that time range. */
        juce::Result renderTrack (Project&, te::AudioTrack&, te::TimeRange, double sampleRate, const juce::File& dest);

        /** The full mix (or the loop) as audio, for analysis. */
        juce::Result renderToBuffer (Project&, bool loopOnly, bool masterPlugins, juce::AudioBuffer<float>&, double& sampleRate);
    }
}
