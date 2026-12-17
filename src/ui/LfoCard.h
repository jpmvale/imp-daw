#pragma once
#include <JuceHeader.h>
#include "ui/AppState.h"
#include "model/Language.h"

namespace imp
{
    class ParamKnob;

    /** One free LFO of the track: its shape and speed, a live trace, and the parameters it
        moves with how much (shown at the end of the device chain). */
    class LfoCard : public juce::Component
    {
    public:
        LfoCard (AppState&, te::Track&, te::LFOModifier&);
        ~LfoCard() override;

        void paint (juce::Graphics&) override;
        void resized() override;
        void update();
        static constexpr int preferredWidth = 430;

        te::LFOModifier::Ptr lfo;

    private:
        class Scope;
        class TargetRow;
        AppState& state;
        te::Track::Ptr track;
        juce::ComboBox waveBox, syncBox, rateBox;
        juce::Label waveLabel, syncLabel, rateLabel, targetsLabel;
        juce::ToggleButton bipolarButton { "Bipolar (oscila para os dois lados)"_t };
        juce::TextButton removeButton { "X" }, addTargetButton { "+ Destino"_t };
        juce::OwnedArray<ParamKnob> knobs;
        std::unique_ptr<Scope> scope;
        juce::Viewport targetsView;
        juce::Component targetsContent;
        juce::OwnedArray<TargetRow> targets;
        juce::String targetsSignature;

        void refreshTargets();
        void showTargetMenu();
    };
}
