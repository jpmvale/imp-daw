#include "ui/PianoRoll.h"
#include "model/Patterns.h"
#include "model/MidiEdit.h"
#include "model/Timeline.h"
#include "model/Session.h"
#include "ui/Theme.h"
#include "ui/Strings.h"

namespace imp
{
static bool isBlackKey (int pitch)
{
    const int n = pitch % 12;
    return n == 1 || n == 3 || n == 6 || n == 8 || n == 10;
}

//==============================================================================
NoteGrid::NoteGrid (PianoRoll& r) : roll (r)
{
    setWantsKeyboardFocus (true);
}

te::MidiNote* NoteGrid::noteAt (juce::Point<float> p, bool* nearEnd) const
{
    auto clip = roll.getClip();
    if (clip == nullptr) return nullptr;

    auto& notes = clip->getSequence().getNotes();
    for (int i = notes.size(); --i >= 0;)
    {
        auto n = notes.getUnchecked (i);
        auto x1 = roll.beatToX (n->getStartBeat().inBeats());
        auto x2 = roll.beatToX (n->getEndBeat().inBeats());
        auto y = roll.pitchToY (n->getNoteNumber());
        if (p.x >= x1 && p.x <= x2 && p.y >= y && p.y < y + roll.rowHeight)
        {
            if (nearEnd != nullptr)
                *nearEnd = x2 - p.x < std::min (8.0f, (x2 - x1) / 3.0f);
            return n;
        }
    }
    return nullptr;
}

void NoteGrid::paint (juce::Graphics& g)
{
    auto clip = roll.getClip();
    const float gridH = (float) getHeight() - PianoRoll::velocityHeight;

    g.fillAll (Colours::background);

    // Pitch rows
    for (int p = 0; p < 128; ++p)
    {
        auto y = roll.pitchToY (p);
        if (y > gridH || y + roll.rowHeight < 0) continue;
        if (isBlackKey (p))
        {
            g.setColour (Colours::panel.withAlpha (0.55f));
            g.fillRect (0.0f, y, (float) getWidth(), roll.rowHeight);
        }
        if (p % 12 == 0)
        {
            g.setColour (Colours::gridStrong.withAlpha (0.6f));
            g.drawHorizontalLine ((int) (y + roll.rowHeight), 0.0f, (float) getWidth());
        }
    }

    // Beat lines
    const double first = std::max (0.0, std::floor (roll.xToBeat (0)));
    const double last = roll.xToBeat ((float) getWidth());
    // Bars follow the song's time signature (the clip may start anywhere)
    auto& edit = roll.state.edit();
    double origin = 0.0;
    if (clip != nullptr && clip->getClipSlot() == nullptr)
        origin = clip->getStartBeat().inBeats() - clip->getOffsetInBeats().inBeats();
    auto isBarLine = [&] (double b)
    {
        if (clip == nullptr || clip->getClipSlot() != nullptr)
            return std::fmod (b + 1e-9, 4.0) < 1e-6;
        const double songBeat = origin + b;
        return std::abs (Timeline::getBarStartBeat (edit, Timeline::getBarAt (edit, songBeat)) - songBeat) < 1e-6;
    };
    for (double b = first; b <= last; b += roll.gridBeats)
    {
        const bool bar = isBarLine (b);
        const bool beat = std::fmod (b + 1e-9, 1.0) < 1e-6;
        g.setColour (bar ? Colours::gridStrong : (beat ? Colours::gridWeak.brighter (0.15f) : Colours::gridWeak));
        g.drawVerticalLine ((int) roll.beatToX (b), 0.0f, gridH);
    }

    if (clip == nullptr)
        return;

    // Outside the clip's length
    auto endX = roll.beatToX (roll.clipLengthBeats());
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (std::max (0.0f, endX), 0.0f, (float) getWidth(), gridH));
    g.setColour (Colours::accent.withAlpha (0.6f));
    g.drawVerticalLine ((int) endX, 0.0f, gridH);

    auto colour = clip->getTrack() != nullptr ? clip->getTrack()->getColour() : Colours::accent;

