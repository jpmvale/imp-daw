#include "ui/MixerView.h"
#include "ui/Theme.h"
#include "ui/Strings.h"
#include "ui/CpuMenu.h"
#include "model/LimiterPlugin.h"
#include "model/ImpEffects.h"
#include "model/Language.h"

namespace imp
{
void LevelMeter::attach (te::LevelMeasurer* m)
{
    if (m == measurer) return;
    detach();
    measurer = m;
    if (measurer != nullptr)
        measurer->addClient (client);
}

void LevelMeter::detach()
{
    if (measurer != nullptr)
        measurer->removeClient (client);
    measurer = nullptr;
}

void LevelMeter::update()
{
    for (int c = 0; c < 2; ++c)
    {
        float db = measurer != nullptr ? client.getAndClearAudioLevel (c).dB : -100.0f;
        // Falls slowly, rises instantly
        level[c] = db > level[c] ? db : std::max (-100.0f, level[c] - 1.5f);
    }
    repaint();
}

void LevelMeter::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (Colours::background);
    g.fillRoundedRectangle (r, 2.0f);

    auto toY = [&r] (float db) { return r.getBottom() - r.getHeight() * juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 66.0f); };
    const float w = (r.getWidth() - 3.0f) / 2.0f;
    for (int c = 0; c < 2; ++c)
    {
        auto bar = juce::Rectangle<float> (r.getX() + 1.0f + c * (w + 1.0f), toY (level[c]), w, 0.0f).withBottom (r.getBottom() - 1.0f);
        juce::ColourGradient grad (juce::Colour (0xff66bb6a), 0.0f, r.getBottom(), Colours::record, 0.0f, r.getY(), false);
        grad.addColour (0.75, juce::Colour (0xffffca28));
        g.setGradientFill (grad);
        g.fillRect (bar);
    }
    g.setColour (Colours::outline);
    g.drawHorizontalLine ((int) toY (0.0f), r.getX(), r.getRight());
}

//==============================================================================
ChannelStrip::ChannelStrip (AppState& s, te::Track* t) : track (t), state (s)
{
    fader.onPopupMenu = [this] { if (auto v = getVolume()) MidiLearnUI::showMenu (state.project.getMidiLearn(), *v->volParam, &fader); };
    pan.onPopupMenu = [this] { if (auto v = getVolume()) MidiLearnUI::showMenu (state.project.getMidiLearn(), *v->panParam, &pan); };
    fader.setTooltip ("Volume (duplo clique volta a 0 dB, botão direito: aprender MIDI)"_t);
    fader.setSliderStyle (juce::Slider::LinearVertical);
    fader.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    fader.setRange (-60.0, 6.0, 0.1);
    fader.setSkewFactorFromMidPoint (-12.0);
    fader.setDoubleClickReturnValue (true, 0.0);
    fader.onValueChange = [this]
    {
        if (auto v = getVolume()) v->setVolumeDb ((float) fader.getValue());
        dbLabel.setText (juce::String (fader.getValue(), 1) + " dB", juce::dontSendNotification);
    };
    addAndMakeVisible (fader);

    pan.setSliderStyle (juce::Slider::RotaryVerticalDrag);
    pan.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    pan.setRange (-1.0, 1.0, 0.01);
    pan.setDoubleClickReturnValue (true, 0.0);
    pan.setTooltip ("Pan (duplo clique centraliza, botão direito: aprender MIDI)"_t);
    pan.onValueChange = [this] { if (auto v = getVolume()) v->setPan ((float) pan.getValue()); };
    addAndMakeVisible (pan);

    dbLabel.setJustificationType (juce::Justification::centred);
    dbLabel.setFont (juce::FontOptions (11.0f));
    dbLabel.setColour (juce::Label::textColourId, Colours::textDim);
    addAndMakeVisible (dbLabel);

    if (track != nullptr)
    {
        muteButton.setColour (juce::TextButton::buttonOnColourId, Colours::mute);
        soloButton.setColour (juce::TextButton::buttonOnColourId, Colours::solo);
        muteButton.onClick = [this] { track->setMute (! track->isMuted (false)); update(); };
        soloButton.onClick = [this] { track->setSolo (! track->isSolo (false)); update(); };
        addAndMakeVisible (muteButton);
        addAndMakeVisible (soloButton);
        if (auto lm = Project::getLevelMeter (*track))
            meter.attach (&lm->measurer);
    }
    else
    {
        // Master: the limiter keeps the song loud without clipping
        limiterButton.setClickingTogglesState (true);
        limiterButton.setColour (juce::TextButton::buttonOnColourId, Colours::accent);
        limiterButton.setTooltip ("Limiter no master: segura os picos em -0,3 dB para a música não distorcer"_t);
        limiterButton.onClick = [this]
        {
            state.edit().getUndoManager().beginNewTransaction();
            state.project.setMasterLimiterEnabled (limiterButton.getToggleState());
        };
        addAndMakeVisible (limiterButton);
    }
    addAndMakeVisible (meter);
    rebuildSends();
    update();
}

