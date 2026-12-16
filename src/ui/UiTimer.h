#pragma once
#include <JuceHeader.h>
#include "model/CpuUsage.h"

namespace imp
{
    /** The timer that redraws a screen: slower while saving power. */
    class UiTimer : public juce::Timer
    {
    public:
        UiTimer()             { registry().add (this); }
        ~UiTimer() override   { registry().removeFirstMatchingValue (this); }

        /** Starts at hz times a second (fewer in power saving mode). */
        void startUiTimer (int hz)
        {
            nominalHz = hz;
            startTimerHz (PowerSaving::uiRate (hz));
        }

        /** Restarts every running screen timer at the rate of the current mode. */
        static void updateRates()
        {
            for (auto t : registry())
                if (t->isTimerRunning() && t->nominalHz > 0)
                    t->startTimerHz (PowerSaving::uiRate (t->nominalHz));
        }

    private:
        int nominalHz = 0;
        static juce::Array<UiTimer*>& registry()
        {
            static juce::Array<UiTimer*> timers;
            return timers;
        }
    };
}
