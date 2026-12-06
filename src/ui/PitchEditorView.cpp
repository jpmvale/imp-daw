#include "ui/PitchEditorView.h"
#include "ui/Theme.h"
#include "ui/Strings.h"
#include "model/PitchDetect.h"
#include "model/MidiEffects.h"
#include "model/Project.h"
#include "model/AudioClips.h"

namespace imp
{
namespace PE = PitchEdit;

static constexpr int toolbarHeight = 36, statusHeight = 22, keysWidth = 44;

static juce::String noteName (int midi)
{
    return juce::MidiMessage::getMidiNoteName (midi, true, true, 4);
}

static bool isBlackKey (int midi)
{
    const int pc = ((midi % 12) + 12) % 12;
    return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}

PitchEditorView::PitchEditorView (AppState& s) : state (s)
{
    setWantsKeyboardFocus (true);

    auto setupLabel = [this] (juce::Label& l, const juce::String& text)
    {
        l.setText (text, juce::dontSendNotification);
        l.setColour (juce::Label::textColourId, Colours::textDim);
        l.setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (l);
    };
    setupLabel (keyLabel, "Tom");
    setupLabel (strengthLabel, juce::String::fromUTF8 ("Força"));
    setupLabel (flattenLabel, "Achatar vibrato");
    messageLabel.setColour (juce::Label::textColourId, Colours::textDim);
    messageLabel.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (messageLabel);

    const auto keys = ChordPlugin::getKeyNames();
    for (int i = 0; i < keys.size(); ++i) keyBox.addItem (keys[i], i + 1);
    const auto scales = PitchDetect::getScaleNames();
    for (int i = 0; i < scales.size(); ++i) scaleBox.addItem (scales[i], i + 1);
    keyBox.setSelectedId (1, juce::dontSendNotification);
    scaleBox.setSelectedId (1, juce::dontSendNotification);
    keyBox.onChange = scaleBox.onChange = [this] { repaint(); };
    addAndMakeVisible (keyBox);
    addAndMakeVisible (scaleBox);

    for (auto* sl : { &strengthSlider, &flattenSlider })
    {
        sl->setSliderStyle (juce::Slider::LinearHorizontal);
        sl->setTextBoxStyle (juce::Slider::TextBoxRight, true, 44, 20);
        sl->setRange (0.0, 100.0, 1.0);
        sl->setTextValueSuffix ("%");
        addAndMakeVisible (*sl);
    }
    strengthSlider.setValue (100.0, juce::dontSendNotification);
    strengthSlider.setTooltip (juce::String::fromUTF8 ("Quanto \"Corrigir na escala\" aproxima cada nota da nota certa"));
    flattenSlider.setTooltip (juce::String::fromUTF8 ("Tira o vibrato e as oscilações das notas escolhidas (ou de todas)"));
    flattenSlider.onValueChange = [this]
    {
        for (int k : targetNotes())
            notes[(size_t) k].flatten = (float) (flattenSlider.getValue() / 100.0);
        repaint();
    };
    flattenSlider.onDragEnd = [this] { commit(); };

    correctButton.setTooltip (juce::String::fromUTF8 ("Leva as notas escolhidas (ou todas) para a nota mais perto da escala"));
    correctButton.onClick = [this]
    {
        auto which = targetNotes();
        PE::correctToScale (notes, keyBox.getSelectedId() - 1, scaleBox.getSelectedId() - 1,
                            (float) (strengthSlider.getValue() / 100.0), (float) (flattenSlider.getValue() / 100.0), &which);
        commit();
    };
    resetButton.setTooltip (juce::String::fromUTF8 ("Desfaz as mudanças das notas escolhidas (ou de todas)"));
    resetButton.onClick = [this]
    {
        for (int k : targetNotes())
        {
            notes[(size_t) k].shift = 0.0f;
            notes[(size_t) k].flatten = 0.0f;
        }
        commit();
    };
    revertButton.setTooltip (juce::String::fromUTF8 ("O clipe volta a tocar o arquivo original, sem nenhuma edição de afinação"));
    revertButton.onClick = [this]
    {
        if (clip == nullptr) return;
        state.edit().getUndoManager().beginNewTransaction();
        PE::revert (*clip);
        loadNotes();
    };
    for (auto* b : { &correctButton, &resetButton, &revertButton })
        addAndMakeVisible (*b);

    // Clips that are stretched, looped, reversed or transposed: one click puts them back to plain audio
    fixButton.setButtonText (juce::String::fromUTF8 ("Desligar e editar a afinação"));
    fixButton.onClick = [this]
    {
        if (clip == nullptr) return;
        state.edit().getUndoManager().beginNewTransaction();
        if (AudioClips::isFollowingTempo (*clip)) AudioClips::setFollowTempo (*clip, false);
        if (AudioClips::isLooping (*clip))        AudioClips::setLooping (*clip, false);
        if (AudioClips::isReversed (*clip))       AudioClips::setReversed (*clip, false);
        if (std::abs (AudioClips::getTranspose (*clip)) > 0.001f) AudioClips::setTranspose (*clip, 0.0f);
        if (std::abs (clip->getSpeedRatio() - 1.0) > 1.0e-6) clip->setSpeedRatio (1.0);
        startAnalysis();
    };
    addChildComponent (fixButton);

    watcher.onChange = [this]
    {
        if (clip == nullptr || drag != Drag::none) return;
        if (clip->getParent() == nullptr) { setClip (nullptr); return; }
        if (! PE::canEdit (*clip) || PE::getOriginalFile (*clip) != analysedFile)
            startAnalysis();
        else
            loadNotes();
    };

    state.addChangeListener (this);
    changeListenerCallback (nullptr);
    startTimerHz (30);
}

PitchEditorView::~PitchEditorView()
{
    state.removeChangeListener (this);
    ++analysisGeneration;
    pool.removeAllJobs (true, 20000);
}

void PitchEditorView::changeListenerCallback (juce::ChangeBroadcaster*)
{
    auto selected = dynamic_cast<te::WaveAudioClip*> (state.getSelectedClip());
    if (selected != clip.get())
        setClip (selected);
}

void PitchEditorView::setClip (te::WaveAudioClip* c)
{
    clip = c;
    watcher.watch (c != nullptr ? c->state : juce::ValueTree());
    startAnalysis();
}

void PitchEditorView::startAnalysis()
{
    ++analysisGeneration;
    analysis = {};
    original.setSize (0, 0);
    notes.clear();
    selected.clear();
    analysedFile = juce::File();
    analysing = false;
    problem.clear();

    if (clip != nullptr)
    {
        juce::String why;
        juce::AudioBuffer<float> buffer;
        double sr = 0.0;
        if (! PE::canEdit (*clip, &why))
            problem = why;
        else if (! PE::loadOriginal (*clip, buffer, sr))
            problem = juce::String::fromUTF8 ("Não consegui ler o áudio deste clipe (o limite é de 20 minutos).");
        else
        {
            analysing = true;
            analysedFile = PE::getOriginalFile (*clip);
            original = buffer;
            const int generation = analysisGeneration;
            pool.addJob ([safe = juce::Component::SafePointer<PitchEditorView> (this), buffer, sr, generation]
            {
                auto result = std::make_shared<PE::Analysis> (PE::analyse (buffer, sr));
                juce::MessageManager::callAsync ([safe, result, generation]
                {
                    if (safe == nullptr || safe->analysisGeneration != generation) return;
                    safe->analysis = std::move (*result);
                    safe->analysing = false;
                    safe->loadNotes();
                    safe->fitView();
                });
            });
        }
    }
    updateControls();
    repaint();
}

void PitchEditorView::loadNotes()
{
    if (clip == nullptr || analysis.isEmpty()) return;
    auto saved = PE::getSavedNotes (*clip);
    notes = saved.empty() ? analysis.notes : saved;
    selected.removeIf ([this] (int k) { return k >= (int) notes.size(); });
    updateControls();
    repaint();
}

void PitchEditorView::commit()
{
    if (clip == nullptr || analysis.isEmpty() || original.getNumSamples() == 0) return;
    state.edit().getUndoManager().beginNewTransaction();
    if (! PE::apply (*clip, original, analysis, notes, state.project.getAudioFolder()))
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, juce::String::fromUTF8 ("Afinação"),
                                                juce::String::fromUTF8 ("Não consegui gravar o áudio afinado na pasta do projeto."));
    updateControls();
    repaint();
}

