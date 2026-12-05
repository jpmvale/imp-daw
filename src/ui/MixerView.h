#pragma once
#include <JuceHeader.h>
#include "ui/AppState.h"
#include "ui/EditWatcher.h"

namespace imp
{
    /** Peak meter fed by a Tracktion LevelMeasurer. */
    class LevelMeter : public juce::Component
    {
    public:
        LevelMeter() = default;
        ~LevelMeter() override { detach(); }
        void attach (te::LevelMeasurer*);
        void detach();
        void update();
        void paint (juce::Graphics&) override;
    private:
        te::LevelMeasurer* measurer = nullptr;
        te::LevelMeasurer::Client client;
        float level[2] = { -100.0f, -100.0f };
    };

    class ChannelStrip : public juce::Component
    {
    public:
        ChannelStrip (AppState&, te::AudioTrack*);   // nullptr = master
        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override;
        void update();

        te::AudioTrack::Ptr track;
        LevelMeter meter;

    private:
        AppState& state;
        juce::Slider fader, pan;
        juce::TextButton muteButton { "M" }, soloButton { "S" }, limiterButton { "Limiter" };
        juce::Label dbLabel;
        juce::OwnedArray<juce::Slider> sends;
        juce::Array<int> sendBusses;
        te::VolumeAndPanPlugin* getVolume() const;
        void rebuildSends();
    };

    class MixerView : public juce::Component, private juce::Timer, private juce::ChangeListener
    {
    public:
        explicit MixerView (AppState&);
        ~MixerView() override;
        void resized() override;
        void paint (juce::Graphics&) override;
        void rebuild();

    private:
        AppState& state;
        juce::OwnedArray<ChannelStrip> strips;
        std::unique_ptr<ChannelStrip> master;
        juce::Viewport viewport;
        juce::Component content;
        juce::TextButton addReturnButton;
        TreeWatcher watcher;
        te::Plugin::Ptr masterMeterPlugin;

        void timerCallback() override;
        void changeListenerCallback (juce::ChangeBroadcaster*) override { repaint(); for (auto s : strips) s->repaint(); }
    };
}
