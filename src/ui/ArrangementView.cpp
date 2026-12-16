#include "ui/ArrangementView.h"
#include "model/ClipEdit.h"
#include "model/Takes.h"
#include "model/Timeline.h"
#include "model/AudioToMidi.h"
#include "model/LoopSlicer.h"
#include "ui/StemSeparationUI.h"
#include "model/AudioQuantize.h"
#include "ui/Theme.h"
#include "ui/Strings.h"
#include "model/Automation.h"
#include "model/Session.h"
#include "model/AudioClips.h"
#include "ui/BrowserPanel.h"

namespace imp
{
static juce::String kindLabel (TrackKind k)
{
    switch (k)
    {
        case TrackKind::drums: return "Bateria";
        case TrackKind::audio: return "Áudio"_u;
        case TrackKind::returnBus: return "Retorno (envios no mixer)";
        case TrackKind::instrument: break;
    }
    return "Instrumento";
}

//==============================================================================
TrackHeader::TrackHeader (AppState& s, te::AudioTrack& t) : track (&t), state (s)
{
    name.setEditable (false, true, false);
    name.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    name.onTextChange = [this] { if (track != nullptr) track->setName (name.getText()); };
    name.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (name);

    muteButton.setColour (juce::TextButton::buttonOnColourId, Colours::mute);
    soloButton.setColour (juce::TextButton::buttonOnColourId, Colours::solo);
    armButton.setColour (juce::TextButton::buttonOnColourId, Colours::record);
    muteButton.setTooltip ("Silenciar");
    soloButton.setTooltip ("Solo");
    armButton.setTooltip ("Armar para gravação"_u);

    muteButton.onClick = [this] { track->setMute (! track->isMuted (false)); refresh(); };
    soloButton.onClick = [this] { track->setSolo (! track->isSolo (false)); refresh(); };
    armButton.onClick  = [this]
    {
        const bool arm = ! state.project.isTrackArmed (*track);
        if (getTrackKind (*track) != TrackKind::audio)
            state.selectTrack (track.get());   // MIDI goes to the selected track

        state.project.setTrackArmed (*track, arm);
        if (arm && getTrackKind (*track) == TrackKind::audio && state.project.getTrackInput (*track).isEmpty())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Gravar",
                                                    "Nenhuma entrada de áudio encontrada. Escolha a interface em Arquivo > Configurações de áudio e MIDI."_u);
        refresh();
    };

    autoButton.setTooltip ("Mostrar automação"_u);
    autoButton.setColour (juce::TextButton::buttonOnColourId, Colours::accentBlue);
    autoButton.onClick = [this]
    {
        auto& lane = state.lane (*track);
        lane.visible = ! lane.visible;
        if (lane.paramID.isEmpty())
            if (auto vol = track->getVolumePlugin())
                lane.paramID = Automation::getID (*vol->volParam);
        refresh();
        if (auto v = findParentComponentOfClass<ArrangementView>())
            v->rebuild();
    };

    for (auto* b : { &muteButton, &soloButton, &armButton, &autoButton })
        addAndMakeVisible (b);

    inputButton.setTooltip ("Entrada que esta faixa grava e se você ouve a entrada"_u);
    inputButton.setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
    inputButton.setColour (juce::TextButton::textColourOffId, Colours::textDim);
    inputButton.setConnectedEdges (15);
    inputButton.onClick = [this] { showInputMenu(); };
    addChildComponent (inputButton);

    paramBox.onChange = [this]
    {
        auto i = paramBox.getSelectedId() - 1;
        if (juce::isPositiveAndBelow (i, paramList.size()))
        {
            state.lane (*track).paramID = Automation::getID (*paramList[i]);
            if (auto v = findParentComponentOfClass<ArrangementView>())
                v->repaint();
        }
    };
    addChildComponent (paramBox);
    clearAutoButton.setTooltip ("Apagar os pontos deste parâmetro"_u);
    clearAutoButton.onClick = [this]
    {
        if (auto p = Automation::find (*track, state.lane (*track).paramID))
        {
            state.edit().getUndoManager().beginNewTransaction();
            Automation::clear (*p, &state.edit().getUndoManager());
        }
    };
    addChildComponent (clearAutoButton);

    volume.onPopupMenu = [this]
    {
        if (auto v = track->getVolumePlugin())
            MidiLearnUI::showMenu (state.project.getMidiLearn(), *v->volParam, &volume);
    };
    volume.setSliderStyle (juce::Slider::LinearHorizontal);
    volume.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    volume.setRange (-60.0, 6.0, 0.1);
    volume.setSkewFactorFromMidPoint (-12.0);
    volume.setDoubleClickReturnValue (true, 0.0);
    volume.setPopupDisplayEnabled (true, true, nullptr);
    volume.setTextValueSuffix (" dB");
    volume.onValueChange = [this]
    {
        if (auto v = track->getVolumePlugin())
            v->setVolumeDb ((float) volume.getValue());
    };
    addAndMakeVisible (volume);

    refresh();
}

void TrackHeader::refresh()
{
    if (track == nullptr) return;
    name.setText (track->getName(), juce::dontSendNotification);
    muteButton.setToggleState (track->isMuted (false), juce::dontSendNotification);
    soloButton.setToggleState (track->isSolo (false), juce::dontSendNotification);
    armButton.setToggleState (state.project.isTrackArmed (*track), juce::dontSendNotification);

    if (auto v = track->getVolumePlugin())
        if (! volume.isMouseButtonDown())
            volume.setValue (v->getVolumeDb(), juce::dontSendNotification);

    if (getTrackKind (*track) == TrackKind::audio)
    {
        auto in = state.project.getTrackInput (*track);
        auto text = juce::String::fromUTF8 ("\xe2\x86\x92 ") + (in.isNotEmpty() ? in : juce::String ("Escolher entrada"));
        const auto mon = state.project.getTrackMonitor (*track);
        if (mon == Project::Monitor::on) text << juce::String::fromUTF8 (" \xe2\x80\xa2 ouvindo");
        inputButton.setButtonText (text + juce::String::fromUTF8 (" \xe2\x96\xbe"));
        inputButton.setVisible (true);
    }
    else
        inputButton.setVisible (false);

    const bool laneVisible = state.lane (*track).visible;
    autoButton.setToggleState (laneVisible, juce::dontSendNotification);
    paramBox.setVisible (laneVisible);
    clearAutoButton.setVisible (laneVisible);
    if (laneVisible)
        fillParamBox();

    auto group = Project::getGroup (*track);
    const auto gid = group != nullptr ? group->itemID : te::EditItemID();
    if (gid != groupID)
    {
        groupID = gid;
        resized();
    }

    repaint();
}

int TrackHeader::leftInset() const
{
    return groupID.isValid() ? 12 : 0;
}

void TrackHeader::fillParamBox()
{
    auto params = Automation::getParameters (*track);
    auto current = state.lane (*track).paramID;

    // Rebuild only when the parameter list or the "has points" markers change.
    juce::String signature;
    for (auto* p : params)
        signature << Automation::getID (*p) << (p->hasAutomationPoints() ? "*" : "") << "|";

    if (signature != paramSignature)
    {
        paramSignature = signature;
        paramList = params;
        paramBox.clear (juce::dontSendNotification);

        auto* root = paramBox.getRootMenu();
        const auto marker = juce::String::fromUTF8 (" \xe2\x97\x8f"); // bullet: has points
        std::unique_ptr<juce::PopupMenu> sub;
        te::Plugin* subOwner = nullptr;

        auto flush = [&]
        {
            if (sub != nullptr && subOwner != nullptr)
                root->addSubMenu (subOwner->getName(), *sub);
            sub.reset();
            subOwner = nullptr;
        };

        for (int i = 0; i < params.size(); ++i)
        {
            auto* p = params[i];
            auto label = p->getParameterName();
            if (p->hasAutomationPoints()) label << marker;

            auto* owner = p->getPlugin();
            if (owner == nullptr || dynamic_cast<te::VolumeAndPanPlugin*> (owner) != nullptr)
            {
                flush();
                root->addItem (i + 1, Automation::getDisplayName (*p) + (p->hasAutomationPoints() ? marker : juce::String()));
                continue;
            }

            if (owner != subOwner)
            {
                flush();
                sub = std::make_unique<juce::PopupMenu>();
                subOwner = owner;
            }
            sub->addItem (i + 1, label);
        }
        flush();
    }

    for (int i = 0; i < paramList.size(); ++i)
        if (Automation::getID (*paramList[i]) == current)
        {
            paramBox.setSelectedId (i + 1, juce::dontSendNotification);
            paramBox.setText (Automation::getDisplayName (*paramList[i]), juce::dontSendNotification);
        }
}

void TrackHeader::paint (juce::Graphics& g)
{
    const bool selected = state.getSelectedTrack() == track.get();
    g.fillAll (selected ? Colours::panelLight : Colours::panel);
    const int inset = leftInset();
    if (auto group = Project::getGroup (*track))
    {
        // Group strip: the group's colour, with its name on the first track of the group
        g.setColour (group->getColour());
        g.fillRect (0, 0, inset - 2, getHeight());
        auto tracks = Project::getGroupTracks (*group);
        if (tracks.getFirst() == track.get())
        {
            juce::Graphics::ScopedSaveState save (g);
            g.addTransform (juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi, 0.0f, 0.0f)
                                .translated (0.0f, (float) ArrangementView::trackHeight));
            g.setColour (juce::Colours::black.withAlpha (0.8f));
            g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
            g.drawFittedText (group->getName(), 2, 0, ArrangementView::trackHeight - 4, inset - 2, juce::Justification::centred, 1, 0.6f);
        }
    }
    g.setColour (track->getColour());
    g.fillRect (inset, 0, 5, getHeight());
    g.setColour (Colours::outline);
    g.drawHorizontalLine (getHeight() - 1, 0.0f, (float) getWidth());
    if (getHeight() > ArrangementView::trackHeight)
    {
        g.setColour (Colours::background.withAlpha (0.5f));
        g.fillRect (5 + inset, ArrangementView::trackHeight, getWidth() - 5 - inset, getHeight() - ArrangementView::trackHeight);
        g.setColour (Colours::textDim);
        g.setFont (juce::FontOptions (10.0f));
        g.drawText ("Automação"_u, 14 + inset, ArrangementView::trackHeight + 4, 100, 12, juce::Justification::left);
    }

    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (11.0f));
    auto kind = kindLabel (getTrackKind (*track));
    if (state.project.getMidiTargetTrack() == track.get())
        kind << juce::String::fromUTF8 ("  \xe2\x80\xa2 teclado");
    if (state.project.isFrozen (*track))
    {
        g.setColour (juce::Colour (0xff81d4fa));
        kind << juce::String::fromUTF8 ("  \xe2\x80\xa2 congelada");
    }
    g.drawText (kind, 14 + inset, 24, inputButton.isVisible() ? 40 : getWidth() - 20 - inset, 14, juce::Justification::centredLeft);
}

