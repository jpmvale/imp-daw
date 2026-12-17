#include "ui/NotationView.h"
#include "ui/Theme.h"
#include "ui/Strings.h"
#include "model/MusicXml.h"
#include "model/Session.h"
#include "model/Timeline.h"
#include "model/Language.h"

namespace imp
{
namespace N = Notation;

namespace
{
    const juce::Identifier clefProperty ("impScoreClef");

    // SMuFL metronome-mark notes for the input buttons
    juce_wchar figureGlyph (N::Value v)
    {
        switch (v)
        {
            case N::Value::whole:        return 0xE1D2;
            case N::Value::half:         return 0xE1D3;
            case N::Value::quarter:      return 0xE1D5;
            case N::Value::eighth:       return 0xE1D7;
            case N::Value::sixteenth:    return 0xE1D9;
            case N::Value::thirtySecond: return 0xE1DB;
        }
        return 0xE1D5;
    }

    juce::String figureName (N::Value v)
    {
        switch (v)
        {
            case N::Value::whole:        return "Semibreve (4 tempos)"_t;
            case N::Value::half:         return "Mínima (2 tempos)"_t;
            case N::Value::quarter:      return "Semínima (1 tempo)"_t;
            case N::Value::eighth:       return "Colcheia (meio tempo)"_t;
            case N::Value::sixteenth:    return "Semicolcheia (1/4 de tempo)"_t;
            case N::Value::thirtySecond: return "Fusa (1/8 de tempo)"_t;
        }
        return {};
    }
}

//==============================================================================
/** A button showing a note value (or the dot) in the music font. */
class NotationView::FigureButton : public juce::Button
{
public:
    FigureButton (juce_wchar g, const juce::String& tip) : juce::Button (tip), glyph (g)
    {
        setTooltip (tip);
        setClickingTogglesState (false);
    }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (getToggleState() ? Colours::accent.withAlpha (0.85f) : (over || down ? Colours::panelLight.brighter (0.1f) : Colours::panelLight));
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour ((getToggleState() ? juce::Colours::black : Colours::text).withMultipliedAlpha (isEnabled() ? 1.0f : 0.35f));
        const float space = 5.0f;
        auto b = N::glyphBounds (glyph, space);
        const juce::Point<float> origin (r.getCentreX() - b.getCentreX(), r.getCentreY() - b.getCentreY());
        N::drawGlyph (g, glyph, origin, space);
    }

private:
    juce_wchar glyph;
};

//==============================================================================
class NotationView::Canvas : public juce::Component
{
public:
    explicit Canvas (NotationView& v) : view (v)   { setWantsKeyboardFocus (false); }

    void paint (juce::Graphics& g) override
    {
        N::ScoreColours colours;
        g.fillAll (colours.paper);
        auto& layout = view.layout;
        if (layout == nullptr) return;

        // Selected notes (by their index in the clip)
        juce::Array<int> sel;
        if (auto c = view.getClip(); c != nullptr && ! view.wholeTrack)
        {
            auto& notes = c->getSequence().getNotes();
            for (auto n : view.selected)
                if (auto i = notes.indexOf (n); i >= 0) sel.add (i);
        }
        layout->paint (g, g.getClipBounds().toFloat(), [&sel] (int source) { return sel.contains (source); }, colours);

        // Where a click would write a note
        if (hover.has_value() && view.canEdit())
        {
            const float sp = layout->getOptions().space;
            if (auto p = layout->pointForBeat (hover->beat))
            {
                g.setColour (colours.selected.withAlpha (0.45f));
                const auto glyph = view.inputValue == N::Value::whole ? (juce_wchar) 0xE0A2
                                 : view.inputValue == N::Value::half ? (juce_wchar) 0xE0A3 : (juce_wchar) 0xE0A4;
                N::drawGlyph (g, glyph, { p->x, hover->y }, sp);
            }
        }

        // Playhead
        const double beat = view.playheadBeat();
        if (beat >= 0.0)
            if (auto p = layout->pointForBeat (beat))
            {
                auto& sys = layout->getSystems()[(size_t) p->system];
                const float sp = layout->getOptions().space;
                g.setColour (Colours::accent);
                g.fillRect (p->x - 1.0f, sys.staffTop[0] - 2.0f * sp, 2.0f, sys.staffTop[layout->getScore().numStaves() - 1] + 6.0f * sp - sys.staffTop[0]);
            }
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        std::optional<N::ScoreLayout::Place> h;
        if (view.layout != nullptr && view.canEdit() && ! view.layout->noteAt (e.position).has_value())
            h = view.layout->placeAt (e.position);
        const bool changed = h.has_value() != hover.has_value()
                          || (h.has_value() && (std::abs (h->beat - hover->beat) > 1e-9 || h->diatonic != hover->diatonic || h->staff != hover->staff));
        hover = h;
        if (changed) repaint();
        setMouseCursor (h.has_value() ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor);
    }
    void mouseExit (const juce::MouseEvent&) override   { if (hover.has_value()) { hover.reset(); repaint(); } }
    void mouseDown (const juce::MouseEvent& e) override { hover.reset(); view.clicked (e.position, e.mods); }
    void mouseDrag (const juce::MouseEvent& e) override { view.dragged (e.position); }
    void mouseUp (const juce::MouseEvent&) override     { view.released(); }