    // Notes
    for (auto n : clip->getSequence().getNotes())
    {
        auto x1 = roll.beatToX (n->getStartBeat().inBeats());
        auto x2 = roll.beatToX (n->getEndBeat().inBeats());
        auto y = roll.pitchToY (n->getNoteNumber());
        if (x2 < 0 || x1 > getWidth() || y > gridH || y + roll.rowHeight < 0) continue;

        juce::Rectangle<float> r (x1, y + 1.0f, std::max (3.0f, x2 - x1 - 1.0f), roll.rowHeight - 2.0f);
        const float velAlpha = 0.45f + 0.55f * (float) n->getVelocity() / 127.0f;
        g.setColour (colour.withAlpha (velAlpha));
        g.fillRoundedRectangle (r, 2.5f);
        g.setColour (n == roll.selectedNote ? Colours::text : colour.darker (0.5f));
        g.drawRoundedRectangle (r, 2.5f, n == roll.selectedNote ? 1.5f : 1.0f);

        if (r.getWidth() > 26 && roll.rowHeight >= 11)
        {
            g.setColour (juce::Colours::black.withAlpha (0.7f));
            g.setFont (juce::FontOptions (10.0f));
            g.drawText (juce::MidiMessage::getMidiNoteName (n->getNoteNumber(), true, true, 4), r.reduced (3, 0), juce::Justification::centredLeft, false);
        }
    }

    // Velocity / controller lane
    auto lane = juce::Rectangle<float> (0.0f, gridH, (float) getWidth(), (float) PianoRoll::velocityHeight);
    g.setColour (Colours::panel);
    g.fillRect (lane);
    g.setColour (Colours::outline);
    g.drawHorizontalLine ((int) gridH, 0.0f, (float) getWidth());
    if (roll.laneType != MidiEdit::velocityLane)
        paintControllerLane (g, *clip, lane, colour);
    else
    for (auto n : clip->getSequence().getNotes())
    {
        auto x = roll.beatToX (n->getStartBeat().inBeats());
        if (x < -4 || x > getWidth()) continue;
        auto h = (lane.getHeight() - 8.0f) * (float) n->getVelocity() / 127.0f;
        g.setColour (n == roll.selectedNote ? Colours::text : colour);
        g.fillRect (x, lane.getBottom() - 4.0f - h, 3.0f, h);
        g.fillEllipse (x - 2.0f, lane.getBottom() - 6.0f - h, 7.0f, 7.0f);
    }
    if (roll.laneType == MidiEdit::velocityLane)
    {
        g.setColour (Colours::textDim);
        g.setFont (juce::FontOptions (10.0f));
        g.drawText ("Velocidade", lane.reduced (4, 2).toNearestInt(), juce::Justification::topLeft);
    }

    // Playhead
    auto ph = roll.beatToX (roll.playheadBeat());
    if (ph >= 0 && ph <= getWidth())
    {
        g.setColour (Colours::playhead.withAlpha (0.8f));
        g.drawVerticalLine ((int) ph, 0.0f, (float) getHeight());
    }
}