void TrackHeader::resized()
{
    auto all = getLocalBounds().withTrimmedLeft (leftInset());
    auto r = all.removeFromTop (ArrangementView::trackHeight).reduced (8, 4);
    r.removeFromLeft (4);
    auto top = r.removeFromTop (20);
    auto buttons = top.removeFromRight (104);
    name.setBounds (top);
    for (auto* b : { &muteButton, &soloButton, &armButton, &autoButton })
    {
        b->setBounds (buttons.removeFromLeft (23));
        buttons.removeFromLeft (3);
    }
    inputButton.setBounds (r.getX() + 44, r.getY() + 1, r.getWidth() - 44, 14);
    r.removeFromTop (16);
    volume.setBounds (r.removeFromTop (18).withTrimmedRight (2));

    if (! all.isEmpty())
    {
        auto lane = all.reduced (8, 4).withTrimmedLeft (4).withTrimmedTop (14);
        clearAutoButton.setBounds (lane.removeFromRight (52).withHeight (22));
        lane.removeFromRight (4);
        paramBox.setBounds (lane.withHeight (22));
    }
}

void TrackHeader::mouseDown (const juce::MouseEvent& e)
{
    state.selectTrack (track.get());

    if (e.mods.isPopupMenu())
        showMenu();
    else if (e.getNumberOfClicks() == 2)
        name.showEditor();
}

void TrackHeader::showInputMenu()
{
    auto& p = state.project;
    auto current = p.getTrackInput (*track);
    juce::PopupMenu m;
    m.addSectionHeader ("Gravar da entrada");
    auto names = p.getAudioInputNames();
    if (names.isEmpty())
        m.addItem ("Nenhuma entrada de áudio (veja Arquivo > Configurações de áudio e MIDI)"_u, false, false, nullptr);
    for (auto& n : names)
        m.addItem ((n.contains ("+") ? juce::String::fromUTF8 ("Estéreo: ") : juce::String ("Mono: ")) + n, true, n == current,
                   [this, n] { state.project.setTrackInput (*track, n); refresh(); });
    m.addItem ("Nenhuma", true, current.isEmpty(), [this] { state.project.setTrackArmed (*track, false); state.project.setTrackInput (*track, {}); refresh(); });

    m.addSectionHeader ("Ouvir a entrada");
    const auto mon = p.getTrackMonitor (*track);
    auto setMon = [this] (Project::Monitor v) { return [this, v] { state.project.setTrackMonitor (*track, v); refresh(); }; };
    m.addItem ("Automático (enquanto a faixa está armada)"_u, true, mon == Project::Monitor::automatic, setMon (Project::Monitor::automatic));
    m.addItem ("Sempre", true, mon == Project::Monitor::on, setMon (Project::Monitor::on));
    m.addItem ("Nunca (use fones na interface)"_u, true, mon == Project::Monitor::off, setMon (Project::Monitor::off));
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&inputButton));
}

void TrackHeader::showMenu()
{
    juce::PopupMenu m;
    m.addItem ("Renomear", [this] { name.showEditor(); });
    if (isMidiTrack (*track))
        m.addItem ("Novo clipe no fim", [this]
        {
            auto& p = state.project;
            auto end = p.getSongLength();
            auto beat = state.edit().tempoSequence.toBeats (te::TimePosition() + end);
            if (track->getClips().isEmpty()) beat = te::BeatPosition();
            if (auto c = p.addDefaultClip (*track, beat)) state.selectClip (c);
        });

    juce::PopupMenu colours;
    const juce::Colour palette[] = { juce::Colour (0xffff7a59), juce::Colour (0xff4fc3f7), juce::Colour (0xff9ccc65),
                                     juce::Colour (0xffffca28), juce::Colour (0xffba68c8), juce::Colour (0xff4db6ac),
                                     juce::Colour (0xfff06292), juce::Colour (0xff7986cb) };
    const char* names[] = { "Laranja", "Azul", "Verde", "Amarelo", "Roxo", "Turquesa", "Rosa", "Anil" };
    for (int i = 0; i < 8; ++i)
        colours.addItem (names[i], [this, c = palette[i]] { track->setColour (c); });
    m.addSubMenu ("Cor", colours);

    // Groups: tracks summed into one bus with its own volume and effects
    m.addSeparator();
    te::AudioTrack::Ptr t = track;
    auto current = Project::getGroup (*track);
    auto tracks = state.project.getTracks();
    const int index = tracks.indexOf (track.get());
    auto undoable = [this] { state.edit().getUndoManager().beginNewTransaction(); };

    if (current == nullptr && index + 1 < tracks.size() && Project::getGroup (*tracks[index + 1]) == nullptr
        && getTrackKind (*tracks[index + 1]) != TrackKind::returnBus && getTrackKind (*track) != TrackKind::returnBus)
        m.addItem ("Agrupar com a faixa de baixo (" + tracks[index + 1]->getName() + ")", [this, t, next = te::AudioTrack::Ptr (tracks[index + 1]), undoable]
        {
            undoable();
            state.project.createGroup ({ t.get(), next.get() });
        });
    if (current == nullptr)
        m.addItem ("Criar grupo com esta faixa", [this, t, undoable] { undoable(); state.project.createGroup ({ t.get() }); });

    juce::PopupMenu groups;
    for (auto g : state.project.getGroups())
        if (g != current)
            groups.addItem (g->getName(), [this, t, grp = te::FolderTrack::Ptr (g), undoable] { undoable(); state.project.moveToGroup (*t, grp.get()); });
    if (groups.getNumItems() > 0)
        m.addSubMenu ("Mover para o grupo", groups);

    if (current != nullptr)
    {
        m.addItem ("Tirar do grupo " + current->getName(), [this, t, undoable] { undoable(); state.project.moveToGroup (*t, nullptr); });
        m.addItem ("Desfazer o grupo " + current->getName(), [this, grp = te::FolderTrack::Ptr (current), undoable]
        {
            undoable();
            state.project.ungroup (*grp);
        });
        m.addItem ("Efeitos do grupo " + current->getName(), [this, grp = te::FolderTrack::Ptr (current)] { state.selectGroup (grp.get()); });
    }

    m.addSeparator();
    if (getTrackKind (*track) != TrackKind::returnBus)
    {
        const bool frozen = state.project.isFrozen (*track);
        m.addItem (frozen ? "Descongelar faixa" : "Congelar faixa (economiza CPU)", ! track->getClips().isEmpty() || frozen, frozen, [this, t, frozen]
        {
            state.edit().getUndoManager().beginNewTransaction();
            auto r = state.project.setFrozen (*t, ! frozen);
            if (r.failed())
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Congelar faixa", r.getErrorMessage());
            repaint();
            if (auto parent = getParentComponent()) parent->repaint();
        });
    }
    m.addItem ("Apagar faixa", [this]
    {
        auto t = track;
        state.clearSelection();
        state.project.deleteTrack (*t);
    });
    m.showMenuAsync ({});
}

//==============================================================================
TrackLanes::TrackLanes (ArrangementView& v) : view (v)
{
    setWantsKeyboardFocus (true);   // so copy/paste go to the clips, not the last editor clicked
}

te::SmartThumbnail* TrackLanes::getThumbnail (te::WaveAudioClip& clip)
{
    auto& t = thumbnails[clip.itemID];
    if (t == nullptr)
        t = std::make_unique<te::SmartThumbnail> (view.state.edit().engine, clip.getAudioFile(), *this, &view.state.edit());
    else if (auto file = clip.getAudioFile(); file.getFile() != lastThumbnailFile[clip.itemID])
        t->setNewFile (file);   // another take was chosen
    lastThumbnailFile[clip.itemID] = clip.getAudioFile().getFile();
    return t.get();
}

