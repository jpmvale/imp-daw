#include "model/LinkSync.h"
#include "model/Project.h"

namespace imp
{
LinkSync::LinkSync (Project& p) : project (p)
{
    attach();
}

LinkSync::~LinkSync()
{
    detach();
}

te::AbletonLink* LinkSync::getLink() const
{
    return edit != nullptr ? &edit->getAbletonLink() : nullptr;
}

void LinkSync::attach()
{
    edit = &project.getEdit();
    auto& link = edit->getAbletonLink();
    link.addListener (this);
    link.setTempoConstraint ({ 20.0, 300.0 });   // the same range as the tempo box
    if (enabled)
    {
        if (tempoToRejoin)
            link.requestTempoChange (*tempoToRejoin);
        tempoToRejoin.reset();
        link.setEnabled (true);
        link.enableStartStopSync (startStopSync);
    }
}

void LinkSync::detach()
{
    if (auto link = getLink())
    {
        if (enabled && link->isConnected())
            tempoToRejoin = link->getSessionTempo();
        link->removeListener (this);
        link->setEnabled (false);
    }
    edit = nullptr;
}

void LinkSync::editAboutToChange()   { detach(); }
void LinkSync::editChanged()
{
    // Without editAboutToChange the old Edit (and its Link) is already gone: just forget it
    if (edit != &project.getEdit())
        edit = nullptr;
    detach();
    attach();
    if (onChange) onChange();
}

bool LinkSync::isEnabled() const
{
    return enabled;
}

void LinkSync::setEnabled (bool shouldBeOn)
{
    enabled = shouldBeOn;
    if (auto link = getLink())
    {
        link->setEnabled (enabled);
        if (enabled)
            link->enableStartStopSync (startStopSync);
    }
    save();
    if (onChange) onChange();
}

void LinkSync::setStartStopSync (bool shouldSync)
{
    startStopSync = shouldSync;
    if (auto link = getLink(); link != nullptr && enabled)
        link->enableStartStopSync (startStopSync);
    save();
    if (onChange) onChange();
}

int LinkSync::getNumPeers() const
{
    auto link = getLink();
    return link != nullptr && enabled ? (int) link->getNumPeers() : 0;
}

std::optional<double> LinkSync::getSessionTempo() const
{
    auto link = getLink();
    return link != nullptr && enabled ? link->getSessionTempo() : std::nullopt;
}

void LinkSync::setBpm (double bpm)
{
    project.setBpm (bpm);
    if (auto link = getLink(); link != nullptr && enabled)
        link->requestTempoChange (bpm);
}

void LinkSync::setPlaying (bool shouldPlay)
{
    auto& transport = project.getTransport();
    if (auto link = getLink(); link != nullptr && enabled && startStopSync && link->isConnected())
    {
        link->requestStartStopChange (shouldPlay);   // everyone starts on the next bar
        return;
    }
    if (shouldPlay) transport.play (false);
    else            transport.stop (false, false);
}

//==============================================================================
void LinkSync::linkRequestedStartStopChange (bool isPlaying)
{
    if (! enabled || ! startStopSync || edit == nullptr)
        return;
    auto& transport = edit->getTransport();
    if (isPlaying && ! transport.isPlaying())       transport.play (false);
    else if (! isPlaying && transport.isPlaying())  transport.stop (false, false);
    if (onChange) onChange();
}

void LinkSync::linkRequestedTempoChange (double newBpm)
{
    if (! enabled || edit == nullptr)
        return;
    // With tempo changes in the song, the one playing now follows
    auto& ts = edit->tempoSequence;
    if (ts.getNumTempos() <= 1)
        project.setBpm (newBpm);
    else
        ts.getTempoAt (edit->getTransport().getPosition()).setBpm (newBpm);
    if (onChange) onChange();
}

void LinkSync::linkConnectionChanged()
{
    if (onChange) onChange();
}

void LinkSync::linkRequestedPositionChange (te::BeatDuration adjustment)
{
    // Audio thread: jump by the difference, on the next block
    if (edit == nullptr)
        return;
    if (auto epc = edit->getTransport().getCurrentPlaybackContext())
    {
        auto& ts = edit->tempoSequence;
        const auto now = epc->getPosition();
        epc->postPosition (ts.toTime (ts.toBeats (now) + adjustment));
    }
}

juce::File LinkSync::getDefaultSettingsFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Imp").getChildFile ("link.xml");
}

void LinkSync::load (const juce::File& f)
{
    settingsFile = f;
    if (auto xml = juce::parseXML (f))
    {
        startStopSync = xml->getBoolAttribute ("startStop", true);
        if (xml->getBoolAttribute ("enabled", false) != enabled)
            setEnabled (! enabled);
    }
}

void LinkSync::save() const
{
    if (settingsFile == juce::File())
        return;
    juce::XmlElement xml ("LINK");
    xml.setAttribute ("enabled", enabled);
    xml.setAttribute ("startStop", startStopSync);
    settingsFile.getParentDirectory().createDirectory();
    xml.writeTo (settingsFile);
}
}
