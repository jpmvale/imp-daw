#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;
    class Project;
    class NoteRangePlugin;

    /** Racks: several chains of plugins side by side in one slot of a track. Each chain has its
        own volume, pan, mute and solo and, in instrument racks, a key/velocity range (a
        NoteRangePlugin at its start), so a rack can layer instruments, split the keyboard or run
        effects in parallel. Eight macro knobs per rack can move any parameter inside.

        Built on Tracktion racks: the plugins carry their chain number as a property, every chain
        ends in a VolumeAndPan "fader" that holds the chain's name and switches, and rewire()
        rebuilds the rack's connections from that whenever something changes. */
    namespace Racks
    {
        struct Chain
        {
            int index = 0;
            juce::String name;
            te::VolumeAndPanPlugin* fader = nullptr;   // the chain's volume and pan (always last)
            juce::Array<te::Plugin*> plugins;         // in order, without the fader
            bool muted = false, soloed = false;

            /** The chain's key range, when its first plugin is one. */
            NoteRangePlugin* getRange() const;
        };

        enum class Kind { instrument, effect };

        enum class Preset { emptyEffects, emptyInstruments, parallelCompression, instrumentLayers, keyboardSplit, numPresets };
        juce::String getPresetName (Preset);
        juce::String getPresetDescription (Preset);
        bool presetNeedsInstrumentTrack (Preset);

        /** The rack type behind a RackInstance (null for any other plugin). */
        te::RackType* getType (te::Plugin&);
        Kind getKind (te::RackType&);
        juce::Array<Chain> getChains (te::RackType&);
        /** The chain a plugin inside a rack belongs to (-1 when it isn't in one). */
        int getChainOf (te::Plugin&);
        bool isFader (te::Plugin&);
        /** A readable name for a plugin inside a rack ("Cadeia 2" for a chain fader). */
        juce::String describePlugin (te::Plugin&);

        /** A new, empty rack on the track (instrument racks where the instrument goes, effect racks
            before the fader), with one chain and its eight macros. */
        te::RackInstance* create (Project&, te::Track&, Kind, const juce::String& name, int index = -1);
        te::RackInstance* createPreset (Project&, te::Track&, Preset);
        /** Puts a plugin of the track into a new rack, in the same slot, as the first chain. */
        te::RackInstance* wrap (Project&, te::Plugin&);
        /** Deletes the rack from its track, and its type when no other instance uses it. */
        void remove (te::RackInstance&);

        int addChain (te::RackType&, const juce::String& name = {});
        void removeChain (te::RackType&, int chain);
        void renameChain (te::RackType&, int chain, const juce::String&);
        void setMuted (te::RackType&, int chain, bool);
        void setSoloed (te::RackType&, int chain, bool);
        /** Gives the chain a key range (adds the NoteRangePlugin the first time). */
        NoteRangePlugin* setKeyRange (te::RackType&, int chain, int lowNote, int highNote);

        /** Adds a plugin to a chain. position -1 puts MIDI effects first, then instruments, then effects. */
        bool addPlugin (te::RackType&, int chain, te::Plugin::Ptr, int position = -1);
        te::Plugin* addPlugin (te::RackType&, int chain, const juce::String& xmlType, int position = -1);
        void removePlugin (te::Plugin&);
        /** Moves a plugin earlier (-1) or later (+1) in its chain. */
        void movePlugin (te::Plugin&, int delta);

        /** Rebuilds the connections: rack input -> each audible chain -> its fader -> rack output. */
        void rewire (te::RackType&);

        static constexpr int numMacros = 8;
        /** The rack's macros (made the first time, all at zero). */
        juce::ReferenceCountedArray<te::MacroParameter> getMacros (te::RackType&);
        /** The rack whose macro this is (or null). */
        te::RackType* getRackOfMacro (te::Edit&, te::MacroParameter&);
    }
}
