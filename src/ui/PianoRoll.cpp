#include "ui/PianoRoll.h"
#include "model/Patterns.h"
#include "model/MidiTools.h"
#include "model/ClipEnvelopes.h"
#include "ui/GrooveMenu.h"
#include "model/MidiEdit.h"
#include "model/Timeline.h"
#include "model/Session.h"
#include "model/PitchDetect.h"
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

    // Pitch rows: black keys shaded, or with a scale: notes off it darker and the root tinted
    const auto sc = roll.scale;
    for (size_t i = 0; i < roll.rows.size(); ++i)
    {
        const int p = roll.rows[i];
        const float y = (float) i * roll.rowHeight - roll.scrollY;
        if (y > gridH || y + roll.rowHeight < 0) continue;
        if (sc.isOn())
        {
            if (! Scales::contains (sc, p))
            {
                g.setColour (juce::Colours::black.withAlpha (0.32f));
                g.fillRect (0.0f, y, (float) getWidth(), roll.rowHeight);
            }
            else if (Scales::isRoot (sc, p))
            {
                g.setColour (Colours::accent.withAlpha (0.10f));
                g.fillRect (0.0f, y, (float) getWidth(), roll.rowHeight);
            }
        }
        else if (isBlackKey (p))
        {
            g.setColour (Colours::panel.withAlpha (0.55f));
            g.fillRect (0.0f, y, (float) getWidth(), roll.rowHeight);
        }
        if (sc.isOn() ? Scales::isRoot (sc, p) : p % 12 == 0)
        {
            g.setColour (Colours::gridStrong.withAlpha (0.6f));
            g.drawHorizontalLine ((int) (y + roll.rowHeight), 0.0f, (float) getWidth());
        }
        else if (roll.foldToScale)
        {
            g.setColour (Colours::gridWeak);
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

    // Notes of other tracks, faint, behind
    if (roll.ghosts != PianoRoll::Ghosts::off)
        paintGhostNotes (g, *clip, gridH);

    // Notes
    const bool showExpression = clip->getMPEMode();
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
        const bool offScale = sc.isOn() && ! Scales::contains (sc, n->getNoteNumber());
        const bool sel = roll.isSelected (n);
        if (sel)
        {
            g.setColour (juce::Colours::white.withAlpha (0.22f));
            g.fillRoundedRectangle (r, 2.5f);
        }
        g.setColour (sel ? Colours::text : (offScale ? juce::Colour (0xffff5a5a) : colour.darker (0.5f)));
        g.drawRoundedRectangle (r, 2.5f, sel || offScale ? 1.5f : 1.0f);

        // MPE: the note's pitch curve over it (a semitone per row)
        if (showExpression && NoteExpression::hasExpression (*n, NoteExpression::Type::pitch))
        {
            const double start = n->getStartBeat().inBeats(), len = n->getLengthBeats().inBeats();
            const float cy = y + roll.rowHeight * 0.5f;
            juce::Path curve;
            const int segs = std::max (2, (int) ((x2 - x1) / 3.0f));
            for (int k = 0; k <= segs; ++k)
            {
                const double b = len * k / segs;
                const float px = roll.beatToX (start + b);
                const float py = cy - NoteExpression::getValueAt (*n, NoteExpression::Type::pitch, b) * roll.rowHeight;
                if (k == 0) curve.startNewSubPath (px, py); else curve.lineTo (px, py);
            }
            g.setColour (juce::Colours::white.withAlpha (0.85f));
            g.strokePath (curve, juce::PathStrokeType (1.5f));
        }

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
    if (PianoRoll::isEnvelopeLane (roll.laneType))
        paintEnvelopeLane (g, *clip, lane, colour);
    else if (PianoRoll::isExpressionLane (roll.laneType))
        paintExpressionLane (g, *clip, lane, colour);
    else if (roll.laneType != MidiEdit::velocityLane)
        paintControllerLane (g, *clip, lane, colour);
    else
    for (auto n : clip->getSequence().getNotes())
    {
        auto x = roll.beatToX (n->getStartBeat().inBeats());
        if (x < -4 || x > getWidth()) continue;
        auto h = (lane.getHeight() - 8.0f) * (float) n->getVelocity() / 127.0f;
        g.setColour (roll.isSelected (n) ? Colours::text : colour);
        g.fillRect (x, lane.getBottom() - 4.0f - h, 3.0f, h);
        g.fillEllipse (x - 2.0f, lane.getBottom() - 6.0f - h, 7.0f, 7.0f);
    }
    if (roll.laneType == MidiEdit::velocityLane)
    {
        g.setColour (Colours::textDim);
        g.setFont (juce::FontOptions (10.0f));
        g.drawText ("Velocidade", lane.reduced (4, 2).toNearestInt(), juce::Justification::topLeft);
    }

    if (lassoActive)
    {
        auto r = juce::Rectangle<float> (lassoStart, lassoEnd);
        g.setColour (Colours::accent.withAlpha (0.12f));
        g.fillRect (r);
        g.setColour (Colours::accent.withAlpha (0.8f));
        g.drawRect (r, 1.0f);
    }

    // Playhead
    auto ph = roll.beatToX (roll.playheadBeat());
    if (ph >= 0 && ph <= getWidth())
    {
        g.setColour (Colours::playhead.withAlpha (0.8f));
        g.drawVerticalLine ((int) ph, 0.0f, (float) getHeight());
    }
}

float NoteGrid::laneYToEnvelope (float y) const
{
    const float laneTop = (float) getHeight() - PianoRoll::velocityHeight;
    return juce::jlimit (0.0f, 1.0f, 1.0f - (y - laneTop - 6.0f) / (PianoRoll::velocityHeight - 12.0f));
}

void NoteGrid::paintEnvelopeLane (juce::Graphics& g, te::MidiClip& clip, juce::Rectangle<float> lane, juce::Colour)
{
    auto param = roll.getEnvelopeParam();
    if (param == nullptr)
        return;
    auto area = lane.reduced (0.0f, 6.0f);
    auto valueToY = [&] (float v) { return area.getBottom() - area.getHeight() * v; };
    const double endBeat = roll.clipLengthBeats();
    const bool has = ClipEnvelopes::has (clip, *param);
    const auto colour = has ? Colours::modulation : Colours::textDim;

    // The value over the clip (the parameter's own value, flat, until something is drawn)
    juce::Path p;
    const float x0 = std::max (0.0f, roll.beatToX (0.0)), x1 = std::min ((float) getWidth(), roll.beatToX (endBeat));
    bool started = false;
    for (float x = x0; x <= x1; x += 3.0f)
    {
        const float y = valueToY (ClipEnvelopes::getValueAt (clip, *param, roll.xToBeat (x)));
        if (! started) { p.startNewSubPath (x, y); started = true; } else p.lineTo (x, y);
    }
    juce::Path fill (p);
    fill.lineTo (x1, area.getBottom());
    fill.lineTo (x0, area.getBottom());
    fill.closeSubPath();
    g.setColour (colour.withAlpha (0.18f));
    g.fillPath (fill);
    g.setColour (colour);
    g.strokePath (p, juce::PathStrokeType (1.5f));

    const auto points = ClipEnvelopes::getPoints (clip, *param);
    if (points.size() < 64)
        for (auto& pt : points)
            g.fillEllipse (roll.beatToX (pt.first) - 2.5f, valueToY (pt.second) - 2.5f, 5.0f, 5.0f);

    juce::String label = ("Envelope: "_u) + ClipEnvelopes::getName (*param);
    if (hoverValue >= 0)
        label << "  " << param->valueToString (param->valueRange.convertFrom0to1 (hoverValue / 1000.0f));
    else if (! has)
        label << juce::String::fromUTF8 ("  (desenhe com o mouse; botão direito apaga)");
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (10.0f));
    g.drawText (label, lane.reduced (4, 2).toNearestInt(), juce::Justification::topLeft);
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

void NoteGrid::paintGhostNotes (juce::Graphics& g, te::MidiClip& clip, float gridH)
{
    juce::Array<te::EditItemID> only;
    if (roll.ghosts == PianoRoll::Ghosts::chosen)
    {
        only = roll.ghostTracks;
        if (only.isEmpty()) return;
    }
    for (auto& gn : MidiEdit::getGhostNotes (clip, only, roll.clipLengthBeats()))
    {
        const float x1 = roll.beatToX (gn.start), x2 = roll.beatToX (gn.start + gn.length);
        const float y = roll.pitchToY (gn.pitch);
        if (x2 < 0 || x1 > getWidth() || y > gridH || y + roll.rowHeight < 0) continue;
        juce::Rectangle<float> r (x1, y + 2.0f, std::max (3.0f, x2 - x1 - 1.0f), roll.rowHeight - 4.0f);
        g.setColour (gn.colour.withAlpha (0.16f));
        g.fillRoundedRectangle (r, 2.0f);
        g.setColour (gn.colour.withAlpha (0.55f));
        g.drawRoundedRectangle (r, 2.0f, 1.0f);
    }
}

float NoteGrid::expressionToLaneY (float v) const
{
    const float laneTop = (float) getHeight() - PianoRoll::velocityHeight + 6.0f;
    const float h = PianoRoll::velocityHeight - 12.0f;
    const auto type = PianoRoll::expressionType (roll.laneType);
    const float norm = type == NoteExpression::Type::pitch
                         ? 0.5f + 0.5f * juce::jlimit (-1.0f, 1.0f, v / PianoRoll::pitchLaneRange)
                         : juce::jlimit (0.0f, 1.0f, v);
    return laneTop + h * (1.0f - norm);
}

float NoteGrid::laneYToExpression (float y) const
{
    const float laneTop = (float) getHeight() - PianoRoll::velocityHeight + 6.0f;
    const float h = PianoRoll::velocityHeight - 12.0f;
    const float norm = juce::jlimit (0.0f, 1.0f, 1.0f - (y - laneTop) / h);
    if (PianoRoll::expressionType (roll.laneType) == NoteExpression::Type::pitch)
        return (norm - 0.5f) * 2.0f * PianoRoll::pitchLaneRange;
    return norm;
}

te::MidiNote* NoteGrid::expressionNoteAt (te::MidiClip& clip, double beat) const
{
    auto contains = [beat] (te::MidiNote* n)
    {
        return beat >= n->getStartBeat().inBeats() - 1.0e-6 && beat <= n->getEndBeat().inBeats() + 1.0e-6;
    };
    auto& notes = clip.getSequence().getNotes();
    if (roll.selectedNote != nullptr && notes.contains (roll.selectedNote) && contains (roll.selectedNote))
        return roll.selectedNote;
    te::MidiNote* best = nullptr;
    for (auto n : notes)
        if (contains (n) && (best == nullptr || n->getNoteNumber() > best->getNoteNumber()))
            best = n;   // the top note of a chord
    return best;
}

void NoteGrid::paintExpressionLane (juce::Graphics& g, te::MidiClip& clip, juce::Rectangle<float> lane, juce::Colour colour)
{
    const auto type = PianoRoll::expressionType (roll.laneType);
    g.setColour (Colours::outline);
    g.drawHorizontalLine ((int) expressionToLaneY (NoteExpression::getDefault (type)), 0.0f, (float) getWidth());
    if (type == NoteExpression::Type::pitch)
    {
        // Octave lines
        g.setColour (Colours::outline.withAlpha (0.5f));
        g.drawHorizontalLine ((int) expressionToLaneY (12.0f), 0.0f, (float) getWidth());
        g.drawHorizontalLine ((int) expressionToLaneY (-12.0f), 0.0f, (float) getWidth());
    }

    for (auto n : clip.getSequence().getNotes())
    {
        const double start = n->getStartBeat().inBeats(), len = n->getLengthBeats().inBeats();
        const float x1 = roll.beatToX (start), x2 = roll.beatToX (start + len);
        if (x2 < 0 || x1 > getWidth()) continue;
        const bool selected = n == roll.selectedNote;
        juce::Path curve;
        const int segs = std::max (2, (int) ((x2 - x1) / 2.0f));
        for (int k = 0; k <= segs; ++k)
        {
            const double b = len * k / segs;
            const float px = roll.beatToX (start + b), py = expressionToLaneY (NoteExpression::getValueAt (*n, type, b));
            if (k == 0) curve.startNewSubPath (px, py); else curve.lineTo (px, py);
        }
        g.setColour (selected ? Colours::text : colour.withAlpha (0.8f));
        g.strokePath (curve, juce::PathStrokeType (selected ? 2.0f : 1.2f));
        g.setColour (colour.withAlpha (0.35f));
        g.drawVerticalLine ((int) x1, lane.getY() + 4.0f, lane.getBottom() - 4.0f);
    }

    juce::String label = NoteExpression::getName (type);
    if (hoverValue >= 0)
        label << "  " << (type == NoteExpression::Type::pitch
                            ? juce::String (laneYToExpression ((float) hoverValue), 1) + " semitons"
                            : juce::String (juce::roundToInt (laneYToExpression ((float) hoverValue) * 100.0f)) + "%");
    else if (! clip.getMPEMode())
        label << juce::String::fromUTF8 ("  (desenhe sobre uma nota: o MPE do clipe liga sozinho)");
    else
        label << juce::String::fromUTF8 ("  (desenhe sobre a nota escolhida; botão direito apaga)");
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
    if (PianoRoll::isEnvelopeLane (roll.laneType) && e.position.y >= laneTop)
    {
        hoverValue = juce::roundToInt (laneYToEnvelope (e.position.y) * 1000.0f);
        setMouseCursor (juce::MouseCursor::CrosshairCursor);
        repaint();
        return;
    }
    if (PianoRoll::isExpressionLane (roll.laneType) && e.position.y >= laneTop)
    {
        hoverValue = (int) e.position.y;
        setMouseCursor (juce::MouseCursor::CrosshairCursor);
        repaint();
        return;
    }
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

    if (e.position.y >= gridH && PianoRoll::isEnvelopeLane (roll.laneType))
    {
        if (roll.getEnvelopeParam() == nullptr)
            return;
        mode = (e.mods.isPopupMenu() || e.mods.isCommandDown()) ? Mode::eraseEnvelope : Mode::envelope;
        lastCtrlBeat = std::max (0.0, roll.xToBeat (e.position.x));
        if (mode == Mode::envelope && ! e.mods.isAltDown())
            lastCtrlBeat = std::max (0.0, std::round (lastCtrlBeat / roll.gridBeats) * roll.gridBeats);
        lastEnvValue = laneYToEnvelope (e.position.y);
        mouseDrag (e);
        return;
    }

    if (e.position.y >= gridH && PianoRoll::isExpressionLane (roll.laneType))
    {
        const double beat = roll.xToBeat (e.position.x);
        exprNote = expressionNoteAt (*clip, beat);
        if (exprNote == nullptr)
            return;
        mode = (e.mods.isPopupMenu() || e.mods.isCommandDown()) ? Mode::eraseExpression : Mode::expression;
        if (mode == Mode::expression && ! clip->getMPEMode())
        {
            NoteExpression::setClipMPE (*clip, true, roll.undo());
            roll.updateToolbar();
        }
        roll.selectOnly (exprNote);
        lastCtrlBeat = beat - exprNote->getStartBeat().inBeats();
        lastExprValue = laneYToExpression (e.position.y);
        if (e.mods.isShiftDown() && PianoRoll::expressionType (roll.laneType) == NoteExpression::Type::pitch)
            lastExprValue = std::round (lastExprValue);
        mouseDrag (e);
        return;
    }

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
    dragGroup.clear();
    lassoActive = false;

    if (n != nullptr && (e.mods.isPopupMenu() || e.mods.isCommandDown()))
    {
        // Deletes the note, or every selected note when it is one of them
        auto doomed = roll.isSelected (n) ? roll.getSelection() : juce::Array<te::MidiNote*> { n };
        for (auto d : doomed)
            clip->getSequence().removeNote (*d, roll.undo());
        roll.selectOnly (nullptr);
        dragNote = nullptr;
        repaint();
        return;
    }

    if (n == nullptr)
    {
        if (e.mods.isPopupMenu()) return;
        if (e.mods.isShiftDown())
        {
            // Lasso: Shift + drag on empty space
            lassoActive = true;
            lassoStart = lassoEnd = e.position;
            lassoBase = roll.getSelection();
            mode = Mode::none;
            repaint();
            return;
        }
        const double beat = std::max (0.0, roll.snap (roll.xToBeat (e.position.x)));
        const int pitch = roll.fitPitch (roll.yToPitch (e.position.y));
        n = clip->getSequence().addNote (pitch, te::BeatPosition::fromBeats (beat), te::BeatDuration::fromBeats (roll.lastNoteLength),
                                         100, 0, roll.undo());
        nearEnd = false;
        roll.selectOnly (n);
    }
    else if (e.mods.isShiftDown())
    {
        // Shift + click: adds the note to the selection or takes it out
        auto sel = roll.getSelection();
        if (sel.contains (n))
        {
            sel.removeFirstMatchingValue (n);
            roll.setSelection (sel);
            repaint();
            return;
        }
        sel.add (n);
        roll.setSelection (sel);
        roll.selectedNote = n;
    }
    else if (roll.isSelected (n) && roll.getSelection().size() > 1)
    {
        roll.selectedNote = n;   // keep the group
    }
    else
    {
        roll.selectOnly (n);
    }

    dragNote = n;
    mode = nearEnd ? Mode::resize : Mode::move;
    dragStartBeat = n->getStartBeat().inBeats();
    dragStartLen = n->getLengthBeats().inBeats();
    dragStartPitch = n->getNoteNumber();
    dragStartVel = n->getVelocity();
    if (auto sel = roll.getSelection(); sel.size() > 1)
        for (auto s : sel)
            dragGroup.push_back ({ s, s->getStartBeat().inBeats(), s->getLengthBeats().inBeats(), s->getNoteNumber() });
    preview (n->getNoteNumber(), n->getVelocity());
    repaint();
}

void NoteGrid::updateLasso()
{
    auto clip = roll.getClip();
    if (clip == nullptr) return;
    auto r = juce::Rectangle<float> (lassoStart, lassoEnd);
    auto notes = lassoBase;
    for (auto n : MidiEdit::notesInArea (*clip, roll.xToBeat (r.getX()), roll.xToBeat (r.getRight()),
                                         roll.yToPitch (r.getBottom()), roll.yToPitch (r.getY())))
        notes.addIfNotAlreadyThere (n);
    roll.setSelection (notes);
}

void NoteGrid::mouseDrag (const juce::MouseEvent& e)
{
    auto clip = roll.getClip();
    if (clip == nullptr) return;

    if (mode == Mode::expression || mode == Mode::eraseExpression)
    {
        if (exprNote == nullptr || ! clip->getSequence().getNotes().contains (exprNote))
            return;
        const auto type = PianoRoll::expressionType (roll.laneType);
        const double rel = roll.xToBeat (e.position.x) - exprNote->getStartBeat().inBeats();
        float v = laneYToExpression (e.position.y);
        if (e.mods.isShiftDown() && type == NoteExpression::Type::pitch)
            v = std::round (v);   // whole semitones
        if (mode == Mode::eraseExpression)
        {
            const double slop = 4.0 / roll.pixelsPerBeat;
            NoteExpression::erase (*clip, *exprNote, type, std::min (lastCtrlBeat, rel) - slop, std::max (lastCtrlBeat, rel) + slop, roll.undo());
        }
        else
        {
            NoteExpression::drawLine (*clip, *exprNote, type, lastCtrlBeat, lastExprValue, rel, v, 1.0 / 64.0, roll.undo());
        }
        lastCtrlBeat = rel;
        lastExprValue = v;
        hoverValue = (int) e.position.y;
        repaint();
        return;
    }

    if (mode == Mode::envelope || mode == Mode::eraseEnvelope)
    {
        auto param = roll.getEnvelopeParam();
        if (param == nullptr) return;
        const double beat = juce::jlimit (0.0, roll.clipLengthBeats(), roll.xToBeat (e.position.x));
        const float value = laneYToEnvelope (e.position.y);
        if (mode == Mode::eraseEnvelope)
        {
            const double slop = 4.0 / roll.pixelsPerBeat;
            ClipEnvelopes::erase (*clip, *param, std::min (lastCtrlBeat, beat) - slop, std::max (lastCtrlBeat, beat) + slop, roll.undo());
        }
        else
        {
            ClipEnvelopes::drawLine (*clip, *param, lastCtrlBeat, lastEnvValue, beat, value, roll.undo());
            lastEnvValue = value;
        }
        lastCtrlBeat = beat;
        hoverValue = juce::roundToInt (value * 1000.0f);
        repaint();
        return;
    }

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
            roll.selectOnly (best);
            repaint();
        }
        return;
    }

    if (lassoActive)
    {
        lassoEnd = e.position;
        updateLasso();
        repaint();
        return;
    }

    if (dragNote == nullptr) return;
    const double delta = e.getDistanceFromDragStartX() / roll.pixelsPerBeat;
    const bool fine = e.mods.isAltDown();

    if (! dragGroup.empty() && (mode == Mode::move || mode == Mode::resize))
    {
        auto& seq = clip->getSequence();
        if (mode == Mode::move)
        {
            // The clicked note snaps; the others keep their distance and move by the same interval
            double start = dragStartBeat + delta;
            start = fine ? start : std::round (start / roll.gridBeats) * roll.gridBeats;
            double earliest = dragStartBeat;
            for (auto& o : dragGroup) earliest = std::min (earliest, o.start);
            const double shift = std::max (start - dragStartBeat, -earliest);
            const int rowsMoved = (int) std::round (e.getDistanceFromDragStartY() / roll.rowHeight);
            int semis = 0;
            if (rowsMoved != 0)
            {
                const int target = roll.foldToScale
                    ? roll.rows[(size_t) juce::jlimit (0, (int) roll.rows.size() - 1, roll.rowOfPitch[dragStartPitch] + rowsMoved)]
                    : roll.fitPitch (juce::jlimit (0, 127, dragStartPitch - rowsMoved));
                semis = target - dragStartPitch;
            }
            for (auto& o : dragGroup)
            {
                if (! seq.getNotes().contains (o.note)) continue;
                const int pitch = semis == 0 ? o.pitch : roll.fitPitch (juce::jlimit (0, 127, o.pitch + semis));
                if (pitch != o.note->getNoteNumber())
                    o.note->setNoteNumber (pitch, roll.undo());
                o.note->setStartAndLength (te::BeatPosition::fromBeats (o.start + shift), o.note->getLengthBeats(), roll.undo());
            }
            if (dragNote->getNoteNumber() != dragStartPitch && semis != 0)
                preview (dragNote->getNoteNumber(), dragNote->getVelocity());
        }
        else
        {
            double end = dragStartBeat + dragStartLen + delta;
            end = fine ? end : std::round (end / roll.gridBeats) * roll.gridBeats;
            const double change = end - (dragStartBeat + dragStartLen);
            const double minLen = fine ? 0.01 : roll.gridBeats;
            for (auto& o : dragGroup)
                if (seq.getNotes().contains (o.note))
                    o.note->setStartAndLength (o.note->getStartBeat(), te::BeatDuration::fromBeats (std::max (minLen, o.length + change)), roll.undo());
            roll.lastNoteLength = dragNote->getLengthBeats().inBeats();
        }
        repaint();
        return;
    }

    if (mode == Mode::move)
    {
        double start = dragStartBeat + delta;
        start = fine ? start : std::round (start / roll.gridBeats) * roll.gridBeats;
        start = std::max (0.0, start);
        // Rows, not semitones: a folded scale moves by scale notes; with a scale the note lands on it
        const int rowsMoved = (int) std::round (e.getDistanceFromDragStartY() / roll.rowHeight);
        int pitch = dragStartPitch;
        if (rowsMoved != 0)
        {
            if (roll.foldToScale)
                pitch = roll.rows[(size_t) juce::jlimit (0, (int) roll.rows.size() - 1, roll.rowOfPitch[dragStartPitch] + rowsMoved)];
            else
                pitch = roll.fitPitch (juce::jlimit (0, 127, dragStartPitch - rowsMoved));
        }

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
    dragGroup.clear();
    if (lassoActive)
    {
        lassoActive = false;
        lassoBase.clear();
        repaint();
    }
    if (dragNote != nullptr && mode == Mode::move)
        roll.lastNoteLength = dragNote->getLengthBeats().inBeats();
    mode = Mode::none;
    dragNote = nullptr;
    exprNote = nullptr;
}

