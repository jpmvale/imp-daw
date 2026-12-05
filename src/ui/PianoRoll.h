#pragma once
#include <JuceHeader.h>
#include "ui/AppState.h"
#include "ui/EditWatcher.h"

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
        enum class Mode { none, move, resize, velocity, controller, eraseController } mode = Mode::none;
        te::MidiNote* dragNote = nullptr;
        double lastCtrlBeat = 0;
        int lastCtrlValue = 0;
        int hoverValue = -1;
        void paintControllerLane (juce::Graphics&, te::MidiClip&, juce::Rectangle<float> lane, juce::Colour);
        double dragStartBeat = 0, dragStartLen = 0;
        int dragStartPitch = 0, dragStartVel = 0;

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
        int laneType = -1;   ///< MidiEdit::velocityLane or a controller type
        double pixelsPerBeat = 80.0;
        float rowHeight = 14.0f;
        double scrollBeats = 0.0;
        float scrollY = 0.0f;
        double gridBeats = 0.25;
        double lastNoteLength = 0.25;
        te::MidiNote* selectedNote = nullptr;

        float beatToX (double b) const     { return (float) ((b - scrollBeats) * pixelsPerBeat); }
        double xToBeat (float x) const     { return scrollBeats + x / pixelsPerBeat; }
        float pitchToY (int p) const       { return (127 - p) * rowHeight - scrollY; }
        int yToPitch (float y) const       { return juce::jlimit (0, 127, 127 - (int) std::floor ((y + scrollY) / rowHeight)); }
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
        juce::ComboBox gridBox, laneBox;
        juce::TextButton quantiseButton { "Quantizar" }, lengthButton { "Tamanho do clipe" }, chordsButton { "Acordes" };
        juce::Label clipLabel, emptyLabel;
        TreeWatcher watcher;

        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        void timerCallback() override;
        void scrollBarMoved (juce::ScrollBar*, double) override;
        void updateScrollBars();
        void showQuantiseMenu();
        void showLengthMenu();
        void showChordsMenu();
        friend class NoteGrid;
    };
}
