#include "ui/SessionView.h"
#include "model/Controllers.h"
#include "ui/Theme.h"
#include "ui/Strings.h"
#include "model/Session.h"
#include "ui/BrowserPanel.h"
#include "model/Language.h"

namespace imp
{
namespace
{
    const juce::Colour playingColour { 0xff66bb6a };

    juce::Path triangle (juce::Rectangle<float> r)
    {
        juce::Path p;
        p.addTriangle (r.getX(), r.getY(), r.getX(), r.getBottom(), r.getRight(), r.getCentreY());
        return p;
    }

    bool blinkOn()
    {
        return (juce::Time::getMillisecondCounter() / 250) % 2 == 0;
    }
}

//==============================================================================
SessionGrid::SessionGrid (AppState& s) : state (s)
{
    updateSize();
}

juce::Array<te::AudioTrack*> SessionGrid::tracks() const
{
    juce::Array<te::AudioTrack*> result;
    for (auto t : state.project.getTracks())
        if (getTrackKind (*t) != TrackKind::returnBus)   // returns have no clips
            result.add (t);
    return result;
}

void SessionGrid::updateSize()
{
    const int numScenes = Session::getNumScenes (state.edit());
    setSize (tracks().size() * columnWidth + sceneColumnWidth + 8,
             headerHeight + numScenes * rowHeight + stopRowHeight + 8);
    repaint();
}

juce::Rectangle<int> SessionGrid::cellBounds (int track, int scene) const
{
    return { track * columnWidth, headerHeight + scene * rowHeight, columnWidth, rowHeight };
}

juce::Rectangle<int> SessionGrid::sceneBounds (int scene) const
{
    return { tracks().size() * columnWidth, headerHeight + scene * rowHeight, sceneColumnWidth, rowHeight };
}

int SessionGrid::scenesBottom() const
{
    return headerHeight + Session::getNumScenes (state.edit()) * rowHeight;
}

SessionGrid::Hit SessionGrid::hitTest (juce::Point<int> p) const
{
    Hit h;
    const int numTracks = tracks().size();
    const int numScenes = Session::getNumScenes (state.edit());
    const int col = p.x / columnWidth;
    const bool inSceneColumn = p.x >= numTracks * columnWidth && p.x < numTracks * columnWidth + sceneColumnWidth;

    if (p.y < headerHeight)
    {
        if (col < numTracks) { h.area = Area::header; h.track = col; }
        return h;
    }

    const int row = (p.y - headerHeight) / rowHeight;
    if (row < numScenes)
    {
        if (inSceneColumn)      { h.area = Area::scene; h.scene = row; }
        else if (col < numTracks)
        {
            h.area = Area::slot; h.track = col; h.scene = row;
            h.onLaunch = p.x - col * columnWidth < launchWidth + 4;
        }
        return h;
    }

    if (p.y < scenesBottom() + stopRowHeight)
    {
        if (inSceneColumn)       h.area = Area::stopAll;
        else if (col < numTracks) { h.area = Area::trackStop; h.track = col; }
    }
    return h;
}

//==============================================================================
void SessionGrid::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);
    auto ts = tracks();
    const int numScenes = Session::getNumScenes (state.edit());

    for (int t = 0; t < ts.size(); ++t)
    {
        paintHeader (g, *ts[t], t);
        for (int s = 0; s < numScenes; ++s)
            paintSlot (g, *ts[t], t, s);
    }

    // Scene column header
    auto sh = juce::Rectangle<int> (ts.size() * columnWidth, 0, sceneColumnWidth, headerHeight).reduced (2);
    g.setColour (Colours::panel);
    g.fillRoundedRectangle (sh.toFloat(), 4.0f);
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    g.drawText ("Cenas"_t, sh.reduced (8, 0), juce::Justification::centredLeft);

    for (int s = 0; s < numScenes; ++s)
        paintScene (g, s);

    paintStopRow (g);

    // What a Launchpad or Push shows: an 8x8 window, like Live's coloured box
    if (auto hub = state.controllers)
        for (auto w : hub->getWindows())
        {
            const int lastTrack = std::min (ts.size(), w.x + 8) - 1, lastScene = std::min (numScenes, w.y + 8) - 1;
            if (lastTrack < w.x || lastScene < w.y) continue;
            auto box = cellBounds (w.x, w.y).getUnion (cellBounds (lastTrack, lastScene)).expanded (1);
            g.setColour (Colours::accent.withAlpha (0.9f));
            g.drawRoundedRectangle (box.toFloat(), 5.0f, 2.0f);
        }

    // Drag target
    if (dragging && dropTarget.area == Area::slot)
    {
        g.setColour (Colours::accent);
        g.drawRoundedRectangle (cellBounds (dropTarget.track, dropTarget.scene).reduced (2).toFloat(), 4.0f, 2.0f);
    }
}

