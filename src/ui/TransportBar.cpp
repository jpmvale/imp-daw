#include "ui/TransportBar.h"
#include "ui/Theme.h"
#include "ui/Strings.h"
#include "model/Session.h"
#include "model/Timeline.h"
#include "model/LinkSync.h"
#include "ui/CpuMenu.h"
#include "model/Language.h"

namespace imp
{
static juce::Path makeTriangle()
{
    juce::Path p; p.addTriangle (0, 0, 0, 10, 9, 5); return p;
}

TransportBar::TransportBar (AppState& s) : state (s)
{
    playButton.setButtonText ("Play");
    playButton.setComponentID ("play");        // tutorial targets
    bpmSlider.setComponentID ("bpm");
    stopButton.setButtonText ("Stop");
    recordButton.setButtonText ("Gravar"_t);
    recordMenuButton.setButtonText (juce::String::fromUTF8 ("\xe2\x96\xbe"));
    recordButton.setConnectedEdges (juce::Button::ConnectedOnRight);
    recordMenuButton.setConnectedEdges (juce::Button::ConnectedOnLeft);

    for (auto* b : { &toStartButton, &playButton, &stopButton, &recordButton, &recordMenuButton, static_cast<juce::TextButton*> (&linkButton), &loopButton, &punchButton,
                     &metronomeButton, &settingsButton })
        addAndMakeVisible (b);

    linkButton.setTooltip ("Ableton Link: tocar no mesmo andamento e na mesma batida que outros apps e aparelhos na sua rede (Live, Bitwig, apps de celular, outro Imp). Botão direito: opções"_t);
    linkButton.setColour (juce::TextButton::buttonOnColourId, Colours::accentBlue);
    linkButton.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    linkButton.onClick = [this]
    {
        if (state.link != nullptr) state.link->setEnabled (! state.link->isEnabled());
        updateLinkButton();
    };
    linkButton.onRightClick = [this] { showLinkMenu(); };

    toStartButton.setTooltip ("Voltar ao início (Home)"_t);
    playButton.setTooltip ("Tocar / pausar (Espaço)"_t);
    recordButton.setTooltip ("Gravar nas faixas armadas (R)"_t);
    loopButton.setTooltip ("Repetir o trecho marcado na régua (L)"_t);
    punchButton.setTooltip ("Punch in/out: gravar só dentro do trecho marcado na régua (P)"_t);
    recordMenuButton.setTooltip ("Opções de gravação"_t);
    metronomeButton.setTooltip ("Clique do metrônomo (M)"_t);

    for (auto* b : { &arrangeViewButton, &sessionViewButton })
    {
        addAndMakeVisible (b);
        b->setRadioGroupId (1001);
        b->setColour (juce::TextButton::buttonOnColourId, Colours::accentBlue);
        b->setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    }
    arrangeViewButton.setConnectedEdges (juce::Button::ConnectedOnRight);
    sessionViewButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
    arrangeViewButton.setTooltip ("Linha do tempo (Tab alterna)"_t);
    sessionViewButton.setTooltip ("Session View: lançar clipes e cenas ao vivo (Tab alterna)"_t);
    arrangeViewButton.onClick = [this] { state.showSession (false); };
    sessionViewButton.onClick = [this] { state.showSession (true); };

    loopButton.setClickingTogglesState (true);
    punchButton.setClickingTogglesState (true);
    punchButton.setColour (juce::TextButton::buttonOnColourId, Colours::record);
    metronomeButton.setClickingTogglesState (true);
    recordButton.setColour (juce::TextButton::buttonOnColourId, Colours::record);
    playButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff66bb6a));

    toStartButton.onClick = [this] { state.project.getTransport().setPosition (te::TimePosition()); };
    playButton.onClick = [this]
    {
        auto& t = state.project.getTransport();
        auto play = [this] (bool on) { if (state.link != nullptr) state.link->setPlaying (on); else if (on) state.project.getTransport().play (false); else state.project.getTransport().stop (false, false); };
        if (t.isPlaying()) { play (false); Session::stopAll (state.edit()); }
        else               play (true);
    };
    stopButton.onClick = [this]
    {
        auto& t = state.project.getTransport();
        if (t.isPlaying()) { if (state.link != nullptr) state.link->setPlaying (false); else t.stop (false, false); }
        else               t.setPosition (te::TimePosition());
        Session::stopAll (state.edit());
    };
    recordButton.onClick = [this]
    {
        auto& t = state.project.getTransport();
        if (t.isRecording()) t.stop (false, false);
        else                 t.record (false, true);
    };
    recordMenuButton.onClick = [this] { showRecordMenu(); };
    loopButton.onClick = [this] { state.project.setLooping (loopButton.getToggleState()); updateButtons(); };
    punchButton.onClick = [this] { state.project.setPunchInOut (punchButton.getToggleState()); updateButtons(); };
    metronomeButton.onClick = [this] { state.project.setMetronome (metronomeButton.getToggleState()); };
    settingsButton.onClick = [this] { if (onSettings) onSettings(); };

    bpmSlider.setSliderStyle (juce::Slider::IncDecButtons);
    bpmSlider.setIncDecButtonsMode (juce::Slider::incDecButtonsDraggable_Vertical);
    bpmSlider.setRange (20.0, 300.0, 1.0);
    bpmSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 50, 24);
    bpmSlider.onValueChange = [this]
    {
        // With tempo changes, the box edits the tempo in effect at the playhead
        auto& edit = state.edit();
        auto& ts = edit.tempoSequence;
        if (ts.getNumTempos() <= 1)
        {
            if (state.link != nullptr) state.link->setBpm (bpmSlider.getValue());   // with Link on, everyone follows
            else                       state.project.setBpm (bpmSlider.getValue());
        }
        else
            ts.getTempoAt (state.project.getTransport().getPosition()).setBpm (bpmSlider.getValue());
    };
    addAndMakeVisible (bpmSlider);

    bpmLabel.setText ("BPM", juce::dontSendNotification);
    bpmLabel.setColour (juce::Label::textColourId, Colours::textDim);
    addAndMakeVisible (bpmLabel);

    for (auto* l : { &positionLabel, &timeLabel })
    {
        l->setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 20.0f, juce::Font::bold));
        l->setJustificationType (juce::Justification::centred);
        l->setColour (juce::Label::textColourId, Colours::accent);
        addAndMakeVisible (l);
    }
    timeLabel.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 14.0f, juce::Font::plain));
    timeLabel.setColour (juce::Label::textColourId, Colours::textDim);

    cpuButton.setTooltip ("Quanto o áudio está usando do processador. Clique para ver os plugins mais pesados e o modo econômico."_t);
    cpuButton.onClick = [this] { showCpuMenu (state, cpuButton); };
    addAndMakeVisible (cpuButton);

    nameLabel.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    nameLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (nameLabel);

    refresh();
    startUiTimer (30);
}

