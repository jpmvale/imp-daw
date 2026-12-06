#include "model/PitchShift.h"

namespace imp
{
static float hermite (const std::vector<float>& line, int mask, double pos)
{
    const int i = (int) std::floor (pos);
    const float t = (float) (pos - i);
    const float xm1 = line[(size_t) ((i - 1) & mask)], x0 = line[(size_t) (i & mask)];
    const float x1 = line[(size_t) ((i + 1) & mask)], x2 = line[(size_t) ((i + 2) & mask)];
    const float c1 = 0.5f * (x1 - xm1);
    const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
    const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
    return ((c3 * t + c2) * t + c1) * t + x0;
}

void PeriodShifter::prepare (double sr, int longestPeriod, double minCentre)
{
    sampleRate = sr;
    maxPeriod = std::max (8, longestPeriod);
    fadeLength = std::max (32, (int) (sr * 0.006));
    minDelay = 8.0 + fadeLength * 0.3;       // room for the fading head when reading fast
    centreDelay = std::ceil (std::max (minDelay + maxPeriod, minCentre));   // whole samples: unshifted audio passes untouched
    maxDelay = centreDelay + maxPeriod + fadeLength * 0.3;
    const int lineSize = juce::nextPowerOfTwo ((int) (maxDelay + 3 * maxPeriod + 8));
    lineL.assign ((size_t) lineSize, 0.0f);
    lineR.assign ((size_t) lineSize, 0.0f);
    lineMask = lineSize - 1;
    reset();
}

void PeriodShifter::reset()
{
    std::fill (lineL.begin(), lineL.end(), 0.0f);
    std::fill (lineR.begin(), lineR.end(), 0.0f);
    linePos = 0;
    period = 0.0;
    delay = oldDelay = centreDelay;
    fadeLeft = 0;
}

void PeriodShifter::read (double d, float& l, float& r) const
{
    const double pos = linePos - d;
    l = hermite (lineL, lineMask, pos);
    r = hermite (lineR, lineMask, pos);
}

void PeriodShifter::jump()
{
    const double p = period > 0.0 ? period : sampleRate * 0.01;   // no pitch: any short splice
    double target = delay;
    if (delay < centreDelay)
        while (target < centreDelay - p * 0.5) target += p;
    else
        while (target > centreDelay + p * 0.5) target -= p;
    if (std::abs (target - delay) < 1.0)
        return;
    oldDelay = delay;
    delay = juce::jlimit (minDelay, maxDelay, target);
    fadeLeft = fadeLength;
    coherentFade = period > 0.0;
}

void PeriodShifter::process (float inL, float inR, double rate, float& outL, float& outR)
{
    lineL[(size_t) linePos] = inL;
    lineR[(size_t) linePos] = inR;

    read (delay, outL, outR);
    if (fadeLeft > 0)
    {
        float oldL, oldR;
        read (oldDelay, oldL, oldR);
        const float g = (float) fadeLeft / (float) fadeLength;   // 1 -> 0
        float gOld, gNew;
        if (coherentFade)
        {
            // Same waveform, lined up: gains that add up to 1 keep the level steady
            gOld = 0.5f + 0.5f * std::cos ((1.0f - g) * juce::MathConstants<float>::pi);
            gNew = 1.0f - gOld;
        }
        else
        {
            // Unrelated sound (breath, noise): equal power
            gOld = std::sin (g * juce::MathConstants<float>::halfPi);
            gNew = std::cos (g * juce::MathConstants<float>::halfPi);
        }
        outL = outL * gNew + oldL * gOld;
        outR = outR * gNew + oldR * gOld;
        oldDelay = juce::jlimit (1.0, (double) lineMask - 4.0, oldDelay + 1.0 - rate);
        --fadeLeft;
    }

    linePos = (linePos + 1) & lineMask;
    delay += 1.0 - rate;   // reading faster than writing = higher pitch
    if (fadeLeft == 0)
    {
        // Stay within about one period of the middle, so the timing barely moves
        const double reach = period > 0.0 ? period : sampleRate * 0.01;
        if (std::abs (delay - centreDelay) > reach || delay < minDelay || delay > maxDelay)
            jump();
        else if (period <= 0.0 && rate == 1.0 && std::abs (delay - centreDelay) > 0.01)
        {
            // Not shifting and nothing pitched to splice badly: go back to the exact middle,
            // so the audio after an edit lines up with the original again
            oldDelay = delay;
            delay = centreDelay;
            fadeLeft = fadeLength;
            coherentFade = false;
        }
    }
    delay = juce::jlimit (1.0, (double) lineMask - 4.0, delay);
}
}