void SessionGrid::paintHeader (juce::Graphics& g, te::AudioTrack& track, int index)
{
    auto r = juce::Rectangle<int> (index * columnWidth, 0, columnWidth, headerHeight).reduced (2);
    const bool selected = state.getSelectedTrack() == &track;

    g.setColour (selected ? Colours::panelLight : Colours::panel);
    g.fillRoundedRectangle (r.toFloat(), 4.0f);
    g.setColour (track.getColour());
    g.fillRect (r.removeFromTop (4));

    r = r.reduced (8, 2);
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    g.drawText (track.getName(), r.removeFromTop (18), juce::Justification::centredLeft, true);

    const bool inSession = Session::isTrackInSession (track);
    g.setFont (juce::FontOptions (11.0f));
    g.setColour (inSession ? playingColour : Colours::textDim);
    g.drawText (inSession ? "tocando a sessão"_t : "tocando o arranjo"_t, r, juce::Justification::centredLeft, true);
}

void SessionGrid::paintSlot (juce::Graphics& g, te::AudioTrack& track, int t, int s)
{
    auto r = cellBounds (t, s).reduced (2);
    auto slot = Session::getSlot (track, s);
    auto clip = slot != nullptr ? slot->getClip() : nullptr;
    const bool hovered = hover.area == Area::slot && hover.track == t && hover.scene == s;

    if (clip == nullptr)
    {
        g.setColour (hovered ? Colours::panelLight : Colours::panel);
        g.fillRoundedRectangle (r.toFloat(), 4.0f);

        if (hovered && isMidiTrack (track))
        {
            g.setColour (Colours::textDim);
            g.setFont (juce::FontOptions (11.0f));
            g.drawText ("clique duplo: novo clipe"_t, r, juce::Justification::centred);
        }
        else
        {
            // small stop square, like Ableton's empty slots
            g.setColour (Colours::outline);
            g.fillRect (r.withSizeKeepingCentre (8, 8));
        }
        return;
    }

    const auto st = Session::getState (*slot);
    const bool playing = st == Session::SlotState::playing || st == Session::SlotState::stopping;
    const auto colour = track.getColour();

    g.setColour (colour.withAlpha (playing ? 0.85f : (hovered ? 0.55f : 0.42f)));
    g.fillRoundedRectangle (r.toFloat(), 4.0f);

    if (state.getSelectedClip() == clip)
    {
        g.setColour (Colours::text);
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 4.0f, 1.5f);
    }

    // Launch triangle
    auto launch = r.removeFromLeft (launchWidth).toFloat().withSizeKeepingCentre (11.0f, 12.0f);
    juce::Colour triColour = Colours::text.withAlpha (0.85f);
    if (playing)                                  triColour = st == Session::SlotState::stopping && blinkOn() ? Colours::text : playingColour.brighter (0.4f);
    else if (st == Session::SlotState::queued)    triColour = blinkOn() ? playingColour.brighter (0.4f) : Colours::text.withAlpha (0.4f);

    if (playing) { g.setColour (juce::Colours::black.withAlpha (0.35f)); g.fillEllipse (launch.expanded (6.0f)); }
    g.setColour (triColour);
    g.fillPath (triangle (launch));

    // Follow action, small on the right
    if (auto follow = Session::describeFollow (*clip); follow.isNotEmpty() && r.getWidth() > 90)
    {
        g.setFont (juce::FontOptions (10.0f));
        const int w = std::min (r.getWidth() / 2, juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), follow) + 16);
        auto fr = r.removeFromRight (w).reduced (0, 4);
        g.setColour ((playing ? juce::Colours::black : Colours::text).withAlpha (0.7f));
        juce::Path arrow;
        const float ax = (float) fr.getX() + 2.0f, ay = (float) fr.getCentreY();
        arrow.addArrow ({ ax, ay, ax + 9.0f, ay }, 1.3f, 5.0f, 4.0f);
        g.fillPath (arrow);
        g.drawText (follow, fr.withTrimmedLeft (13).withTrimmedRight (3), juce::Justification::centredLeft, true);
    }

    // Name
    g.setColour (playing ? juce::Colours::black : Colours::text);
    g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    g.drawText (clip->getName(), r.reduced (4, 0), juce::Justification::centredLeft, true);

    // Progress
    if (playing)
    {
        auto bar = cellBounds (t, s).reduced (6, 4).removeFromBottom (3).toFloat();
        g.setColour (juce::Colours::black.withAlpha (0.3f));
        g.fillRect (bar);
        g.setColour (juce::Colours::white.withAlpha (0.9f));
        g.fillRect (bar.withWidth (bar.getWidth() * (float) Session::getProgress (*clip)));
    }
}

