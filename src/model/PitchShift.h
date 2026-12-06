#pragma once
#include <JuceHeader.h>

namespace imp
{
    /** Pitch shifting for one voice, as pitch correctors do it: the sound goes into a short
        delay line and is read back a little faster or slower than it was written, which moves
        the pitch by an exact amount. When the reading head drifts too far it jumps by whole
        periods of the note (so the waveform lines up) with a short crossfade.
        Exact pitch, low latency, no smearing; the formants move with the pitch. */
    class PeriodShifter
    {
    public:
        /** maxPeriod: longest period (lowest note) in samples. minCentre: the reading head
            sits at least this far behind the writing one (room for the analysis frame). */
        void prepare (double sampleRate, int maxPeriod, double minCentre = 0.0);
        void reset();

        /** Period of the note being played now, in samples (0 = no clear pitch). */
        void setPeriod (double samples)          { period = samples; }

        /** One sample in, one out. rate = 2^(semitones / 12). */
        void process (float inL, float inR, double rate, float& outL, float& outR);

        /** How far behind the input the output is, in samples. */
        double getLatencySamples() const         { return centreDelay; }
        bool isPrepared() const                  { return ! lineL.empty(); }

    private:
        double sampleRate = 44100.0, period = 0.0;
        int maxPeriod = 551;
        std::vector<float> lineL, lineR;
        int lineMask = 0, linePos = 0;
        double delay = 0.0, oldDelay = 0.0;   // reading head (and the one fading out after a jump)
        int fadeLeft = 0, fadeLength = 256;
        bool coherentFade = false;   // the two heads read the same waveform a period apart
        double minDelay = 0.0, centreDelay = 0.0, maxDelay = 0.0;

        void read (double d, float& l, float& r) const;
        void jump();
    };
}
