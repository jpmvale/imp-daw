#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace Colours
    {
        const juce::Colour background   { 0xff16181d };
        const juce::Colour panel        { 0xff1f2229 };
        const juce::Colour panelLight   { 0xff2a2e37 };
        const juce::Colour outline      { 0xff363b46 };
        const juce::Colour gridStrong   { 0xff3d4350 };
        const juce::Colour gridWeak     { 0xff262a32 };
        const juce::Colour text         { 0xffe6e8ee };
        const juce::Colour textDim      { 0xff8d94a3 };
        const juce::Colour accent       { 0xffff8a3d };
        const juce::Colour accentBlue   { 0xff4fc3f7 };
        const juce::Colour record       { 0xffef5350 };
        const juce::Colour playhead     { 0xffffffff };
        const juce::Colour mute         { 0xffffca28 };
        const juce::Colour solo         { 0xff4fc3f7 };
        const juce::Colour modulation   { 0xffb388ff };   // LFOs and macros
    }

    class Theme : public juce::LookAndFeel_V4
    {
    public:
        Theme();

        void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& backgroundColour,
                                   bool isMouseOver, bool isButtonDown) override;
        void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                               float rotaryStartAngle, float rotaryEndAngle, juce::Slider&) override;
        void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                               float minSliderPos, float maxSliderPos, juce::Slider::SliderStyle, juce::Slider&) override;
        void drawTabButton (juce::TabBarButton&, juce::Graphics&, bool isMouseOver, bool isMouseDown) override;
        int getTabButtonBestWidth (juce::TabBarButton&, int tabDepth) override;
        juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
    };
}