void NoteGrid::paintControllerLane (juce::Graphics& g, te::MidiClip& clip, juce::Rectangle<float> lane, juce::Colour colour)
{
    const int type = roll.laneType;
    auto area = lane.reduced (0.0f, 6.0f);
    auto valueToY = [&] (int v) { return area.getBottom() - area.getHeight() * MidiEdit::toNormalised (type, v); };

    // Centre / default line
    g.setColour (Colours::outline);
    g.drawHorizontalLine ((int) valueToY (MidiEdit::getDefaultValue (type)), 0.0f, (float) getWidth());

    // Held values as steps, from the start of the clip to its end
    const double endBeat = roll.clipLengthBeats();
    juce::Path p;
    float x = roll.beatToX (0.0);
    float y = valueToY (MidiEdit::getDefaultValue (type));
    p.startNewSubPath (x, y);
    const auto events = MidiEdit::getEvents (clip, type);
    for (auto e : events)
    {
        const float ex = roll.beatToX (e->getBeatPosition().inBeats());
        p.lineTo (ex, y);
        y = valueToY (e->getControllerValue());
        p.lineTo (ex, y);
    }
    p.lineTo (roll.beatToX (endBeat), y);

    juce::Path fill (p);
    const float base = valueToY (MidiEdit::getDefaultValue (type));
    fill.lineTo (roll.beatToX (endBeat), base);
    fill.lineTo (roll.beatToX (0.0), base);
    fill.closeSubPath();
    g.setColour (colour.withAlpha (0.25f));
    g.fillPath (fill);
    g.setColour (colour.brighter (0.3f));
    g.strokePath (p, juce::PathStrokeType (1.5f));

    if (events.size() < 64)   // dots only when there are few of them
        for (auto e : events)
            g.fillEllipse (roll.beatToX (e->getBeatPosition().inBeats()) - 2.5f, valueToY (e->getControllerValue()) - 2.5f, 5.0f, 5.0f);

    juce::String label;
    for (auto& l : MidiEdit::getLanes())
        if (l.type == type) label = l.name;
    if (hoverValue >= 0)
        label << "  " << MidiEdit::describeValue (type, hoverValue);
    else if (events.isEmpty())
        label << juce::String::fromUTF8 ("  (desenhe com o mouse; botão direito apaga)");
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (10.0f));
    g.drawText (label, lane.reduced (4, 2).toNearestInt(), juce::Justification::topLeft);
}

void NoteGrid::mouseExit (const juce::MouseEvent&)
{
    if (hoverValue >= 0) { hoverValue = -1; repaint(); }
}

void NoteGrid::preview (int pitch, int velocity)
{
    roll.previewNote (pitch, velocity, true);
    juce::Component::SafePointer<NoteGrid> safe (this);
    juce::Timer::callAfterDelay (180, [safe, pitch]
    {
        if (safe != nullptr) safe->roll.previewNote (pitch, 0, false);
    });
}

void NoteGrid::mouseMove (const juce::MouseEvent& e)
{
    const float laneTop = (float) getHeight() - PianoRoll::velocityHeight;
    if (roll.laneType != MidiEdit::velocityLane && e.position.y >= laneTop)
    {
        hoverValue = MidiEdit::fromNormalised (roll.laneType, 1.0f - (e.position.y - laneTop - 6.0f) / (PianoRoll::velocityHeight - 12.0f));
        setMouseCursor (juce::MouseCursor::CrosshairCursor);
        repaint();
        return;
    }
    if (hoverValue >= 0) { hoverValue = -1; repaint(); }

    bool nearEnd = false;
    auto n = noteAt (e.position, &nearEnd);
    setMouseCursor (n != nullptr ? (nearEnd ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::DraggingHandCursor)
                                 : juce::MouseCursor::NormalCursor);
}

void NoteGrid::mouseDown (const juce::MouseEvent& e)
{
    auto clip = roll.getClip();
    if (clip == nullptr) return;

    grabKeyboardFocus();
    const float gridH = (float) getHeight() - PianoRoll::velocityHeight;
    roll.undo()->beginNewTransaction();
    mode = Mode::none;

    if (e.position.y >= gridH)
    {
        if (roll.laneType == MidiEdit::velocityLane)
        {
            mode = Mode::velocity;
        }
        else
        {
            mode = (e.mods.isPopupMenu() || e.mods.isCommandDown()) ? Mode::eraseController : Mode::controller;
            lastCtrlBeat = std::max (0.0, roll.xToBeat (e.position.x));
            if (mode == Mode::controller && ! e.mods.isAltDown())
                lastCtrlBeat = std::max (0.0, std::round (lastCtrlBeat / roll.gridBeats) * roll.gridBeats);
            lastCtrlValue = MidiEdit::fromNormalised (roll.laneType, 1.0f - (e.position.y - gridH - 6.0f) / (PianoRoll::velocityHeight - 12.0f));
        }
        mouseDrag (e);
        return;
    }

    bool nearEnd = false;
    auto n = noteAt (e.position, &nearEnd);

    if (n != nullptr && (e.mods.isPopupMenu() || e.mods.isCommandDown()))
    {
        if (roll.selectedNote == n) roll.selectedNote = nullptr;
        clip->getSequence().removeNote (*n, roll.undo());
        dragNote = nullptr;
        repaint();
        return;
    }

    if (n == nullptr)
    {
        if (e.mods.isPopupMenu()) return;
        const double beat = std::max (0.0, roll.snap (roll.xToBeat (e.position.x)));
        const int pitch = roll.yToPitch (e.position.y);
        n = clip->getSequence().addNote (pitch, te::BeatPosition::fromBeats (beat), te::BeatDuration::fromBeats (roll.lastNoteLength),
                                         100, 0, roll.undo());
        nearEnd = false;
    }

    roll.selectedNote = n;
    dragNote = n;
    mode = nearEnd ? Mode::resize : Mode::move;
    dragStartBeat = n->getStartBeat().inBeats();
    dragStartLen = n->getLengthBeats().inBeats();
    dragStartPitch = n->getNoteNumber();
    dragStartVel = n->getVelocity();
    preview (n->getNoteNumber(), n->getVelocity());
    repaint();
}