    std::optional<N::ScoreLayout::Place> hover;

private:
    NotationView& view;
};

//==============================================================================
NotationView::NotationView (AppState& s) : state (s)
{
    setWantsKeyboardFocus (true);
    canvas = std::make_unique<Canvas> (*this);
    viewport.setViewedComponent (canvas.get(), false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);

    titleLabel.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    addAndMakeVisible (titleLabel);

    modeBox.addItem ("Este clipe"_t, 1);
    modeBox.addItem ("Faixa inteira"_t, 2);
    modeBox.setSelectedId (1, juce::dontSendNotification);
    modeBox.setTooltip ("Mostra só o clipe selecionado (dá para editar) ou todos os clipes da faixa no arranjo (para ver e imprimir)"_t);
    modeBox.onChange = [this] { wholeTrack = modeBox.getSelectedId() == 2; selected.clear(); rebuild(); };
    addAndMakeVisible (modeBox);

    clefBox.addItem ("Clave: automática"_t, 1);
    clefBox.addItem ("Clave de sol"_t, 2);
    clefBox.addItem ("Clave de fá"_t, 3);
    clefBox.addItem ("Piano (sol e fá)"_t, 4);
    clefBox.addItem ("Bateria"_t, 5);
    clefBox.setTooltip ("Clave da pauta (fica salva na faixa)"_t);
    clefBox.onChange = [this] { setClefSetting (clefBox.getSelectedId() - 1); rebuild(); };
    addAndMakeVisible (clefBox);

    gridBox.addItem ("Grade 1/8"_t, 1);
    gridBox.addItem ("Grade 1/16"_t, 2);
    gridBox.addItem ("Grade 1/32"_t, 3);
    gridBox.setSelectedId (2, juce::dontSendNotification);
    gridBox.setTooltip ("A menor nota da partitura: as notas tocadas são arredondadas para ela"_t);
    gridBox.onChange = [this]
    {
        const double values[] = { 0.5, 0.25, 0.125 };
        grid = values[juce::jlimit (0, 2, gridBox.getSelectedId() - 1)];
        rebuild();
    };
    addAndMakeVisible (gridBox);

    const N::Value values[] = { N::Value::whole, N::Value::half, N::Value::quarter, N::Value::eighth, N::Value::sixteenth };
    for (auto v : values)
    {
        auto b = figures.add (new FigureButton (figureGlyph (v), "Escrever "_t + figureName (v).toLowerCase() + ". Clique na pauta para pôr a nota"_t));
        b->onClick = [this, v] { inputValue = v; updateControls(); };
        addAndMakeVisible (b);
    }
    {
        auto dot = figures.add (new FigureButton (0xE1E7, "Ponto de aumento: a nota dura metade a mais"_t));
        dot->onClick = [this] { inputDot = ! inputDot; updateControls(); };
        addAndMakeVisible (dot);
    }

    zoomOut.setTooltip ("Diminuir a partitura"_t);
    zoomIn.setTooltip ("Aumentar a partitura"_t);
    zoomOut.onClick = [this] { zoom = juce::jmax (0.6f, zoom / 1.2f); rebuild(); };
    zoomIn.onClick = [this] { zoom = juce::jmin (2.5f, zoom * 1.2f); rebuild(); };
    addAndMakeVisible (zoomOut);
    addAndMakeVisible (zoomIn);

    keyLabel.setColour (juce::Label::textColourId, Colours::textDim);
    keyLabel.setTooltip ("Tom da partitura: a escala da música (botão Escala do piano roll) ou, sem escala, o tom descoberto pelas notas"_t);
    addAndMakeVisible (keyLabel);

    exportButton.setTooltip ("Salvar em PDF para imprimir, ou em MusicXML para abrir no MuseScore, Sibelius, Finale ou Dorico"_t);
    exportButton.onClick = [this] { showExportMenu(); };
    addAndMakeVisible (exportButton);

    emptyLabel.setText ("Selecione um clipe MIDI para ver a partitura. Para trazer uma partitura de outro programa: Arquivo > Importar partitura (MusicXML)."_t,
                        juce::dontSendNotification);
    emptyLabel.setJustificationType (juce::Justification::centred);
    emptyLabel.setColour (juce::Label::textColourId, Colours::textDim);
    addChildComponent (emptyLabel);

    hintLabel.setColour (juce::Label::textColourId, Colours::textDim);
    hintLabel.setFont (juce::FontOptions (12.0f));
    addAndMakeVisible (hintLabel);

    watcher.onChange = [this]
    {
        if (! wholeTrack && ((clip != nullptr && clip->getTrack() == nullptr && clip->getClipSlot() == nullptr)
                              || (stepClip != nullptr && stepClip->getTrack() == nullptr && stepClip->getClipSlot() == nullptr)))
            setClip (nullptr);
        else
            rebuild();
    };

    state.addChangeListener (this);
    setClip (state.getSelectedClip());
    startUiTimer (30);
}

