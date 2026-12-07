#pragma once
#include <JuceHeader.h>
#include "ui/AppState.h"
#include "model/Loudness.h"

namespace imp
{
    class SurroundMasterPanel;

    /** "Master" tab: what comes out of the master bus. Loudness readouts (momentary,
        short-term, integrated, peak) next to the target, a spectrum analyzer, and the
        one-click "Masterizar" that gets the song to the chosen loudness. */
    class MasterView : public juce::Component,
                       private juce::Timer
    {
    public:
        explicit MasterView (AppState&);
        ~MasterView() override;

        void paint (juce::Graphics&) override;
        void resized() override;

        /** Runs the mastering for the target picked in the box (also used by tests and the menu). */
        void runMastering();

    private:
        AppState& state;

        static constexpr int fftOrder = 12, fftSize = 1 << fftOrder;
        juce::dsp::FFT fft { fftOrder };
        juce::dsp::WindowingFunction<float> window { (size_t) fftSize, juce::dsp::WindowingFunction<float>::hann, false };
        std::vector<float> ring = std::vector<float> ((size_t) fftSize, 0.0f), incoming = std::vector<float> (16384, 0.0f);
        std::vector<float> fftData = std::vector<float> ((size_t) fftSize * 2, 0.0f);
        std::vector<float> spectrum = std::vector<float> ((size_t) fftSize / 2, -120.0f);
        int ringPos = 0;
        double sampleRate = 44100.0;

        float momentary = -100.0f, shortTerm = -100.0f, integrated = -100.0f, peak = -100.0f;
        double seconds = 0.0;
        bool wasMastered = false;

        juce::Label titleLabel, targetLabel, resultLabel;
        juce::ComboBox targetBox;
        juce::TextButton masterButton { "Masterizar" }, removeButton, resetButton;
        std::unique_ptr<SurroundMasterPanel> surroundPanel;   // speaker format and how you listen

        void timerCallback() override;
        void updateSpectrum (int numNew);
        void updateButtons();
        const Loudness::Target& currentTarget() const;

        juce::Rectangle<int> readoutArea() const;
        juce::Rectangle<int> spectrumArea() const;
        juce::Rectangle<int> surroundArea() const;
        void paintReadouts (juce::Graphics&, juce::Rectangle<int>);
        void paintSpectrum (juce::Graphics&, juce::Rectangle<int>);

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MasterView)
    };
}