void SessionGrid::paintScene (juce::Graphics& g, int s)
{
    auto r = sceneBounds (s).reduced (2);
    const bool hovered = hover.area == Area::scene && hover.scene == s;

    g.setColour (hovered ? Colours::panelLight : Colours::panel);
    g.fillRoundedRectangle (r.toFloat(), 4.0f);

    // Does any clip of this scene play?
    bool anyPlaying = false;
    for (auto t : tracks())
        if (auto slot = Session::getSlot (*t, s))
            if (Session::getState (*slot) == Session::SlotState::playing)
                anyPlaying = true;

    auto launch = r.removeFromLeft (launchWidth).toFloat().withSizeKeepingCentre (11.0f, 12.0f);
    g.setColour (anyPlaying ? playingColour : Colours::text.withAlpha (0.8f));
    g.fillPath (triangle (launch));

    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText (Session::getSceneName (state.edit(), s), r.reduced (4, 0), juce::Justification::centredLeft, true);
}

void SessionGrid::paintStopRow (juce::Graphics& g)
{
    auto ts = tracks();
    const int y = scenesBottom();

    for (int t = 0; t < ts.size(); ++t)
    {
        auto r = juce::Rectangle<int> (t * columnWidth, y, columnWidth, stopRowHeight).reduced (2, 4);
        const bool hovered = hover.area == Area::trackStop && hover.track == t;
        g.setColour (hovered ? Colours::panelLight : Colours::panel);
        g.fillRoundedRectangle (r.toFloat(), 4.0f);
        g.setColour (Colours::textDim);
        g.fillRect (r.withSizeKeepingCentre (10, 10));
    }

    auto r = juce::Rectangle<int> (ts.size() * columnWidth, y, sceneColumnWidth, stopRowHeight).reduced (2, 4);
    const bool hovered = hover.area == Area::stopAll;
    g.setColour (hovered ? Colours::panelLight : Colours::panel);
    g.fillRoundedRectangle (r.toFloat(), 4.0f);
    g.setColour (Colours::textDim);
    g.fillRect (r.removeFromLeft (launchWidth).withSizeKeepingCentre (10, 10));
    g.setFont (juce::FontOptions (12.0f));
    g.drawText ("Parar tudo"_t, r.reduced (4, 0), juce::Justification::centredLeft);
}