void NoteGrid::mouseDrag (const juce::MouseEvent& e)
{
    auto clip = roll.getClip();
    if (clip == nullptr) return;

    if (mode == Mode::controller || mode == Mode::eraseController)
    {
        const float laneTop = (float) getHeight() - PianoRoll::velocityHeight;
        const double beat = std::max (0.0, roll.xToBeat (e.position.x));
        const int value = MidiEdit::fromNormalised (roll.laneType, 1.0f - (e.position.y - laneTop - 6.0f) / (PianoRoll::velocityHeight - 12.0f));
        if (mode == Mode::eraseController)
        {
            const double slop = 4.0 / roll.pixelsPerBeat;
            MidiEdit::erase (*clip, roll.laneType, std::min (lastCtrlBeat, beat) - slop, std::max (lastCtrlBeat, beat) + slop, roll.undo());
        }
        else
        {
            MidiEdit::drawLine (*clip, roll.laneType, lastCtrlBeat, lastCtrlValue, beat, value, 1.0 / 16.0, roll.undo());
            lastCtrlValue = value;
        }
        lastCtrlBeat = beat;
        hoverValue = value;
        repaint();
        return;
    }

    if (mode == Mode::velocity)
    {
        const float gridH = (float) getHeight() - PianoRoll::velocityHeight;
        // Nearest note start under the mouse
        te::MidiNote* best = nullptr;
        float bestDist = 8.0f;
        for (auto n : clip->getSequence().getNotes())
        {
            auto d = std::abs (roll.beatToX (n->getStartBeat().inBeats()) - e.position.x);
            if (d < bestDist) { bestDist = d; best = n; }
        }
        if (best != nullptr)
        {
            auto v = juce::jlimit (1, 127, (int) std::round (127.0f * (1.0f - (e.position.y - gridH - 4.0f) / (PianoRoll::velocityHeight - 8.0f))));
            best->setVelocity (v, roll.undo());
            roll.selectedNote = best;
            repaint();
        }
        return;
    }

    if (dragNote == nullptr) return;
    const double delta = e.getDistanceFromDragStartX() / roll.pixelsPerBeat;
    const bool fine = e.mods.isAltDown();

    if (mode == Mode::move)
    {
        double start = dragStartBeat + delta;
        start = fine ? start : std::round (start / roll.gridBeats) * roll.gridBeats;
        start = std::max (0.0, start);
        const int pitch = juce::jlimit (0, 127, dragStartPitch + (int) std::round (-e.getDistanceFromDragStartY() / roll.rowHeight));

        if (pitch != dragNote->getNoteNumber())
        {
            dragNote->setNoteNumber (pitch, roll.undo());
            preview (pitch, dragNote->getVelocity());
        }
        dragNote->setStartAndLength (te::BeatPosition::fromBeats (start), dragNote->getLengthBeats(), roll.undo());
    }
    else if (mode == Mode::resize)
    {
        double end = dragStartBeat + dragStartLen + delta;
        end = fine ? end : std::round (end / roll.gridBeats) * roll.gridBeats;
        const double len = std::max (fine ? 0.01 : roll.gridBeats, end - dragStartBeat);
        dragNote->setStartAndLength (dragNote->getStartBeat(), te::BeatDuration::fromBeats (len), roll.undo());
        roll.lastNoteLength = len;
    }
    repaint();
}