void NoteGrid::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (auto clip = roll.getClip())
        if (auto n = noteAt (e.position))
        {
            roll.undo()->beginNewTransaction();
            if (roll.isSelected (n)) roll.selectOnly (nullptr);
            clip->getSequence().removeNote (*n, roll.undo());
            repaint();
        }
}

bool NoteGrid::keyPressed (const juce::KeyPress& k)
{
    auto clip = roll.getClip();
    if (clip == nullptr)
        return false;

    const auto mods = k.getModifiers();
    const int code = k.getKeyCode();
    auto sel = roll.getSelection();

    if (mods.isCommandDown() && ! mods.isShiftDown())
    {
        if (code == 'A' || code == 'a')
        {
            juce::Array<te::MidiNote*> all;
            for (auto n : clip->getSequence().getNotes()) all.add (n);
            roll.setSelection (all);
            repaint();
            return true;
        }
        if (code == 'C' || code == 'c' || code == 'X' || code == 'x')
        {
            if (sel.isEmpty()) return true;   // nothing to copy here; don't copy the clip behind
            PianoRoll::noteClipboard() = MidiEdit::copyNotes (sel);
            if (code == 'X' || code == 'x')
            {
                roll.undo()->beginNewTransaction();
                for (auto n : sel) clip->getSequence().removeNote (*n, roll.undo());
                roll.selectOnly (nullptr);
                repaint();
            }
            return true;
        }
        if (code == 'V' || code == 'v')
        {
            roll.pasteNotes();
            return true;
        }
        if (code == 'D' || code == 'd')
        {
            if (sel.isEmpty()) return true;
            roll.undo()->beginNewTransaction();
            roll.setSelection (MidiEdit::duplicateNotes (*clip, sel, roll.undo()));
            repaint();
            return true;
        }
    }

    if (sel.isEmpty())
        return k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey;   // never the clip behind

    roll.undo()->beginNewTransaction();
    if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey)
    {
        for (auto n : sel) clip->getSequence().removeNote (*n, roll.undo());
        roll.selectOnly (nullptr);
    }
    else if (k.isKeyCode (juce::KeyPress::upKey) || k.isKeyCode (juce::KeyPress::downKey))
    {
        // Shift: an octave; otherwise a step of the scale (a semitone without one)
        const int dir = k.isKeyCode (juce::KeyPress::upKey) ? 1 : -1;
        for (auto n : sel)
        {
            const int p = mods.isShiftDown() ? juce::jlimit (0, 127, n->getNoteNumber() + 12 * dir)
                                             : Scales::step (roll.scale, n->getNoteNumber(), dir);
            n->setNoteNumber (p, roll.undo());
        }
        if (roll.selectedNote != nullptr) preview (roll.selectedNote->getNoteNumber(), roll.selectedNote->getVelocity());
    }
    else if (k.isKeyCode (juce::KeyPress::leftKey) || k.isKeyCode (juce::KeyPress::rightKey))
    {
        double shift = k.isKeyCode (juce::KeyPress::leftKey) ? -roll.gridBeats : roll.gridBeats;
        for (auto n : sel) shift = std::max (shift, -n->getStartBeat().inBeats());
        for (auto n : sel)
            n->setStartAndLength (te::BeatPosition::fromBeats (n->getStartBeat().inBeats() + shift), n->getLengthBeats(), roll.undo());
    }
    else if (k == juce::KeyPress::escapeKey)
    {
        roll.selectOnly (nullptr);
    }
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

    const auto sc = roll.scale;
    const auto keyNames = Scales::getKeyNames();
    for (size_t i = 0; i < roll.rows.size(); ++i)
    {
        const int p = roll.rows[i];
        const float y = (float) i * roll.rowHeight - roll.scrollY;
        if (y > gridH || y + roll.rowHeight < 0) continue;
        auto r = juce::Rectangle<float> (0.0f, y, (float) getWidth(), roll.rowHeight);
        const bool black = isBlackKey (p) && ! roll.foldToScale;
        g.setColour (p == down ? Colours::accent : (isBlackKey (p) ? juce::Colour (0xff22252b) : juce::Colour (0xffd9dce3)));
        g.fillRect (black ? r.withTrimmedRight ((float) getWidth() * 0.35f) : r);
        if (sc.isOn() && ! Scales::contains (sc, p))
        {
            g.setColour (juce::Colours::black.withAlpha (0.35f));
            g.fillRect (r);
        }
        g.setColour (Colours::outline);
        g.drawHorizontalLine ((int) (y + roll.rowHeight), 0.0f, (float) getWidth());
        const bool root = sc.isOn() ? Scales::isRoot (sc, p) : p % 12 == 0;
        // Folded, every row is named; otherwise the roots (or the Cs)
        if (root || (roll.foldToScale && roll.rowHeight >= 11.0f))
        {
            g.setColour (isBlackKey (p) ? juce::Colours::white : Colours::background);
            g.setFont (juce::FontOptions (10.0f, root ? juce::Font::bold : juce::Font::plain));
            g.drawText (keyNames[p % 12] + juce::String (p / 12 - 1), r.reduced (3, 0), juce::Justification::centredRight);
        }
        if (root && sc.isOn())
        {
            g.setColour (Colours::accent);
            g.fillRect (r.withWidth (3.0f));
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

    refreshLaneBox();
    laneBox.setSelectedId (1, juce::dontSendNotification);
    laneBox.setTooltip ("O que a faixa de baixo do piano roll edita: velocidade das notas, pitch bend, um controle MIDI (CC), a expressão de cada nota (MPE) ou um envelope do clipe (volume, pan, qualquer botão dos efeitos)"_u);
    laneBox.beforePopup = [this] { refreshLaneBox(); };
    laneBox.onChange = [this]
    {
        const int id = laneBox.getSelectedId();
        if (id >= 1000)
            laneType = envelopeLaneBase - (id - 1000);
        else if (id >= 100)
            laneType = mpePitchLane - (id - 100);
        else
            laneType = MidiEdit::getLanes()[(size_t) juce::jmax (0, id - 1)].type;
        grid.repaint();
    };
    addAndMakeVisible (laneBox);
    addAndMakeVisible (quantiseButton);

    lengthButton.setTooltip ("Tamanho do clipe em compassos");
    lengthButton.onClick = [this] { showLengthMenu(); };
    addAndMakeVisible (lengthButton);
    chordsButton.setTooltip (juce::String::fromUTF8 ("Progressões de acordes prontas: escolha o estilo e o tom (substitui as notas do clipe)"));
    chordsButton.onClick = [this] { showChordsMenu(); };
    addAndMakeVisible (chordsButton);

    scaleButton.setTooltip ("Escala da música: as notas fora dela ficam escuras, notas novas e arrastadas caem nela e as setas andam pelos graus. Também descobre o tom pelas notas"_u);
    scaleButton.onClick = [this] { showScaleMenu(); };
    addAndMakeVisible (scaleButton);
    ghostButton.setTooltip ("Mostra apagadas as notas das outras faixas que tocam junto com este clipe"_u);
    ghostButton.onClick = [this] { showGhostMenu(); };
    addAndMakeVisible (ghostButton);
    mpeButton.setTooltip ("MPE: cada nota com o próprio pitch, pressão e timbre (teclados como Seaboard, LinnStrument e Osmose). Desenhe na faixa de baixo"_u);
    mpeButton.onClick = [this] { showMPEMenu(); };
    addAndMakeVisible (mpeButton);
    grooveButton.setTooltip ("Groove: o balanço com que o clipe toca (swing, boom bap, lo-fi...), sem mexer nas notas. Uma intensidade para a música toda"_u);
    grooveButton.onClick = [this]
    {
        if (auto c = getClip())
            showGrooveMenu (*c, grooveButton, [this] { updateToolbar(); grid.repaint(); });
    };
    addAndMakeVisible (grooveButton);
    toolsButton.setTooltip ("Humanizar, velocity aleatória, strum, flam, arpejar, inverter, ritmos euclidianos e melodias geradas na escala. Vale para as notas selecionadas (ou todas)"_u);
    toolsButton.onClick = [this] { showToolsMenu(); };
    addAndMakeVisible (toolsButton);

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
        selectedNotes = getSelection();
        grid.repaint();
        clipLabel.setText (clip != nullptr ? clip->getName() : juce::String(), juce::dontSendNotification);
    };

    updateRows();
    scrollY = rowOfPitch[76] * rowHeight;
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

te::AutomatableParameter* PianoRoll::getEnvelopeParam() const
{
    const int i = envelopeLaneBase - laneType;
    if (! isEnvelopeLane (laneType) || ! juce::isPositiveAndBelow (i, envelopeTargets.size()))
        return nullptr;
    auto c = getClip();
    return c != nullptr ? ClipEnvelopes::find (*c, envelopeTargets[i]) : nullptr;
}

void PianoRoll::refreshLaneBox()
{
    // Keep what the lane shows: an envelope by its parameter, the rest by id
    const int shownIndex = envelopeLaneBase - laneType;
    const auto shown = isEnvelopeLane (laneType) && juce::isPositiveAndBelow (shownIndex, envelopeTargets.size())
                           ? envelopeTargets[shownIndex] : ClipEnvelopes::Target();
    const int keepId = laneBox.getSelectedId();

    laneBox.clear (juce::dontSendNotification);
    for (size_t i = 0; i < MidiEdit::getLanes().size(); ++i)
        laneBox.addItem (MidiEdit::getLanes()[i].name, (int) i + 1);
    laneBox.addSeparator();
    laneBox.addItem (NoteExpression::getName (NoteExpression::Type::pitch), 100);
    laneBox.addItem (NoteExpression::getName (NoteExpression::Type::pressure), 101);
    laneBox.addItem (NoteExpression::getName (NoteExpression::Type::timbre), 102);

    envelopeTargets.clear();
    if (auto c = getClip())
    {
        auto targets = ClipEnvelopes::getTargets (*c);
        if (! targets.isEmpty())
            laneBox.addSectionHeading ("Envelope do clipe"_u);
        for (int i = 0; i < targets.size(); ++i)
        {
            envelopeTargets.add (ClipEnvelopes::Target::of (*targets[i]));
            const bool used = ClipEnvelopes::has (*c, *targets[i]);
            laneBox.addItem ((used ? juce::String::fromUTF8 ("\xe2\x97\x8f ") : juce::String()) + ClipEnvelopes::getName (*targets[i]), 1000 + i);
        }
    }

    int id = keepId >= 1000 ? 0 : keepId;
    if (shown.paramID.isNotEmpty())
        for (int i = 0; i < envelopeTargets.size(); ++i)
            if (envelopeTargets[i] == shown) id = 1000 + i;
    if (id == 0)
    {
        id = 1;
        laneType = MidiEdit::getLanes()[0].type;
    }
    else if (id >= 1000)
        laneType = envelopeLaneBase - (id - 1000);
    laneBox.setSelectedId (id, juce::dontSendNotification);
}

void PianoRoll::setClip (te::MidiClip* c)
{
    if (c == clip.get() && c != nullptr) return;

    clip = c;
    selectOnly (nullptr);
    const bool has = c != nullptr;
    emptyLabel.setVisible (! has);
    grid.setVisible (has);
    keys.setVisible (has);
    quantiseButton.setEnabled (has);
    laneBox.setEnabled (has);
    lengthButton.setEnabled (has);
    chordsButton.setEnabled (has);
    scaleButton.setEnabled (has);
    ghostButton.setEnabled (has);
    mpeButton.setEnabled (has);
    grooveButton.setEnabled (has);
    toolsButton.setEnabled (has);
    clipLabel.setText (has ? c->getName() : juce::String(), juce::dontSendNotification);

    if (has)
    {
        watcher.watch (c->state);
        scrollBeats = 0.0;

        // Centre the view on the notes (once laid out: the grid may have no size yet)
        centreOnNotesPending = true;
        centreOnNotes();

        // Fit the clip width
        if (grid.getWidth() > 0)
            pixelsPerBeat = juce::jlimit (20.0, 300.0, (grid.getWidth() - 20) / std::max (4.0, clipLengthBeats()));
    }
    else
    {
        watcher.watch ({});
    }

    refreshLaneBox();
    updateToolbar();
    updateScrollBars();
    repaint();
}

void PianoRoll::centreOnNotes()
{
    auto c = getClip();
    const float gridH = (float) grid.getHeight() - velocityHeight;
    if (c == nullptr || gridH < 2.0f * rowHeight)
        return;
    centreOnNotesPending = false;
    auto& notes = c->getSequence().getNotes();
    if (notes.isEmpty())
        return;
    int lo = 127, hi = 0;
    for (auto n : notes) { lo = std::min (lo, n->getNoteNumber()); hi = std::max (hi, n->getNoteNumber()); }
    const float mid = 0.5f * (rowOfPitch[lo] + rowOfPitch[hi] + 1) * rowHeight;
    scrollY = juce::jlimit (0.0f, std::max (0.0f, contentHeight() - gridH), mid - gridH / 2.0f);
    updateScrollBars();
    grid.repaint();
    keys.repaint();
}

double PianoRoll::clipLengthBeats() const
{
    if (auto c = getClip())
        return c->getLengthInBeats().inBeats() + c->getOffsetInBeats().inBeats();
    return 16.0;
}

juce::Array<te::MidiNote*> PianoRoll::getSelection() const
{
    juce::Array<te::MidiNote*> out;
    auto c = getClip();
    if (c == nullptr) return out;
    auto& notes = c->getSequence().getNotes();
    for (auto n : selectedNotes)
        if (notes.contains (n)) out.addIfNotAlreadyThere (n);
    if (selectedNote != nullptr && notes.contains (selectedNote))
        out.addIfNotAlreadyThere (selectedNote);
    return out;
}

void PianoRoll::pasteNotes()
{
    auto c = getClip();
    auto& cb = noteClipboard();
    if (c == nullptr || cb.isEmpty()) return;

    // At the playhead when it is inside the clip, otherwise right after the selection (or at the start)
    double beat = playheadBeat();
    if (beat < 0.0 || beat >= clipLengthBeats())
    {
        double end = 0.0;
        for (auto n : getSelection()) end = std::max (end, n->getEndBeat().inBeats());
        beat = end;
    }
    beat = snap (beat);
    undo()->beginNewTransaction();
    setSelection (MidiEdit::pasteNotes (*c, cb, beat, undo()));
    grid.repaint();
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
    // Always show the selected MIDI clip, even if a selection message was missed
    // (seen on Windows: the tab showed no clip while one was selected)
    if (isShowing())
        if (auto sel = dynamic_cast<te::MidiClip*> (state.getSelectedClip()); sel != nullptr && sel != getClip())
            setClip (sel);

    // The song scale lives in the Edit (undo, other views can change it)
    const auto s = Scales::get (state.edit());
    if (! (s == scale))
    {
        const float gridH = (float) grid.getHeight() - velocityHeight;
        const int centre = yToPitch (gridH / 2.0f);
        scale = s;
        if (! scale.isOn()) foldToScale = false;
        updateRows();
        scrollY = juce::jlimit (0.0f, std::max (0.0f, contentHeight() - gridH), rowOfPitch[centre] * rowHeight - gridH / 2.0f);
        updateToolbar();
        updateScrollBars();
        grid.repaint();
        keys.repaint();
    }
    if (getClip() != nullptr && state.project.getTransport().isPlaying())
        grid.repaint();
}

void PianoRoll::updateRows()
{
    rows = Scales::getRows (scale, foldToScale && scale.isOn());
    for (int p = 0; p < 128; ++p)
    {
        const int target = foldToScale ? Scales::snap (scale, p) : p;
        const auto it = std::find (rows.begin(), rows.end(), target);
        rowOfPitch[p] = it != rows.end() ? (int) (it - rows.begin()) : 0;
    }
}

void PianoRoll::setFold (bool fold)
{
    const float gridH = (float) grid.getHeight() - velocityHeight;
    const int centre = yToPitch (gridH / 2.0f);
    foldToScale = fold && scale.isOn();
    updateRows();
    scrollY = juce::jlimit (0.0f, std::max (0.0f, contentHeight() - gridH), rowOfPitch[centre] * rowHeight - gridH / 2.0f);
    updateScrollBars();
    grid.repaint();
    keys.repaint();
}

void PianoRoll::updateToolbar()
{
    scaleButton.setButtonText (scale.isOn() ? Scales::describe (scale) : juce::String ("Escala"));
    scaleButton.setColour (juce::TextButton::buttonColourId, scale.isOn() ? Colours::accent.withAlpha (0.35f) : Colours::panel.brighter (0.08f));
    ghostButton.setColour (juce::TextButton::buttonColourId, ghosts != Ghosts::off ? Colours::accent.withAlpha (0.35f) : Colours::panel.brighter (0.08f));
    auto c = getClip();
    const bool mpe = c != nullptr && c->getMPEMode();
    mpeButton.setColour (juce::TextButton::buttonColourId, mpe ? Colours::accent.withAlpha (0.35f) : Colours::panel.brighter (0.08f));
}

void PianoRoll::showScaleMenu()
{
    auto c = getClip();
    if (c == nullptr) return;
    auto setScale = [this] (Scales::Scale s)
    {
        undo()->beginNewTransaction();
        Scales::set (state.edit(), s, undo());
        timerCallback();
    };

    juce::PopupMenu m;
    const auto names = PitchDetect::getScaleNames();
    const auto keyNames = Scales::getKeyNames();
    juce::PopupMenu keyMenu;
    for (int k = 0; k < 12; ++k)
        keyMenu.addItem (keyNames[k], true, scale.key == k, [setScale, k, s = scale]
        {
            setScale ({ k, s.isOn() ? s.scale : 1 });
        });
    m.addSubMenu ("Tom: " + keyNames[scale.key], keyMenu);
    m.addSeparator();
    m.addItem ("Sem escala (todas as notas)", true, ! scale.isOn(), [setScale, s = scale] { setScale ({ s.key, 0 }); });
    for (int i = 1; i < names.size(); ++i)
        m.addItem (names[i], true, scale.scale == i, [setScale, i, s = scale] { setScale ({ s.key, i }); });
    m.addSeparator();
    m.addItem ("Descobrir o tom pelas notas do clipe", ! c->getSequence().getNotes().isEmpty(), false, [this, setScale]
    {
        if (auto cl = getClip())
        {
            const auto found = Scales::detect (cl->getSequence());
            if (found.isOn()) setScale (found);
        }
    });
    m.addItem ("Mostrar só as notas da escala"_u, scale.isOn(), foldToScale, [this] { setFold (! foldToScale); });
    m.addItem ("Mover as notas fora da escala para ela", scale.isOn(), false, [this]
    {
        if (auto cl = getClip())
        {
            undo()->beginNewTransaction();
            Scales::conform (*cl, scale, undo());
            grid.repaint();
        }
    });
    m.addSeparator();
    m.addItem (juce::String::fromUTF8 ("A escala vale para a música toda e fica salva no projeto"), false, false, nullptr);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (scaleButton));
}