juce::Array<int> PitchEditorView::targetNotes() const
{
    if (! selected.isEmpty()) return selected;
    juce::Array<int> all;
    for (int k = 0; k < (int) notes.size(); ++k) all.add (k);
    return all;
}

void PitchEditorView::updateControls()
{
    const bool ready = clip != nullptr && ! analysis.isEmpty() && ! notes.empty();
    for (juce::Component* c : { (juce::Component*) &keyBox, (juce::Component*) &scaleBox, (juce::Component*) &strengthSlider,
                                (juce::Component*) &flattenSlider, (juce::Component*) &correctButton, (juce::Component*) &resetButton })
        c->setEnabled (ready);
    revertButton.setEnabled (clip != nullptr && PE::hasEdits (*clip));

    if (ready)
    {
        auto which = targetNotes();
        if (! which.isEmpty())
            flattenSlider.setValue (std::round (notes[(size_t) which.getFirst()].flatten * 100.0), juce::dontSendNotification);
    }

    fixButton.setVisible (clip != nullptr && problem.isNotEmpty() && clip->getSourceFileReference().getFile().existsAsFile());

    juce::String text;
    if (clip == nullptr)              text = juce::String::fromUTF8 ("Selecione um clipe de áudio com voz (ou outro instrumento que toca uma nota por vez).");
    else if (problem.isNotEmpty())    text = problem;
    else if (analysing)               text = juce::String::fromUTF8 ("Analisando a voz...");
    else if (notes.empty())           text = juce::String::fromUTF8 ("Não achei notas cantadas neste clipe.");
    else                              text = clip->getName() + juce::String::fromUTF8 (": arraste uma nota para mudar a altura (Alt: sem ímã), "
                                                                                       "duplo clique põe na nota certa, arraste no vazio para escolher várias, Ctrl+roda dá zoom");
    messageLabel.setText (text, juce::dontSendNotification);
    messageLabel.setVisible (ready);   // otherwise the text is drawn in the middle
}