void NoteGrid::mouseUp (const juce::MouseEvent&)
{
    if (dragNote != nullptr && mode == Mode::move)
        roll.lastNoteLength = dragNote->getLengthBeats().inBeats();
    mode = Mode::none;
    dragNote = nullptr;
}

void NoteGrid::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (auto clip = roll.getClip())
        if (auto n = noteAt (e.position))
        {
            roll.undo()->beginNewTransaction();
            if (roll.selectedNote == n) roll.selectedNote = nullptr;
            clip->getSequence().removeNote (*n, roll.undo());
            repaint();
        }
}

bool NoteGrid::keyPressed (const juce::KeyPress& k)
{
    auto clip = roll.getClip();
    auto n = roll.selectedNote;
    if (clip == nullptr || n == nullptr || ! clip->getSequence().getNotes().contains (n))
        return false;

    roll.undo()->beginNewTransaction();
    if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey)
    {
        clip->getSequence().removeNote (*n, roll.undo());
        roll.selectedNote = nullptr;
    }
    else if (k == juce::KeyPress::upKey)   n->setNoteNumber (std::min (127, n->getNoteNumber() + (k.getModifiers().isShiftDown() ? 12 : 1)), roll.undo());
    else if (k == juce::KeyPress::downKey) n->setNoteNumber (std::max (0, n->getNoteNumber() - (k.getModifiers().isShiftDown() ? 12 : 1)), roll.undo());
    else if (k == juce::KeyPress::leftKey)  n->setStartAndLength (te::BeatPosition::fromBeats (std::max (0.0, n->getStartBeat().inBeats() - roll.gridBeats)), n->getLengthBeats(), roll.undo());
    else if (k == juce::KeyPress::rightKey) n->setStartAndLength (te::BeatPosition::fromBeats (n->getStartBeat().inBeats() + roll.gridBeats), n->getLengthBeats(), roll.undo());
    else return false;

    repaint();
    return true;
}

//==============================================================================
void PianoKeys::paint (juce::Graphics& g)
{
    g.fillAll (Colours::panel);
    const float gridH = (float) getHeight() - PianoRoll::velocityHeight;
    g.saveState();
    g.reduceClipRegion (0, 0, getWidth(), (int) gridH);

    for (int p = 0; p < 128; ++p)
    {
        auto y = roll.pitchToY (p);
        if (y > gridH || y + roll.rowHeight < 0) continue;
        auto r = juce::Rectangle<float> (0.0f, y, (float) getWidth(), roll.rowHeight);
        g.setColour (p == down ? Colours::accent : (isBlackKey (p) ? juce::Colour (0xff22252b) : juce::Colour (0xffd9dce3)));
        g.fillRect (isBlackKey (p) ? r.withTrimmedRight ((float) getWidth() * 0.35f) : r);
        g.setColour (Colours::outline);
        g.drawHorizontalLine ((int) (y + roll.rowHeight), 0.0f, (float) getWidth());
        if (p % 12 == 0)
        {
            g.setColour (Colours::background);
            g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
            g.drawText ("C" + juce::String (p / 12 - 1), r.reduced (3, 0), juce::Justification::centredRight);
        }
    }
    g.restoreState();
    g.setColour (Colours::panel);
    g.fillRect (0.0f, gridH, (float) getWidth(), (float) PianoRoll::velocityHeight);
}

void PianoKeys::mouseDown (const juce::MouseEvent& e)
{
    if (e.y >= getHeight() - PianoRoll::velocityHeight) return;
    down = roll.yToPitch ((float) e.y);
    roll.previewNote (down, 100, true);
    repaint();
}

void PianoKeys::mouseUp (const juce::MouseEvent&)
{
    if (down >= 0) roll.previewNote (down, 0, false);
    down = -1;
    repaint();
}