void PianoRoll::showGhostMenu()
{
    auto c = getClip();
    if (c == nullptr) return;
    juce::PopupMenu m;
    m.addItem ("Não mostrar"_u, true, ghosts == Ghosts::off, [this] { ghosts = Ghosts::off; updateToolbar(); grid.repaint(); });
    m.addItem ("Todas as outras faixas", true, ghosts == Ghosts::all, [this] { ghosts = Ghosts::all; updateToolbar(); grid.repaint(); });
    const auto tracks = MidiEdit::getGhostSourceTracks (*c);
    if (! tracks.isEmpty())
    {
        m.addSeparator();
        m.addSectionHeader ("Só estas faixas:"_u);
        for (auto t : tracks)
        {
            const auto id = t->itemID;
            const bool on = ghosts == Ghosts::chosen && ghostTracks.contains (id);
            m.addItem (t->getName(), true, on, [this, id]
            {
                if (ghosts != Ghosts::chosen) { ghosts = Ghosts::chosen; ghostTracks.clear(); }
                if (ghostTracks.contains (id)) ghostTracks.removeFirstMatchingValue (id);
                else                           ghostTracks.add (id);
                if (ghostTracks.isEmpty()) ghosts = Ghosts::off;
                updateToolbar();
                grid.repaint();
            });
        }
    }
    else
    {
        m.addSeparator();
        m.addItem ("Nenhuma outra faixa tem notas MIDI ainda", false, false, nullptr);
    }
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (ghostButton));
}