void PitchEditorView::fitView()
{
    if (clip == nullptr) return;
    viewStart = clipOffset();
    viewLength = std::max (0.5, clip->getPosition().getLength().inSeconds());

    double lo = 1000.0, hi = -1000.0;
    for (auto& n : notes)
        if (n.end > viewStart && n.start < viewStart + viewLength)
        {
            lo = std::min ({ lo, n.centre, n.getEditedCentre() });
            hi = std::max ({ hi, n.centre, n.getEditedCentre() });
        }
    if (lo > hi) { lo = 55.0; hi = 67.0; }
    lowNote = (int) std::floor (lo) - 3;
    highNote = (int) std::ceil (hi) + 3;
    while (highNote - lowNote < 14) { --lowNote; ++highNote; }
    repaint();
}

double PitchEditorView::clipOffset() const
{
    return clip != nullptr ? clip->getPosition().getOffset().inSeconds() : 0.0;
}

//==============================================================================
juce::Rectangle<int> PitchEditorView::gridArea() const
{
    return getLocalBounds().withTrimmedTop (toolbarHeight).withTrimmedBottom (statusHeight).withTrimmedLeft (keysWidth);
}

float PitchEditorView::timeToX (double t) const
{
    auto g = gridArea();
    return (float) (g.getX() + (t - viewStart) / viewLength * g.getWidth());
}

double PitchEditorView::xToTime (float x) const
{
    auto g = gridArea();
    return viewStart + (x - g.getX()) / std::max (1, g.getWidth()) * viewLength;
}

float PitchEditorView::midiToY (double midi) const
{
    auto g = gridArea();
    const double rows = highNote - lowNote + 1;
    return (float) (g.getBottom() - (midi - (lowNote - 0.5)) / rows * g.getHeight());
}

double PitchEditorView::yToMidi (float y) const
{
    auto g = gridArea();
    const double rows = highNote - lowNote + 1;
    return (lowNote - 0.5) + (g.getBottom() - y) / std::max (1, g.getHeight()) * rows;
}

juce::Rectangle<float> PitchEditorView::noteBounds (const PE::Note& n) const
{
    const float rowH = midiToY (0.0) - midiToY (1.0);
    const float y = midiToY (n.getEditedCentre());
    const float x1 = timeToX (n.start), x2 = timeToX (n.end);
    return { x1, y - rowH * 0.4f, std::max (3.0f, x2 - x1), rowH * 0.8f };
}

int PitchEditorView::noteAt (juce::Point<float> p) const
{
    for (int k = (int) notes.size(); --k >= 0;)
        if (noteBounds (notes[(size_t) k]).expanded (0.0f, 2.0f).contains (p))
            return k;
    return -1;
}

