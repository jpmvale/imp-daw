#pragma once
#include <JuceHeader.h>
#include "ui/AppState.h"
#include "ui/EditWatcher.h"
#include "model/Scales.h"
#include "model/NoteExpression.h"
#include "model/MidiEdit.h"

namespace imp
{
    class PianoRoll;

    /** The note grid of the piano roll (plus velocity lane). Coordinates are beats
        from the start of the clip's content. */
    class NoteGrid : public juce::Component
    {
    public:
        explicit NoteGrid (PianoRoll&);
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;
        bool keyPressed (const juce::KeyPress&) override;

    private:
        PianoRoll& roll;
        enum class Mode { none, move, resize, velocity, controller, eraseController, expression, eraseExpression,
                          envelope, eraseEnvelope } mode = Mode::none;
        te::MidiNote* dragNote = nullptr;
        te::MidiNote* exprNote = nullptr;     // the note whose MPE expression is being drawn
        float lastExprValue = 0.0f;
        double lastCtrlBeat = 0;
        int lastCtrlValue = 0;
        float lastEnvValue = 0.0f;
        int hoverValue = -1;
        void paintEnvelopeLane (juce::Graphics&, te::MidiClip&, juce::Rectangle<float> lane, juce::Colour);
        float laneYToEnvelope (float y) const;
        void paintControllerLane (juce::Graphics&, te::MidiClip&, juce::Rectangle<float> lane, juce::Colour);
        void paintExpressionLane (juce::Graphics&, te::MidiClip&, juce::Rectangle<float> lane, juce::Colour);
        void paintGhostNotes (juce::Graphics&, te::MidiClip&, float gridH);
        te::MidiNote* expressionNoteAt (te::MidiClip&, double beat) const;
        float laneYToExpression (float y) const;
        float expressionToLaneY (float v) const;
        double dragStartBeat = 0, dragStartLen = 0;
        int dragStartPitch = 0, dragStartVel = 0;

        // Several notes dragged together: where each was when the drag began
        struct NoteOrigin { te::MidiNote* note; double start, length; int pitch; };
        std::vector<NoteOrigin> dragGroup;

        // Lasso (Shift + drag on empty space)
        bool lassoActive = false;
        juce::Point<float> lassoStart, lassoEnd;
        juce::Array<te::MidiNote*> lassoBase;
        void updateLasso();

        te::MidiNote* noteAt (juce::Point<float>, bool* nearEnd = nullptr) const;
        void preview (int pitch, int velocity);
    };

    class PianoKeys : public juce::Component
    {
    public:
        explicit PianoKeys (PianoRoll& r) : roll (r) {}
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
    private:
        PianoRoll& roll;
        int down = -1;
    };