//==============================================================================
void SessionGrid::mouseMove (const juce::MouseEvent& e)
{
    auto h = hitTest (e.getPosition());
    if (h.area != hover.area || h.track != hover.track || h.scene != hover.scene)
    {
        hover = h;
        repaint();
    }
}

void SessionGrid::mouseExit (const juce::MouseEvent&)
{
    hover = {};
    repaint();
}

void SessionGrid::mouseDown (const juce::MouseEvent& e)
{
    auto h = hitTest (e.getPosition());
    auto ts = tracks();
    auto& edit = state.edit();
    dragging = false;
    dragSource = {};

    switch (h.area)
    {
        case Area::header:
            state.selectTrack (ts[h.track]);
            if (e.mods.isPopupMenu())
            {
                juce::PopupMenu m;
                auto t = ts[h.track];
                m.addItem ("Parar os clipes da faixa"_t, [t] { Session::stopTrack (*t); });
                m.addSeparator();
                auto& um = edit.getUndoManager();
                juce::PopupMenu order, shuffle;
                for (int loops : { 1, 2, 4 })
                {
                    const auto label = juce::String (loops) + (loops == 1 ? " vez cada"_t : " vezes cada"_t);
                    order.addItem (label, [t, loops, &um] { um.beginNewTransaction(); Session::playColumnInOrder (*t, loops); });
                    shuffle.addItem (label, [t, loops, &um] { um.beginNewTransaction(); Session::playColumnShuffled (*t, loops); });
                }
                m.addSubMenu ("Tocar os clipes em sequência"_t, order);
                m.addSubMenu ("Tocar os clipes em ordem aleatória"_t, shuffle);
                m.addItem ("Tirar as ações seguintes dos clipes"_t, [t, &um] { um.beginNewTransaction(); Session::clearColumnFollow (*t); });
                m.showMenuAsync ({});
            }
            break;

        case Area::slot:
        {
            auto track = ts[h.track];
            auto clip = Session::getClip (*track, h.scene);

            if (e.mods.isPopupMenu())
            {
                showSlotMenu (*track, h.scene);
                break;
            }

            if (clip == nullptr)
            {
                state.selectTrack (track);
                break;
            }

            if (h.onLaunch)
            {
                Session::launchClip (*clip);
            }
            else
            {
                state.selectClip (clip);
                if (state.onClipOpened) state.onClipOpened (clip);
                dragSource = h;
            }
            break;
        }

        case Area::scene:
            if (e.mods.isPopupMenu()) showSceneMenu (h.scene);
            else                      Session::launchScene (edit, h.scene);
            break;

        case Area::trackStop:
            Session::stopTrack (*ts[h.track]);
            break;

        case Area::stopAll:
            Session::stopAll (edit);
            break;

        case Area::none:
            break;
    }

    repaint();
}

void SessionGrid::mouseDrag (const juce::MouseEvent& e)
{
    if (dragSource.area != Area::slot)
        return;

    if (! dragging && e.getDistanceFromDragStart() < 6)
        return;

    dragging = true;
    dropTarget = hitTest (e.getPosition());
    setMouseCursor (e.mods.isAltDown() || e.mods.isCommandDown() ? juce::MouseCursor::CopyingCursor
                                                                  : juce::MouseCursor::DraggingHandCursor);
    repaint();
}