void TrackLanes::paint (juce::Graphics& g)
{
    auto& state = view.state;
    g.fillAll (Colours::background);

    auto tracks = view.getTracks();
    const auto firstBeat = std::floor (view.xToBeat (0));
    const auto lastBeat = view.xToBeat ((float) getWidth());
    const double ppb = state.arrangePixelsPerBeat;

    // Loop range
    auto& transport = state.project.getTransport();
    if (state.project.isLooping() || state.project.isPunchInOut())
    {
        auto lr = transport.getLoopRange();
        auto x1 = view.beatToX (view.timeToBeat (lr.getStart()));
        auto x2 = view.beatToX (view.timeToBeat (lr.getEnd()));
        g.setColour ((state.project.isPunchInOut() ? Colours::record : Colours::accent).withAlpha (0.05f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (x1, 0, x2, (float) getHeight()));
    }

    // Rows
    for (int i = 0; i < tracks.size(); ++i)
    {
        auto y = view.trackY (i);
        if (state.getSelectedTrack() == tracks[i])
        {
            g.setColour (Colours::panel.withAlpha (0.6f));
            g.fillRect (0, y, getWidth(), ArrangementView::trackHeight);
        }
        if (view.rowHeight (i) > ArrangementView::trackHeight)
        {
            g.setColour (Colours::background.darker (0.3f));
            g.fillRect (0, y + ArrangementView::trackHeight, getWidth(), ArrangementView::laneHeight);
        }
        g.setColour (Colours::gridWeak);
        g.drawHorizontalLine (y + view.rowHeight (i) - 1, 0.0f, (float) getWidth());
    }

    // Grid
    auto& edit = state.edit();
    int nextBar = Timeline::getBarAt (edit, std::max (0.0, firstBeat));
    double nextBarBeat = Timeline::getBarStartBeat (edit, nextBar);
    for (double b = std::max (0.0, firstBeat); b <= lastBeat; b += 1.0)
    {
        while (nextBarBeat < b - 1.0e-6) nextBarBeat = Timeline::getBarStartBeat (edit, ++nextBar);
        const bool bar = std::abs (nextBarBeat - b) < 1.0e-6;
        if (! bar && ppb < 10.0) continue;
        if (bar && ppb < 4.0 && nextBar % 4 != 0) continue;
        g.setColour (bar ? Colours::gridStrong : Colours::gridWeak);
        g.drawVerticalLine ((int) view.beatToX (b), 0.0f, (float) getHeight());
    }

    // Clips
    for (int i = 0; i < tracks.size(); ++i)
    {
        auto y = view.trackY (i);
        if (y + view.rowHeight (i) < 0 || y > getHeight()) continue;

        for (auto clip : tracks[i]->getClips())
        {
            auto pos = clip->getPosition();
            auto x1 = view.beatToX (view.timeToBeat (pos.getStart()));
            auto x2 = view.beatToX (view.timeToBeat (pos.getEnd()));
            if (x2 < 0 || x1 > getWidth()) continue;

            juce::Rectangle<float> r (x1, (float) y + 2.0f, std::max (4.0f, x2 - x1), (float) ArrangementView::trackHeight - 5.0f);
            drawClip (g, *clip, r, tracks[i]->getColour(), state.isClipSelected (clip));
            if (state.project.isFrozen (*tracks[i]))
            {
                // Frozen: an icy veil over the clip (editing it unfreezes the track)
                g.setColour (juce::Colour (0xffb3e5fc).withAlpha (0.28f));
                g.fillRoundedRectangle (r.withTop (r.getY() - 13.0f), 4.0f);
                juce::Graphics::ScopedSaveState save (g);
                g.reduceClipRegion (r.toNearestInt());
                g.setColour (juce::Colour (0xffe1f5fe).withAlpha (0.5f));
                for (float hx = r.getX() - r.getHeight(); hx < r.getRight(); hx += 10.0f)
                    g.drawLine (hx, r.getBottom(), hx + r.getHeight(), r.getY(), 1.0f);
            }
        }

        if (view.rowHeight (i) > ArrangementView::trackHeight)
            drawAutomation (g, *tracks[i], { 0, y + ArrangementView::trackHeight, getWidth(), ArrangementView::laneHeight });
    }

    if (lassoActive)
    {
        auto r = juce::Rectangle<int> (lassoStart, lassoEnd).toFloat();
        g.setColour (Colours::accent.withAlpha (0.12f));
        g.fillRect (r);
        g.setColour (Colours::accent.withAlpha (0.8f));
        g.drawRect (r, 1.0f);
    }

    if (tracks.isEmpty())
    {
        g.setColour (Colours::textDim);
        g.setFont (juce::FontOptions (15.0f));
        g.drawText ("Clique em \"+ Faixa\" para começar"_u, getLocalBounds(), juce::Justification::centred);
    }
}

void TrackLanes::drawClip (juce::Graphics& g, te::Clip& clip, juce::Rectangle<float> r, juce::Colour colour, bool selected)
{
    if (clip.isMuted())
        colour = colour.withSaturation (0.1f).withMultipliedBrightness (0.6f);   // muted: grey
    g.setColour (colour.withAlpha (0.25f));
    g.fillRoundedRectangle (r, 4.0f);
    auto title = r.removeFromTop (15.0f);
    g.setColour (colour.withAlpha (0.85f));
    g.fillRoundedRectangle (title.withHeight (title.getHeight() + 4.0f), 4.0f);
    g.setColour (juce::Colours::black.withAlpha (0.8f));
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    auto label = clip.isMuted() ? "(mudo) " + clip.getName() : clip.getName();
    if (auto numTakes = Takes::getNumTakes (clip); numTakes > 1)
        label << "  [tomada " << (Takes::getCurrentTake (clip) + 1) << "/" << numTakes << "]";
    g.drawText (label, title.reduced (5.0f, 0.0f), juce::Justification::centredLeft, true);

    auto body = r.reduced (2.0f, 3.0f);
    g.saveState();
    g.reduceClipRegion (body.toNearestInt());

    if (auto midi = dynamic_cast<te::MidiClip*> (&clip))
    {
        auto& seq = midi->getSequence();
        int lo = 127, hi = 0;
        for (auto n : seq.getNotes()) { lo = std::min (lo, n->getNoteNumber()); hi = std::max (hi, n->getNoteNumber()); }
        if (lo > hi) { lo = 60; hi = 72; }
        lo -= 2; hi += 2;
        const float noteH = std::max (1.5f, body.getHeight() / (float) (hi - lo + 1));
        const double origin = midi->getStartBeat().inBeats() - midi->getOffsetInBeats().inBeats();

        g.setColour (colour.brighter (0.4f));
        for (auto n : seq.getNotes())
        {
            auto x = view.beatToX (origin + n->getStartBeat().inBeats());
            auto w = (float) (n->getLengthBeats().inBeats() * view.state.arrangePixelsPerBeat);
            auto y = body.getBottom() - (float) (n->getNoteNumber() - lo + 1) * noteH;
            g.fillRect (juce::Rectangle<float> (x - view.beatToX (0) + view.beatToX (0), y, std::max (1.0f, w - 1.0f), std::max (1.5f, noteH - 0.5f)));
        }
    }
    else if (auto step = dynamic_cast<te::StepClip*> (&clip))
    {
        auto pattern = step->getPattern (0);
        const int numSteps = pattern.getNumNotes();
        const int numChans = step->getChannels().size();
        const double stepBeats = pattern.getNoteLength().inBeats();
        const double patternBeats = stepBeats * numSteps;
        const double start = step->getStartBeat().inBeats();
        const double end = step->getEndBeat().inBeats();
        const float rowH = body.getHeight() / (float) std::max (1, numChans);

        g.setColour (colour.brighter (0.4f));
        for (double p = start; p < end; p += patternBeats)
            for (int c = 0; c < numChans; ++c)
                for (int s = 0; s < numSteps; ++s)
                {
                    const double b = p + s * stepBeats;
                    if (b >= end) break;
                    if (! pattern.getNote (c, s)) continue;
                    auto x = view.beatToX (b);
                    g.fillRect (juce::Rectangle<float> (x, body.getY() + c * rowH, std::max (1.5f, (float) (stepBeats * view.state.arrangePixelsPerBeat) - 1.0f), std::max (1.0f, rowH - 1.0f)));
                }
    }
    else if (auto wave = dynamic_cast<te::WaveAudioClip*> (&clip))
    {
        if (auto thumb = getThumbnail (*wave))
        {
            // Map edit time to file time (stretched clips play faster/slower), repeating loops
            const double ratio = AudioClips::getSourceSecondsPerEditSecond (*wave);
            const double srcLen = AudioClips::getSourceSeconds (*wave);
            const double offset = wave->getPosition().getOffset().inSeconds();
            const double len = wave->getPosition().getLength().inSeconds();
            const float pxPerSec = len > 0.0 ? body.getWidth() / (float) len : 0.0f;
            g.setColour (colour.brighter (0.4f));

            if (wave->isLooping() && srcLen > 0.0)
            {
                const double loopStart = wave->beatBasedLooping() ? wave->getLoopStartBeats().inBeats() * 60.0 / std::max (1.0, AudioClips::getSourceBpm (*wave))
                                                                  : wave->getLoopStart().inSeconds();
                const double loopLen = wave->beatBasedLooping() ? wave->getLoopLengthBeats().inBeats() * 60.0 / std::max (1.0, AudioClips::getSourceBpm (*wave))
                                                                : wave->getLoopLength().inSeconds();
                const double editLoopLen = loopLen / ratio;

                if (editLoopLen > 0.001)
                {
                    double t = -std::fmod (offset, editLoopLen);
                    for (int guard = 0; t < len && guard < 512; t += editLoopLen, ++guard)
                    {
                        auto seg = juce::Rectangle<float> (body.getX() + (float) t * pxPerSec, body.getY(), (float) editLoopLen * pxPerSec, body.getHeight());
                        g.saveState();
                        g.reduceClipRegion (body.toNearestInt());
                        thumb->drawChannels (g, seg.toNearestInt(), te::TimeRange (te::TimePosition::fromSeconds (loopStart), te::TimeDuration::fromSeconds (loopLen)), 1.0f);
                        g.restoreState();
                        g.setColour (colour.withAlpha (0.6f));
                        g.drawVerticalLine ((int) seg.getX(), body.getY(), body.getBottom());
                        g.setColour (colour.brighter (0.4f));
                    }
                }
            }
            else
            {
                thumb->drawChannels (g, body.toNearestInt(),
                                     te::TimeRange (te::TimePosition::fromSeconds (offset * ratio), te::TimeDuration::fromSeconds (len * ratio)), 1.0f);
            }

            if (AudioClips::isFollowingTempo (*wave))
            {
                g.setColour (Colours::text.withAlpha (0.7f));
                g.setFont (juce::FontOptions (10.0f));
                g.drawText ("warp", body.reduced (4, 2), juce::Justification::bottomRight);
            }
        }
    }

    g.restoreState();

    if (auto audio = dynamic_cast<te::AudioClipBase*> (&clip))
    {
        // Fades: the faded part is shaded under a curve; handles sit on the title strip
        const double len = std::max (0.001, clip.getPosition().getLength().inSeconds());
        const float pxPerSec = body.getWidth() / (float) len;
        const float inW = (float) audio->getFadeIn().inSeconds() * pxPerSec;
        const float outW = (float) audio->getFadeOut().inSeconds() * pxPerSec;
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        if (inW > 1.0f)
        {
            juce::Path shade;
            shade.addTriangle (body.getX(), body.getY(), body.getX() + inW, body.getY(), body.getX(), body.getBottom());
            g.fillPath (shade);
            g.setColour (colour.brighter (0.6f));
            g.drawLine (body.getX(), body.getBottom(), body.getX() + inW, body.getY(), 1.2f);
            g.setColour (juce::Colours::black.withAlpha (0.35f));
        }
        if (outW > 1.0f)
        {
            juce::Path shade;
            shade.addTriangle (body.getRight(), body.getY(), body.getRight() - outW, body.getY(), body.getRight(), body.getBottom());
            g.fillPath (shade);
            g.setColour (colour.brighter (0.6f));
            g.drawLine (body.getRight() - outW, body.getY(), body.getRight(), body.getBottom(), 1.2f);
        }
        if (r.getWidth() > 24.0f)
        {
            g.setColour (juce::Colours::white.withAlpha (0.9f));
            const float hy = r.getY() - 11.0f;
            g.fillRect (juce::Rectangle<float> (std::max (r.getX() + 1.0f, r.getX() + inW - 3.0f), hy, 6.0f, 6.0f));
            g.fillRect (juce::Rectangle<float> (std::min (r.getRight() - 7.0f, r.getRight() - outW - 3.0f), hy, 6.0f, 6.0f));
        }

        const float gain = audio->getGainDB();
        if (std::abs (gain) > 0.05f && body.getWidth() > 60.0f)
        {
            g.setColour (Colours::text.withAlpha (0.8f));
            g.setFont (juce::FontOptions (10.0f));
            g.drawText ((gain > 0 ? "+" : "") + juce::String (gain, 1) + " dB", body.reduced (4, 2), juce::Justification::topRight);
        }
    }

    g.setColour (selected ? Colours::text : colour);
    g.drawRoundedRectangle (r.withTop (r.getY() - 15.0f), 4.0f, selected ? 2.0f : 1.0f);
}

float TrackLanes::valueToY (te::AutomatableParameter& p, float v, juce::Rectangle<int> lane) const
{
    auto range = p.getValueRange();
    auto norm = range.getLength() > 0 ? (v - range.getStart()) / range.getLength() : 0.0f;
    return (float) lane.getBottom() - 6.0f - norm * ((float) lane.getHeight() - 12.0f);
}

float TrackLanes::yToValue (te::AutomatableParameter& p, float y, juce::Rectangle<int> lane) const
{
    auto range = p.getValueRange();
    auto norm = juce::jlimit (0.0f, 1.0f, ((float) lane.getBottom() - 6.0f - y) / ((float) lane.getHeight() - 12.0f));
    return range.getStart() + norm * range.getLength();
}

te::AutomatableParameter* TrackLanes::automationAt (juce::Point<int> p, juce::Rectangle<int>* laneBounds) const
{
    auto tracks = view.getTracks();
    auto index = view.trackIndexAtY (p.y);
    if (! juce::isPositiveAndBelow (index, tracks.size()) || view.rowHeight (index) <= ArrangementView::trackHeight)
        return nullptr;

    juce::Rectangle<int> lane (0, view.trackY (index) + ArrangementView::trackHeight, getWidth(), ArrangementView::laneHeight);
    if (! lane.contains (p))
        return nullptr;

    if (laneBounds != nullptr) *laneBounds = lane;
    return Automation::find (*tracks[index], view.state.lane (*tracks[index]).paramID);
}

int TrackLanes::automationPointAt (te::AutomatableParameter& param, juce::Rectangle<int> lane, juce::Point<int> p) const
{
    auto& curve = param.getCurve();
    for (int i = 0; i < curve.getNumPoints(); ++i)
    {
        juce::Point<float> pt (view.beatToX (Automation::getPointBeat (param, i)), valueToY (param, curve.getPointValue (i), lane));
        if (pt.getDistanceFrom (p.toFloat()) < 7.0f)
            return i;
    }
    return -1;
}

void TrackLanes::drawAutomation (juce::Graphics& g, te::AudioTrack& track, juce::Rectangle<int> lane)
{
    auto param = Automation::find (track, view.state.lane (track).paramID);
    if (param == nullptr) return;

    auto colour = track.getColour().brighter (0.3f);
    auto& curve = param->getCurve();

    g.setColour (Colours::gridWeak);
    g.drawHorizontalLine ((int) valueToY (*param, param->getValueRange().getStart(), lane), 0.0f, (float) getWidth());
    g.drawHorizontalLine ((int) valueToY (*param, param->getValueRange().getEnd(), lane), 0.0f, (float) getWidth());

    if (curve.getNumPoints() == 0)
    {
        auto y = valueToY (*param, param->getCurrentBaseValue(), lane);
        g.setColour (colour.withAlpha (0.4f));
        g.drawHorizontalLine ((int) y, 0.0f, (float) getWidth());
        g.setColour (Colours::textDim);
        g.setFont (juce::FontOptions (11.0f));
        g.drawText ("Clique para adicionar pontos de automação ("_u + Automation::getDisplayName (*param) + ")",
                    lane.reduced (8, 2), juce::Justification::topLeft);
        return;
    }

    juce::Path path;
    for (int x = 0; x <= getWidth(); x += 2)
    {
        auto y = valueToY (*param, Automation::getValueAtBeat (*param, view.xToBeat ((float) x)), lane);
        if (x == 0) path.startNewSubPath ((float) x, y);
        else        path.lineTo ((float) x, y);
    }

    juce::Path fill (path);
    fill.lineTo ((float) getWidth(), (float) lane.getBottom());
    fill.lineTo (0.0f, (float) lane.getBottom());
    fill.closeSubPath();
    g.setColour (colour.withAlpha (0.12f));
    g.fillPath (fill);
    g.setColour (colour);
    g.strokePath (path, juce::PathStrokeType (1.5f));

    for (int i = 0; i < curve.getNumPoints(); ++i)
    {
        auto x = view.beatToX (Automation::getPointBeat (*param, i));
        if (x < -6 || x > getWidth() + 6) continue;
        auto y = valueToY (*param, curve.getPointValue (i), lane);
        g.setColour (Colours::background);
        g.fillEllipse (x - 4.5f, y - 4.5f, 9.0f, 9.0f);
        g.setColour (i == dragPointIndex && dragParam == param ? Colours::text : colour);
        g.drawEllipse (x - 4.0f, y - 4.0f, 8.0f, 8.0f, 2.0f);
    }
}

te::Clip* TrackLanes::clipAt (juce::Point<int> p, DragMode* mode) const
{
    auto tracks = view.getTracks();
    auto index = view.trackIndexAtY (p.y);
    if (! juce::isPositiveAndBelow (index, tracks.size()) || p.y >= view.trackY (index) + ArrangementView::trackHeight)
        return nullptr;

    // Search last-drawn first so the topmost clip wins
    auto clips = tracks[index]->getClips();
    for (int i = clips.size(); --i >= 0;)
    {
        auto clip = clips.getUnchecked (i);
        auto pos = clip->getPosition();
        auto x1 = view.beatToX (view.timeToBeat (pos.getStart()));
        auto x2 = view.beatToX (view.timeToBeat (pos.getEnd()));

        if (p.x >= x1 && p.x <= x2)
        {
            if (mode != nullptr)
            {
                *mode = (x2 - p.x < 7.0f && x2 - x1 > 14.0f) ? DragMode::resizeEnd : DragMode::move;

                // Fade handles: the small squares on the clip's title strip
                if (auto audio = dynamic_cast<te::AudioClipBase*> (clip); audio != nullptr && x2 - x1 > 24.0f
                    && p.y < view.trackY (index) + 2 + 16)
                {
                    const float pxPerSec = (x2 - x1) / (float) std::max (0.001, pos.getLength().inSeconds());
                    const float inX = x1 + (float) audio->getFadeIn().inSeconds() * pxPerSec;
                    const float outX = x2 - (float) audio->getFadeOut().inSeconds() * pxPerSec;
                    if (std::abs ((float) p.x - std::max (inX, x1 + 4.0f)) < 6.0f)        *mode = DragMode::fadeIn;
                    else if (std::abs ((float) p.x - std::min (outX, x2 - 4.0f)) < 6.0f)  *mode = DragMode::fadeOut;
                }
            }
            return clip;
        }
    }
    return nullptr;
}

void TrackLanes::mouseMove (const juce::MouseEvent& e)
{
    if (automationAt (e.getPosition()) != nullptr)
    {
        setMouseCursor (juce::MouseCursor::CrosshairCursor);
        return;
    }
    DragMode mode = DragMode::none;
    clipAt (e.getPosition(), &mode);
    setMouseCursor (mode == DragMode::resizeEnd ? juce::MouseCursor::LeftRightResizeCursor
                    : (mode == DragMode::fadeIn || mode == DragMode::fadeOut) ? juce::MouseCursor::PointingHandCursor
                    : juce::MouseCursor::NormalCursor);
}

void TrackLanes::mouseDown (const juce::MouseEvent& e)
{
    auto& state = view.state;
    dragParam = nullptr;
    dragPointIndex = -1;

    juce::Rectangle<int> lane;
    if (auto param = automationAt (e.getPosition(), &lane))
    {
        auto* um = &state.edit().getUndoManager();
        um->beginNewTransaction();
        int index = automationPointAt (*param, lane, e.getPosition());

        if (e.mods.isPopupMenu())
        {
            te::AutomatableParameter::Ptr keep = param;
            juce::PopupMenu m;
            if (index >= 0)
                m.addItem ("Apagar ponto", [keep, index, um] { Automation::removePoint (*keep, index, um); });
            m.addItem ("Limpar automação"_u, [keep, um] { Automation::clear (*keep, um); });
            m.showMenuAsync ({});
            return;
        }

        if (index < 0)
        {
            const double grid = e.mods.isAltDown() ? 0.0 : state.arrangeGridBeats / 4.0;
            auto beat = std::max (0.0, state.project.snapBeat (te::BeatPosition::fromBeats (view.xToBeat ((float) e.x)), grid).inBeats());
            index = Automation::addPoint (*param, beat, yToValue (*param, (float) e.y, lane), um);
        }

        dragParam = param;
        dragPointIndex = index;
        dragMode = DragMode::automationPoint;
        repaint();
        return;
    }

    DragMode mode = DragMode::none;
    auto clip = clipAt (e.getPosition(), &mode);
    dragMode = DragMode::none;
    dragClip = nullptr;
    dragOrigins.clear();
    lassoActive = lassoPending = false;
    grabKeyboardFocus();

    if (clip != nullptr)
    {
        const bool toggle = ! e.mods.isPopupMenu() && mode == DragMode::move
                             && (e.mods.isShiftDown() || e.mods.isCommandDown());
        if (toggle)
        {
            state.toggleClipSelection (clip);
            if (! state.isClipSelected (clip))
            {
                repaint();
                return;
            }
        }
        else if (state.isClipSelected (clip) && state.getSelectedClips().size() > 1)
            state.setSelectedClips (state.getSelectedClips(), clip);   // keep the group, edit this one
        else
            state.selectClip (clip);

        if (e.mods.isPopupMenu())
        {
            showClipMenu (*clip);
            return;
        }

        state.edit().getUndoManager().beginNewTransaction();
        dragClip = clip;
        dragMode = mode;
        dragStartPos = clip->getPosition();
        dragStartBeat = view.timeToBeat (dragStartPos.getStart());
        dragStartLenBeats = view.timeToBeat (dragStartPos.getEnd()) - dragStartBeat;
        dragStartTrack = view.trackIndexAtY (e.y);
        if (mode == DragMode::move && state.getSelectedClips().size() > 1)
            dragOrigins = ClipOps::snapshot (state.getSelectedClips(), view.getTracks());
        if (auto audio = dynamic_cast<te::AudioClipBase*> (clip))
            dragStartFade = (mode == DragMode::fadeIn ? audio->getFadeIn() : audio->getFadeOut()).inSeconds();
    }
    else
    {
        auto tracks = view.getTracks();
        auto index = view.trackIndexAtY (e.y);
        lassoBase = e.mods.isShiftDown() ? state.getSelectedClips() : juce::Array<te::Clip*>();
        if (! e.mods.isShiftDown())
        {
            state.selectClip (nullptr);
            if (juce::isPositiveAndBelow (index, tracks.size()))
                state.selectTrack (tracks[index]);
        }

        if (! e.mods.isPopupMenu())
        {
            lassoPending = true;
            lassoStart = lassoEnd = e.getPosition();
            state.project.getTransport().setPosition (view.beatToTime (std::max (0.0, view.state.project.snapBeat (te::BeatPosition::fromBeats (view.xToBeat ((float) e.x)), state.arrangeGridBeats).inBeats())));
        }
    }
    repaint();
}

void TrackLanes::updateLasso()
{
    auto tracks = view.getTracks();
    auto area = juce::Rectangle<int> (lassoStart, lassoEnd);
    auto trackAt = [&] (int y)
    {
        return juce::jlimit (0, std::max (0, tracks.size() - 1), view.trackIndexAtY (y));
    };
    auto clips = lassoBase;
    if (! tracks.isEmpty())
        for (auto c : ClipOps::clipsInArea (tracks, trackAt (area.getY()), trackAt (area.getBottom()),
                                            view.xToBeat ((float) area.getX()), view.xToBeat ((float) area.getRight())))
            clips.addIfNotAlreadyThere (c);
    view.state.setSelectedClips (clips, view.state.getSelectedClip());
}

void TrackLanes::mouseDrag (const juce::MouseEvent& e)
{
    if (dragMode == DragMode::automationPoint && dragParam != nullptr && dragPointIndex >= 0)
    {
        juce::Rectangle<int> lane;
        auto tracks = view.getTracks();
        for (int i = 0; i < tracks.size(); ++i)
            if (Automation::find (*tracks[i], view.state.lane (*tracks[i]).paramID) == dragParam.get())
                lane = { 0, view.trackY (i) + ArrangementView::trackHeight, getWidth(), ArrangementView::laneHeight };

        const double grid = e.mods.isAltDown() ? 0.0 : view.state.arrangeGridBeats / 4.0;
        auto beat = std::max (0.0, view.state.project.snapBeat (te::BeatPosition::fromBeats (view.xToBeat ((float) e.x)), grid).inBeats());
        dragPointIndex = Automation::movePoint (*dragParam, dragPointIndex, beat, yToValue (*dragParam, (float) e.y, lane), &view.state.edit().getUndoManager());
        repaint();
        return;
    }

    if (lassoPending)
    {
        if (! lassoActive && e.getDistanceFromDragStart() < 5)
            return;
        lassoActive = true;
        lassoEnd = e.getPosition();
        updateLasso();
        repaint();
        return;
    }

    if (dragClip == nullptr || dragMode == DragMode::none)
        return;

    auto& state = view.state;
    const double grid = e.mods.isAltDown() ? 0.0 : state.arrangeGridBeats;
    const double delta = e.getDistanceFromDragStartX() / state.arrangePixelsPerBeat;

    if (dragMode == DragMode::move && dragOrigins.size() > 1)
    {
        // The clicked clip snaps; the others keep their distance to it
        auto newStart = std::max (0.0, state.project.snapBeat (te::BeatPosition::fromBeats (dragStartBeat + delta), grid).inBeats());
        const int index = view.trackIndexAtY (e.y);
        const int deltaTracks = juce::isPositiveAndBelow (index, view.getTracks().size()) ? index - dragStartTrack : 0;
        ClipOps::move (dragOrigins, view.getTracks(), newStart - dragStartBeat, deltaTracks);
    }
    else if (dragMode == DragMode::move)
    {
        auto newStart = std::max (0.0, state.project.snapBeat (te::BeatPosition::fromBeats (dragStartBeat + delta), grid).inBeats());
        dragClip->setStart (view.beatToTime (newStart), false, true);

        // Moving to another track of the same kind
        auto tracks = view.getTracks();
        auto index = view.trackIndexAtY (e.y);
        if (juce::isPositiveAndBelow (index, tracks.size()))
        {
            auto target = tracks[index];
            auto current = dynamic_cast<te::AudioTrack*> (dragClip->getTrack());
            if (target != current && current != nullptr && getTrackKind (*target) == getTrackKind (*current))
                dragClip->moveTo (*target);
        }
    }
    else if (dragMode == DragMode::fadeIn || dragMode == DragMode::fadeOut)
    {
        if (auto audio = dynamic_cast<te::AudioClipBase*> (dragClip.get()))
        {
            const double secsPerPixel = dragStartPos.getLength().inSeconds()
                                         / std::max (1.0f, view.beatToX (view.timeToBeat (dragStartPos.getEnd())) - view.beatToX (view.timeToBeat (dragStartPos.getStart())));
            const double dx = e.getDistanceFromDragStartX() * secsPerPixel;
            const double len = dragStartPos.getLength().inSeconds();
            if (dragMode == DragMode::fadeIn)
                audio->setFadeIn (te::TimeDuration::fromSeconds (juce::jlimit (0.0, len, dragStartFade + dx)));
            else
                audio->setFadeOut (te::TimeDuration::fromSeconds (juce::jlimit (0.0, len, dragStartFade - dx)));
        }
    }
    else if (dragMode == DragMode::resizeEnd)
    {
        const double minLen = grid > 0.0 ? grid : 0.25;
        auto newEnd = state.project.snapBeat (te::BeatPosition::fromBeats (dragStartBeat + dragStartLenBeats + delta), grid).inBeats();
        newEnd = std::max (dragStartBeat + minLen, newEnd);

        auto wave = dynamic_cast<te::WaveAudioClip*> (dragClip.get());
        if (wave != nullptr && e.mods.isCommandDown() && ! wave->isLooping())
        {
            // Cmd/Ctrl: stretch the audio to the new length (same pitch)
            AudioClips::stretchTo (*wave, view.beatToTime (newEnd) - wave->getPosition().getStart());
        }
        else if (wave != nullptr)
        {
            // Audio can't grow beyond its source file
            auto maxEnd = dragStartPos.getStart() + (te::TimeDuration::fromSeconds (wave->getSourceLength().inSeconds()) - dragStartPos.getOffset());
            auto t = std::min (view.beatToTime (newEnd), maxEnd);
            dragClip->setEnd (t, true);
        }
        else
        {
            dragClip->setEnd (view.beatToTime (newEnd), true);
        }
    }

    repaint();
}

void TrackLanes::mouseUp (const juce::MouseEvent&)
{
    dragMode = DragMode::none;
    dragClip = nullptr;
    dragOrigins.clear();
    lassoActive = lassoPending = false;
    lassoBase.clear();
    dragParam = nullptr;
    dragPointIndex = -1;
    repaint();
}

void TrackLanes::mouseDoubleClick (const juce::MouseEvent& e)
{
    auto& state = view.state;

    juce::Rectangle<int> lane;
    if (auto param = automationAt (e.getPosition(), &lane))
    {
        auto index = automationPointAt (*param, lane, e.getPosition());
        if (index >= 0)
            Automation::removePoint (*param, index, &state.edit().getUndoManager());
        repaint();
        return;
    }

    if (auto clip = clipAt (e.getPosition()))
    {
        if (state.onClipOpened) state.onClipOpened (clip);
        return;
    }

    auto tracks = view.getTracks();
    auto index = view.trackIndexAtY (e.y);
    if (! juce::isPositiveAndBelow (index, tracks.size()))
    {
        if (view.onAddTrackRequested) view.onAddTrackRequested();
        return;
    }

    auto bar = Timeline::getBarStartBeat (state.edit(), Timeline::getBarAt (state.edit(), std::max (0.0, view.xToBeat ((float) e.x))));
    state.edit().getUndoManager().beginNewTransaction();
    if (auto clip = state.project.addDefaultClip (*tracks[index], te::BeatPosition::fromBeats (bar)))
    {
        state.selectClip (clip);
        if (state.onClipOpened) state.onClipOpened (clip);
    }
}

void TrackLanes::showClipMenu (te::Clip& clip)
{
    auto& state = view.state;
    te::Clip::Ptr c = &clip;
    juce::PopupMenu m;
    m.addItem ("Abrir no editor", [this, c] { if (view.state.onClipOpened) view.state.onClipOpened (c.get()); });
    if (dynamic_cast<te::WaveAudioClip*> (c.get()) != nullptr)
        m.addItem (juce::String::fromUTF8 ("Editar afinação (voz)"), [this, c] { if (view.state.onPitchEditorOpened) view.state.onPitchEditorOpened (c.get()); });
    if (dynamic_cast<te::MidiClip*> (c.get()) != nullptr)
        m.addItem ("Ver partitura", [this, c] { if (view.state.onScoreOpened) view.state.onScoreOpened (c.get()); });
    m.addItem ("Clipe mudo", true, clip.isMuted(), [this, c]
    {
        view.state.edit().getUndoManager().beginNewTransaction();
        c->setMuted (! c->isMuted());
        repaint();
    });
    const int numSelected = state.getSelectedClips().size();
    auto many = [numSelected] (const char* one, const char* several)
    {
        return numSelected > 1 ? juce::String::fromUTF8 (several).replace ("%", juce::String (numSelected)) : juce::String::fromUTF8 (one);
    };
    auto command = [&state] (const char* id) { return [&state, id] { if (state.runCommand) state.runCommand (id); }; };
    m.addItem (many ("Duplicar", "Duplicar % clipes"), command ("duplicate"));
    m.addItem (many ("Copiar", "Copiar % clipes"), command ("copy"));
    m.addItem (many ("Recortar", "Recortar % clipes"), command ("cut"));
    m.addItem ("Colar na agulha", state.hasClipboard, false, command ("paste"));
    m.addItem ("Renderizar em áudio (nova faixa)"_u, command ("bounce"));
    m.addItem ("Copiar para a Session View"_u, [this, c]
    {
        view.state.edit().getUndoManager().beginNewTransaction();
        Session::copyClipToFirstFreeSlot (*c);
    });
    m.addItem ("Renomear", [c]
    {
        auto w = std::make_shared<juce::AlertWindow> ("Renomear clipe", "", juce::MessageBoxIconType::NoIcon);
        w->addTextEditor ("name", c->getName());
        w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancelar", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([w, c] (int r)
        {
            if (r == 1) c->setName (w->getTextEditorContents ("name"));
        }));
    });
    m.addSeparator();
    const auto playhead = state.project.getTransport().getPosition();
    m.addItem ("Dividir na agulha (S)", c->getPosition().time.contains (playhead), false, [&state, c, playhead]
    {
        state.edit().getUndoManager().beginNewTransaction();
        if (auto right = ClipEdit::split (*c, playhead)) state.selectClip (right);
    });
    if (auto next = ClipEdit::getNextClip (*c); next != nullptr && ClipEdit::canJoin ({ c.get(), next }))
        m.addItem (juce::String::fromUTF8 ("Juntar com o próximo (") + next->getName() + ")", [&state, c, n = te::Clip::Ptr (next)]
        {
            state.edit().getUndoManager().beginNewTransaction();
            if (auto j = ClipEdit::join ({ c.get(), n.get() }, state.project.getAudioFolder())) state.selectClip (j);
        });
    if (auto numTakes = Takes::getNumTakes (*c); numTakes > 1)
    {
        juce::PopupMenu takes;
        const auto names = Takes::getTakeNames (*c);
        const int current = Takes::getCurrentTake (*c);
        for (int i = 0; i < names.size(); ++i)
            takes.addItem (names[i], true, i == current, [&state, c, i]
            {
                state.edit().getUndoManager().beginNewTransaction();
                Takes::setCurrentTake (*c, i);
            });
        takes.addSeparator();
        takes.addItem ("Ficar só com a tomada atual"_u, [&state, c]
        {
            state.edit().getUndoManager().beginNewTransaction();
            Takes::keepOnlyCurrentTake (*c);
        });
        takes.addItem ("Dica: divida o clipe (S) e escolha uma tomada para cada pedaço."_u, false, false, nullptr);
        m.addSubMenu ("Tomadas (" + juce::String (numTakes) + ")", takes);
    }
    if (auto wave = dynamic_cast<te::WaveAudioClip*> (c.get()))
    {
        te::WaveAudioClip::Ptr w (wave);
        m.addItem ("Normalizar (pico em -0,3 dB)", [&state, w] { state.edit().getUndoManager().beginNewTransaction(); ClipEdit::normalise (*w); });
        m.addItem ("Fades curtos (sem cliques)", [&state, w]
        {
            state.edit().getUndoManager().beginNewTransaction();
            w->setFadeIn (te::TimeDuration::fromSeconds (0.01));
            w->setFadeOut (te::TimeDuration::fromSeconds (0.03));
        });
        m.addItem ("Tirar fades", [&state, w] { state.edit().getUndoManager().beginNewTransaction(); w->setFadeIn ({}); w->setFadeOut ({}); });

        auto toMidi = [&state, w] (AudioToMidi::Mode mode)
        {
            state.edit().getUndoManager().beginNewTransaction();
            juce::String why;
            if (auto midi = AudioToMidi::convert (state.project, *w, mode, &why))
            {
                if (auto t = dynamic_cast<te::AudioTrack*> (midi->getTrack())) state.selectTrack (t);
                state.selectClip (midi);
                if (state.onClipOpened) state.onClipOpened (midi);
            }
            else
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Converter para MIDI", why);
        };
        juce::PopupMenu convert;
        convert.addItem ("Melodia (voz, baixo, assobio, solo) → nova faixa de instrumento"_u, [toMidi] { toMidi (AudioToMidi::Mode::melody); });
        convert.addItem ("Bateria (beatbox, loop de bateria) → nova faixa de bateria"_u, [toMidi] { toMidi (AudioToMidi::Mode::drums); });
        m.addSubMenu ("Converter para MIDI", convert);

        auto toPads = [&state, w] (LoopSlicer::Mode mode)
        {
            state.edit().getUndoManager().beginNewTransaction();
            juce::String why;
            if (auto midi = LoopSlicer::slice (state.project, *w, mode, &why))
            {
                if (auto t = dynamic_cast<te::AudioTrack*> (midi->getTrack())) state.selectTrack (t);
                state.selectClip (midi);
                if (state.onClipOpened) state.onClipOpened (midi);
            }
            else
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Fatiar em pads", why);
        };
        juce::PopupMenu slices;
        slices.addItem ("Nas batidas (transientes)", [toPads] { toPads (LoopSlicer::Mode::transients); });
        slices.addItem ("A cada 1/8", [toPads] { toPads (LoopSlicer::Mode::eighths); });
        slices.addItem ("A cada 1/16", [toPads] { toPads (LoopSlicer::Mode::sixteenths); });
        m.addSubMenu ("Fatiar em pads", slices);
        m.addItem ("Separar stems (IA): voz, bateria, baixo e resto"_u, [&state, w] { StemSeparationUI::separate (state, w); });

        juce::PopupMenu quantize;
        struct Grid { const char* label; double beats; };
        static const Grid grids[] = { { "1/4", 1.0 }, { "1/8", 0.5 }, { "1/16", 0.25 } };
        for (auto& g : grids)
            quantize.addItem (juce::String ("Nas batidas de ") + g.label, [&state, w, grid = g.beats]
            {
                state.edit().getUndoManager().beginNewTransaction();
                auto pieces = AudioQuantize::quantize (*w, grid);
                if (pieces.size() <= 1)
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, juce::String::fromUTF8 ("Quantizar áudio"),
                                                            juce::String::fromUTF8 ("Não achei batidas para alinhar neste clipe."));
            });
        m.addSubMenu (juce::String::fromUTF8 ("Quantizar áudio"), quantize, ! w->isLooping() && ! w->getIsReversed());
    }
    m.addSeparator();
    m.addItem (many ("Apagar", "Apagar % clipes"), command ("delete"));
    m.showMenuAsync ({});
}