    class PianoRoll : public juce::Component,
                      private juce::ChangeListener,
                      private juce::Timer,
                      private juce::ScrollBar::Listener
    {
    public:
        explicit PianoRoll (AppState&);
        ~PianoRoll() override;

        void resized() override;
        void paint (juce::Graphics&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

        void setClip (te::MidiClip*);
        te::MidiClip* getClip() const;

        AppState& state;

        // Geometry
        static constexpr int keysWidth = 60, velocityHeight = 84;
        int laneType = -1;   ///< MidiEdit::velocityLane, a controller type, or an MPE lane
        static constexpr int mpePitchLane = -10, mpePressureLane = -11, mpeTimbreLane = -12;
        static bool isExpressionLane (int t)            { return t <= mpePitchLane && t >= mpeTimbreLane; }
        static NoteExpression::Type expressionType (int t)
        {
            return t == mpePressureLane ? NoteExpression::Type::pressure
                 : t == mpeTimbreLane   ? NoteExpression::Type::timbre : NoteExpression::Type::pitch;
        }
        static constexpr float pitchLaneRange = 12.0f;   ///< the pitch lane shows +-12 semitones
        // Clip envelopes: lane envelopeLaneBase - i draws envelopeTargets[i] (a track parameter)
        static constexpr int envelopeLaneBase = -100;
        static bool isEnvelopeLane (int t)              { return t <= envelopeLaneBase; }
        juce::Array<te::AutomatableParameter::Ptr> envelopeTargets;
        te::AutomatableParameter* getEnvelopeParam() const
        {
            const int i = envelopeLaneBase - laneType;
            return isEnvelopeLane (laneType) && juce::isPositiveAndBelow (i, envelopeTargets.size()) ? envelopeTargets[i].get() : nullptr;
        }
        double pixelsPerBeat = 80.0;
        float rowHeight = 14.0f;
        double scrollBeats = 0.0;
        float scrollY = 0.0f;
        double gridBeats = 0.25;
        double lastNoteLength = 0.25;
        te::MidiNote* selectedNote = nullptr;            ///< the note last clicked (shown in the lanes)
        juce::Array<te::MidiNote*> selectedNotes;         ///< every selected note, selectedNote included

        /** The selected notes that still exist in the clip. */
        juce::Array<te::MidiNote*> getSelection() const;
        bool isSelected (const te::MidiNote* n) const     { return n != nullptr && (n == selectedNote || selectedNotes.contains (const_cast<te::MidiNote*> (n))); }
        void selectOnly (te::MidiNote* n)                 { selectedNote = n; selectedNotes.clearQuick(); if (n != nullptr) selectedNotes.add (n); }
        void setSelection (const juce::Array<te::MidiNote*>& notes)
        {
            selectedNotes = notes;
            if (! notes.contains (selectedNote)) selectedNote = notes.isEmpty() ? nullptr : notes.getFirst();
        }
        /** Pastes copied notes at the playhead (inside the clip) or after the selection. */
        void pasteNotes();
        static MidiEdit::NoteClipboard& noteClipboard()   { static MidiEdit::NoteClipboard cb; return cb; }

        float beatToX (double b) const     { return (float) ((b - scrollBeats) * pixelsPerBeat); }
        double xToBeat (float x) const     { return scrollBeats + x / pixelsPerBeat; }
        // Rows: every pitch, or only the song scale's when folded. Pitches off a folded
        // scale sit on the row of the nearest scale note.
        std::vector<int> rows;
        int rowOfPitch[128] {};
        Scales::Scale scale;
        bool foldToScale = false;
        void updateRows();
        float contentHeight() const        { return (float) rows.size() * rowHeight; }
        float pitchToY (int p) const       { return (float) rowOfPitch[juce::jlimit (0, 127, p)] * rowHeight - scrollY; }
        int yToPitch (float y) const
        {
            const int i = juce::jlimit (0, (int) rows.size() - 1, (int) std::floor ((y + scrollY) / rowHeight));
            return rows[(size_t) i];
        }
        /** Where a dragged or new note lands: on the scale when there is one. */
        int fitPitch (int p) const         { return Scales::snap (scale, p); }

        // Ghost notes of other tracks
        enum class Ghosts { off, all, chosen };
        Ghosts ghosts = Ghosts::off;
        juce::Array<te::EditItemID> ghostTracks;
        double snap (double beat) const    { return gridBeats > 0 ? std::floor (beat / gridBeats + 1e-6) * gridBeats : beat; }
        double clipLengthBeats() const;
        double playheadBeat() const;
        juce::UndoManager* undo() const    { return &state.edit().getUndoManager(); }
        void previewNote (int pitch, int velocity, bool on);

    private:
        te::MidiClip::Ptr clip;
        NoteGrid grid { *this };
        PianoKeys keys { *this };
        juce::ScrollBar hScroll { false }, vScroll { true };
        /** The lane chooser: its list of clip envelopes is refreshed each time it opens. */
        struct LaneBox : public juce::ComboBox
        {
            std::function<void()> beforePopup;
            void showPopup() override   { if (beforePopup) beforePopup(); juce::ComboBox::showPopup(); }
        };
        juce::ComboBox gridBox;
        LaneBox laneBox;
        void refreshLaneBox();
        juce::TextButton quantiseButton { "Quantizar" }, lengthButton { "Tamanho" }, chordsButton { "Acordes" },
                         scaleButton { "Escala" }, ghostButton { "Outras faixas" }, mpeButton { "MPE" },
                         grooveButton { "Groove" }, toolsButton { "Ferramentas" };
        juce::Label clipLabel, emptyLabel;
        TreeWatcher watcher;

        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        void timerCallback() override;
        void scrollBarMoved (juce::ScrollBar*, double) override;
        void updateScrollBars();
        void showQuantiseMenu();
        void showLengthMenu();
        void showChordsMenu();
        void showScaleMenu();
        void showGhostMenu();
        void showMPEMenu();
        void showToolsMenu();
        void updateToolbar();
        void setFold (bool);
        void centreOnNotes();
        bool centreOnNotesPending = false;
        friend class NoteGrid;
        friend class PianoKeys;
        friend class UiSelfTest;
    };
}
