#include "model/Controllers.h"
#include "model/Project.h"

namespace imp
{
ControllerHub::ControllerHub (Project& p) : project (p)
{
    scan();
    startTimerHz (20);
}

ControllerHub::~ControllerHub()
{
    stopTimer();
    cancelPendingUpdate();
    for (auto& c : connections)
    {
        if (c->input != nullptr) c->input->stop();
        if (c->pad != nullptr) c->pad->stop();
    }
    connections.clear();
}

juce::StringArray ControllerHub::getConnectedNames() const
{
    juce::StringArray names;
    for (auto& c : connections)
        names.add (PadController::getModelName (c->pad->getModel()));
    return names;
}

juce::Array<juce::Point<int>> ControllerHub::getWindows() const
{
    juce::Array<juce::Point<int>> windows;
    for (auto& c : connections)
        windows.add ({ c->pad->getTrackOffset(), c->pad->getSceneOffset() });
    return windows;
}

void ControllerHub::editAboutToChange()   { paused = true; }

void ControllerHub::editChanged()
{
    paused = false;
    for (auto& c : connections)
        c->pad->invalidate();
}

void ControllerHub::scan()
{
    const auto inputs = juce::MidiInput::getAvailableDevices();
    const auto outputs = juce::MidiOutput::getAvailableDevices();
    bool changed = false;

    // Gone: unplugged
    for (auto it = connections.begin(); it != connections.end();)
    {
        const bool present = std::any_of (inputs.begin(), inputs.end(), [&] (auto& d) { return d.identifier == (*it)->inputId; });
        if (! present)
        {
            if ((*it)->input != nullptr) (*it)->input->stop();
            it = connections.erase (it);
            changed = true;
        }
        else
            ++it;
    }

    // New: plugged in. Tracktion must let go of the ports first (one owner on Windows)
    for (auto& in : inputs)
    {
        auto model = PadController::detect (in.name);
        if (! model || std::any_of (connections.begin(), connections.end(), [&] (auto& c) { return c->inputId == in.identifier; }))
            continue;

        const juce::MidiDeviceInfo* out = nullptr;
        for (auto& o : outputs)
            if (PadController::detect (o.name) == model && (out == nullptr || o.name.equalsIgnoreCase (in.name)))
                out = &o;
        if (out == nullptr)
            continue;

        auto& dm = project.engine.getDeviceManager();
        for (auto& d : dm.getMidiInDevices())
            if (d->getName() == in.name && d->isEnabled()) d->setEnabled (false);
        for (int i = 0; i < dm.getNumMidiOutDevices(); ++i)
            if (auto d = dm.getMidiOutDevice (i); d != nullptr && d->getName() == out->name && d->isEnabled())
                d->setEnabled (false);

        auto c = std::make_unique<Connection>();
        c->inputId = in.identifier;
        c->outputId = out->identifier;
        c->input = juce::MidiInput::openDevice (in.identifier, this);
        c->output = juce::MidiOutput::openDevice (out->identifier);
        if (c->input == nullptr || c->output == nullptr)
            continue;
        auto* output = c->output.get();
        c->pad = std::make_unique<PadController> (*model, project, [output] (const juce::MidiMessage& m) { output->sendMessageNow (m); });
        c->input->start();
        c->pad->start();
        connections.push_back (std::move (c));
        changed = true;
    }

    if (changed && onDevicesChanged)
        onDevicesChanged();
}

void ControllerHub::timerCallback()
{
    if (++ticks % 40 == 0)   // every 2 s: plugged or unplugged?
        scan();
    if (paused)
        return;
    for (auto& c : connections)
        c->pad->refresh();
}

void ControllerHub::handleIncomingMidiMessage (juce::MidiInput* source, const juce::MidiMessage& m)
{
    if (m.isActiveSense() || m.isMidiClock())
        return;
    {
        const juce::ScopedLock sl (pendingLock);
        pending.emplace_back (source, m);
    }
    triggerAsyncUpdate();
}

void ControllerHub::handleAsyncUpdate()
{
    std::vector<std::pair<juce::MidiInput*, juce::MidiMessage>> messages;
    {
        const juce::ScopedLock sl (pendingLock);
        messages.swap (pending);
    }
    if (paused)
        return;
    for (auto& [source, m] : messages)
        for (auto& c : connections)
            if (c->input.get() == source)
                c->pad->handleIncoming (m);
}
}