void TransportBar::refresh()
{
    bpmSlider.setValue (state.project.getBpm(), juce::dontSendNotification);
    loopButton.setToggleState (state.project.isLooping(), juce::dontSendNotification);
    metronomeButton.setToggleState (state.project.isMetronomeOn(), juce::dontSendNotification);
    nameLabel.setText (state.project.getName() + (state.edit().hasChangedSinceSaved() ? " *" : ""), juce::dontSendNotification);
    updateButtons();
}

void TransportBar::updateButtons()
{
    auto& t = state.project.getTransport();
    playButton.setToggleState (t.isPlaying(), juce::dontSendNotification);
    playButton.setButtonText (t.isPlaying() ? "Pausar"_t : "Play");
    recordButton.setToggleState (t.isRecording(), juce::dontSendNotification);
    loopButton.setToggleState (state.project.isLooping(), juce::dontSendNotification);
    punchButton.setToggleState (state.project.isPunchInOut(), juce::dontSendNotification);
    arrangeViewButton.setToggleState (! state.isSessionShowing(), juce::dontSendNotification);
    sessionViewButton.setToggleState (state.isSessionShowing(), juce::dontSendNotification);
}

void TransportBar::updateLinkButton()
{
    auto link = state.link;
    const bool on = link != nullptr && link->isEnabled();
    const int peers = on ? link->getNumPeers() : 0;
    linkButton.setToggleState (on, juce::dontSendNotification);
    const juce::String text = peers > 0 ? "Link " + juce::String (peers) : juce::String ("Link");
    if (linkButton.getButtonText() != text)
        linkButton.setButtonText (text);
}

