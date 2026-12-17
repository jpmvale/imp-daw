#include "model/UndoHistory.h"
#include "model/Project.h"
#include "model/Language.h"

namespace imp
{
namespace IDs = te::IDs;

bool UndoHistory::logging = false;

UndoHistory::UndoHistory (te::Edit& e)
    : edit (e), undoManager (e.getUndoManager()), root (e.state)
{
    root.addListener (this);
    undoManager.addChangeListener (this);
}

UndoHistory::~UndoHistory()
{
    undoManager.removeChangeListener (this);
    root.removeListener (this);
}

juce::String UndoHistory::unnamed()
{
    return "Edição"_t;
}

juce::StringArray UndoHistory::getSteps() const
{
    juce::StringArray steps;
    const auto undos = undoManager.getUndoDescriptions();   // newest first
    for (int i = undos.size(); --i >= 0;)
        steps.add (undos[i].isNotEmpty() ? undos[i] : unnamed());
    for (auto& r : undoManager.getRedoDescriptions())
        steps.add (r.isNotEmpty() ? r : unnamed());
    return steps;
}

int UndoHistory::getCurrentIndex() const
{
    return undoManager.getUndoDescriptions().size() - 1;
}

void UndoHistory::goTo (int index)
{
    flush();
    int current = getCurrentIndex();
    while (current > index && undoManager.canUndo() && undoManager.undo())
        --current;
    while (current < index && undoManager.canRedo() && undoManager.redo())
        ++current;
}

void UndoHistory::flush()
{
    nameOpenTransaction (false);
}

//==============================================================================
juce::String UndoHistory::pluginName (const juce::ValueTree& plugin)
{
    const auto type = plugin[IDs::type].toString();
    for (auto& e : getBuiltInEffects())
        if (e.xmlTypeName == type)
            return e.displayName;
    if (type == "volume") return "Volume";
    if (auto name = plugin[IDs::name].toString(); name.isNotEmpty()) return name;
    return type;
}

juce::String UndoHistory::describe (Kind kind, int count, const Event& first)
{
    auto plural = [count] (const juce::String& one, const juce::String& many)
    {
        return count > 1 ? many.replace ("%", juce::String (count)) : one;
    };
    switch (kind)
    {
        case Kind::trackAdded:
        {
            // The name is set after the track goes in, so read it now
            const auto name = first.tree[IDs::name].toString();
            return count > 1 ? plural ("", "% faixas novas"_t) : name.isNotEmpty() ? "Nova faixa: "_t + name : "Nova faixa"_t;
        }
        case Kind::trackRemoved:  return plural ("Faixa apagada"_t, "% faixas apagadas"_t);
        case Kind::timeSig:       return "Fórmula de compasso"_t;
        case Kind::tempo:         return "Andamento"_t;
        case Kind::clipAdded:     return plural ("Clipe criado"_t, "% clipes criados"_t);
        case Kind::clipRemoved:   return plural ("Clipe apagado"_t, "% clipes apagados"_t);
        case Kind::pluginAdded:   return count > 1 ? plural ("", "% efeitos adicionados"_t) : "Efeito: "_t + first.detail;
        case Kind::pluginRemoved: return count > 1 ? plural ("", "% efeitos removidos"_t) : "Efeito removido: "_t + first.detail;
        case Kind::noteAdded:     return plural ("Nota adicionada"_t, "% notas adicionadas"_t);
        case Kind::noteRemoved:   return plural ("Nota apagada"_t, "% notas apagadas"_t);
        case Kind::clipMove:      return plural ("Clipe movido"_t, "% clipes movidos"_t);
        case Kind::clipResize:    return plural ("Tamanho do clipe"_t, "Tamanho de % clipes"_t);
        case Kind::clipEdit:      return plural ("Clipe editado"_t, "% clipes editados"_t);
        case Kind::noteEdit:      return plural ("Nota editada"_t, "% notas editadas"_t);
        case Kind::steps:         return "Passos da bateria"_t;
        case Kind::automation:    return "Automação"_t;
        case Kind::marker:        return "Marcador"_t;
        case Kind::rename:        return "Renomear"_t;
        case Kind::pluginParam:   return first.detail.isNotEmpty() ? "Ajuste: "_t + first.detail : "Ajuste de efeito"_t;
        case Kind::trackEdit:     return "Faixa editada"_t;
        case Kind::other:         break;
    }
    return unnamed();
}

void UndoHistory::record (Kind kind, const juce::ValueTree& tree, const juce::String& detail)
{
    // Undo and redo replay old steps; other threads (background jobs) never come from the user
    if (undoManager.isPerformingUndoRedo() || ! juce::MessageManager::existsAndIsCurrentThread())
        return;

    if (const int actions = undoManager.getNumActionsInCurrentTransaction(); actions > 0)
    {
        // A step is open: this change belongs to it, and it can be renamed right now. It is
        // the step seen last time if the depth is the same and it only gained actions (a step
        // can start with actions that change no part of the Edit this listens to).
        const bool sameStep = ! checkStep && actions >= namedActions
                                && undoManager.getUndoDescriptions().size() == namedDepth;
        namedActions = actions;
        pending.push_back ({ kind, tree, detail });
        nameOpenTransaction (sameStep);
        return;
    }

    // The first action of a new step (or a change outside any step). Changes still waiting
    // belong to a step that was closed meanwhile: they must not name the one starting now.
    checkStep = true;
    const int step = undoManager.getUndoDescriptions().size() + 1;
    if (! pending.empty() && pendingStep != step)
        pending.clear();
    pendingStep = step;
    if (pending.size() < 20000)
        pending.push_back ({ kind, tree, detail });
}

static bool isTransport (const juce::ValueTree& v)
{
    return v.hasType (IDs::TRANSPORT) || v.getParent().hasType (IDs::TRANSPORT);
}

static bool isInAutomation (const juce::ValueTree& v)
{
    return v.hasType (IDs::AUTOMATIONCURVE) || v.getParent().hasType (IDs::AUTOMATIONCURVE);
}

static bool isSteps (const juce::ValueTree& v)
{
    for (auto t = v; t.isValid(); t = t.getParent())
    {
        if (t.hasType (IDs::STEPCLIP)) return true;
        if (te::Clip::isClipState (t) || te::TrackList::isTrack (t)) return false;
    }
    return false;
}

// Properties Tracktion changes without undo (mute and solo are not steps in Tracktion)
static bool isNotUndoable (const juce::Identifier& id)
{
    static const juce::Identifier ids[] = { IDs::mute, IDs::solo, IDs::soloIsolate, IDs::bypass, IDs::showingTakes,
                                            IDs::lastSignificantChange, IDs::hash, IDs::frozen, IDs::frozenIndividually,
                                            IDs::effectsVisible, IDs::playSlotClips, IDs::midiNoteMap, IDs::ghostTracks,
                                            IDs::maxInputs, IDs::timecodeFormat, IDs::alwaysUseRelativePaths };
    for (auto& i : ids)
        if (i == id)
            return true;
    return false;
}

void UndoHistory::logChange (const juce::String& what)
{
    if (! logging)
        return;
    const auto thread = juce::MessageManager::existsAndIsCurrentThread() ? "" : " (outra thread)";
    const int actions = undoManager.getNumActionsInCurrentTransaction();
    auto& log = otherChanges[undoManager.getUndoDescriptions().size() - (actions > 0 ? 1 : 0)];
    if (log.size() < 10)
        log.addIfNotAlreadyThere (what + thread + (actions > 0 ? "" : " (sem passo aberto)")
                                  + (undoManager.isPerformingUndoRedo() ? " (desfazendo)" : ""));
}

void UndoHistory::valueTreePropertyChanged (juce::ValueTree& v, const juce::Identifier& id)
{
    logChange (v.getType().toString() + "." + id.toString());
    // A clip's mute is a step (a track's isn't)
    if (isTransport (v) || (isNotUndoable (id) && ! (id == IDs::mute && te::Clip::isClipState (v))))
        return;
    if (v.hasType (IDs::MARKERCLIP))                    record (Kind::marker, v);
    else if (isInAutomation (v))                        record (Kind::automation, v);
    else if (v.hasType (IDs::NOTE))                     record (Kind::noteEdit, v);
    else if (isSteps (v) && ! v.hasType (IDs::STEPCLIP)) record (Kind::steps, v);
    else if (te::Clip::isClipState (v))
    {
        if (id == IDs::start || id == IDs::offset)      record (Kind::clipMove, v);
        else if (id == IDs::length)                     record (Kind::clipResize, v);
        else if (id == IDs::name)                       record (Kind::rename, v);
        else                                            record (Kind::clipEdit, v);
    }
    else if (te::TrackList::isTrack (v))
    {
        if (id == IDs::name)                            record (Kind::rename, v);
        else                                            record (Kind::trackEdit, v);
    }
    else if (v.hasType (IDs::PLUGIN))
    {
        juce::String what = pluginName (v);
        if (v[IDs::type].toString() == "volume")
            what = id == IDs::pan ? "Pan" : "Volume";
        record (Kind::pluginParam, v, what);
    }
    else if (v.hasType (IDs::TEMPO))                    record (Kind::tempo, v);
    else if (v.hasType (IDs::TIMESIG))                  record (Kind::timeSig, v);
    else                                                record (Kind::other, v, id.toString());
}

void UndoHistory::valueTreeChildAdded (juce::ValueTree& parent, juce::ValueTree& child)
{
    logChange ("+" + child.getType().toString() + " em " + parent.getType().toString());
    if (isTransport (parent))
        return;
    if (te::TrackList::isTrack (child))                 record (Kind::trackAdded, child);
    else if (child.hasType (IDs::MARKERCLIP))           record (Kind::marker, child);
    else if (te::Clip::isClipState (child))             record (Kind::clipAdded, child);
    else if (child.hasType (IDs::PLUGIN))               record (Kind::pluginAdded, child, pluginName (child));
    else if (child.hasType (IDs::NOTE))                 record (Kind::noteAdded, child);
    else if (isInAutomation (child) || isInAutomation (parent)) record (Kind::automation, child);
    else if (isSteps (parent))                          record (Kind::steps, child);
    else if (child.hasType (IDs::TEMPO))                record (Kind::tempo, child);
    else if (child.hasType (IDs::TIMESIG))              record (Kind::timeSig, child);
    else                                                record (Kind::other, child, "+ " + parent.getType().toString());
}

void UndoHistory::valueTreeChildRemoved (juce::ValueTree& parent, juce::ValueTree& child, int)
{
    logChange ("-" + child.getType().toString() + " de " + parent.getType().toString());
    if (isTransport (parent))
        return;
    if (te::TrackList::isTrack (child))                 record (Kind::trackRemoved, child);
    else if (child.hasType (IDs::MARKERCLIP))           record (Kind::marker, child);
    else if (te::Clip::isClipState (child))             record (Kind::clipRemoved, child);
    else if (child.hasType (IDs::PLUGIN))               record (Kind::pluginRemoved, child, pluginName (child));
    else if (child.hasType (IDs::NOTE))                 record (Kind::noteRemoved, child);
    else if (isInAutomation (child) || isInAutomation (parent)) record (Kind::automation, child);
    else if (isSteps (parent))                          record (Kind::steps, child);
    else if (child.hasType (IDs::TEMPO))                record (Kind::tempo, child);
    else if (child.hasType (IDs::TIMESIG))              record (Kind::timeSig, child);
    else                                                record (Kind::other, child, "- " + parent.getType().toString());
}

juce::String UndoHistory::getUnnamedChanges (int step) const
{
    auto it = otherChanges.find (step);
    return it != otherChanges.end() ? it->second.joinIntoString (", ") : juce::String();
}

void UndoHistory::changeListenerCallback (juce::ChangeBroadcaster*)
{
    nameOpenTransaction (false);
}

void UndoHistory::startStep()
{
    for (auto& k : stats)
        k = {};
    addedClips.clearQuick();
    removedClips.clearQuick();
}

void UndoHistory::add (const Event& e)
{
    auto kind = e.kind;
    if (kind == Kind::clipAdded || kind == Kind::clipRemoved)
    {
        const auto id = e.tree[IDs::id].toString();
        auto& other = kind == Kind::clipAdded ? removedClips : addedClips;
        if (other.contains (id))
        {
            // Taken off one track and put on another: one move, not a removal and an addition
            auto& undone = stats[(size_t) (kind == Kind::clipAdded ? Kind::clipRemoved : Kind::clipAdded)];
            for (int i = undone.trees.size(); --i >= 0;)
                if (undone.trees.getReference (i)[IDs::id].toString() == id)
                    undone.trees.remove (i);
            undone.any = ! undone.trees.isEmpty() || undone.more > 0;
            kind = Kind::clipMove;
        }
        else
        {
            (kind == Kind::clipAdded ? addedClips : removedClips).add (id);
        }
    }

    auto& k = stats[(size_t) kind];
    if (! k.any)
    {
        k.any = true;
        k.first = e;
    }
    if (k.trees.size() < 1000)
        k.trees.addIfNotAlreadyThere (e.tree);
    else
        ++k.more;
}

void UndoHistory::nameOpenTransaction (bool sameStepAsBefore)
{
    if (undoManager.isPerformingUndoRedo())
        return;

    if (! sameStepAsBefore)
    {
        juce::Array<const juce::UndoableAction*> actions;
        undoManager.getActionsInCurrentTransaction (actions);
        if (actions.isEmpty())
        {
            // Nothing open: the step was closed by a new one, or it was an undo or redo. Changes
            // that came in meanwhile were not part of any step.
            if (pendingStep != undoManager.getUndoDescriptions().size() + 1)
                pending.clear();
            checkStep = true;
            return;
        }

        const int depth = undoManager.getUndoDescriptions().size();
        if (depth != namedDepth || actions.getFirst() != namedFirstAction)
        {
            startStep();
            namedDepth = depth;
            namedFirstAction = actions.getFirst();
            namedAs = undoManager.getCurrentTransactionName();
            explicitName = namedAs.isNotEmpty();
        }
        namedActions = actions.size();
        checkStep = false;
    }

    if (! explicitName && undoManager.getCurrentTransactionName() != namedAs)
        explicitName = true;   // someone named it meanwhile

    if (explicitName)
    {
        pending.clear();
        return;
    }

    for (auto& e : pending)
        add (e);
    pending.clear();

    for (int i = numKinds; --i >= 0;)
    {
        auto& k = stats[(size_t) i];
        if (k.trees.isEmpty() && k.more == 0)
            continue;
        const auto name = describe ((Kind) i, k.trees.size() + k.more, k.first);
        if (name != namedAs)
        {
            undoManager.setCurrentTransactionName (name);
            namedAs = name;
        }
        return;
    }
}
}