NotationView::~NotationView()
{
    state.removeChangeListener (this);
}

te::MidiClip* NotationView::getClip() const
{
    return clip != nullptr && (clip->getTrack() != nullptr || clip->getClipSlot() != nullptr) ? clip.get() : nullptr;
}

te::AudioTrack* NotationView::getTrack() const
{
    te::Clip* c = getClip();
    if (c == nullptr && stepClip != nullptr && (stepClip->getTrack() != nullptr || stepClip->getClipSlot() != nullptr))
        c = stepClip.get();
    if (c != nullptr)
    {
        if (auto slot = c->getClipSlot()) return dynamic_cast<te::AudioTrack*> (&slot->track);
        return dynamic_cast<te::AudioTrack*> (c->getTrack());
    }
    return trackID.isValid() ? te::findAudioTrackForID (state.edit(), trackID) : nullptr;
}

void NotationView::setClip (te::Clip* any)
{
    auto c = dynamic_cast<te::MidiClip*> (any);
    auto step = dynamic_cast<te::StepClip*> (any);
    if ((c != nullptr && c == clip.get()) || (step != nullptr && step == stepClip.get()))
        return;
    clip = c;
    stepClip = step;
    selected.clear();
    if (c != nullptr)
        if (auto t = getTrack()) trackID = t->itemID;
    if (step != nullptr)
        if (auto t = getTrack()) trackID = t->itemID;
    if (c == nullptr && step == nullptr)
        if (auto t = state.getSelectedTrack(); t != nullptr && isMidiTrack (*t)) trackID = t->itemID;
    rebuild();
}

int NotationView::clefSetting() const
{
    if (auto t = getTrack()) return juce::jlimit (0, 4, (int) t->state.getProperty (clefProperty, 0));
    return 0;
}

void NotationView::setClefSetting (int c)
{
    if (auto t = getTrack()) t->state.setProperty (clefProperty, c, nullptr);
}

juce::String NotationView::currentSignature() const
{
    auto& edit = state.edit();
    const auto s = Scales::get (edit);
    juce::String sig;
    sig << s.key << ":" << s.scale << ":" << juce::roundToInt (state.project.getBpm() * 100.0);
    for (auto& t : Timeline::getTimeSigChanges (edit)) sig << ":" << t.bar << "/" << t.numerator;
    return sig;
}