//==============================================================================
PianoRoll::PianoRoll (AppState& s) : state (s)
{
    addAndMakeVisible (grid);
    addAndMakeVisible (keys);
    addAndMakeVisible (hScroll);
    addAndMakeVisible (vScroll);
    hScroll.addListener (this);
    vScroll.addListener (this);
    hScroll.setAutoHide (false);
    vScroll.setAutoHide (false);

    gridBox.addItem ("Grade 1/4", 1);
    gridBox.addItem ("Grade 1/8", 2);
    gridBox.addItem ("Grade 1/16", 3);
    gridBox.addItem ("Grade 1/32", 4);
    gridBox.addItem ("Grade 1/8 tercina", 5);
    gridBox.addItem ("Grade 1/16 tercina", 6);
    gridBox.setSelectedId (3, juce::dontSendNotification);
    gridBox.onChange = [this]
    {
        const double values[] = { 1.0, 0.5, 0.25, 0.125, 1.0 / 3.0, 1.0 / 6.0 };
        gridBeats = values[gridBox.getSelectedId() - 1];
        lastNoteLength = gridBeats;
        repaint();
        grid.repaint();
    };
    addAndMakeVisible (gridBox);

    quantiseButton.setTooltip ("Alinha as notas à grade, com força e swing"_u);
    quantiseButton.onClick = [this] { showQuantiseMenu(); };

    for (size_t i = 0; i < MidiEdit::getLanes().size(); ++i)
        laneBox.addItem (MidiEdit::getLanes()[i].name, (int) i + 1);
    laneBox.setSelectedId (1, juce::dontSendNotification);
    laneBox.setTooltip ("O que a faixa de baixo do piano roll edita: velocidade das notas, pitch bend ou um controle MIDI (CC)"_u);
    laneBox.onChange = [this]
    {
        laneType = MidiEdit::getLanes()[(size_t) juce::jmax (0, laneBox.getSelectedId() - 1)].type;
        grid.repaint();
    };
    addAndMakeVisible (laneBox);
    addAndMakeVisible (quantiseButton);

    lengthButton.onClick = [this] { showLengthMenu(); };
    addAndMakeVisible (lengthButton);
    chordsButton.setTooltip (juce::String::fromUTF8 ("Progressões de acordes prontas: escolha o estilo e o tom (substitui as notas do clipe)"));
    chordsButton.onClick = [this] { showChordsMenu(); };
    addAndMakeVisible (chordsButton);

    clipLabel.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    addAndMakeVisible (clipLabel);

    emptyLabel.setText ("Clique duas vezes numa faixa de instrumento para criar um clipe MIDI, ou dois cliques num clipe para editá-lo aqui."_u, juce::dontSendNotification);
    emptyLabel.setJustificationType (juce::Justification::centred);
    emptyLabel.setColour (juce::Label::textColourId, Colours::textDim);
    addChildComponent (emptyLabel);

    watcher.onChange = [this]
    {
        if (clip != nullptr && clip->getTrack() == nullptr) setClip (nullptr);
        if (selectedNote != nullptr && (clip == nullptr || ! clip->getSequence().getNotes().contains (selectedNote)))
            selectedNote = nullptr;
        grid.repaint();
        clipLabel.setText (clip != nullptr ? clip->getName() : juce::String(), juce::dontSendNotification);
    };

    scrollY = (127 - 76) * rowHeight;
    state.addChangeListener (this);
    setClip (nullptr);
    startTimerHz (30);
}

PianoRoll::~PianoRoll()
{
    state.removeChangeListener (this);
}

te::MidiClip* PianoRoll::getClip() const
{
    return clip != nullptr && clip->getTrack() != nullptr ? clip.get() : nullptr;
}

void PianoRoll::setClip (te::MidiClip* c)
{
    if (c == clip.get() && c != nullptr) return;

    clip = c;
    selectedNote = nullptr;
    const bool has = c != nullptr;
    emptyLabel.setVisible (! has);
    grid.setVisible (has);
    keys.setVisible (has);
    quantiseButton.setEnabled (has);
    laneBox.setEnabled (has);
    lengthButton.setEnabled (has);
    chordsButton.setEnabled (has);
    clipLabel.setText (has ? c->getName() : juce::String(), juce::dontSendNotification);

    if (has)
    {
        watcher.watch (c->state);
        scrollBeats = 0.0;

        // Centre the view on the notes
        auto& notes = c->getSequence().getNotes();
        if (! notes.isEmpty())
        {
            int lo = 127, hi = 0;
            for (auto n : notes) { lo = std::min (lo, n->getNoteNumber()); hi = std::max (hi, n->getNoteNumber()); }
            const float gridH = (float) grid.getHeight() - velocityHeight;
            scrollY = std::max (0.0f, (127 - (lo + hi) / 2) * rowHeight - gridH / 2.0f);
        }

        // Fit the clip width
        if (grid.getWidth() > 0)
            pixelsPerBeat = juce::jlimit (20.0, 300.0, (grid.getWidth() - 20) / std::max (4.0, clipLengthBeats()));
    }
    else
    {
        watcher.watch ({});
    }

    updateScrollBars();
    repaint();
}