//==============================================================================
void PitchEditorView::resized()
{
    auto bar = getLocalBounds().removeFromTop (toolbarHeight).reduced (6, 5);
    keyLabel.setBounds (bar.removeFromLeft (36));
    keyBox.setBounds (bar.removeFromLeft (64));
    bar.removeFromLeft (4);
    scaleBox.setBounds (bar.removeFromLeft (170));
    strengthLabel.setBounds (bar.removeFromLeft (52));
    strengthSlider.setBounds (bar.removeFromLeft (130));
    bar.removeFromLeft (4);
    correctButton.setBounds (bar.removeFromLeft (140));
    flattenLabel.setBounds (bar.removeFromLeft (112));
    flattenSlider.setBounds (bar.removeFromLeft (130));
    bar.removeFromLeft (8);
    revertButton.setBounds (bar.removeFromRight (140));
    bar.removeFromRight (6);
    resetButton.setBounds (bar.removeFromRight (110));

    messageLabel.setBounds (getLocalBounds().removeFromBottom (statusHeight).reduced (8, 0));
    fixButton.setBounds (gridArea().withSizeKeepingCentre (260, 30).translated (-keysWidth / 2, 40));
}

void PitchEditorView::paint (juce::Graphics& g)
{
    g.fillAll (Colours::panel);
    auto grid = gridArea();
    if (clip == nullptr || analysis.isEmpty())
    {
        g.setColour (Colours::textDim);
        g.setFont (14.0f);
        g.drawFittedText (messageLabel.getText(), grid.reduced (20), juce::Justification::centred, 3);
        return;
    }

    // Rows: one per semitone, notes of the scale lighter, black keys darker
    const int key = keyBox.getSelectedId() - 1, scale = scaleBox.getSelectedId() - 1;
    const float rowH = midiToY (0.0) - midiToY (1.0);
    auto keys = getLocalBounds().withTrimmedTop (toolbarHeight).withTrimmedBottom (statusHeight).withWidth (keysWidth);
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (grid.getUnion (keys));
        for (int m = lowNote; m <= highNote; ++m)
        {
            const float y = midiToY (m + 0.5);
            const bool inScale = PitchDetect::nearestInScale (m, key, scale) == m;
            g.setColour (isBlackKey (m) ? Colours::background : Colours::panel);
            g.fillRect ((float) grid.getX(), y, (float) grid.getWidth(), rowH);
            if (inScale && scale > 0)
            {
                g.setColour (Colours::accentBlue.withAlpha (0.05f));
                g.fillRect ((float) grid.getX(), y, (float) grid.getWidth(), rowH);
            }
            g.setColour (Colours::gridWeak);
            g.drawHorizontalLine ((int) (y + rowH), (float) grid.getX(), (float) grid.getRight());

            g.setColour (isBlackKey (m) ? juce::Colour (0xff2b2f37) : juce::Colour (0xffd9dce3));
            g.fillRect ((float) keys.getX(), y + 0.5f, (float) keys.getWidth() - 1.0f, rowH - 1.0f);
            if (m % 12 == 0 || rowH >= 13.0f)
            {
                g.setColour (isBlackKey (m) ? Colours::textDim : juce::Colour (0xff30343c));
                g.setFont (juce::jmin (11.0f, rowH - 1.0f));
                g.drawText (noteName (m), keys.withY ((int) y).withHeight ((int) rowH).reduced (3, 0), juce::Justification::centredRight, false);
            }
        }

        // Beats of the project under the clip
        auto& ts = state.edit().tempoSequence;
        const double clipStart = clip->getPosition().getStart().inSeconds();
        const double firstBeat = std::ceil (ts.toBeats (te::TimePosition::fromSeconds (std::max (0.0, clipStart + viewStart - clipOffset()))).inBeats());
        for (double b = firstBeat;; b += 1.0)
        {
            const double edit = ts.toTime (te::BeatPosition::fromBeats (b)).inSeconds();
            const double src = edit - clipStart + clipOffset();
            if (src > viewStart + viewLength) break;
            g.setColour (std::fmod (b, 4.0) < 0.01 ? Colours::gridStrong : Colours::gridWeak);
            g.drawVerticalLine ((int) timeToX (src), (float) grid.getY(), (float) grid.getBottom());
        }

        // Where the clip plays from and to
        const double clipEndSrc = clipOffset() + clip->getPosition().getLength().inSeconds();
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom ((float) grid.getX(), (float) grid.getY(), timeToX (clipOffset()), (float) grid.getBottom()));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (timeToX (clipEndSrc), (float) grid.getY(), (float) grid.getRight(), (float) grid.getBottom()));

        // Notes
        for (int k = 0; k < (int) notes.size(); ++k)
        {
            auto& n = notes[(size_t) k];
            if (n.end < viewStart || n.start > viewStart + viewLength) continue;
            auto r = noteBounds (n);
            const bool sel = selected.contains (k), edited = n.isEdited();
            if (std::abs (n.shift) > 0.01f)
            {
                // Where it was
                const float y0 = midiToY (n.centre);
                g.setColour (Colours::textDim.withAlpha (0.5f));
                const float dashes[] = { 4.0f, 3.0f };
                g.drawDashedLine (juce::Line<float> (r.getX(), y0, r.getRight(), y0), dashes, 2, 1.0f);
            }
            const auto colour = edited ? Colours::accent : Colours::accentBlue;
            g.setColour (colour.withAlpha (sel ? 0.55f : (k == hoverNote ? 0.42f : 0.3f)));
            g.fillRoundedRectangle (r, std::min (6.0f, r.getHeight() * 0.4f));
            g.setColour (sel ? juce::Colours::white : colour.withAlpha (0.8f));
            g.drawRoundedRectangle (r, std::min (6.0f, r.getHeight() * 0.4f), sel ? 1.6f : 1.0f);

            if (r.getWidth() > 46.0f && r.getHeight() > 9.0f)
            {
                const double c = n.getEditedCentre();
                const int nearest = juce::roundToInt (c);
                const int cents = juce::roundToInt ((c - nearest) * 100.0);
                g.setColour (Colours::text);
                g.setFont (juce::jmin (11.0f, r.getHeight() - 1.0f));
                g.drawText (noteName (nearest) + (cents != 0 ? (cents > 0 ? " +" : " ") + juce::String (cents) : juce::String()),
                            r.reduced (4.0f, 0.0f), juce::Justification::centredLeft, false);
            }
        }

        // Pitch curves: as sung (grey) and after the edits (orange)
        auto curve = [this, &g] (bool editedCurve, juce::Colour colour, float thickness)
        {
            juce::Path path;
            bool drawing = false;
            const int first = std::max (0, analysis.frameAt (viewStart) - 1);
            const int last = std::min ((int) analysis.pitch.size() - 1, analysis.frameAt (viewStart + viewLength) + 1);
            std::vector<bool> inEditedNote;
            if (editedCurve)
            {
                inEditedNote.assign ((size_t) (last - first + 1), false);
                for (auto& n : notes)
                    if (n.isEdited())
                        for (int f = std::max (first, (int) std::ceil (n.start / analysis.frameSeconds)); f <= last && f * analysis.frameSeconds < n.end; ++f)
                            inEditedNote[(size_t) (f - first)] = true;
            }
            for (int f = first; f <= last; ++f)
            {
                if (editedCurve && ! inEditedNote[(size_t) (f - first)]) { drawing = false; continue; }
                const float m = editedCurve ? PE::getEditedPitch (analysis, notes, f) : analysis.pitch[(size_t) f];
                if (m < 0.0f) { drawing = false; continue; }
                const juce::Point<float> p (timeToX (f * analysis.frameSeconds), midiToY (m));
                if (drawing) path.lineTo (p); else path.startNewSubPath (p);
                drawing = true;
            }
            g.setColour (colour);
            g.strokePath (path, juce::PathStrokeType (thickness));
        };
        curve (false, Colours::textDim.withAlpha (0.7f), 1.0f);
        if (std::any_of (notes.begin(), notes.end(), [] (const PE::Note& n) { return n.isEdited(); }))
            curve (true, Colours::accent, 1.6f);

        // Playhead
        const double ph = state.project.getTransport().getPosition().inSeconds() - clip->getPosition().getStart().inSeconds() + clipOffset();
        if (ph >= viewStart && ph <= viewStart + viewLength)
        {
            g.setColour (Colours::playhead.withAlpha (0.8f));
            g.drawVerticalLine ((int) timeToX (ph), (float) grid.getY(), (float) grid.getBottom());
        }

        if (drag == Drag::box)
        {
            g.setColour (Colours::accentBlue.withAlpha (0.15f));
            g.fillRect (box);
            g.setColour (Colours::accentBlue.withAlpha (0.7f));
            g.drawRect (box);
        }
    }
}

