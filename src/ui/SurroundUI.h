#pragma once
#include <JuceHeader.h>
#include "ui/UiTimer.h"
#include "ui/AppState.h"
#include "model/Surround.h"

namespace imp
{
    class ParamKnob;

    /** The room seen from above: the speakers of the project's format around the listener.
        With a panner, the track's sound is a dot (two, for left and right) you drag around and
        the speakers light up with how much each gets; without one (the master), they light up
        with what comes out of each. Speakers on the ceiling are the squares further in. */
    class RoomView : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        RoomView();
        void setFormat (Surround::Format);
        void setPanner (SurroundPanner*);
        /** Linear peak per channel (the master view). */
        void setLevels (const float* levels, int numChannels);

        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;

    private:
        Surround::Format format = Surround::Format::s5_1;
        te::Plugin::Ptr panner;
        float levels[Surround::maxChannels] {};
        bool dragging = false;

        juce::Rectangle<float> getRoom() const;
        juce::Point<float> toScreen (float x, float y) const;
        juce::Point<float> toRoom (juce::Point<float>) const;
        SurroundPanner* getPanner() const;
        void moveTo (juce::Point<float>);
    };

    /** The last card of a track's chain in a surround project: the room to place the track in,
        plus width, size, height and the LFE share. */
    class SurroundCard : public juce::Component
    {
    public:
        SurroundCard (AppState&, SurroundPanner&);
        ~SurroundCard() override;
        void paint (juce::Graphics&) override;
        void resized() override;
        void update();
        int getPreferredWidth() const;

        te::Plugin::Ptr plugin;

    private:
        AppState& state;
        RoomView room;
        juce::OwnedArray<ParamKnob> knobs;
        juce::Label positionLabel;
        Surround::Format shownFormat = Surround::Format::stereo;
        void buildKnobs();
    };

    /** In the Master tab: the project's speaker format, how you listen while mixing, and the
        room with each speaker's level. */
    class SurroundMasterPanel : public juce::Component, private UiTimer
    {
    public:
        explicit SurroundMasterPanel (AppState&);
        void paint (juce::Graphics&) override;
        void resized() override;
        int getPreferredWidth() const;

    private:
        AppState& state;
        juce::Label formatLabel, monitorLabel, hintLabel;
        juce::ComboBox formatBox, monitorBox;
        RoomView room;
        float shown[Surround::maxChannels] {};

        void refresh();
        void timerCallback() override;
    };
}