void NotationView::rebuild()
{
    signature = currentSignature();
    auto track = getTrack();
    auto c = getClip();
    auto step = c == nullptr && stepClip != nullptr && track != nullptr ? stepClip.get() : nullptr;
    const bool has = wholeTrack ? track != nullptr : (c != nullptr || step != nullptr);
    emptyLabel.setVisible (! has);
    viewport.setVisible (has);
    layout.reset();

    if (has)
    {
        double length = 0.0;
        std::vector<N::Note> notes;
        double clipStart = 0.0;
        if (wholeTrack)
            notes = N::notesOfTrack (*track, length);
        else if (step != nullptr)
        {
            notes = N::notesOf (*step, length);
            clipStart = step->getClipSlot() != nullptr ? 0.0 : step->getStartBeat().inBeats();
        }
        else
        {
            notes = N::notesOf (*c, length);
            clipStart = c->getClipSlot() != nullptr ? 0.0 : c->getStartBeat().inBeats();
        }
        auto o = N::optionsFor (state.edit(), notes, wholeTrack, clipStart);
        o.grid = grid;
        const N::Clef clefs[] = { N::Clef::automatic, N::Clef::treble, N::Clef::bass, N::Clef::piano, N::Clef::percussion };
        o.clef = clefs[clefSetting()];
        if (o.clef == N::Clef::automatic && track != nullptr && N::isDrumTrack (*track))
            o.clef = N::Clef::percussion;
        o.title = wholeTrack ? (track != nullptr ? track->getName() : juce::String()) : c != nullptr ? c->getName() : step->getName();
        o.subtitle = state.project.getName();
        if (wholeTrack && track != nullptr && o.title == track->getName()) o.subtitle = state.project.getName();
        score = N::build (notes, std::max (4.0, length), o);
        layoutCanvas();
        // Forget selected notes that are gone
        if (c != nullptr)
        {
            auto& seqNotes = c->getSequence().getNotes();
            for (int i = selected.size(); --i >= 0;)
                if (! seqNotes.contains (selected[i])) selected.remove (i);
        }
        watcher.watch (wholeTrack ? track->state : c != nullptr ? c->state : step->state);
    }
    else
    {
        watcher.watch ({});
    }
    updateControls();
    canvas->repaint();
}

void NotationView::layoutCanvas()
{
    if (! viewport.isVisible() || viewport.getWidth() <= 0)
        return;
    N::LayoutOptions lo;
    lo.width = (float) juce::jmax (300, viewport.getMaximumVisibleWidth());
    lo.space = 7.0f * zoom;
    lo.margin = juce::jmax (24.0f, 4.0f * lo.space);
    lo.top = 14.0f;
    layout = std::make_unique<N::ScoreLayout> (score, lo);
    canvas->setSize ((int) lo.width, juce::jmax (viewport.getHeight(), juce::roundToInt (layout->getHeight())));
    canvas->repaint();
}

void NotationView::updateControls()
{
    auto c = getClip();
    auto track = getTrack();
    titleLabel.setText (wholeTrack ? (track != nullptr ? track->getName() : juce::String())
                                   : c != nullptr ? c->getName() : stepClip != nullptr ? stepClip->getName() : juce::String(),
                        juce::dontSendNotification);
    clefBox.setSelectedId (clefSetting() + 1, juce::dontSendNotification);
    keyLabel.setText (layout != nullptr && score.clef != N::Clef::percussion ? N::describeKey (score.key) : juce::String(), juce::dontSendNotification);
    const N::Value values[] = { N::Value::whole, N::Value::half, N::Value::quarter, N::Value::eighth, N::Value::sixteenth };
    for (int i = 0; i < 5; ++i)
    {
        figures[i]->setToggleState (values[i] == inputValue, juce::dontSendNotification);
        figures[i]->setEnabled (canEdit());
    }
    figures[5]->setToggleState (inputDot, juce::dontSendNotification);
    figures[5]->setEnabled (canEdit());
    exportButton.setEnabled (layout != nullptr);
    hintLabel.setText (wholeTrack ? "Faixa inteira: para ver, tocar e imprimir. Para editar, escolha \"Este clipe\"."_t
                                  : canEdit() ? "Clique na pauta para escrever. Setas mudam a nota (Shift: oitava, Alt: meio tom), Delete apaga."_t
                                  : stepClip != nullptr ? "Clipe do step sequencer: edite os passos na aba Step sequencer."_t
                                                        : juce::String(), juce::dontSendNotification);
    for (auto* b : figures) b->repaint();
}