bool TrackLanes::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (BrowserPanel::isAudioFile (juce::File (f)) || BrowserPanel::isMidiFile (juce::File (f)))
            return true;
    return false;
}

bool TrackLanes::isInterestedInDragSource (const SourceDetails& details)
{
    auto f = BrowserPanel::getDraggedFile (details);
    return BrowserPanel::isAudioFile (f) || BrowserPanel::isMidiFile (f);
}

void TrackLanes::itemDropped (const SourceDetails& details)
{
    auto f = BrowserPanel::getDraggedFile (details);
    if (f.existsAsFile())
        filesDropped ({ f.getFullPathName() }, details.localPosition.x, details.localPosition.y);
}

void TrackLanes::filesDropped (const juce::StringArray& files, int x, int y)
{
    auto& state = view.state;
    auto tracks = view.getTracks();
    auto index = view.trackIndexAtY (y);
    te::AudioTrack* dropTrack = juce::isPositiveAndBelow (index, tracks.size()) ? tracks[index] : nullptr;

    state.edit().getUndoManager().beginNewTransaction();

    auto beat = std::max (0.0, state.project.snapBeat (te::BeatPosition::fromBeats (view.xToBeat ((float) x)), state.arrangeGridBeats).inBeats());
    te::AudioTrack* audioTrack = nullptr;
    te::AudioTrack* midiTrack = nullptr;
    double audioBeat = beat, midiBeat = beat;

    for (auto& path : files)
    {
        juce::File f (path);

        if (BrowserPanel::isMidiFile (f))
        {
            if (midiTrack == nullptr)
                midiTrack = dropTrack != nullptr && isMidiTrack (*dropTrack)
                              ? dropTrack : state.project.addInstrumentTrack (f.getFileNameWithoutExtension());

            if (auto clip = state.project.importMidi (*midiTrack, f, te::BeatPosition::fromBeats (midiBeat)))
            {
                midiBeat = clip->getEndBeat().inBeats();
                state.selectClip (clip);
            }
        }
        else if (BrowserPanel::isAudioFile (f))
        {
            // Dropped on a sampler track: the sound goes into the sampler
            if (dropTrack != nullptr)
                if (auto sampler = Project::getSampler (*dropTrack))
                {
                    sampler->loadSound (f, sampler->rootNote.get());
                    state.selectTrack (dropTrack);
                    continue;
                }

            if (audioTrack == nullptr)
                audioTrack = dropTrack != nullptr && getTrackKind (*dropTrack) == TrackKind::audio
                               ? dropTrack : state.project.addAudioTrack (f.getFileNameWithoutExtension());

            if (auto clip = state.project.importAudio (*audioTrack, f, view.beatToTime (audioBeat)))
            {
                audioBeat = clip->getEndBeat().inBeats();
                state.selectClip (clip);
            }
        }
    }
}