void SessionGrid::mouseUp (const juce::MouseEvent& e)
{
    setMouseCursor (juce::MouseCursor::NormalCursor);

    if (dragging && dropTarget.area == Area::slot
        && (dropTarget.track != dragSource.track || dropTarget.scene != dragSource.scene))
    {
        auto ts = tracks();
        if (auto clip = Session::getClip (*ts[dragSource.track], dragSource.scene))
        {
            state.edit().getUndoManager().beginNewTransaction();
            const bool copy = e.mods.isAltDown() || e.mods.isCommandDown();
            auto result = copy ? Session::copyClipToSlot (*clip, *ts[dropTarget.track], dropTarget.scene)
                               : Session::moveClipToSlot (*clip, *ts[dropTarget.track], dropTarget.scene);
            if (result != nullptr)
                state.selectClip (result);
        }
    }

    dragging = false;
    dragSource = dropTarget = {};
    repaint();
}

void SessionGrid::mouseDoubleClick (const juce::MouseEvent& e)
{
    auto h = hitTest (e.getPosition());
    if (h.area != Area::slot || e.mods.isPopupMenu())
        return;

    auto track = tracks()[h.track];
    if (Session::getClip (*track, h.scene) != nullptr)
        return;

    state.edit().getUndoManager().beginNewTransaction();
    if (auto c = Session::createClip (state.project, *track, h.scene))
    {
        state.selectClip (c);
        if (state.onClipOpened) state.onClipOpened (c);
    }
}

//==============================================================================
bool SessionGrid::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (BrowserPanel::isAudioFile (juce::File (f)) || BrowserPanel::isMidiFile (juce::File (f)))
            return true;
    return false;
}

void SessionGrid::filesDropped (const juce::StringArray& files, int x, int y)
{
    dropFiles (files, { x, y });
}

bool SessionGrid::isInterestedInDragSource (const SourceDetails& details)
{
    auto f = BrowserPanel::getDraggedFile (details);
    return BrowserPanel::isAudioFile (f) || BrowserPanel::isMidiFile (f);
}

void SessionGrid::itemDropped (const SourceDetails& details)
{
    auto f = BrowserPanel::getDraggedFile (details);
    if (f.existsAsFile())
        dropFiles ({ f.getFullPathName() }, details.localPosition);
}

void SessionGrid::dropFiles (const juce::StringArray& files, juce::Point<int> pos)
{
    auto h = hitTest (pos);
    auto ts = tracks();
    int scene = h.scene >= 0 ? h.scene : 0;
    auto target = h.track >= 0 ? ts[h.track] : nullptr;

    state.edit().getUndoManager().beginNewTransaction();

    for (auto& path : files)
    {
        juce::File f (path);
        const bool midi = BrowserPanel::isMidiFile (f);
        auto track = target;

        // MIDI goes on instrument/drum tracks, audio on audio tracks: make one if needed
        if (track == nullptr || isMidiTrack (*track) != midi)
            track = midi ? state.project.addInstrumentTrack (f.getFileNameWithoutExtension())
                         : state.project.addAudioTrack (f.getFileNameWithoutExtension());

        if (track == nullptr)
            continue;

        if (auto c = Session::importFileToSlot (state.project, *track, scene, f))
            state.selectClip (c);

        target = track;
        ++scene;
    }

    updateSize();
}