//==============================================================================
void NotationView::resized()
{
    auto r = getLocalBounds();
    auto bar = r.removeFromTop (34).reduced (6, 4);
    auto place = [&bar] (juce::Component& comp, int w)
    {
        if (bar.getWidth() < w) { comp.setBounds ({}); return; }
        comp.setBounds (bar.removeFromLeft (w));
        bar.removeFromLeft (6);
    };
    place (titleLabel, getWidth() > 1100 ? 150 : 100);
    place (modeBox, 120);
    place (clefBox, 150);
    place (gridBox, 100);
    for (int i = 0; i < figures.size(); ++i)
    {
        if (bar.getWidth() < 30) { figures[i]->setBounds ({}); continue; }
        figures[i]->setBounds (bar.removeFromLeft (28));
        bar.removeFromLeft (i == 4 ? 4 : 2);
    }
    bar.removeFromLeft (6);
    place (zoomOut, 26);
    place (zoomIn, 26);
    place (exportButton, 86);
    place (keyLabel, 140);

    hintLabel.setBounds (r.removeFromBottom (20).reduced (8, 0));
    viewport.setBounds (r);
    emptyLabel.setBounds (r.reduced (20));
    layoutCanvas();
}

void NotationView::paint (juce::Graphics& g)
{
    g.fillAll (Colours::panel);
}

double NotationView::playheadBeat() const
{
    auto& transport = state.project.getTransport();
    if (! transport.isPlaying() && ! transport.isRecording())
        return -1.0;
    const double song = state.edit().tempoSequence.toBeats (transport.getPosition()).inBeats();
    if (wholeTrack)
        return song;
    te::Clip* c = getClip();
    if (c == nullptr) c = stepClip.get();
    if (c == nullptr) return -1.0;
    if (c->getClipSlot() != nullptr)
        return Session::getContentBeat (*c).value_or (-1.0);
    const double pos = song - (c->getStartBeat().inBeats() - c->getOffsetInBeats().inBeats());
    return pos >= 0.0 && pos < score.length() ? pos : -1.0;
}

//==============================================================================
te::MidiNote* NotationView::noteForSource (int source) const
{
    auto c = getClip();
    if (c == nullptr || source < 0) return nullptr;
    auto& notes = c->getSequence().getNotes();
    return juce::isPositiveAndBelow (source, notes.size()) ? notes[source] : nullptr;
}

void NotationView::clicked (juce::Point<float> p, const juce::ModifierKeys& mods)
{
    grabKeyboardFocus();
    if (layout == nullptr) return;
    dragNote = nullptr;

    if (auto hit = layout->noteAt (p))
    {
        auto n = canEdit() ? noteForSource (hit->source) : nullptr;
        if (n != nullptr)
        {
            if (mods.isShiftDown())
            {
                if (selected.contains (n)) selected.removeFirstMatchingValue (n);
                else selected.add (n);
            }
            else if (! selected.contains (n))
            {
                selected = { n };
            }
            dragNote = n;
            dragPitch = n->getNoteNumber();
            state.edit().getUndoManager().beginNewTransaction();
        }
        preview (hit->pitch);
        canvas->repaint();
        return;
    }

    if (! mods.isShiftDown()) selected.clear();
    if (canEdit())
        if (auto place = layout->placeAt (p))
            addNote (*place);
    canvas->repaint();
}

void NotationView::dragged (juce::Point<float> p)
{
    if (dragNote == nullptr || layout == nullptr || ! canEdit()) return;
    auto place = layout->placeAt (p);
    if (! place.has_value() || place->pitch == dragPitch) return;
    const int delta = place->pitch - dragPitch;
    dragPitch = place->pitch;
    auto* um = &state.edit().getUndoManager();
    for (auto n : selected)
        n->setNoteNumber (juce::jlimit (0, 127, n->getNoteNumber() + delta), um);
    preview (dragPitch);
}

void NotationView::released()
{
    dragNote = nullptr;
}

void NotationView::addNote (const N::ScoreLayout::Place& place)
{
    auto c = getClip();
    if (c == nullptr) return;
    auto& seq = c->getSequence();
    double length = N::beatsOf (inputValue) * (inputDot ? 1.5 : 1.0);
    // Inside the clip
    double clipLength = c->getOffsetInBeats().inBeats() + c->getLengthInBeats().inBeats();
    length = std::min (length, std::max (grid, clipLength - place.beat));

    // Clicking where the same note already is selects it
    for (auto n : seq.getNotes())
        if (n->getNoteNumber() == place.pitch && std::abs (n->getStartBeat().inBeats() - place.beat) < grid * 0.5)
        {
            selected = { n };
            preview (place.pitch);
            return;
        }

    auto* um = &state.edit().getUndoManager();
    um->beginNewTransaction();
    int velocity = 100;
    if (seq.getNotes().size() > 0) velocity = seq.getNotes().getLast()->getVelocity();
    auto n = seq.addNote (place.pitch, te::BeatPosition::fromBeats (place.beat), te::BeatDuration::fromBeats (length), velocity, 0, um);
    selected = { n };
    preview (place.pitch);
}