void PitchEditorView::timerCallback()
{
    if (clip != nullptr && ! analysis.isEmpty() && state.project.getTransport().isPlaying())
        repaint (gridArea());
}

//==============================================================================
void PitchEditorView::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    if (analysis.isEmpty() || ! gridArea().contains (e.getPosition())) return;

    const int k = noteAt (e.position);
    if (k >= 0)
    {
        if (e.mods.isShiftDown())
        {
            if (selected.contains (k)) selected.removeFirstMatchingValue (k); else selected.add (k);
        }
        else if (! selected.contains (k))
            selected = { k };
        if (selected.contains (k))
        {
            drag = Drag::notes;
            dragNote = k;
            notesAtDragStart = notes;
        }
    }
    else
    {
        if (! e.mods.isShiftDown()) selected.clear();
        drag = Drag::box;
        box = {};
    }
    updateControls();
    repaint();
}

void PitchEditorView::mouseDrag (const juce::MouseEvent& e)
{
    if (drag == Drag::notes && dragNote >= 0)
    {
        const double moved = yToMidi (e.position.y) - yToMidi ((float) e.getMouseDownY());
        const auto& from = notesAtDragStart[(size_t) dragNote];
        double delta = moved;
        if (! e.mods.isAltDown())   // snap: the dragged note lands on a whole note
            delta = std::round (from.getEditedCentre() + moved) - from.getEditedCentre();
        for (int k : selected)
            notes[(size_t) k].shift = (float) (notesAtDragStart[(size_t) k].shift + delta);
        repaint();
    }
    else if (drag == Drag::box)
    {
        box = juce::Rectangle<int> (e.getMouseDownPosition(), e.getPosition()).getIntersection (gridArea());
        juce::Array<int> inBox;
        for (int k = 0; k < (int) notes.size(); ++k)
            if (noteBounds (notes[(size_t) k]).intersects (box.toFloat())) inBox.add (k);
        selected = inBox;
        repaint();
    }
}