void TransportBar::showLinkMenu()
{
    auto link = state.link;
    if (link == nullptr) return;
    juce::PopupMenu m;
    m.addSectionHeader ("Ableton Link");
    m.addItem ("Ligado"_t, true, link->isEnabled(), [this, link] { link->setEnabled (! link->isEnabled()); updateLinkButton(); });
    m.addItem ("Play e stop juntos com os outros"_t, true, link->isStartStopSync(), [link] { link->setStartStopSync (! link->isStartStopSync()); });
    m.addSeparator();
    const int peers = link->getNumPeers();
    m.addItem (! link->isEnabled() ? "Desligado"_t
               : peers == 0 ? "Procurando outros apps na rede..."_t
               : (peers == 1 ? "1 app conectado"_t : juce::String (peers) + " apps conectados"_t), false, false, nullptr);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&linkButton));
}

void TransportBar::showRecordMenu()
{
    using Mode = Project::LoopRecordMode;
    const auto mode = state.project.getLoopRecordMode();
    juce::PopupMenu m;
    m.addSectionHeader ("Contagem antes de gravar"_t);
    const int countIn = state.project.getCountInBars();
    m.addItem ("Sem contagem"_t, true, countIn == 0, [this] { state.project.setCountInBars (0); });
    m.addItem ("1 compasso"_t, true, countIn == 1, [this] { state.project.setCountInBars (1); });
    m.addItem ("2 compassos"_t, true, countIn == 2, [this] { state.project.setCountInBars (2); });
    m.addSeparator();
    m.addSectionHeader ("Gravando MIDI com o loop ligado"_t);
    m.addItem ("Uma tomada por volta (escolher depois)"_t, true, mode == Mode::takes,
               [this] { state.project.setLoopRecordMode (Mode::takes); });
    m.addItem ("Somar as notas a cada volta (overdub)"_t, true, mode == Mode::overdub,
               [this] { state.project.setLoopRecordMode (Mode::overdub); });
    m.addSeparator();
    m.addItem ("Punch in/out: gravar só no trecho marcado (P)"_t, true, state.project.isPunchInOut(),
               [this] { state.project.setPunchInOut (! state.project.isPunchInOut()); updateButtons(); });
    m.addSeparator();
    m.addItem ("Áudio em loop: sempre uma tomada por volta"_t, false, false, nullptr);
    m.addItem ("Várias faixas armadas (R) gravam juntas, cada uma da sua entrada"_t, false, false, nullptr);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&recordMenuButton));
}

void TransportBar::timerCallback()
{
    auto& t = state.project.getTransport();
    auto pos = t.getPosition();
    auto& ts = state.edit().tempoSequence;
    auto beats = ts.toBeats (pos).inBeats();
    const auto p = Timeline::getPosition (state.edit(), beats);
    positionLabel.setText (juce::String::formatted ("%03d . %d . %d", p.bar + 1, p.beat + 1, p.sixteenth + 1), juce::dontSendNotification);

    const double secs = pos.inSeconds();
    timeLabel.setText (juce::String::formatted ("%02d:%06.3f", (int) secs / 60, std::fmod (secs, 60.0)), juce::dontSendNotification);

    const double bpmNow = Timeline::getBpmAt (state.edit(), beats);
    if (! bpmSlider.isMouseButtonDown() && std::abs (bpmSlider.getValue() - bpmNow) > 0.001)
        bpmSlider.setValue (bpmNow, juce::dontSendNotification);

    loopButton.setToggleState (state.project.isLooping(), juce::dontSendNotification);
    metronomeButton.setToggleState (state.project.isMetronomeOn(), juce::dontSendNotification);
    nameLabel.setText (state.project.getName() + (state.edit().hasChangedSinceSaved() ? " *" : ""), juce::dontSendNotification);
    updateButtons();
    updateLinkButton();
    if (++cpuTicks >= PowerSaving::uiRate (30) / 4)
    {
        cpuTicks = 0;
        updateCpuButton();
    }
}

