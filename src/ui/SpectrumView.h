#pragma once
#include <JuceHeader.h>
#include "ui/UiTimer.h"
#include "ui/AppState.h"
#include "model/Spectrum.h"

namespace imp
{
    namespace SpectrumDraw
    {
        struct Range
        {
            float minHz = 20.0f, maxHz = 20000.0f, topDb = 0.0f, bottomDb = -90.0f;
            float xOf (juce::Rectangle<float> plot, float hz) const;
            float yOf (juce::Rectangle<float> plot, float db) const;
        };

        /** Frequency lines with labels (50 Hz ... 10 kHz) and dB lines every 15 dB. */
        void paintGrid (juce::Graphics&, juce::Rectangle<float> plot, const Range&, bool labels = true);
        /** The spectrum as a filled curve (one point every two pixels, 1/6 octave each). */
        void paintCurve (juce::Graphics&, juce::Rectangle<float> plot, const Spectrum::Analyser&, const Range&,
                         juce::Colour, float fillAlpha = 0.25f, float lineWidth = 1.4f);
    }

    /** The analyser's card: the track's spectrum at that point of the chain, and another
        track's on top of it to compare (kick and bass, voice and guitar...). */
    class SpectrumCard : public juce::Component, private UiTimer
    {
    public:
        SpectrumCard (AppState&, SpectrumPlugin&);
        ~SpectrumCard() override;
        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        AppState& state;
        te::Plugin::Ptr plugin;
        Spectrum::Analyser own, other;
        juce::ComboBox compareBox;
        juce::Array<te::Track::Ptr> compareTracks;
        juce::String otherName;

        SpectrumPlugin* getPlugin() const   { return dynamic_cast<SpectrumPlugin*> (plugin.get()); }
        SpectrumPlugin* getOther() const;
        void refreshCompareBox();
        void timerCallback() override;
    };
}