void ChannelStrip::rebuildSends()
{
    juce::Array<int> busses;
    if (auto at = audioTrack(); at != nullptr && getTrackKind (*at) != TrackKind::returnBus)
        for (auto r : state.project.getReturnTracks())
            busses.add (state.project.getReturnBus (*r));

    if (busses == sendBusses)
        return;

    sendBusses = busses;
    sends.clear();

    for (auto bus : busses)
    {
        auto s = sends.add (new juce::Slider (juce::Slider::RotaryVerticalDrag, juce::Slider::NoTextBox));
        // Knob position 0..1 maps to -60..+6 dB; fully left is off
        s->setRange (0.0, 1.0, 0.001);
        s->setDoubleClickReturnValue (true, 0.0);
        s->setColour (juce::Slider::rotarySliderFillColourId, Colours::accentBlue);
        juce::String name;
        for (auto r : state.project.getReturnTracks())
            if (state.project.getReturnBus (*r) == bus) name = r->getName();
        s->setTooltip ("Envio para "_t + name + " (duplo clique desliga)"_t);
        s->onValueChange = [this, s, bus]
        {
            const double pos = s->getValue();
            const float db = pos <= 0.0005 ? Project::sendOffDb : (float) (-60.0 + pos * 66.0);
            if (auto at = audioTrack()) state.project.setSendDb (*at, bus, db);
            s->setTooltip (db <= Project::sendOffDb ? juce::String ("desligado") : juce::String (db, 1) + " dB");
        };
        addAndMakeVisible (s);
    }
    resized();
}

te::VolumeAndPanPlugin* ChannelStrip::getVolume() const
{
    if (track != nullptr) return Project::getVolumePlugin (*track);
    return state.edit().getMasterVolumePlugin().get();
}

void ChannelStrip::update()
{
    if (auto v = getVolume())
    {
        if (! fader.isMouseButtonDown())
            fader.setValue (v->getVolumeDb(), juce::dontSendNotification);
        if (! pan.isMouseButtonDown())
            pan.setValue (v->getPan(), juce::dontSendNotification);
        dbLabel.setText (juce::String (v->getVolumeDb(), 1) + " dB", juce::dontSendNotification);
    }
    if (track != nullptr)
    {
        rebuildSends();
        for (int i = 0; i < sends.size(); ++i)
            if (! sends[i]->isMouseButtonDown())
            {
                const float db = state.project.getSendDb (*audioTrack(), sendBusses[i]);
                sends[i]->setValue (db <= -60.0f ? 0.0 : (db + 60.0) / 66.0, juce::dontSendNotification);
            }

        muteButton.setToggleState (track->isMuted (false), juce::dontSendNotification);
        soloButton.setToggleState (track->isSolo (false), juce::dontSendNotification);
    }
    else
    {
        auto limiter = dynamic_cast<LimiterPlugin*> (state.project.getMasterLimiter());
        const bool on = limiter != nullptr && limiter->isEnabled();
        limiterButton.setToggleState (on, juce::dontSendNotification);
        const float gr = on ? limiter->getGainReductionDb() : 0.0f;
        limiterButton.setButtonText (gr < -0.5f ? "Lim " + juce::String (gr, 1) : juce::String ("Limiter"));
    }
    meter.update();
    updateMidiLearn();
    updateCpu();
}