double PianoRoll::clipLengthBeats() const
{
    if (auto c = getClip())
        return c->getLengthInBeats().inBeats() + c->getOffsetInBeats().inBeats();
    return 16.0;
}

double PianoRoll::playheadBeat() const
{
    auto c = getClip();
    if (c == nullptr) return -1.0;
    if (c->getClipSlot() != nullptr)
        return Session::getContentBeat (*c).value_or (-1.0);
    auto pos = state.edit().tempoSequence.toBeats (state.project.getTransport().getPosition()).inBeats();
    return pos - (c->getStartBeat().inBeats() - c->getOffsetInBeats().inBeats());
}

void PianoRoll::previewNote (int pitch, int velocity, bool on)
{
    auto c = getClip();
    if (c == nullptr) return;

    // Make sure the clip's track is the one listening to the keyboard
    if (auto t = dynamic_cast<te::AudioTrack*> (c->getTrack()))
        if (state.project.getMidiTargetTrack() != t)
            state.project.routeMidiInputsTo (t);

    if (auto dev = state.project.getOnScreenKeyboardDevice())
    {
        if (on) dev->keyboardState.noteOn (1, pitch, (float) velocity / 127.0f);
        else    dev->keyboardState.noteOff (1, pitch, 0.0f);
    }
}

void PianoRoll::showQuantiseMenu()
{
    if (getClip() == nullptr) return;
    auto apply = [this] (double strength, double swing)
    {
        if (auto c = getClip())
        {
            undo()->beginNewTransaction();
            MidiEdit::QuantiseOptions o;
            o.gridBeats = gridBeats;
            o.strength = strength;
            o.swing = swing;
            MidiEdit::quantise (*c, o, undo());
            grid.repaint();
        }
    };

    juce::PopupMenu m;
    m.addSectionHeader ("Na grade atual (" + gridBox.getText().fromFirstOccurrenceOf ("Grade ", false, false) + ")");
    m.addItem ("Quantizar 100%", [apply] { apply (1.0, 0.5); });
    m.addItem ("Quantizar 50% (mantém um pouco do jeito tocado)"_u, [apply] { apply (0.5, 0.5); });
    juce::PopupMenu swing;
    for (int pct : { 54, 58, 62, 66, 71 })
        swing.addItem (juce::String (pct) + "%" + (pct == 66 ? juce::String::fromUTF8 (" (tercina)") : juce::String())
                         + (pct == 54 ? " (leve)" : ""),
                       [apply, pct] { apply (1.0, pct / 100.0); });
    m.addSubMenu ("Com swing", swing);
    m.addSeparator();
    m.addItem (juce::String::fromUTF8 ("Swing empurra cada segunda nota da grade para trás, como no MPC"), false, false, nullptr);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (quantiseButton));
}

void PianoRoll::showLengthMenu()
{
    juce::PopupMenu m;
    for (int bars : { 1, 2, 4, 8, 16 })
        m.addItem (juce::String (bars) + (bars == 1 ? " compasso" : " compassos"), [this, bars]
        {
            if (auto c = getClip())
            {
                undo()->beginNewTransaction();
                c->setLength (state.edit().tempoSequence.toTime (c->getStartBeat() + te::BeatDuration::fromBeats (bars * 4.0))
                              - c->getPosition().getStart(), true);
                grid.repaint();
            }
        });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (lengthButton));
}

void PianoRoll::changeListenerCallback (juce::ChangeBroadcaster*)
{
    setClip (dynamic_cast<te::MidiClip*> (state.getSelectedClip()));
}