void TransportBar::updateCpuButton()
{
    const auto usage = CpuUsage::total (state.edit().engine);
    const auto text = "CPU " + (usage > 0.0 ? CpuUsage::describe (usage) : juce::String ("-")) + (PowerSaving::isOn() ? " eco" : "");
    if (cpuButton.getButtonText() != text)
        cpuButton.setButtonText (text);
    cpuButton.setColour (juce::TextButton::textColourOffId, CpuUsage::severity (usage) > 0 ? cpuColour (usage) : Colours::text);
    cpuButton.setToggleState (PowerSaving::isOn(), juce::dontSendNotification);
}

void TransportBar::paint (juce::Graphics& g)
{
    g.fillAll (Colours::panel);
    g.setColour (Colours::outline);
    g.drawHorizontalLine (getHeight() - 1, 0.0f, (float) getWidth());

    auto display = positionLabel.getBounds().getUnion (timeLabel.getBounds()).expanded (6, 4).toFloat();
    g.setColour (Colours::background);
    g.fillRoundedRectangle (display, 6.0f);

    g.setColour (Colours::accent);
    g.setFont (juce::FontOptions (22.0f, juce::Font::bold));
    g.drawText ("imp", 12, 0, 60, getHeight(), juce::Justification::centredLeft);
}

void TransportBar::resized()
{
    auto r = getLocalBounds().reduced (8, 10);
    // Narrow windows (laptops, 1024 px screens) get smaller controls so everything fits
    const bool compact = getWidth() < 1400;
    const bool tiny = getWidth() < 1150;
    auto size = [compact, tiny] (int wide, int narrow, int smallest) { return tiny ? smallest : compact ? narrow : wide; };
    r.removeFromLeft (size (60, 52, 40));

    auto button = [&r] (juce::Component& c, int w) { c.setBounds (r.removeFromLeft (w)); r.removeFromLeft (4); };
    button (toStartButton, size (36, 32, 26));
    button (playButton, size (70, 62, 52));
    button (stopButton, size (56, 52, 44));
    recordButton.setBounds (r.removeFromLeft (size (64, 60, 52)));
    button (recordMenuButton, 22);
    r.removeFromLeft (size (12, 8, 4));

    auto display = r.removeFromLeft (size (170, 140, 104));
    positionLabel.setBounds (display.removeFromTop (display.getHeight() * 3 / 5));
    timeLabel.setBounds (display);
    r.removeFromLeft (size (16, 10, 6));

    button (bpmLabel, size (36, 34, 34));
    button (bpmSlider, size (110, 84, 56));
    r.removeFromLeft (size (8, 4, 2));
    button (linkButton, size (58, 52, 42));
    loopButton.setBounds (r.removeFromLeft (size (52, 48, 42)));
    r.removeFromLeft (2);
    button (punchButton, size (60, 56, 50));
    metronomeButton.setButtonText (tiny ? juce::String ("Click") : "Metr\xc3\xb4nomo"_t);
    button (metronomeButton, size (96, 90, 54));
    r.removeFromLeft (size (16, 10, 4));
    arrangeViewButton.setBounds (r.removeFromLeft (size (76, 70, 58)));
    sessionViewButton.setBounds (r.removeFromLeft (size (76, 70, 58)));
    r.removeFromLeft (size (8, 6, 4));

    settingsButton.setBounds (r.removeFromRight (size (100, 92, 76)));
    r.removeFromRight (4);
    cpuButton.setBounds (r.removeFromRight (size (92, 86, 72)));
    r.removeFromRight (8);
    nameLabel.setBounds (r);
    nameLabel.setVisible (r.getWidth() > 60);
}
}
