#pragma once
#include <JuceHeader.h>
#include "model/MidiLearn.h"

namespace imp
{
    namespace te = tracktion;

    /** Menus and drawing shared by every knob that can be modulated (LFOs, rack macros). */
    namespace ModulationUI
    {
        /** The track a parameter belongs to (plugins inside racks, rack macros and LFOs too). */
        te::Track* findTrack (te::AutomatableParameter&);
        /** The rack a parameter lives in: its plugin's rack, or the rack of a macro. */
        te::RackType* findRack (te::AutomatableParameter&);

        /** A knob's right-click menu: MIDI learn, modulate with an LFO or a macro and, for a
            macro, rename it and choose what it moves. */
        void showMenu (te::AutomatableParameter&, MidiLearn&, juce::Component* target);

        /** Every modulatable parameter of the track as submenus per plugin. */
        void addParameterMenu (juce::PopupMenu&, te::Track&,
                               std::function<void (te::AutomatableParameter&)> onChosen,
                               std::function<bool (te::AutomatableParameter&)> isTicked,
                               const te::AutomatableParameter* exclude = nullptr);

        /** An arc around a rotary slider from the set value to where modulation has it now. */
        void drawIndicator (juce::Graphics&, juce::Slider&, te::AutomatableParameter&);

        /** Asks for a new name and calls back with it. */
        void askForName (const juce::String& title, const juce::String& current, std::function<void (juce::String)>);

        /** The amount of a link as text ("+50%"). */
        juce::String amountText (float amount);
    }
}