void PianoRoll::timerCallback()
{
    if (getClip() != nullptr && state.project.getTransport().isPlaying())
        grid.repaint();
}

void PianoRoll::updateScrollBars()
{
    const float gridH = (float) grid.getHeight() - velocityHeight;
    const double total = std::max (clipLengthBeats() + 8.0, 32.0);
    hScroll.setRangeLimits (0.0, total, juce::dontSendNotification);
    hScroll.setCurrentRange (scrollBeats, grid.getWidth() / pixelsPerBeat, juce::dontSendNotification);
    vScroll.setRangeLimits (0.0, 128.0 * rowHeight, juce::dontSendNotification);
    vScroll.setCurrentRange (scrollY, std::max (1.0f, gridH), juce::dontSendNotification);
}

void PianoRoll::scrollBarMoved (juce::ScrollBar* bar, double start)
{
    if (bar == &hScroll) scrollBeats = start;
    else                 scrollY = (float) start;
    grid.repaint();
    keys.repaint();
}

void PianoRoll::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (e.mods.isCommandDown() || e.mods.isCtrlDown())
    {
        auto x = e.getEventRelativeTo (&grid).position.x;
        auto anchor = xToBeat (x);
        pixelsPerBeat = juce::jlimit (15.0, 600.0, pixelsPerBeat * (w.deltaY > 0 ? 1.15 : 1.0 / 1.15));
        scrollBeats = std::max (0.0, anchor - x / pixelsPerBeat);
    }
    else if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY))
    {
        auto d = std::abs (w.deltaX) > 0.0f ? w.deltaX : w.deltaY;
        scrollBeats = std::max (0.0, scrollBeats - d * 300.0 / pixelsPerBeat);
    }
    else
    {
        const float gridH = (float) grid.getHeight() - velocityHeight;
        scrollY = juce::jlimit (0.0f, std::max (0.0f, 128.0f * rowHeight - gridH), scrollY - w.deltaY * 250.0f);
    }
    updateScrollBars();
    grid.repaint();
    keys.repaint();
}

void PianoRoll::paint (juce::Graphics& g)
{
    g.fillAll (Colours::panel);
}

void PianoRoll::resized()
{
    auto r = getLocalBounds();
    auto bar = r.removeFromTop (32).reduced (6, 4);
    clipLabel.setBounds (bar.removeFromLeft (180));
    gridBox.setBounds (bar.removeFromLeft (150));
    bar.removeFromLeft (6);
    quantiseButton.setBounds (bar.removeFromLeft (90));
    bar.removeFromLeft (6);
    lengthButton.setBounds (bar.removeFromLeft (130));
    bar.removeFromLeft (6);
    chordsButton.setBounds (bar.removeFromLeft (90));
    bar.removeFromLeft (12);
    laneBox.setBounds (bar.removeFromLeft (190));

    emptyLabel.setBounds (r);
    hScroll.setBounds (r.removeFromBottom (12).withTrimmedLeft (keysWidth).withTrimmedRight (12));
    vScroll.setBounds (r.removeFromRight (12));
    keys.setBounds (r.removeFromLeft (keysWidth));
    grid.setBounds (r);
    updateScrollBars();
}

void PianoRoll::showChordsMenu()
{
    if (clip == nullptr) return;
    juce::PopupMenu m;
    auto& progs = Patterns::getProgressions();
    auto keys = Patterns::getKeyNames();

    for (int p = 0; p < (int) progs.size(); ++p)
    {
        juce::PopupMenu keyMenu;
        for (int k = 0; k < 12; ++k)
            keyMenu.addItem (progs[(size_t) p].minor ? keys[k] + "m" : keys[k], [this, p, k, c = clip]
            {
                state.edit().getUndoManager().beginNewTransaction();
                Patterns::writeProgression (*c, p, k);
                repaint();
            });
        m.addSubMenu (progs[(size_t) p].name, keyMenu);
    }
    m.addSeparator();
    m.addItem (juce::String::fromUTF8 ("Dica: o efeito MIDI \"Acordes\" transforma cada nota tocada num acorde"), false, false, nullptr);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (chordsButton));
}
}