//==============================================================================
TimeRuler::TimeRuler (ArrangementView& v) : view (v) {}

void TimeRuler::paint (juce::Graphics& g)
{
    auto& state = view.state;
    auto& edit = state.edit();
    g.fillAll (Colours::panel);

    // Top strip: markers, tempo and time-signature changes
    const float strip = (float) stripHeight;
    g.setColour (Colours::background.withAlpha (0.6f));
    g.fillRect (0.0f, 0.0f, (float) getWidth(), strip);
    badges.clear();
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));

    const auto markers = Timeline::getMarkers (edit);
    for (size_t i = 0; i < markers.size(); ++i)
    {
        const float x = view.beatToX (markers[i].beat);
        const float nextX = i + 1 < markers.size() ? view.beatToX (markers[i + 1].beat) : (float) getWidth() + 200.0f;
        if (nextX < 0.0f || x > (float) getWidth()) continue;
        const float w = std::min (nextX - x - 2.0f, juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), markers[i].name) + 12.0f);
        juce::Rectangle<float> r (x, 1.0f, std::max (8.0f, w), strip - 2.0f);
        g.setColour (Colours::accentBlue.withAlpha (draggingMarker == markers[i].state ? 1.0f : 0.85f));
        g.fillRoundedRectangle (r, 3.0f);
        g.fillRect (x, 1.0f, 2.0f, (float) getHeight());
        g.setColour (juce::Colours::black);
        g.drawText (markers[i].name, r.reduced (5.0f, 0.0f), juce::Justification::centredLeft, true);
        badges.push_back ({ r, BadgeKind::marker, (int) i, markers[i].state });
    }

    g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
    auto drawBadge = [&] (double beat, const juce::String& text, juce::Colour c, BadgeKind kind, int index)
    {
        const float x = view.beatToX (beat);
        if (x < -60.0f || x > (float) getWidth()) return;
        const float w = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), text) + 10.0f;
        float left = x;
        for (auto& b : badges)   // don't cover a marker's name or another badge
            if (b.area.getY() < strip && b.area.getX() <= left + 1.0f && b.area.getRight() > left)
                left = b.area.getRight() + 2.0f;
        juce::Rectangle<float> r (left, 2.0f, w, strip - 4.0f);
        g.setColour (c);
        g.drawRoundedRectangle (r, 3.0f, 1.0f);
        g.fillRect (x, strip - 3.0f, 1.0f, 3.0f);
        g.drawText (text, r, juce::Justification::centred, false);
        badges.push_back ({ r, kind, index, {} });
    };
    const auto tempos = Timeline::getTempoChanges (edit);
    for (size_t i = 1; i < tempos.size(); ++i)
        drawBadge (tempos[i].beat, juce::String (tempos[i].bpm, tempos[i].bpm == std::round (tempos[i].bpm) ? 0 : 1) + " BPM",
                   Colours::accent, BadgeKind::tempo, (int) i);
    if (tempos.size() > 1 && tempos[0].ramp)
        drawBadge (tempos[0].beat, juce::String (tempos[0].bpm, 0) + juce::String::fromUTF8 (" BPM \xe2\x86\x98"), Colours::accent, BadgeKind::tempo, 0);
    const auto sigs = Timeline::getTimeSigChanges (edit);
    for (size_t i = 1; i < sigs.size(); ++i)
        drawBadge (Timeline::getBarStartBeat (edit, sigs[i].bar), juce::String (sigs[i].numerator) + "/4",
                   juce::Colour (0xffb39ddb), BadgeKind::timeSig, (int) i);

    // Loop / punch region
    const float loopTop = strip + 2.0f;
    const bool punch = state.project.isPunchInOut();
    if (state.project.isLooping() || punch || loopDragStart >= 0.0)
    {
        auto lr = state.project.getTransport().getLoopRange();
        auto x1 = view.beatToX (view.timeToBeat (lr.getStart()));
        auto x2 = view.beatToX (view.timeToBeat (lr.getEnd()));
        const bool on = state.project.isLooping() || punch;
        g.setColour ((punch ? Colours::record : Colours::accent).withAlpha (on ? 0.6f : 0.25f));
        g.fillRoundedRectangle (juce::Rectangle<float>::leftTopRightBottom (x1, loopTop, x2, loopTop + 7.0f), 2.0f);
        if (punch)
        {
            g.setColour (Colours::record);
            g.fillRect (juce::Rectangle<float> (x1 - 1.0f, strip, 2.0f, (float) getHeight() - strip));
            g.fillRect (juce::Rectangle<float> (x2 - 1.0f, strip, 2.0f, (float) getHeight() - strip));
        }
    }

    // Bars (following time-signature changes)
    const double ppb = state.arrangePixelsPerBeat;
    int barStep = 1;
    while (barStep * 4 * ppb < 40.0) barStep *= 2;

    g.setFont (juce::FontOptions (11.0f));
    const int firstBar = Timeline::getBarAt (edit, std::max (0.0, view.xToBeat (0)));
    const double lastBeat = view.xToBeat ((float) getWidth());
    for (int bar = firstBar; ; ++bar)
    {
        const double beat = Timeline::getBarStartBeat (edit, bar);
        if (beat > lastBeat) break;
        auto x = view.beatToX (beat);
        const bool labelled = (bar % barStep) == 0;
        g.setColour (labelled ? Colours::textDim : Colours::gridStrong);
        g.drawVerticalLine ((int) x, labelled ? loopTop + 10.0f : loopTop + 18.0f, (float) getHeight());
        if (labelled)
            g.drawText (juce::String (bar + 1), (int) x + 4, (int) loopTop + 9, 40, 14, juce::Justification::left);
    }

    g.setColour (Colours::outline);
    g.drawHorizontalLine (stripHeight, 0.0f, (float) getWidth());
    g.drawHorizontalLine (getHeight() - 1, 0.0f, (float) getWidth());
}