void PianoRoll::showMPEMenu()
{
    auto c = getClip();
    if (c == nullptr) return;
    const bool on = c->getMPEMode();
    juce::PopupMenu m;
    m.addItem ("MPE neste clipe (cada nota no seu canal)", true, on, [this, on]
    {
        if (auto cl = getClip())
        {
            undo()->beginNewTransaction();
            NoteExpression::setClipMPE (*cl, ! on, undo());
            updateToolbar();
            grid.repaint();
        }
    });
    m.addSeparator();
    auto n = selectedNote;
    const bool hasNote = n != nullptr && c->getSequence().getNotes().contains (n);
    auto onNote = [this] (std::function<void (te::MidiClip&, te::MidiNote&)> f)
    {
        return [this, f]
        {
            auto cl = getClip();
            if (cl == nullptr || selectedNote == nullptr || ! cl->getSequence().getNotes().contains (selectedNote)) return;
            undo()->beginNewTransaction();
            if (! cl->getMPEMode()) NoteExpression::setClipMPE (*cl, true, undo());
            f (*cl, *selectedNote);
            if (laneType == MidiEdit::velocityLane || ! isExpressionLane (laneType))
            {
                laneBox.setSelectedId (100, juce::sendNotification);
            }
            updateToolbar();
            grid.repaint();
        };
    };
    m.addSectionHeader (hasNote ? juce::String ("Na nota escolhida") : juce::String ("Escolha uma nota para:"));
    m.addItem ("Deslizar até a próxima nota (glide)"_u, hasNote, false, onNote ([] (te::MidiClip& cl, te::MidiNote& note)
    {
        NoteExpression::glideToNext (cl, note, std::min (0.5, note.getLengthBeats().inBeats() * 0.5), &cl.edit.getUndoManager());
    }));
    m.addItem ("Vibrato", hasNote, false, onNote ([] (te::MidiClip& cl, te::MidiNote& note)
    {
        NoteExpression::addVibrato (cl, note, 0.4f, 5.5 * 60.0 / cl.edit.tempoSequence.getBpmAt (cl.getPosition().getStart()), 0.25,
                                    &cl.edit.getUndoManager());
    }));
    m.addItem ("Limpar a expressão da nota"_u, hasNote, false, onNote ([] (te::MidiClip& cl, te::MidiNote& note)
    {
        for (auto t : { NoteExpression::Type::pitch, NoteExpression::Type::pressure, NoteExpression::Type::timbre })
            NoteExpression::clear (cl, note, t, &cl.edit.getUndoManager());
    }));
    m.addSeparator();
    const bool all = NoteExpression::isRecordingAllInputsAsMPE();
    m.addItem ("Gravar MPE de qualquer teclado (não só Seaboard, LinnStrument, Osmose...)"_u, true, all, [this, all]
    {
        NoteExpression::setRecordAllInputsAsMPE (! all);
        NoteExpression::applyRecordingMode (state.project.engine);
    });
    m.addItem (juce::String::fromUTF8 ("Tocam MPE: 4OSC, Wavetable, Granular, os instrumentos do Imp e plugins MPE"), false, false, nullptr);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (mpeButton));
}

