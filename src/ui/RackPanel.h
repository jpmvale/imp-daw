#pragma once
#include <JuceHeader.h>
#include "ui/AppState.h"
#include "ui/EditWatcher.h"
#include "model/Language.h"

namespace imp
{
    class ParamKnob;
    class PluginCard;

    /** The inside of a rack, shown in its card: eight macros, the list of chains (name, key
        range, volume, mute/solo) and the plugins of the selected chain. */
    class RackPanel : public juce::Component
    {
    public:
        RackPanel (AppState&, te::RackInstance&);
        ~RackPanel() override;

        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override;
        /** Called by the card's timer: knobs, meters and range texts. */
        void update();
        int getPreferredWidth() const;

    private:
        class ChainRow;
        AppState& state;
        te::RackInstance::Ptr rack;
        te::RackType::Ptr type;
        TreeWatcher watcher;
        juce::String structure;
        int selected = 0;

        juce::OwnedArray<ParamKnob> macroKnobs;
        juce::OwnedArray<ChainRow> rows;
        juce::OwnedArray<PluginCard> cards;
        juce::TextButton addChainButton { "+ Cadeia"_t }, addPluginButton { "+ Na cadeia"_t };
        juce::Label emptyLabel;

        static constexpr int macroW = 58, macroH = 78, chainsW = 230, rowH = 30, addW = 96;

        void refresh();
        juce::String describeStructure() const;
        void select (int chain);
        void showAddPluginMenu();
        void showChainMenu (int chain);
    };
}