const TimeRuler::Badge* TimeRuler::badgeAt (juce::Point<float> p) const
{
    for (auto it = badges.rbegin(); it != badges.rend(); ++it)
        if (it->area.expanded (2.0f, 0.0f).contains (p))
            return &*it;
    return nullptr;
}

void TimeRuler::mouseMove (const juce::MouseEvent& e)
{
    auto b = e.y < stripHeight ? badgeAt (e.position) : nullptr;
    setMouseCursor (b != nullptr && b->kind == BadgeKind::marker ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
}

void TimeRuler::mouseDown (const juce::MouseEvent& e)
{
    auto& state = view.state;
    auto& edit = state.edit();
    draggingMarker = {};
    markerMoved = false;
    loopDragStart = -1.0;

    if (e.y < stripHeight)
    {
        const double beat = std::max (0.0, view.xToBeat ((float) e.x));
        if (auto b = badgeAt (e.position))
        {
            if (e.mods.isPopupMenu()) { showBadgeMenu (*b); return; }
            if (b->kind == BadgeKind::marker)
            {
                draggingMarker = b->marker;
                edit.getUndoManager().beginNewTransaction();
                state.project.getTransport().setPosition (view.beatToTime ((double) b->marker["beat"]));
            }
            else
            {
                showBadgeMenu (*b);
            }
            return;
        }
        if (e.mods.isPopupMenu())
            showStripMenu (beat);
        return;
    }

    if (e.y < stripHeight + 11 || e.mods.isShiftDown())
    {
        loopDragStart = Timeline::getBarStartBeat (edit, Timeline::getBarAt (edit, std::max (0.0, view.xToBeat ((float) e.x))));
        mouseDrag (e);
        return;
    }

    auto& t = state.project.getTransport();
    t.setUserDragging (true);
    t.setPosition (view.beatToTime (std::max (0.0, view.xToBeat ((float) e.x))));
}

void TimeRuler::mouseDrag (const juce::MouseEvent& e)
{
    auto& state = view.state;
    auto& edit = state.edit();
    auto beat = std::max (0.0, view.xToBeat ((float) e.x));

    if (draggingMarker.isValid())
    {
        if (e.getDistanceFromDragStart() < 4 && ! markerMoved) return;
        markerMoved = true;
        const double snapped = e.mods.isAltDown() ? beat : (state.arrangeGridBeats >= 1.0 ? Timeline::snapToBar (edit, beat)
                                                                                         : std::round (beat) );
        Timeline::moveMarker (edit, draggingMarker, snapped);
        state.project.getTransport().setPosition (view.beatToTime (snapped));
        repaint();
        return;
    }

    if (loopDragStart >= 0.0)
    {
        auto other = Timeline::snapToBar (edit, beat);
        const double oneBarLater = Timeline::getBarStartBeat (edit, Timeline::getBarAt (edit, loopDragStart) + 1);
        auto a = std::min (loopDragStart, other), b = std::max (oneBarLater, other);
        if (other < loopDragStart) b = oneBarLater, a = std::min (other, loopDragStart);
        state.project.getTransport().setLoopRange ({ view.beatToTime (a), view.beatToTime (b) });
        if (! state.project.isPunchInOut())
            state.project.setLooping (true);
        view.repaint();
        return;
    }

    if (e.y >= stripHeight || e.mouseWasDraggedSinceMouseDown())
        if (state.project.getTransport().isUserDragging())
            state.project.getTransport().setPosition (view.beatToTime (beat));
}

void TimeRuler::mouseUp (const juce::MouseEvent&)
{
    view.state.project.getTransport().setUserDragging (false);
    loopDragStart = -1.0;
    draggingMarker = {};
    view.repaint();
}

void TimeRuler::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.y >= stripHeight) return;
    auto& edit = view.state.edit();
    if (auto b = badgeAt (e.position))
    {
        if (b->kind == BadgeKind::marker)
        {
            auto m = b->marker;
            auto w = std::make_shared<juce::AlertWindow> ("Renomear marcador", "", juce::MessageBoxIconType::NoIcon);
            w->addTextEditor ("name", m["name"].toString());
            w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
            w->addButton ("Cancelar", 0, juce::KeyPress (juce::KeyPress::escapeKey));
            w->enterModalState (true, juce::ModalCallbackFunction::create ([w, m, &edit] (int r)
            {
                if (r == 1) { edit.getUndoManager().beginNewTransaction(); Timeline::renameMarker (edit, m, w->getTextEditorContents ("name")); }
            }));
        }
        return;
    }
    edit.getUndoManager().beginNewTransaction();
    const double beat = Timeline::snapToBar (edit, std::max (0.0, view.xToBeat ((float) e.x)));
    Timeline::addMarker (edit, beat, Timeline::suggestMarkerName (edit));
    repaint();
}