void SessionGrid::showSlotMenu (te::AudioTrack& track, int scene)
{
    auto& st = state;
    te::Clip::Ptr clip = Session::getClip (track, scene);
    te::AudioTrack* t = &track;
    juce::PopupMenu m;

    if (clip == nullptr)
    {
        m.addItem ("Novo clipe"_t, isMidiTrack (track), false, [&st, t, scene]
        {
            st.edit().getUndoManager().beginNewTransaction();
            if (auto c = Session::createClip (st.project, *t, scene)) { st.selectClip (c); if (st.onClipOpened) st.onClipOpened (c); }
        });
        m.addItem ("Parar os clipes da faixa"_t, [t] { Session::stopTrack (*t); });
        m.showMenuAsync ({});
        return;
    }

    m.addItem ("Tocar"_t, [clip] { Session::launchClip (*clip); });
    m.addItem ("Abrir no editor"_t, [&st, clip] { st.selectClip (clip.get()); if (st.onClipOpened) st.onClipOpened (clip.get()); });
    m.addItem ("Duplicar"_t, [&st, clip]
    {
        st.edit().getUndoManager().beginNewTransaction();
        if (auto d = Session::copyClipToFirstFreeSlot (*clip)) st.selectClip (d);
    });
    m.addItem ("Copiar para o fim do arranjo"_t, [&st, clip, t]
    {
        st.edit().getUndoManager().beginNewTransaction();
        auto newState = clip->state.createCopy();
        te::EditItemID::remapIDs (newState, nullptr, st.edit());
        if (auto c = t->insertClipWithState (newState))
        {
            auto& ts = st.edit().tempoSequence;
            auto start = Session::getArrangementEnd (st.edit());
            auto len = clip->isLooping() ? clip->getLoopLengthBeats() : clip->getLengthInBeats();
            c->setPosition ({ { ts.toTime (start), ts.toTime (start + len) }, c->getPosition().getOffset() });
        }
    });
    m.addItem ("Renomear"_t, [clip]
    {
        auto w = std::make_shared<juce::AlertWindow> ("Renomear clipe"_t, "", juce::MessageBoxIconType::NoIcon);
        w->addTextEditor ("name", clip->getName());
        w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancelar"_t, 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([w, clip] (int r)
        {
            if (r == 1) clip->setName (w->getTextEditorContents ("name"));
        }));
    });
    m.addSubMenu ("Depois de tocar (ação seguinte)"_t, followMenu (*clip));
    m.addSeparator();
    m.addItem ("Apagar"_t, [&st, clip]
    {
        st.edit().getUndoManager().beginNewTransaction();
        if (st.getSelectedClip() == clip.get()) st.selectClip (nullptr);
        clip->removeFromParent();
    });
    m.showMenuAsync ({});
}

juce::PopupMenu SessionGrid::followMenu (te::Clip& c)
{
    te::Clip::Ptr clip = &c;
    auto& um = state.edit().getUndoManager();
    const auto f = Session::getFollow (c);
    auto apply = [clip, &um] (std::function<void (Session::Follow&)> change)
    {
        return [clip, &um, change]
        {
            auto nf = Session::getFollow (*clip);
            change (nf);
            um.beginNewTransaction();
            Session::setFollow (*clip, nf);
        };
    };

    const auto& choices = Session::getFollowChoices();
    auto isGroup = [] (te::FollowAction a)
    {
        const auto n = te::toString (a);
        return n.contains ("Group");
    };

    juce::PopupMenu m, groups;
    m.addSectionHeader ("O que acontece depois"_t);
    for (auto& ch : choices)
    {
        auto item = apply ([a = ch.action] (Session::Follow& nf)
        {
            nf.action = a;
            if (a == te::FollowAction::none) nf = {};
        });
        if (isGroup (ch.action)) groups.addItem (ch.name, true, f.action == ch.action, item);
        else                     m.addItem (ch.name, true, f.action == ch.action, item);
    }
    m.addSubMenu ("Grupos (clipes sem slot vazio entre eles)"_t, groups);

    m.addSeparator();
    m.addSectionHeader ("Quando"_t);
    for (int loops : { 1, 2, 4, 8 })
        m.addItem ("Depois de "_t + juce::String (loops) + (loops == 1 ? " loop" : " loops"), f.isOn(), f.isOn() && f.inLoops && std::abs (f.amount - loops) < 1.0e-6,
                   apply ([loops] (Session::Follow& nf) { nf.inLoops = true; nf.amount = loops; }));
    for (int bars : { 1, 2, 4, 8 })
        m.addItem ("Depois de "_t + juce::String (bars) + (bars == 1 ? " compasso"_t : " compassos"_t), f.isOn(), f.isOn() && ! f.inLoops && std::abs (f.amount - bars) < 1.0e-6,
                   apply ([bars] (Session::Follow& nf) { nf.inLoops = false; nf.amount = bars; }));

    m.addSeparator();
    juce::PopupMenu other, chance;
    for (auto& ch : choices)
        if (ch.action != te::FollowAction::none)
            other.addItem (ch.name, f.isOn(), f.other == ch.action && f.chance < 0.999,
                           apply ([a = ch.action] (Session::Follow& nf) { nf.other = a; if (nf.chance >= 0.999) nf.chance = 0.5; }));
    for (int pct : { 75, 50, 25 })
        chance.addItem (juce::String (pct) + "% a primeira, "_t + juce::String (100 - pct) + "% a segunda"_t, f.isOn() && f.other != te::FollowAction::none,
                        f.other != te::FollowAction::none && std::abs (f.chance * 100.0 - pct) < 0.5,
                        apply ([pct] (Session::Follow& nf) { nf.chance = pct / 100.0; }));
    m.addSubMenu ("Às vezes outra ação (sorteio)"_t, other, f.isOn());
    m.addSubMenu ("Chance", chance, f.isOn() && f.other != te::FollowAction::none && f.chance < 0.999);
    m.addItem ("Sempre a primeira"_t, f.isOn() && f.chance < 0.999, false, apply ([] (Session::Follow& nf) { nf.other = te::FollowAction::none; nf.chance = 1.0; }));
    return m;
}

