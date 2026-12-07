#include "model/Racks.h"
#include "model/Project.h"
#include "model/MidiEffects.h"
#include "model/SamplerInstrument.h"
#include "model/Modulation.h"

namespace imp::Racks
{
namespace
{
    const juce::Identifier chainID ("impChain"), faderID ("impChainFader"), chainNameID ("impChainName"),
                           muteID ("impMute"), soloID ("impSolo"), kindID ("impRackKind");

    juce::UndoManager* undo (te::RackType& type)   { return &type.edit.getUndoManager(); }

    int audioInputs (te::Plugin& p)
    {
        if (! p.takesAudioInput()) return 0;
        juce::StringArray ins;
        p.getChannelNames (&ins, nullptr);
        return juce::jlimit (0, 2, ins.size());
    }

    int audioOutputs (te::Plugin& p)
    {
        if (p.getNumOutputChannelsGivenInputs (2) <= 0) return 0;
        juce::StringArray outs;
        p.getChannelNames (nullptr, &outs);
        return juce::jlimit (0, 2, outs.size());
    }

    void connectAudio (te::RackType& type, te::EditItemID from, int fromChannels, te::EditItemID to, int toChannels)
    {
        for (int i = 0; i < toChannels; ++i)   // a mono source feeds both sides
            type.addConnection (from, std::min (i, fromChannels - 1) + 1, to, i + 1);
    }

    juce::ValueTree instanceStateOf (te::Plugin& p)   { return p.state.getParent(); }   // the rack's PLUGININSTANCE

    /** Moves a plugin of the rack so that it comes just before `before` (or last in the rack). */
    void placeBefore (te::RackType& type, te::Plugin& p, te::Plugin* before)
    {
        auto moving = instanceStateOf (p);
        const int from = type.state.indexOf (moving);
        if (from < 0) return;
        int to = type.state.getNumChildren() - 1;
        if (before != nullptr)
        {
            const int target = type.state.indexOf (instanceStateOf (*before));
            if (target < 0) return;
            to = from < target ? target - 1 : target;
        }
        if (from != to)
            type.state.moveChild (from, to, undo (type));
    }

    int defaultIndex (te::Track& track, Kind kind)
    {
        auto& list = track.pluginList;
        if (kind == Kind::instrument)
        {
            int i = 0;
            for (auto p : list.getPlugins())
                if (Project::isMidiEffect (*p)) ++i;
                else break;
            return i;
        }
        int index = list.size();
        if (auto v = Project::getVolumePlugin (track))
            index = list.indexOf (v);
        return index;
    }

    te::Plugin* firstInstrument (te::Track& track)
    {
        for (auto p : track.pluginList.getPlugins())
            if (p->isSynth() && dynamic_cast<te::RackInstance*> (p) == nullptr)
                return p;
        return nullptr;
    }

    te::Plugin* addLibraryInstrument (te::RackType& type, int chain, const juce::String& id)
    {
        auto p = addPlugin (type, chain, SamplerInstrument::xmlTypeName);
        if (auto sampler = dynamic_cast<SamplerInstrument*> (p))
            sampler->loadInstrument (id);
        return p;
    }