void TimeRuler::askTempo (double beat, double current, bool ramp)
{
    auto& edit = view.state.edit();
    auto w = std::make_shared<juce::AlertWindow> ("Andamento a partir daqui",
                                                  "Compasso " + juce::String (Timeline::getBarAt (edit, beat) + 1), juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("bpm", juce::String (current, 1).trimCharactersAtEnd ("0").trimCharactersAtEnd ("."), "BPM");
    w->addComboBox ("tipo", { juce::String::fromUTF8 ("Muda de uma vez"), juce::String::fromUTF8 ("Vai mudando até a próxima mudança (rampa)") });
    if (auto box = w->getComboBoxComponent ("tipo")) box->setSelectedItemIndex (ramp ? 1 : 0);
    w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancelar", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([w, beat, &edit, this] (int r)
    {
        const double bpm = w->getTextEditorContents ("bpm").replaceCharacter (',', '.').getDoubleValue();
        if (r != 1 || bpm < 20.0 || bpm > 300.0) return;
        edit.getUndoManager().beginNewTransaction();
        auto box = w->getComboBoxComponent ("tipo");
        Timeline::setTempoChange (edit, beat, bpm, box != nullptr && box->getSelectedItemIndex() == 1);
        view.repaint();
    }));
}

void TimeRuler::showStripMenu (double beat)
{
    auto& edit = view.state.edit();
    const int bar = Timeline::getBarAt (edit, beat);
    const double barBeat = Timeline::snapToBar (edit, beat);
    const int targetBar = Timeline::getBarAt (edit, barBeat);
    juce::PopupMenu m;
    m.addSectionHeader ("Compasso " + juce::String (targetBar + 1));
    m.addItem ("Adicionar marcador de seção"_u, [&edit, barBeat, this]
    {
        edit.getUndoManager().beginNewTransaction();
        Timeline::addMarker (edit, barBeat, Timeline::suggestMarkerName (edit));
        repaint();
    });
    m.addItem ("Mudar o andamento aqui...", [this, barBeat, &edit] { askTempo (barBeat, Timeline::getBpmAt (edit, barBeat), false); });
    juce::PopupMenu sig;
    const int current = Timeline::getBeatsPerBar (edit, barBeat);
    for (auto n : Timeline::getAllowedNumerators())
        sig.addItem (juce::String (n) + "/4", true, n == current, [&edit, targetBar, n, this]
        {
            edit.getUndoManager().beginNewTransaction();
            Timeline::setTimeSig (edit, targetBar, n);
            view.repaint();
        });
    m.addSubMenu (juce::String::fromUTF8 ("Fórmula de compasso daqui em diante"), sig);
    juce::ignoreUnused (bar);
    m.showMenuAsync ({});
}

void TimeRuler::showBadgeMenu (const Badge& b)
{
    auto& state = view.state;
    auto& edit = state.edit();
    juce::PopupMenu m;
    if (b.kind == BadgeKind::marker)
    {
        auto marker = b.marker;
        const double start = (double) marker["beat"];
        const double songEnd = view.timeToBeat (te::TimePosition() + state.project.getSongLength());
        const auto section = Timeline::getSectionAt (edit, start + 1.0e-3, songEnd);
        m.addSectionHeader (marker["name"].toString());
        m.addItem (juce::String::fromUTF8 ("Repetir esta seção (loop)"), ! section.isEmpty(), false, [&state, section, this]
        {
            state.project.getTransport().setLoopRange ({ view.beatToTime (section.getStart()), view.beatToTime (section.getEnd()) });
            state.project.setLooping (true);
            view.repaint();
        });
        m.addItem ("Renomear (dois cliques)", [this, b]
        {
            auto& ed = view.state.edit();
            auto mk = b.marker;
            auto w = std::make_shared<juce::AlertWindow> ("Renomear marcador", "", juce::MessageBoxIconType::NoIcon);
            w->addTextEditor ("name", mk["name"].toString());
            w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
            w->addButton ("Cancelar", 0, juce::KeyPress (juce::KeyPress::escapeKey));
            w->enterModalState (true, juce::ModalCallbackFunction::create ([w, mk, &ed] (int r)
            {
                if (r == 1) { ed.getUndoManager().beginNewTransaction(); Timeline::renameMarker (ed, mk, w->getTextEditorContents ("name")); }
            }));
        });
        m.addItem ("Apagar marcador", [&edit, marker, this]
        {
            edit.getUndoManager().beginNewTransaction();
            Timeline::removeMarker (edit, marker);
            repaint();
        });
    }
    else if (b.kind == BadgeKind::tempo)
    {
        const auto tempos = Timeline::getTempoChanges (edit);
        if (! juce::isPositiveAndBelow (b.index, (int) tempos.size())) return;
        const auto t = tempos[(size_t) b.index];
        m.addSectionHeader (juce::String (t.bpm, 1) + " BPM");
        m.addItem ("Mudar...", [this, t] { askTempo (t.beat, t.bpm, t.ramp); });
        m.addItem (juce::String::fromUTF8 ("Rampa até a próxima mudança"), true, t.ramp, [&edit, t, this]
        {
            edit.getUndoManager().beginNewTransaction();
            Timeline::setTempoChange (edit, t.beat, t.bpm, ! t.ramp);
            view.repaint();
        });
        if (b.index > 0)
            m.addItem ("Tirar esta mudança"_u, [&edit, index = b.index, this]
            {
                edit.getUndoManager().beginNewTransaction();
                Timeline::removeTempoChange (edit, index);
                view.repaint();
            });
    }
    else
    {
        m.addItem (juce::String::fromUTF8 ("Tirar esta mudança de fórmula"), [&edit, index = b.index, this]
        {
            edit.getUndoManager().beginNewTransaction();
            Timeline::removeTimeSig (edit, index);
            view.repaint();
        });
    }
    m.showMenuAsync ({});
}