void ChannelStrip::updateMidiLearn()
{
    auto v = getVolume();
    if (v == nullptr) return;
    juce::String ft, pt;
    auto& learn = state.project.getMidiLearn();
    const auto fs = MidiLearnUI::getStatus (learn, *v->volParam, ft);
    const auto ps = MidiLearnUI::getStatus (learn, *v->panParam, pt);
    if (fs != faderLearn || ps != panLearn || ft != faderLearnText || pt != panLearnText)
    {
        faderLearn = fs; panLearn = ps; faderLearnText = ft; panLearnText = pt;
        repaint();
    }
}

void ChannelStrip::paintOverChildren (juce::Graphics& g)
{
    MidiLearnUI::drawBadge (g, fader.getBounds().withHeight (14).translated (0, -2), faderLearn,
                            faderLearnText);
    MidiLearnUI::drawBadge (g, pan.getBounds().withTrimmedTop (pan.getHeight() - 13), panLearn,
                            panLearnText);
}

void ChannelStrip::paint (juce::Graphics& g)
{
    const bool selected = track != nullptr && state.getChainTrack() == track.get();
    auto r = getLocalBounds().toFloat().reduced (2.0f);
    g.setColour (selected ? Colours::panelLight : Colours::panel.brighter (0.03f));
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (track != nullptr ? track->getColour() : Colours::accent);
    g.fillRoundedRectangle (r.removeFromTop (4.0f), 2.0f);

    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawFittedText (track != nullptr ? track->getName() : juce::String ("Master"), getLocalBounds().removeFromTop (26).reduced (6, 4).withTrimmedTop (4),
                      juce::Justification::centred, 1);

    for (int i = 0; i < sends.size(); ++i)
    {
        g.setColour (Colours::textDim);
        g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
        g.drawText (juce::String::charToString ((juce::juce_wchar) ('A' + sendBusses[i])), sends[i]->getBounds().withHeight (10).translated (0, -8),
                    juce::Justification::centred);
    }

    if (auto at = audioTrack(); at != nullptr && getTrackKind (*at) == TrackKind::returnBus)
    {
        g.setColour (Colours::accentBlue);
        g.setFont (juce::FontOptions (10.0f));
        g.drawText ("retorno", getLocalBounds().withTrimmedTop (24).removeFromTop (14), juce::Justification::centred);
    }
    else if (auto group = groupTrack())
    {
        g.setColour (group->getColour().brighter (0.4f));
        g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
        auto n = Project::getGroupTracks (*group).size();
        g.drawText ("grupo ("_t + juce::String (n) + (n == 1 ? " faixa)"_t : " faixas)"_t), getLocalBounds().withTrimmedTop (24).removeFromTop (14),
                    juce::Justification::centred);
    }
    else if (auto at2 = audioTrack())
    {
        // Tracks inside a group carry the group's colour at the bottom
        if (auto group = Project::getGroup (*at2))
        {
            g.setColour (group->getColour());
            g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (2.0f).removeFromBottom (4.0f), 2.0f);
        }
    }

    auto bottom = getLocalBounds().removeFromBottom (18).reduced (4, 0);
    if (track != nullptr)
    {
        auto n = state.project.getUserPlugins (*track).size();
        const auto plugins = juce::String (n) + (n == 1 ? " plugin" : " plugins");
        g.setFont (juce::FontOptions (10.0f));
        if (cpuText.isNotEmpty())
        {
            // "2 plugins · 12%": the CPU part coloured when heavy
            const auto cpu = juce::String::fromUTF8 (" \xc2\xb7 ") + cpuText;
            juce::GlyphArrangement ga;
            ga.addLineOfText (g.getCurrentFont(), plugins, 0, 0);
            const int wPlugins = (int) std::ceil (ga.getBoundingBox (0, -1, true).getWidth());
            ga.clear();
            ga.addLineOfText (g.getCurrentFont(), cpu, 0, 0);
            const int wCpu = (int) std::ceil (ga.getBoundingBox (0, -1, true).getWidth());
            auto line = bottom.withSizeKeepingCentre (std::min (bottom.getWidth(), wPlugins + wCpu + 2), bottom.getHeight());
            g.setColour (Colours::textDim);
            g.drawText (plugins, line.removeFromLeft (wPlugins + 1), juce::Justification::centredLeft, false);
            g.setColour (CpuUsage::severity (cpuUsage) > 0 ? cpuColour (cpuUsage) : Colours::textDim);
            g.drawText (cpu, line, juce::Justification::centredLeft, false);
        }
        else
        {
            g.setColour (Colours::textDim);
            g.drawText (plugins, bottom, juce::Justification::centred);
        }
    }
    else
    {
        g.setColour (CpuUsage::severity (cpuUsage) > 0 ? cpuColour (cpuUsage) : Colours::textDim);
        g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
        g.drawText ("CPU " + (cpuText.isNotEmpty() ? cpuText : juce::String ("-")) + (PowerSaving::isOn() ? " eco" : ""), bottom, juce::Justification::centred);
    }
}

