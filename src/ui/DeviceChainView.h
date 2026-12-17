#pragma once
#include <JuceHeader.h>
#include "ui/UiTimer.h"
#include "ui/MidiLearnUI.h"
#include "ui/AppState.h"
#include "ui/EditWatcher.h"
#include "model/Language.h"

namespace imp
{
    class VocalTunerPlugin;
    class ConvolutionReverbPlugin;
    class WavetableSynth;
    class GranularSynth;
    class RackPanel;
    class LfoCard;
    class SurroundCard;
    /** A knob bound to one automatable parameter of a plugin. */
    class ParamKnob : public juce::Component
    {
    public:
        ParamKnob (te::AutomatableParameter&, MidiLearn&);
        void resized() override;
        void paintOverChildren (juce::Graphics&) override;
        void update();
    private:
        te::AutomatableParameter::Ptr param;
        MidiLearn& midiLearn;
        LearnableSlider slider;
        juce::Label name, value;
        MidiLearnUI::Status learnStatus = MidiLearnUI::Status::none;
        juce::String learnText { "?" };
        float lastModulated = 0.0f;
    };

    /** One plugin in the chain: title bar + its parameters. */
    class PluginCard : public juce::Component
    {
    public:
        PluginCard (AppState&, te::Plugin&);
        ~PluginCard() override;
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void resized() override;
        void update();
        int getPreferredWidth() const;
        te::Plugin::Ptr plugin;
        juce::String getCpuText() const   { return cpuText; }

    private:
        juce::String cpuText;   // this plugin's share of the CPU, updated twice a second
        double cpuUsage = 0.0;
        int cpuTicks = 0;
        AppState& state;
        juce::TextButton enableButton { "On" }, removeButton { "X" }, editorButton { "Abrir"_t },
                         leftButton { "<" }, rightButton { ">" };
        juce::OwnedArray<ParamKnob> knobs;
        void addParamKnobs();
        std::unique_ptr<juce::TextButton> reloadButton;   // isolated plugins that crashed or hung
        int sandboxStatus = -1;
        juce::OwnedArray<juce::ComboBox> combos;   // 4OSC: preset, waves, filter, voices
        juce::OwnedArray<juce::Label> comboLabels;
        void addFourOscControls (te::FourOscPlugin&);
        juce::ComboBox* sidechainBox = nullptr;           // compressors: which track drives it; vocoder: the carrier
        juce::Array<te::AudioTrack::Ptr> sidechainTracks;
        void addSidechainControl();
        void refreshSidechainBox();
        std::unique_ptr<juce::TextButton> loadSoundButton;   // sampler: pick a sound file
        std::unique_ptr<juce::Component> waveform;
        std::shared_ptr<juce::FileChooser> chooser;
        void addSamplerControls (SamplerInstrument&);
        void addWavetableControls (WavetableSynth&);
        void addGranularControls (GranularSynth&);
        void addTunerControls (VocalTunerPlugin&);
        void addConvolutionControls (ConvolutionReverbPlugin&);
        void refreshConvolutionBox();
        juce::ComboBox* roomBox = nullptr;                 // convolution reverb: the space or IR file
        std::unique_ptr<juce::Component> eqGraph;           // equaliser: the response curve
        std::unique_ptr<juce::Component> spectrumView;      // analyser: the track's spectrum
        std::unique_ptr<RackPanel> rackPanel;               // racks: macros, chains, plugins
        static constexpr int knobW = 66, knobH = 78, eqGraphW = 300, spectrumW = 420;
        int rows = 2;
        friend class UiSelfTest;
    };

    /** Instrument + effects of the selected track, with an "add effect" menu. */
    /** Fills a menu with the Imp's effects, one submenu per category (EQ e filtros,
        Dinâmica, Espaço...). onPick gets the plugin's xml type. */
    void addEffectsMenu (juce::PopupMenu&, std::function<void (const juce::String&)> onPick);

    class DeviceChainView : public juce::Component, private juce::ChangeListener, private UiTimer
    {
    public:
        explicit DeviceChainView (AppState&);
        ~DeviceChainView() override;
        void paint (juce::Graphics&) override;
        void resized() override;
        void rebuild();

    private:
        AppState& state;
        te::Track::Ptr track;
        juce::OwnedArray<PluginCard> cards;
        juce::OwnedArray<LfoCard> lfoCards;
        std::unique_ptr<SurroundCard> surroundCard;   // surround projects: the panner, last
        juce::Viewport viewport;
        juce::Component content;
        juce::TextButton addButton { "+ Efeito"_t }, addLfoButton { "+ LFO"_t };
        juce::Label title, emptyLabel, cpuLabel;
        int cpuTicks = 0;
        TreeWatcher watcher;

        void showAddMenu();
        void syncLfoCards();
        void syncSurroundCard();
        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        void timerCallback() override;
        friend class UiSelfTest;
    };
}
