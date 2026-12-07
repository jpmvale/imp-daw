#include "model/MidiLearn.h"
#include "model/Project.h"

namespace imp
{
static const juce::Identifier mappingsType ("IMPMIDILEARN"), mappingType ("MAPPING"),
                              channelID ("channel"), ccID ("cc"), ownerID ("owner"), paramID ("param");

MidiLearn::MidiLearn (Project& p) : project (p)
{
    project.engine.getDeviceManager().deviceManager.addMidiInputDeviceCallback ({}, this);
}

MidiLearn::~MidiLearn()
{
    project.engine.getDeviceManager().deviceManager.removeMidiInputDeviceCallback ({}, this);
    cancelPendingUpdate();
}

juce::ValueTree MidiLearn::getState (bool create) const
{
    auto& editState = project.getEdit().state;
    auto v = editState.getChildWithName (mappingsType);
    if (! v.isValid() && create)
    {
        v = juce::ValueTree (mappingsType);
        editState.appendChild (v, nullptr);
    }
    return v;
}

juce::String MidiLearn::getOwnerID (te::AutomatableParameter& p)
{
    if (auto plugin = p.getPlugin())
        return plugin->itemID.toString();
    // LFOs and rack macros: the modifier or the macro list they belong to
    if (dynamic_cast<te::MacroParameter*> (&p) != nullptr)
        return {};    // a macro's own id is already unique
    return p.getOwnerID().toString();
}

te::AutomatableParameter* MidiLearn::findParameter (const juce::ValueTree& m) const
{
    const auto owner = m[ownerID].toString();
    const auto id = m[paramID].toString();

    for (auto p : project.getEdit().getAllAutomatableParams (true))
        if (p->paramID == id && getOwnerID (*p) == owner)
            return p;

    return nullptr;
}

void MidiLearn::startLearning (te::AutomatableParameter& p)   { learning = &p; if (onChange) onChange(); }
void MidiLearn::cancelLearning()                               { learning = nullptr; if (onChange) onChange(); }

void MidiLearn::addMapping (te::AutomatableParameter& p, int channel, int controller)
{
    removeMapping (p);

    // One parameter per controller: the newest mapping wins
    auto state = getState (true);
    for (int i = state.getNumChildren(); --i >= 0;)
        if ((int) state.getChild (i)[channelID] == channel && (int) state.getChild (i)[ccID] == controller)
            state.removeChild (i, nullptr);

    juce::ValueTree m (mappingType);
    m.setProperty (channelID, channel, nullptr)
     .setProperty (ccID, controller, nullptr)
     .setProperty (ownerID, getOwnerID (p), nullptr)
     .setProperty (paramID, p.paramID, nullptr);
    state.appendChild (m, nullptr);
}

bool MidiLearn::getMapping (te::AutomatableParameter& p, int& channel, int& controller) const
{
    auto state = getState (false);
    const auto owner = getOwnerID (p);
    for (auto m : state)
        if (m[paramID].toString() == p.paramID && m[ownerID].toString() == owner)
        {
            channel = m[channelID];
            controller = m[ccID];
            return true;
        }
    return false;
}

void MidiLearn::removeMapping (te::AutomatableParameter& p)
{
    auto state = getState (false);
    const auto owner = getOwnerID (p);
    for (int i = state.getNumChildren(); --i >= 0;)
        if (state.getChild (i)[paramID].toString() == p.paramID && state.getChild (i)[ownerID].toString() == owner)
            state.removeChild (i, nullptr);
    if (onChange) onChange();
}

int MidiLearn::getNumMappings() const
{
    return getState (false).getNumChildren();
}

void MidiLearn::handleMidi (const juce::MidiMessage& msg)
{
    if (! msg.isController())
        return;

    const int channel = msg.getChannel(), controller = msg.getControllerNumber();
    const float value = (float) msg.getControllerValue() / 127.0f;

    if (learning != nullptr)
    {
        auto p = learning;
        learning = nullptr;
        addMapping (*p, channel, controller);
        p->setNormalisedParameter (value, juce::sendNotification);
        if (onChange) onChange();
        return;
    }

    for (auto m : getState (false))
        if ((int) m[channelID] == channel && (int) m[ccID] == controller)
            if (auto p = findParameter (m))
                p->setNormalisedParameter (value, juce::sendNotification);
}

void MidiLearn::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& msg)
{
    if (! msg.isController())
        return;

    const juce::ScopedLock sl (pendingLock);
    pending.add (msg);
    triggerAsyncUpdate();
}

void MidiLearn::handleAsyncUpdate()
{
    juce::Array<juce::MidiMessage> messages;
    {
        const juce::ScopedLock sl (pendingLock);
        messages.swapWith (pending);
    }

    // Only the newest value of each controller matters
    for (int i = 0; i < messages.size(); ++i)
    {
        bool newerExists = false;
        for (int j = i + 1; j < messages.size() && ! newerExists; ++j)
            newerExists = messages[j].getChannel() == messages[i].getChannel()
                       && messages[j].getControllerNumber() == messages[i].getControllerNumber();
        if (! newerExists)
            handleMidi (messages[i]);
    }
}
}