void ChannelStrip::updateCpu()
{
    if (++cpuTicks < PowerSaving::uiRate (25) / 2)
        return;
    cpuTicks = 0;
    cpuUsage = track != nullptr ? CpuUsage::ofTrack (*track) : CpuUsage::total (state.edit().engine);
    if (auto text = CpuUsage::describe (cpuUsage); text != cpuText)
    {
        cpuText = text;
        repaint (getLocalBounds().removeFromBottom (18));
    }
}

void ChannelStrip::resized()
{
    auto r = getLocalBounds().reduced (6, 4);
    r.removeFromTop (24);
    if (groupTrack() != nullptr || (audioTrack() != nullptr && getTrackKind (*audioTrack()) == TrackKind::returnBus))
        r.removeFromTop (12);   // room for the "retorno" / "grupo" caption

    if (! sends.isEmpty())
    {
        auto row = r.removeFromTop (34);
        const int w = std::min (34, row.getWidth() / std::max (1, sends.size()));
        auto knobs = row.withSizeKeepingCentre (w * sends.size(), 34);
        for (auto s : sends)
            s->setBounds (knobs.removeFromLeft (w).reduced (2));
    }

    pan.setBounds (r.removeFromTop (40).withSizeKeepingCentre (40, 40));
    if (track != nullptr)
    {
        auto b = r.removeFromTop (22).withSizeKeepingCentre (56, 22);
        muteButton.setBounds (b.removeFromLeft (26));
        soloButton.setBounds (b.removeFromRight (26));
    }
    else
    {
        limiterButton.setBounds (r.removeFromTop (22).withSizeKeepingCentre (72, 22));
    }
    r.removeFromTop (4);
    r.removeFromBottom (16);
    dbLabel.setBounds (r.removeFromBottom (16));
    auto faderArea = r;
    meter.setBounds (faderArea.removeFromRight (12).reduced (0, 6));
    fader.setBounds (faderArea);
}

void ChannelStrip::mouseDown (const juce::MouseEvent& e)
{
    if (track == nullptr && e.y >= getHeight() - 18)
    {
        showCpuMenu (state, *this);
        return;
    }
    if (auto at = audioTrack())
        state.selectTrack (at);
    else if (auto group = groupTrack())
    {
        state.selectGroup (group);
        if (e.mods.isPopupMenu())
            showGroupMenu();
    }
}