void PianoRoll::updateScrollBars()
{
    const float gridH = (float) grid.getHeight() - velocityHeight;
    const double total = std::max (clipLengthBeats() + 8.0, 32.0);
    hScroll.setRangeLimits (0.0, total, juce::dontSendNotification);
    hScroll.setCurrentRange (scrollBeats, grid.getWidth() / pixelsPerBeat, juce::dontSendNotification);
    vScroll.setRangeLimits (0.0, contentHeight(), juce::dontSendNotification);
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
        scrollY = juce::jlimit (0.0f, std::max (0.0f, contentHeight() - gridH), scrollY - w.deltaY * 250.0f);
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
    clipLabel.setBounds (bar.removeFromLeft (bar.getWidth() > 1250 ? 160 : 110));
    gridBox.setBounds (bar.removeFromLeft (130));
    bar.removeFromLeft (6);
    quantiseButton.setBounds (bar.removeFromLeft (80));
    bar.removeFromLeft (4);
    lengthButton.setBounds (bar.removeFromLeft (72));
    bar.removeFromLeft (4);
    chordsButton.setBounds (bar.removeFromLeft (72));
    bar.removeFromLeft (10);
    scaleButton.setBounds (bar.removeFromLeft (150));
    bar.removeFromLeft (4);
    ghostButton.setBounds (bar.removeFromLeft (104));
    bar.removeFromLeft (4);
    mpeButton.setBounds (bar.removeFromLeft (52));
    bar.removeFromLeft (4);
    grooveButton.setBounds (bar.removeFromLeft (66));
    bar.removeFromLeft (4);
    toolsButton.setBounds (bar.removeFromLeft (92));
    bar.removeFromLeft (10);
    laneBox.setBounds (bar.removeFromLeft (std::min (200, std::max (140, bar.getWidth()))));

    emptyLabel.setBounds (r);
    hScroll.setBounds (r.removeFromBottom (12).withTrimmedLeft (keysWidth).withTrimmedRight (12));
    vScroll.setBounds (r.removeFromRight (12));
    keys.setBounds (r.removeFromLeft (keysWidth));
    grid.setBounds (r);
    if (centreOnNotesPending)
        centreOnNotes();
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

void PianoRoll::showToolsMenu()
{
    if (getClip() == nullptr) return;
    namespace MT = MidiTools;
    using Fn = std::function<MT::Notes (te::MidiClip&, const MT::Notes&)>;

    // Runs a tool on the selection (or every note) as one undo step, then selects what it made
    auto run = [this] (Fn fn)
    {
        return [this, fn]
        {
            auto c = getClip();
            if (c == nullptr) return;
            undo()->beginNewTransaction();
            auto result = fn (*c, getSelection());
            if (! result.isEmpty())
                setSelection (result);
            selectedNotes = getSelection();
            grid.repaint();
        };
    };
    auto seed = [] { return (juce::int64) juce::Random::getSystemRandom().nextInt64(); };
    const bool hasSelection = ! getSelection().isEmpty();

    juce::PopupMenu m;
    m.addSectionHeader (hasSelection ? juce::String ("Nas notas selecionadas") : "Em todas as notas do clipe"_u);

    juce::PopupMenu human;
    const std::tuple<const char*, double, int, double> levels[] = { { "Leve", 0.012, 6, 0.05 }, { "Médio", 0.025, 12, 0.1 }, { "Forte", 0.045, 20, 0.18 } };
    for (auto& [name, timing, vel, len] : levels)
        human.addItem (juce::String::fromUTF8 (name), run ([=, this] (te::MidiClip& c, const MT::Notes& n)
        {
            MT::Humanise h { timing, vel, len, seed() };
            MT::humanise (c, n, h, undo());
            return MT::Notes();
        }));
    m.addSubMenu ("Humanizar (tempo, força e tamanho)"_u, human);

    juce::PopupMenu vel;
    const std::tuple<const char*, int, int> ranges[] = { { "Suave (70 a 100)", 70, 100 }, { "Médio (60 a 120)", 60, 120 }, { "Bem variado (30 a 127)", 30, 127 } };
    for (auto& [name, lo, hi] : ranges)
        vel.addItem (juce::String::fromUTF8 (name), run ([=, this] (te::MidiClip& c, const MT::Notes& n)
        {
            MT::randomiseVelocity (c, n, lo, hi, seed(), undo());
            return MT::Notes();
        }));
    m.addSubMenu ("Velocity aleatória", vel);
    m.addSeparator();

    juce::PopupMenu transform;
    transform.addItem ("Strum para cima (acordes como violão)"_u, run ([this] (te::MidiClip& c, const MT::Notes& n) { MT::strum (c, n, gridBeats / 4.0, false, undo()); return MT::Notes(); }));
    transform.addItem ("Strum para baixo", run ([this] (te::MidiClip& c, const MT::Notes& n) { MT::strum (c, n, gridBeats / 4.0, true, undo()); return MT::Notes(); }));
    transform.addItem ("Flam (nota fantasma antes)", run ([this] (te::MidiClip& c, const MT::Notes& n) { return MT::flam (c, n, gridBeats / 4.0, undo()); }));
    juce::PopupMenu chop;
    for (int pieces : { 2, 3, 4, 8 })
        chop.addItem ("Em " + juce::String (pieces), run ([this, pieces] (te::MidiClip& c, const MT::Notes& n) { return MT::chop (c, n, pieces, undo()); }));
    transform.addSubMenu ("Picotar (repetir cada nota)", chop);
    juce::PopupMenu arp;
    const std::pair<const char*, MT::ArpOrder> orders[] = { { "Para cima", MT::ArpOrder::up }, { "Para baixo", MT::ArpOrder::down }, { "Sobe e desce", MT::ArpOrder::upDown } };
    for (auto& [name, order] : orders)
        arp.addItem (name, run ([this, order = order] (te::MidiClip& c, const MT::Notes& n) { return MT::arpeggiate (c, n, gridBeats, order, undo()); }));
    transform.addSubMenu ("Arpejar acordes (na grade)", arp);
    transform.addSeparator();
    transform.addItem ("Tocar de trás para frente"_u, run ([this] (te::MidiClip& c, const MT::Notes& n) { MT::reverse (c, n, undo()); return MT::Notes(); }));
    transform.addItem ("Espelhar (melodia de cabeça para baixo)"_u, run ([this] (te::MidiClip& c, const MT::Notes& n) { MT::mirror (c, n, scale, undo()); return MT::Notes(); }));
    transform.addItem ("Legato (cada nota até a próxima)"_u, run ([this] (te::MidiClip& c, const MT::Notes& n) { MT::legato (c, n, undo()); return MT::Notes(); }));
    juce::PopupMenu vary;
    for (auto [name, amount] : { std::pair<const char*, double> { "Pouca", 0.3 }, { "Média", 0.6 }, { "Muita", 1.0 } })
        vary.addItem (juce::String::fromUTF8 (name), run ([this, amount = amount, seed] (te::MidiClip& c, const MT::Notes& n)
        {
            MT::vary (c, n, scale.isOn() ? scale : Scales::Scale { 0, 0 }, amount, gridBeats, seed(), undo());
            return MT::Notes();
        }));
    transform.addSubMenu ("Variação (mexe em algumas notas)"_u, vary);
    m.addSubMenu ("Transformar", transform);

    // Generators write over the clip: the pitch comes from the selected note (or C1 for drums)
    juce::PopupMenu gen;
    auto pitchForRhythm = [this]
    {
        if (auto sel = getSelection(); ! sel.isEmpty()) return sel.getFirst()->getNoteNumber();
        if (auto c = getClip(); c != nullptr && ! c->getSequence().getNotes().isEmpty()) return c->getSequence().getNotes().getFirst()->getNoteNumber();
        return 36;
    };
    juce::PopupMenu euclid;
    const std::tuple<int, int, const char*> rhythms[] = { { 3, 8, "tresillo" }, { 5, 8, "cinquillo" }, { 2, 5, "" }, { 3, 4, "" }, { 5, 12, "" }, { 7, 12, "" }, { 5, 16, "bossa" }, { 7, 16, "" }, { 9, 16, "" } };
    for (auto& [pulses, steps, name] : rhythms)
        euclid.addItem (juce::String (pulses) + " em " + juce::String (steps) + (juce::String (name).isNotEmpty() ? " (" + juce::String (name) + ")" : juce::String()),
                        run ([this, pulses = pulses, steps = steps, pitchForRhythm] (te::MidiClip& c, const MT::Notes&)
        {
            return MT::generateEuclid (c, pitchForRhythm(), pulses, steps, 0, gridBeats, clipLengthBeats(), 100, undo());
        }));
    gen.addSubMenu ("Ritmo euclidiano (na nota selecionada, na grade)", euclid);
    juce::PopupMenu melody;
    for (auto [name, density] : { std::pair<const char*, double> { "Calma", 0.35 }, { "Média", 0.6 }, { "Agitada", 0.85 } })
        melody.addItem (juce::String::fromUTF8 (name), run ([this, density = density, seed] (te::MidiClip& c, const MT::Notes&)
        {
            MT::MelodyOptions o;
            o.scale = scale.isOn() ? scale : Scales::Scale { 0, 1 };
            o.stepBeats = std::max (0.25, gridBeats);
            o.density = density;
            o.lengthBeats = clipLengthBeats();
            o.seed = seed();
            return MT::generateMelody (c, o, undo());
        }));
    gen.addSubMenu ("Melodia na escala ("_u + (scale.isOn() ? Scales::describe (scale) : juce::String ("C maior")) + ")", melody);
    gen.addSeparator();
    gen.addItem ("Gerar substitui as notas do clipe. Cmd/Ctrl + Z desfaz; clique de novo para outra ideia"_u, false, false, nullptr);
    m.addSubMenu ("Gerar ideias", gen);

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (toolsButton));
}
}