void SessionGrid::showSceneMenu (int scene)
{
    auto& st = state;
    juce::PopupMenu m;
    m.addItem ("Tocar cena"_t, [&st, scene] { Session::launchScene (st.edit(), scene); });
    m.addItem ("Renomear"_t, [this, scene] { renameScene (scene); });
    m.addSeparator();
    m.addItem ("Copiar cena para o fim do arranjo"_t, [&st, scene]
    {
        st.edit().getUndoManager().beginNewTransaction();
        Session::copySceneToArrangement (st.edit(), scene, Session::getArrangementEnd (st.edit()));
    });
    m.addSeparator();
    m.addItem ("Inserir cena acima"_t, [&st, scene] { st.edit().getUndoManager().beginNewTransaction(); Session::insertScene (st.edit(), scene); });
    m.addItem ("Inserir cena abaixo"_t, [&st, scene] { st.edit().getUndoManager().beginNewTransaction(); Session::insertScene (st.edit(), scene + 1); });
    m.addItem ("Apagar cena"_t, Session::getNumScenes (state.edit()) > 1, false, [&st, scene]
    {
        st.edit().getUndoManager().beginNewTransaction();
        if (auto c = st.getSelectedClip(); c != nullptr && c->getClipSlot() != nullptr && c->getClipSlot()->getIndex() == scene)
            st.selectClip (nullptr);
        Session::deleteScene (st.edit(), scene);
    });
    m.showMenuAsync ({});
}

void SessionGrid::renameScene (int scene)
{
    auto& st = state;
    auto w = std::make_shared<juce::AlertWindow> ("Renomear cena"_t, "", juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("name", Session::getSceneName (state.edit(), scene));
    w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancelar"_t, 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([w, &st, scene] (int r)
    {
        if (r == 1) Session::setSceneName (st.edit(), scene, w->getTextEditorContents ("name"));
    }));
}