void ChannelStrip::showGroupMenu()
{
    te::FolderTrack::Ptr group = groupTrack();
    if (group == nullptr) return;

    juce::PopupMenu m;
    m.addItem ("Renomear grupo"_t, [this, group]
    {
        auto w = std::make_shared<juce::AlertWindow> ("Renomear grupo"_t, juce::String(), juce::MessageBoxIconType::NoIcon);
        w->addTextEditor ("name", group->getName());
        w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancelar"_t, 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([w, group] (int r)
        {
            if (r == 1 && w->getTextEditorContents ("name").trim().isNotEmpty())
                group->setName (w->getTextEditorContents ("name").trim());
        }));
    });
    m.addItem ("Desfazer grupo (as faixas continuam)"_t, [this, group]
    {
        state.clearSelection();
        state.edit().getUndoManager().beginNewTransaction();
        state.project.ungroup (*group);
    });
    m.showMenuAsync ({});
}

//==============================================================================
MixerView::MixerView (AppState& s) : state (s)
{
    setComponentID ("mixer");   // tutorial target
    viewport.setViewedComponent (&content, false);
    viewport.setScrollBarsShown (false, true);
    addAndMakeVisible (viewport);

    addReturnButton.setButtonText ("+ Retorno"_t);
    addReturnButton.setTooltip ("Cria uma faixa de retorno (ex.: reverb compartilhado). Cada faixa ganha um knob de envio."_t);
    addReturnButton.onClick = [this]
    {
        juce::PopupMenu m;
        auto add = [this] (const juce::String& fx, const juce::String& name)
        {
            state.edit().getUndoManager().beginNewTransaction();
            state.project.addReturnTrack (fx, name);
        };
        m.addItem ("Reverb", [add] { add (imp::ImpReverbPlugin::xmlTypeName, "Reverb"); });
        m.addItem ("Delay", [add] { add (te::DelayPlugin::xmlTypeName, "Delay"); });
        m.addItem ("Chorus", [add] { add (te::ChorusPlugin::xmlTypeName, "Chorus"); });
        m.addItem ("Sem efeito"_t, [add] { add ({}, {}); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (addReturnButton));
    };
    addAndMakeVisible (addReturnButton);

    watcher.onChange = [this] { rebuild(); };
    state.addChangeListener (this);
    rebuild();
    startUiTimer (25);
}

MixerView::~MixerView()
{
    state.removeChangeListener (this);
}

void MixerView::rebuild()
{
    watcher.watch (state.edit().state);
    auto tracks = state.project.getMixerTracks();

    bool same = tracks.size() == strips.size();
    for (int i = 0; same && i < tracks.size(); ++i)
        same = strips[i]->track.get() == tracks[i];

    if (! same)
    {
        strips.clear();
        for (auto t : tracks)
            content.addAndMakeVisible (strips.add (new ChannelStrip (state, t)));
    }

    if (master == nullptr)
    {
        master = std::make_unique<ChannelStrip> (state, nullptr);
        addAndMakeVisible (*master);
    }

    if (auto m = state.project.getMasterMeter())
    {
        masterMeterPlugin = m;
        master->meter.attach (&m->measurer);
    }

    for (auto st : strips) st->repaint();
    resized();
}

void MixerView::timerCallback()
{
    for (auto s : strips)
        s->update();

    if (master != nullptr)
    {
        master->update();
    }
}

void MixerView::paint (juce::Graphics& g)
{
    g.fillAll (Colours::panel);
}

void MixerView::resized()
{
    auto r = getLocalBounds().reduced (4);
    if (master != nullptr)
    {
        auto m = r.removeFromRight (96);
        addReturnButton.setBounds (m.removeFromTop (26).reduced (4, 0));
        m.removeFromTop (4);
        master->setBounds (m);
    }
    r.removeFromRight (8);
    viewport.setBounds (r);

    const int w = 92;
    content.setSize (std::max (r.getWidth(), strips.size() * w), r.getHeight() - (strips.size() * w > r.getWidth() ? 10 : 0));
    for (int i = 0; i < strips.size(); ++i)
        strips[i]->setBounds (i * w, 0, w, content.getHeight());
}
}