void NotationView::moveSelected (int diatonicSteps, int semitones, double beats)
{
    if (selected.isEmpty() || ! canEdit()) return;
    auto* um = &state.edit().getUndoManager();
    um->beginNewTransaction();
    int last = -1;
    for (auto n : selected)
    {
        int pitch = n->getNoteNumber() + semitones;
        if (diatonicSteps != 0)
        {
            if (score.clef == N::Clef::percussion)
                pitch += diatonicSteps;
            else
            {
                const auto spelt = N::spell (n->getNoteNumber(), score.key);
                pitch = N::pitchOfDiatonic (spelt.diatonic() + diatonicSteps, score.key);
            }
        }
        pitch = juce::jlimit (0, 127, pitch);
        if (pitch != n->getNoteNumber()) n->setNoteNumber (pitch, um);
        if (beats != 0.0)
        {
            const double start = std::max (0.0, n->getStartBeat().inBeats() + beats);
            n->setStartAndLength (te::BeatPosition::fromBeats (start), n->getLengthBeats(), um);
        }
        last = pitch;
    }
    if (last >= 0 && (diatonicSteps != 0 || semitones != 0)) preview (last);
}

void NotationView::deleteSelected()
{
    auto c = getClip();
    if (c == nullptr || selected.isEmpty() || ! canEdit()) return;
    auto* um = &state.edit().getUndoManager();
    um->beginNewTransaction();
    for (auto n : selected)
        if (c->getSequence().getNotes().contains (n))
            c->getSequence().removeNote (*n, um);
    selected.clear();
}

void NotationView::preview (int pitch)
{
    auto track = getTrack();
    if (track == nullptr) return;
    if (state.project.getMidiTargetTrack() != track)
        state.project.routeMidiInputsTo (track);
    if (auto dev = state.project.getOnScreenKeyboardDevice())
    {
        dev->keyboardState.noteOn (1, pitch, 0.8f);
        juce::Timer::callAfterDelay (300, [safe = juce::Component::SafePointer<NotationView> (this), pitch]
        {
            if (safe != nullptr)
                if (auto d = safe->state.project.getOnScreenKeyboardDevice())
                    d->keyboardState.noteOff (1, pitch, 0.0f);
        });
    }
}

bool NotationView::keyPressed (const juce::KeyPress& key)
{
    if (! canEdit() || selected.isEmpty()) return false;
    const auto mods = key.getModifiers();
    const int code = key.getKeyCode();
    if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey) { deleteSelected(); return true; }
    if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey)
    {
        const int dir = code == juce::KeyPress::upKey ? 1 : -1;
        if (mods.isShiftDown())     moveSelected (0, 12 * dir, 0.0);
        else if (mods.isAltDown())  moveSelected (0, dir, 0.0);
        else                        moveSelected (dir, 0, 0.0);
        return true;
    }
    if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey)
    {
        moveSelected (0, 0, (code == juce::KeyPress::rightKey ? 1.0 : -1.0) * (mods.isShiftDown() ? 1.0 : grid));
        return true;
    }
    if (code == juce::KeyPress::escapeKey) { selected.clear(); canvas->repaint(); return true; }
    return false;
}

//==============================================================================
void NotationView::showExportMenu()
{
    juce::PopupMenu m;
    m.addItem ("Salvar em PDF (para imprimir)..."_t, [this] { exportPdf(); });
    m.addItem (wholeTrack ? "MusicXML desta faixa..."_t : "MusicXML deste clipe..."_t, [this] { exportMusicXml (false); });
    m.addItem ("MusicXML da música inteira (todas as faixas)..."_t, [this] { exportMusicXml (true); });
    m.addSeparator();
    m.addItem ("Importar partitura (MusicXML)..."_t, [this] { chooseScoreToImport (state, chooser); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&exportButton));
}