//==============================================================================
ArrangementView::ArrangementView (AppState& s) : state (s)
{
    addAndMakeVisible (ruler);
    addAndMakeVisible (lanes);
    addAndMakeVisible (hScroll);
    addAndMakeVisible (vScroll);
    addAndMakeVisible (addTrackButton);
    addAndMakeVisible (zoomSlider);

    hScroll.addListener (this);
    vScroll.addListener (this);
    hScroll.setAutoHide (false);
    vScroll.setAutoHide (false);

    addTrackButton.onClick = [this] { if (onAddTrackRequested) onAddTrackRequested(); };

    zoomSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    zoomSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    zoomSlider.setRange (3.0, 120.0);
    zoomSlider.setSkewFactorFromMidPoint (24.0);
    zoomSlider.setValue (state.arrangePixelsPerBeat, juce::dontSendNotification);
    zoomSlider.setTooltip ("Zoom (Ctrl/Cmd + roda do mouse)");
    zoomSlider.onValueChange = [this] { setZoom (zoomSlider.getValue(), 0.0f); };

    state.addChangeListener (this);
    watcher.onChange = [this]
    {
        rebuild();
        lanes.repaint();
        ruler.repaint();
    };
    rebuild();
    startUiTimer (30);
}

ArrangementView::~ArrangementView()
{
    state.removeChangeListener (this);
}

void ArrangementView::rebuild()
{
    watcher.watch (state.edit().state);

    auto tracks = getTracks();
    bool same = tracks.size() == headers.size();
    for (int i = 0; same && i < tracks.size(); ++i)
        same = headers[i]->track.get() == tracks[i];

    if (! same)
    {
        headers.clear();
        for (auto t : tracks)
            addAndMakeVisible (headers.add (new TrackHeader (state, *t)));
        layoutHeaders();
    }
    else
    {
        for (auto h : headers)
            h->refresh();
    }

    layoutHeaders();
    updateScrollBars();
}

int ArrangementView::rowHeight (int index) const
{
    auto tracks = getTracks();
    if (! juce::isPositiveAndBelow (index, tracks.size())) return trackHeight;
    auto it = state.automationLanes.find (tracks[index]->itemID);
    return trackHeight + (it != state.automationLanes.end() && it->second.visible ? laneHeight : 0);
}

int ArrangementView::trackY (int index) const
{
    int y = 0;
    for (int i = 0; i < index; ++i)
        y += rowHeight (i);
    return y - scrollY;
}

int ArrangementView::totalHeight() const
{
    int h = 0;
    for (int i = 0; i < getTracks().size(); ++i)
        h += rowHeight (i);
    return h;
}

int ArrangementView::trackIndexAtY (int y) const
{
    int top = -scrollY;
    const int n = getTracks().size();
    for (int i = 0; i < n; ++i)
    {
        const int h = rowHeight (i);
        if (y >= top && y < top + h) return i;
        top += h;
    }
    return y < -scrollY ? -1 : n + (y - top) / trackHeight;
}

double ArrangementView::getVisibleBeats() const
{
    return lanes.getWidth() / state.arrangePixelsPerBeat;
}

double ArrangementView::getTotalBeats() const
{
    auto songBeats = timeToBeat (te::TimePosition() + state.project.getSongLength());
    return std::max (64.0 * 4.0, songBeats + 32.0 * 4.0);
}

void ArrangementView::setZoom (double ppb, float anchorX)
{
    auto anchorBeat = xToBeat (anchorX);
    state.arrangePixelsPerBeat = juce::jlimit (3.0, 120.0, ppb);
    scrollBeats = std::max (0.0, anchorBeat - anchorX / state.arrangePixelsPerBeat);
    zoomSlider.setValue (state.arrangePixelsPerBeat, juce::dontSendNotification);

    // Finer grid when zoomed in
    state.arrangeGridBeats = state.arrangePixelsPerBeat > 60.0 ? 0.25 : (state.arrangePixelsPerBeat > 16.0 ? 1.0 : 4.0);
    updateScrollBars();
    repaint();
}

void ArrangementView::updateScrollBars()
{
    hScroll.setRangeLimits (0.0, getTotalBeats(), juce::dontSendNotification);
    hScroll.setCurrentRange (scrollBeats, getVisibleBeats(), juce::dontSendNotification);
    vScroll.setRangeLimits (0.0, (double) totalHeight() + trackHeight, juce::dontSendNotification);
    vScroll.setCurrentRange (scrollY, lanes.getHeight(), juce::dontSendNotification);
}

void ArrangementView::scrollBarMoved (juce::ScrollBar* bar, double start)
{
    if (bar == &hScroll) { scrollBeats = std::max (0.0, start); followPlayhead = false; }
    else                 { scrollY = (int) start; layoutHeaders(); }
    repaint();
}

void ArrangementView::layoutHeaders()
{
    for (int i = 0; i < headers.size(); ++i)
        headers[i]->setBounds (0, rulerHeight + trackY (i), headerWidth, rowHeight (i));
}

void ArrangementView::resized()
{
    auto r = getLocalBounds();
    auto bottom = r.removeFromBottom (14);
    vScroll.setBounds (r.removeFromRight (14).withTrimmedTop (rulerHeight));

    auto top = r.removeFromTop (rulerHeight);
    auto corner = top.removeFromLeft (headerWidth).removeFromBottom (rulerHeight - TimeRuler::stripHeight);
    addTrackButton.setBounds (corner.reduced (6, 3).removeFromLeft (80));
    zoomSlider.setBounds (corner.reduced (6, 3).removeFromRight (100));
    ruler.setBounds (top);

    bottom.removeFromLeft (headerWidth);
    hScroll.setBounds (bottom.withTrimmedRight (14));

    r.removeFromLeft (headerWidth);
    lanes.setBounds (r);
    layoutHeaders();
    updateScrollBars();
}

void ArrangementView::paint (juce::Graphics& g)
{
    g.fillAll (Colours::panel);
}

void ArrangementView::paintOverChildren (juce::Graphics& g)
{
    // Playhead across ruler and lanes
    auto beat = timeToBeat (state.project.getTransport().getPosition());
    auto x = (float) lanes.getX() + beatToX (beat);
    if (x >= lanes.getX() && x <= lanes.getRight())
    {
        g.setColour (state.project.getTransport().isRecording() ? Colours::record : Colours::playhead);
        g.drawLine (x, (float) ruler.getY(), x, (float) lanes.getBottom(), 1.5f);
        juce::Path tri;
        const float ty = (float) ruler.getY() + TimeRuler::stripHeight + 10.0f;
        tri.addTriangle (x - 6.0f, ty, x + 6.0f, ty, x, ty + 8.0f);
        g.fillPath (tri);
    }

    g.setColour (Colours::outline);
    g.drawVerticalLine (headerWidth - 1, 0.0f, (float) getHeight());
}

void ArrangementView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (e.mods.isCommandDown() || e.mods.isCtrlDown())
    {
        auto local = e.getEventRelativeTo (&lanes).position.x;
        setZoom (state.arrangePixelsPerBeat * (w.deltaY > 0 ? 1.15 : 1.0 / 1.15), local);
        return;
    }

    if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY))
    {
        auto d = (std::abs (w.deltaX) > 0.0f ? w.deltaX : w.deltaY) * 400.0 / state.arrangePixelsPerBeat;
        scrollBeats = std::max (0.0, scrollBeats - d);
        followPlayhead = false;
    }
    else
    {
        auto maxY = std::max (0, totalHeight() + trackHeight - lanes.getHeight());
        scrollY = juce::jlimit (0, maxY, scrollY - (int) (w.deltaY * 300.0f));
        layoutHeaders();
    }

    updateScrollBars();
    repaint();
}

void ArrangementView::scrollToShowPlayhead()
{
    auto beat = timeToBeat (state.project.getTransport().getPosition());
    if (beat < scrollBeats || beat > scrollBeats + getVisibleBeats() * 0.95)
    {
        scrollBeats = std::max (0.0, beat - getVisibleBeats() * 0.05);
        updateScrollBars();
        repaint();
    }
}

void ArrangementView::zoomToFit()
{
    auto clips = ClipOps::arrangementOnly (state.getSelectedClips());
    if (clips.isEmpty())
        clips = ClipOps::allClips (getTracks());
    auto span = clips.isEmpty() ? juce::Range<double> (0.0, 16.0) : ClipOps::getSpan (clips);
    if (span.getLength() < 1.0)
        span = span.withLength (1.0);

    const double width = std::max (100, lanes.getWidth());
    state.arrangePixelsPerBeat = juce::jlimit (3.0, 120.0, width * 0.92 / span.getLength());
    zoomSlider.setValue (state.arrangePixelsPerBeat, juce::dontSendNotification);
    state.arrangeGridBeats = state.arrangePixelsPerBeat > 60.0 ? 0.25 : (state.arrangePixelsPerBeat > 16.0 ? 1.0 : 4.0);
    scrollBeats = std::max (0.0, span.getStart() - width * 0.04 / state.arrangePixelsPerBeat);
    followPlayhead = false;
    updateScrollBars();
    repaint();
}

void ArrangementView::timerCallback()
{
    auto& transport = state.project.getTransport();
    if (transport.isPlaying())
    {
        if (! followPlayhead && transport.isPlaying())
        {
            auto beat = timeToBeat (transport.getPosition());
            if (beat >= scrollBeats && beat <= scrollBeats + getVisibleBeats())
                followPlayhead = true;
        }
        if (followPlayhead)
            scrollToShowPlayhead();
    }

    // Repaint the playhead area (and recording clips grow while recording)
    if (transport.isRecording())
        lanes.repaint();

    repaint (lanes.getX(), 0, lanes.getWidth(), getHeight());
}

void ArrangementView::changeListenerCallback (juce::ChangeBroadcaster*)
{
    for (auto h : headers)
        h->refresh();
    lanes.repaint();
}
}