//==============================================================================
SessionView::SessionView (AppState& s) : state (s), grid (s)
{
    viewport.setViewedComponent (&grid, false);
    viewport.setScrollBarsShown (true, true);
    addAndMakeVisible (viewport);

    controllerLabel.setColour (juce::Label::textColourId, Colours::accent);
    controllerLabel.setJustificationType (juce::Justification::centredRight);
    controllerLabel.setTooltip ("Os pads lançam os clipes do quadro laranja; as setas do controlador movem o quadro"_t);
    addAndMakeVisible (controllerLabel);

    quantLabel.setText ("Lançar em"_t, juce::dontSendNotification);
    quantLabel.setColour (juce::Label::textColourId, Colours::textDim);
    quantLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (quantLabel);

    int id = 1;
    for (auto& o : Session::getQuantisationOptions())
        quantBox.addItem (o.name, id++);
    quantBox.setTooltip ("Quando um clipe começa a tocar depois do clique (sincronizado com o compasso)"_t);
    quantBox.onChange = [this]
    {
        auto& opts = Session::getQuantisationOptions();
        const int i = quantBox.getSelectedId() - 1;
        if (juce::isPositiveAndBelow (i, (int) opts.size()))
            Session::setQuantisation (state.edit(), opts[(size_t) i].type);
    };
    addAndMakeVisible (quantBox);

    addSceneButton.setButtonText ("+ Cena"_t);
    addSceneButton.onClick = [this]
    {
        state.edit().getUndoManager().beginNewTransaction();
        Session::insertScene (state.edit(), -1);
    };
    stopAllButton.setButtonText ("Parar tudo"_t);
    stopAllButton.onClick = [this] { Session::stopAll (state.edit()); };
    backButton.setButtonText ("Voltar ao arranjo"_t);
    backButton.setTooltip ("Para os clipes da sessão e faz todas as faixas tocarem o arranjo de novo"_t);
    backButton.setColour (juce::TextButton::buttonColourId, Colours::accent);
    backButton.setColour (juce::TextButton::textColourOffId, juce::Colours::black);
    backButton.onClick = [this] { Session::backToArrangement (state.edit()); };

    for (auto* b : { &addSceneButton, &stopAllButton, &backButton })
        addAndMakeVisible (b);

    watcher.onChange = [this] { grid.updateSize(); refreshControls(); };
    watcher.watch (state.edit().state);
    state.addChangeListener (this);

    refreshControls();
    startUiTimer (20);
}

SessionView::~SessionView()
{
    state.removeChangeListener (this);
}

void SessionView::refreshControls()
{
    auto current = Session::getQuantisation (state.edit());
    auto& opts = Session::getQuantisationOptions();
    for (size_t i = 0; i < opts.size(); ++i)
        if (opts[i].type == current)
            quantBox.setSelectedId ((int) i + 1, juce::dontSendNotification);

    backButton.setVisible (Session::isAnyTrackInSession (state.edit()));
}

void SessionView::changeListenerCallback (juce::ChangeBroadcaster*)
{
    grid.repaint();
}

void SessionView::timerCallback()
{
    if (! isShowing())
        return;

    juce::String connected;
    if (auto hub = state.controllers)
        connected = hub->getConnectedNames().joinIntoString (", ");
    const auto text = connected.isNotEmpty() ? connected + " conectado"_t : juce::String();
    if (controllerLabel.getText() != text)
    {
        controllerLabel.setText (text, juce::dontSendNotification);
        grid.repaint();
    }
    if (connected.isNotEmpty())
        grid.repaint();   // the controller's window moves with its arrows

    const bool inSession = Session::isAnyTrackInSession (state.edit());
    if (backButton.isVisible() != inSession)
        backButton.setVisible (inSession);

    grid.repaint();
}

void SessionView::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);
    g.setColour (Colours::panel);
    g.fillRect (getLocalBounds().removeFromTop (36));
}

void SessionView::resized()
{
    auto r = getLocalBounds();
    auto bar = r.removeFromTop (36).reduced (6, 5);

    addSceneButton.setBounds (bar.removeFromLeft (80));
    bar.removeFromLeft (6);
    stopAllButton.setBounds (bar.removeFromLeft (96));
    bar.removeFromLeft (16);
    quantLabel.setBounds (bar.removeFromLeft (80));
    bar.removeFromLeft (4);
    quantBox.setBounds (bar.removeFromLeft (130));
    backButton.setBounds (bar.removeFromRight (150));
    bar.removeFromRight (8);
    controllerLabel.setBounds (bar);

    viewport.setBounds (r.reduced (4, 4));
}
}