void NotationView::exportPdf()
{
    if (layout == nullptr) return;
    auto name = score.title.isNotEmpty() ? score.title : state.project.getName();
    chooser = std::make_shared<juce::FileChooser> ("Salvar partitura em PDF"_t,
                                                   juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile (juce::File::createLegalFileName (name) + ".pdf"),
                                                   "*.pdf");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, sc = score] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f == juce::File()) return;
        f = f.withFileExtension ("pdf");
        juce::MouseCursor::showWaitCursor();
        const bool ok = N::writePdf (N::renderPages (sc), f);
        juce::MouseCursor::hideWaitCursor();
        if (ok) f.revealToUser();
        else juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Partitura"_t, "Não deu para salvar o PDF."_t);
    });
}

void NotationView::exportMusicXml (bool wholeSong)
{
    std::vector<MusicXml::Part> parts;
    if (wholeSong)
        parts = MusicXml::partsOfSong (state.project, grid);
    else if (layout != nullptr)
        parts.push_back ({ getTrack() != nullptr ? getTrack()->getName() : score.title, score, -1 });
    if (parts.empty())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Partitura"_t, "Não há notas para exportar."_t);
        return;
    }
    const auto title = wholeSong ? state.project.getName() : score.title;
    chooser = std::make_shared<juce::FileChooser> ("Exportar MusicXML"_t,
                                                   juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile (juce::File::createLegalFileName (title) + ".musicxml"),
                                                   "*.musicxml");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [parts, title] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f == juce::File()) return;
        f = f.withFileExtension ("musicxml");
        if (MusicXml::writeFile (parts, title, f)) f.revealToUser();
        else juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Partitura"_t, "Não deu para salvar o arquivo."_t);
    });
}

void NotationView::chooseScoreToImport (AppState& state, std::shared_ptr<juce::FileChooser>& chooser)
{
    chooser = std::make_shared<juce::FileChooser> ("Importar partitura (MusicXML)"_t,
                                                   juce::File::getSpecialLocation (juce::File::userDocumentsDirectory),
                                                   "*.musicxml;*.mxl;*.xml");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [&state] (const juce::FileChooser& fc)
    {
        if (auto f = fc.getResult(); f.existsAsFile())
            importScore (state, f);
    });
}

void NotationView::importScore (AppState& state, const juce::File& f)
{
    juce::String error;
    juce::MouseCursor::showWaitCursor();   // the instruments may be made now
    state.project.getUndoManager().beginNewTransaction();
    auto tracks = MusicXml::importInto (state.project, f, &error);
    juce::MouseCursor::hideWaitCursor();
    if (tracks.isEmpty())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Importar partitura"_t, error);
        return;
    }
    if (auto first = tracks.getFirst(); first != nullptr && ! first->getClips().isEmpty())
        state.selectClip (first->getClips().getFirst());
}

//==============================================================================
void NotationView::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (auto c = state.getSelectedClip(); dynamic_cast<te::MidiClip*> (c) != nullptr || dynamic_cast<te::StepClip*> (c) != nullptr)
    {
        setClip (c);
    }
    else if (auto t = state.getSelectedTrack(); t != nullptr && isMidiTrack (*t) && t->itemID != trackID)
    {
        // Another track: follow it (its whole part, or nothing to edit)
        clip = nullptr;
        stepClip = nullptr;
        selected.clear();
        trackID = t->itemID;
        rebuild();
    }
}

void NotationView::timerCallback()
{
    if (! isShowing()) return;
    if (currentSignature() != signature)
        rebuild();

    const double beat = playheadBeat();
    if (beat >= 0.0 && layout != nullptr)
    {
        canvas->repaint();
        // Keep the line being played in view
        if (auto p = layout->pointForBeat (beat); p.has_value() && p->system != lastPlayheadSystem)
        {
            lastPlayheadSystem = p->system;
            auto& sys = layout->getSystems()[(size_t) p->system];
            const int top = viewport.getViewPositionY(), bottom = top + viewport.getMaximumVisibleHeight();
            if (sys.top < (float) top || sys.bottom > (float) bottom)
                viewport.setViewPosition (0, juce::jmax (0, juce::roundToInt (sys.top) - 10));
        }
    }
    else if (lastPlayheadSystem >= 0)
    {
        lastPlayheadSystem = -1;
        canvas->repaint();
    }
}
}