    /** A macro that brings a chain in: the chain's fader rests at silence and the macro raises it to 0 dB. */
    void macroForChainLevel (te::RackType& type, int macroIndex, int chain, const juce::String& name, float startDb)
    {
        auto chains = getChains (type);
        auto macros = getMacros (type);
        if (! juce::isPositiveAndBelow (chain, chains.size()) || chains[chain].fader == nullptr || macroIndex >= macros.size())
            return;
        auto fader = chains[chain].fader;
        auto macro = macros[macroIndex];
        const float unity = te::decibelsToVolumeFaderPosition (0.0f);
        fader->volParam->setParameter (0.0f, juce::sendNotification);
        Modulation::link (*fader->volParam, *macro, unity);
        macro->macroName = name;
        macro->setParameter (te::decibelsToVolumeFaderPosition (startDb) / unity, juce::sendNotification);
    }
}

//==============================================================================
NoteRangePlugin* Chain::getRange() const
{
    return plugins.isEmpty() ? nullptr : dynamic_cast<NoteRangePlugin*> (plugins.getFirst());
}

juce::String getPresetName (Preset p)
{
    switch (p)
    {
        case Preset::emptyEffects:        return "Rack de efeitos vazio";
        case Preset::emptyInstruments:    return "Rack de instrumentos vazio";
        case Preset::parallelCompression: return juce::String::fromUTF8 ("Compressão paralela");
        case Preset::instrumentLayers:    return "Camadas de instrumento";
        case Preset::keyboardSplit:       return juce::String::fromUTF8 ("Divisão de teclado");
        case Preset::numPresets:          break;
    }
    return {};
}

juce::String getPresetDescription (Preset p)
{
    switch (p)
    {
        case Preset::emptyEffects:        return juce::String::fromUTF8 ("cadeias de efeitos lado a lado");
        case Preset::emptyInstruments:    return juce::String::fromUTF8 ("vários instrumentos tocando juntos");
        case Preset::parallelCompression: return juce::String::fromUTF8 ("o som seco mais uma cópia bem comprimida");
        case Preset::instrumentLayers:    return juce::String::fromUTF8 ("o instrumento da faixa com cordas por baixo");
        case Preset::keyboardSplit:       return juce::String::fromUTF8 ("baixo na mão esquerda, o instrumento da faixa na direita");
        case Preset::numPresets:          break;
    }
    return {};
}

bool presetNeedsInstrumentTrack (Preset p)
{
    return p == Preset::emptyInstruments || p == Preset::instrumentLayers || p == Preset::keyboardSplit;
}

te::RackType* getType (te::Plugin& p)
{
    if (auto ri = dynamic_cast<te::RackInstance*> (&p))
        return ri->type.get();
    return nullptr;
}

Kind getKind (te::RackType& type)
{
    return type.state[kindID].toString() == "instrument" ? Kind::instrument : Kind::effect;
}

bool isFader (te::Plugin& p)
{
    return p.state[faderID] && dynamic_cast<te::VolumeAndPanPlugin*> (&p) != nullptr;
}

juce::Array<Chain> getChains (te::RackType& type)
{
    juce::Array<Chain> chains;
    const auto plugins = type.getPlugins();

    for (auto p : plugins)
        if (isFader (*p))
        {
            Chain c;
            c.index = (int) p->state[chainID];
            c.fader = dynamic_cast<te::VolumeAndPanPlugin*> (p);
            c.name = p->state[chainNameID].toString();
            c.muted = p->state[muteID];
            c.soloed = p->state[soloID];
            chains.add (c);
        }

    std::sort (chains.begin(), chains.end(), [] (const Chain& a, const Chain& b) { return a.index < b.index; });
    for (int i = 0; i < chains.size(); ++i)
    {
        chains.getReference (i).index = i;
        if (chains[i].name.isEmpty())
            chains.getReference (i).name = "Cadeia " + juce::String (i + 1);
    }

    for (auto p : plugins)
    {
        if (isFader (*p) || chains.isEmpty())
            continue;
        const int wanted = p->state.getProperty (chainID, 0);
        for (auto& c : chains)
            if ((int) c.fader->state[chainID] == wanted)
            {
                c.plugins.add (p);
                break;
            }
    }
    return chains;
}

int getChainOf (te::Plugin& p)
{
    if (! p.isInRack())
        return -1;
    if (auto type = p.getOwnerRackType())
    {
        const auto chains = getChains (*type);
        for (auto& c : chains)
            if (c.fader == &p || c.plugins.contains (&p))
                return c.index;
    }
    return -1;
}

juce::String describePlugin (te::Plugin& p)
{
    if (isFader (p))
        if (auto type = p.getOwnerRackType())
            for (auto& c : getChains (*type))
                if (c.fader == &p)
                    return c.name.startsWithIgnoreCase ("Cadeia") ? c.name : c.name + " (cadeia)";
    return p.getName();
}

//==============================================================================
juce::ReferenceCountedArray<te::MacroParameter> getMacros (te::RackType& type)
{
    auto& list = type.getMacroParameterListForWriting();
    auto macros = list.getMacroParameters();
    while (macros.size() < numMacros)
    {
        auto m = list.createMacroParameter();
        if (m == nullptr) break;
        m->macroName = "Macro " + juce::String (macros.size() + 1);
        m->defaultValue = 0.0f;
        m->setParameter (0.0f, juce::sendNotification);
        macros = list.getMacroParameters();
    }
    return macros;
}

te::RackType* getRackOfMacro (te::Edit& edit, te::MacroParameter& macro)
{
    for (auto type : edit.getRackList().getTypes())
        if (type->getMacroParameters().contains (&macro))
            return type;
    return nullptr;
}

//==============================================================================
te::RackInstance* create (Project&, te::Track& track, Kind kind, const juce::String& name, int index)
{
    auto& edit = track.edit;
    auto type = edit.getRackList().addNewRack();
    if (type == nullptr)
        return nullptr;

    type->rackName = name;
    type->state.setProperty (kindID, kind == Kind::instrument ? "instrument" : "effect", &edit.getUndoManager());
    getMacros (*type);
    addChain (*type);

    if (index < 0)
        index = defaultIndex (track, kind);
    auto plugin = track.pluginList.insertPlugin (te::RackInstance::create (*type), index);
    return dynamic_cast<te::RackInstance*> (plugin.get());
}

te::RackInstance* wrap (Project& project, te::Plugin& plugin)
{
    auto track = plugin.getOwnerTrack();
    if (track == nullptr || plugin.isInRack() || dynamic_cast<te::RackInstance*> (&plugin) != nullptr
        || ! te::RackType::isPluginAllowed (&plugin))
        return nullptr;

    const int index = track->pluginList.indexOf (&plugin);
    if (index < 0)
        return nullptr;

    te::Plugin::Ptr keep (&plugin);
    const auto kind = plugin.isSynth() ? Kind::instrument : Kind::effect;
    auto rack = create (project, *track, kind, "Rack: " + plugin.getName(), index);
    if (rack == nullptr)
        return nullptr;

    keep->removeFromParent();
    addPlugin (*rack->type, 0, keep);
    renameChain (*rack->type, 0, keep->getName());
    return rack;
}

te::RackInstance* createPreset (Project& project, te::Track& track, Preset preset)
{
    switch (preset)
    {
        case Preset::emptyEffects:
            return create (project, track, Kind::effect, "Rack de efeitos");

        case Preset::emptyInstruments:
            return create (project, track, Kind::instrument, "Rack de instrumentos");

        case Preset::parallelCompression:
        {
            auto rack = create (project, track, Kind::effect, juce::String::fromUTF8 ("Compressão paralela"));
            if (rack == nullptr) return nullptr;
            auto& type = *rack->type;
            renameChain (type, 0, "Seco");
            const int wet = addChain (type, "Comprimido");
            if (auto comp = dynamic_cast<te::CompressorPlugin*> (addPlugin (type, wet, te::CompressorPlugin::xmlTypeName)))
            {
                comp->thresholdGain.setParameter (juce::Decibels::decibelsToGain (-30.0f), juce::sendNotification);
                comp->ratio.setParameter (1.0f / 8.0f, juce::sendNotification);   // stored as 1/ratio
                comp->attackMs.setParameter (2.0f, juce::sendNotification);
                comp->releaseMs.setParameter (120.0f, juce::sendNotification);
                comp->outputDb.setParameter (8.0f, juce::sendNotification);
            }
            macroForChainLevel (type, 0, wet, "Comprimido", -6.0f);
            return rack;
        }

        case Preset::instrumentLayers:
        case Preset::keyboardSplit:
        {
            const bool split = preset == Preset::keyboardSplit;
            te::RackInstance* rack = nullptr;
            if (auto instrument = firstInstrument (track))
                rack = wrap (project, *instrument);
            if (rack == nullptr)
            {
                rack = create (project, track, Kind::instrument, {});
                if (rack == nullptr) return nullptr;
                addLibraryInstrument (*rack->type, 0, "piano");
                renameChain (*rack->type, 0, "Piano");
            }
            auto& type = *rack->type;
            type.rackName = getPresetName (preset);

            if (split)
            {
                renameChain (type, 0, juce::String::fromUTF8 ("Mão direita"));
                setKeyRange (type, 0, 60, 127);
                const int left = addChain (type, juce::String::fromUTF8 ("Mão esquerda"));
                addLibraryInstrument (type, left, "baixo");
                setKeyRange (type, left, 0, 59);
            }
            else
            {
                const int pad = addChain (type, "Cordas");
                addLibraryInstrument (type, pad, "cordas");
                macroForChainLevel (type, 0, pad, "Cordas", -8.0f);
            }
            return rack;
        }

        case Preset::numPresets:
            break;
    }
    return nullptr;
}

void remove (te::RackInstance& rack)
{
    te::RackType::Ptr type = rack.type;
    auto& edit = rack.edit;
    rack.deleteFromParent();

    if (type == nullptr)
        return;
    for (auto p : te::getAllPlugins (edit, false))
        if (auto other = dynamic_cast<te::RackInstance*> (p))
            if (other->type == type)
                return;   // still used elsewhere
    edit.getRackList().removeRackType (type);
}

//==============================================================================
int addChain (te::RackType& type, const juce::String& name)
{
    const int index = getChains (type).size();
    auto fader = type.edit.getPluginCache().createNewPlugin (te::VolumeAndPanPlugin::xmlTypeName, {});
    if (fader == nullptr)
        return -1;

    fader->state.setProperty (faderID, true, nullptr);
    fader->state.setProperty (chainID, index, nullptr);
    fader->state.setProperty (chainNameID, name.isNotEmpty() ? name : "Cadeia " + juce::String (index + 1), nullptr);
    if (! type.addPlugin (fader, { 0.9f, (float) (index + 1) / 10.0f }, false))
        return -1;
    rewire (type);
    return index;
}

void removeChain (te::RackType& type, int chain)
{
    auto chains = getChains (type);
    if (! juce::isPositiveAndBelow (chain, chains.size()))
        return;

    for (auto p : chains[chain].plugins)
        p->deleteFromParent();
    if (auto f = chains[chain].fader)
        f->deleteFromParent();

    auto* um = undo (type);
    for (int i = chain + 1; i < chains.size(); ++i)
    {
        chains[i].fader->state.setProperty (chainID, i - 1, um);
        for (auto p : chains[i].plugins)
            p->state.setProperty (chainID, i - 1, um);
    }
    rewire (type);
}

void renameChain (te::RackType& type, int chain, const juce::String& name)
{
    auto chains = getChains (type);
    if (juce::isPositiveAndBelow (chain, chains.size()))
        chains[chain].fader->state.setProperty (chainNameID, name, undo (type));
}

void setMuted (te::RackType& type, int chain, bool muted)
{
    auto chains = getChains (type);
    if (! juce::isPositiveAndBelow (chain, chains.size()))
        return;
    chains[chain].fader->state.setProperty (muteID, muted, undo (type));
    rewire (type);
}

void setSoloed (te::RackType& type, int chain, bool soloed)
{
    auto chains = getChains (type);
    if (! juce::isPositiveAndBelow (chain, chains.size()))
        return;
    chains[chain].fader->state.setProperty (soloID, soloed, undo (type));
    rewire (type);
}

NoteRangePlugin* setKeyRange (te::RackType& type, int chain, int lowNote, int highNote)
{
    auto chains = getChains (type);
    if (! juce::isPositiveAndBelow (chain, chains.size()))
        return nullptr;

    auto range = chains[chain].getRange();
    if (range == nullptr)
    {
        auto p = type.edit.getPluginCache().createNewPlugin (NoteRangePlugin::xmlTypeName, {});
        if (p == nullptr || ! addPlugin (type, chain, p, 0))
            return nullptr;
        range = dynamic_cast<NoteRangePlugin*> (p.get());
    }
    if (range != nullptr)
        range->setRange (lowNote, highNote);
    return range;
}

//==============================================================================
bool addPlugin (te::RackType& type, int chain, te::Plugin::Ptr plugin, int position)
{
    auto chains = getChains (type);
    if (plugin == nullptr || ! juce::isPositiveAndBelow (chain, chains.size()) || ! te::RackType::isPluginAllowed (plugin))
        return false;

    auto existing = chains[chain].plugins;
    if (position < 0)
    {
        // MIDI effects first, then the instrument, then audio effects (like a track)
        int midiEffects = 0;
        for (auto p : existing)
            if (Project::isMidiEffect (*p)) ++midiEffects;
            else break;
        position = Project::isMidiEffect (*plugin) || plugin->isSynth() ? midiEffects : existing.size();
    }
    position = juce::jlimit (0, existing.size(), position);

    plugin->state.setProperty (chainID, chain, nullptr);
    const int count = existing.size() + 1;
    if (! type.addPlugin (plugin, { (float) (position + 1) / (float) (count + 2), (float) (chain + 1) / 10.0f }, false))
        return false;

    if (position < existing.size())
        placeBefore (type, *plugin, existing[position]);
    rewire (type);
    return true;
}

te::Plugin* addPlugin (te::RackType& type, int chain, const juce::String& xmlType, int position)
{
    auto p = type.edit.getPluginCache().createNewPlugin (xmlType, {});
    if (p == nullptr || ! addPlugin (type, chain, p, position))
        return nullptr;

    if (auto eq = dynamic_cast<te::EqualiserPlugin*> (p.get()))
    {
        eq->setLowFreq (80.0f);
        eq->setMidFreq1 (400.0f);
        eq->setMidFreq2 (2500.0f);
        eq->setHighFreq (10000.0f);
    }
    return p.get();
}

void removePlugin (te::Plugin& plugin)
{
    if (isFader (plugin))
        return;
    te::RackType::Ptr type = plugin.getOwnerRackType();
    plugin.deleteFromParent();
    if (type != nullptr)
        rewire (*type);
}

void movePlugin (te::Plugin& plugin, int delta)
{
    te::RackType::Ptr type = plugin.getOwnerRackType();
    if (type == nullptr || isFader (plugin))
        return;
    const int chain = getChainOf (plugin);
    auto chains = getChains (*type);
    if (! juce::isPositiveAndBelow (chain, chains.size()))
        return;

    auto& list = chains.getReference (chain).plugins;
    const int index = list.indexOf (&plugin);
    const int target = index + delta;
    if (index < 0 || ! juce::isPositiveAndBelow (target, list.size()))
        return;

    // Moving a plugin onto its neighbour's place swaps them
    const int from = type->state.indexOf (instanceStateOf (plugin));
    const int to = type->state.indexOf (instanceStateOf (*list[target]));
    if (from >= 0 && to >= 0)
        type->state.moveChild (from, to, undo (*type));
    rewire (*type);
}

//==============================================================================
void rewire (te::RackType& type)
{
    struct Connection { te::EditItemID source, dest; int sourcePin, destPin; };
    std::vector<Connection> old;
    for (auto c : type.getConnections())
        old.push_back ({ c->sourceID.get(), c->destID.get(), c->sourcePin.get(), c->destPin.get() });
    for (auto& c : old)
        type.removeConnection (c.source, c.sourcePin, c.dest, c.destPin);

    const auto chains = getChains (type);
    bool anySolo = false;
    for (auto& c : chains)
        anySolo = anySolo || c.soloed;

    const te::EditItemID rackIO;   // the rack's own inputs and outputs
    for (auto& c : chains)
    {
        if (c.fader == nullptr || c.muted || (anySolo && ! c.soloed))
            continue;

        te::EditItemID audioFrom = rackIO, midiFrom = rackIO;
        int audioChannels = 2;
        for (auto p : c.plugins)
        {
            if (p->takesMidiInput())
            {
                type.addConnection (midiFrom, 0, p->itemID, 0);
                midiFrom = p->itemID;
            }
            if (const int ins = audioInputs (*p); ins > 0)
                connectAudio (type, audioFrom, audioChannels, p->itemID, ins);
            if (const int outs = audioOutputs (*p); outs > 0)
            {
                audioFrom = p->itemID;
                audioChannels = outs;
            }
        }
        connectAudio (type, audioFrom, audioChannels, c.fader->itemID, 2);
        connectAudio (type, c.fader->itemID, 2, rackIO, 2);
    }
}
}