void PitchEditorView::mouseUp (const juce::MouseEvent&)
{
    const auto was = drag;
    drag = Drag::none;
    if (was == Drag::notes)
    {
        bool changed = false;
        for (size_t k = 0; k < notes.size() && k < notesAtDragStart.size(); ++k)
            changed = changed || notes[k].shift != notesAtDragStart[k].shift;
        if (changed) commit();
    }
    updateControls();
    repaint();
}

void PitchEditorView::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int k = noteAt (e.position);
    if (k < 0) return;
    auto& n = notes[(size_t) k];
    n.shift = (float) (std::round (n.getEditedCentre()) - n.centre);
    selected = { k };
    commit();
}

void PitchEditorView::mouseMove (const juce::MouseEvent& e)
{
    const int k = noteAt (e.position);
    if (k != hoverNote)
    {
        hoverNote = k;
        setMouseCursor (k >= 0 ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void PitchEditorView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (analysis.isEmpty()) return;
    const double full = std::max (analysis.length, 0.5);
    if (e.mods.isCommandDown() || e.mods.isCtrlDown())
    {
        const double at = xToTime (e.position.x);
        const double factor = w.deltaY > 0 ? 0.8 : 1.25;
        viewLength = juce::jlimit (0.25, full, viewLength * factor);
        viewStart = at - (at - viewStart) * factor;
    }
    else if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY))
    {
        const double d = (std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY) * viewLength * 0.5;
        viewStart -= d;
    }
    else
    {
        const int step = w.deltaY > 0 ? 1 : -1;
        if (lowNote + step >= 12 && highNote + step <= 115) { lowNote += step; highNote += step; }
    }
    viewStart = juce::jlimit (0.0, std::max (0.0, full - viewLength), viewStart);
    repaint();
}

bool PitchEditorView::keyPressed (const juce::KeyPress& k)
{
    if (notes.empty()) return false;
    if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey)
    {
        resetButton.triggerClick();
        return true;
    }
    if (k.getModifiers().isCommandDown() && k.getKeyCode() == 'A')
    {
        selected.clear();
        for (int i = 0; i < (int) notes.size(); ++i) selected.add (i);
        updateControls();
        repaint();
        return true;
    }
    if ((k.getKeyCode() == juce::KeyPress::upKey || k.getKeyCode() == juce::KeyPress::downKey) && ! selected.isEmpty())
    {
        const float step = (k.getKeyCode() == juce::KeyPress::upKey ? 1.0f : -1.0f) * (k.getModifiers().isAltDown() ? 0.1f : 1.0f);
        for (int i : selected) notes[(size_t) i].shift += step;
        commit();
        return true;
    }
    return false;
}
}
