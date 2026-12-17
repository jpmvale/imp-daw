#pragma once
#include <JuceHeader.h>
#include "ui/UiTimer.h"
#include "ui/AppState.h"
#include "ui/EditWatcher.h"
#include "model/PitchEdit.h"
#include "model/Language.h"

namespace imp
{
    /** "Afinação" tab: the notes sung in the selected audio clip as blobs on a piano grid.
        Drag a note up or down to change its pitch (snaps to semitones, Alt = free), double-click
        to put it exactly on its nearest note, correct everything to a key and scale, and flatten
        vibrato. Every change renders a new file; the original stays untouched. */
    class PitchEditorView : public juce::Component,
                            private juce::ChangeListener,
                            private UiTimer
    {
    public:
        explicit PitchEditorView (AppState&);
        ~PitchEditorView() override;

        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
        bool keyPressed (const juce::KeyPress&) override;

    private:
        AppState& state;
        te::WaveAudioClip::Ptr clip;
        TreeWatcher watcher;
        juce::ThreadPool pool { 1 };
        int analysisGeneration = 0;

        juce::AudioBuffer<float> original;
        PitchEdit::Analysis analysis;
        std::vector<PitchEdit::Note> notes;
        juce::Array<int> selected;
        bool analysing = false;
        juce::File analysedFile;
        juce::String problem;   // why the clip can't be edited

        // View: source seconds across, MIDI notes up
        double viewStart = 0.0, viewLength = 1.0;
        int lowNote = 48, highNote = 72;

        // Dragging
        enum class Drag { none, notes, box };
        Drag drag = Drag::none;
        std::vector<PitchEdit::Note> notesAtDragStart;
        int dragNote = -1;
        juce::Rectangle<int> box;
        int hoverNote = -1;

        juce::Label titleLabel, messageLabel, keyLabel, flattenLabel, strengthLabel;
        juce::ComboBox keyBox, scaleBox;
        juce::Slider strengthSlider, flattenSlider;
        juce::TextButton correctButton { "Corrigir na escala"_t }, resetButton { "Zerar notas"_t },
                         revertButton { "Voltar ao original"_t }, fixButton;

        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        void timerCallback() override;
        void setClip (te::WaveAudioClip*);
        void startAnalysis();
        void loadNotes();
        void commit();
        void fitView();
        void updateControls();
        juce::Array<int> targetNotes() const;   // selection, or every note

        juce::Rectangle<int> gridArea() const;
        float timeToX (double sourceSeconds) const;
        double xToTime (float x) const;
        float midiToY (double midi) const;
        double yToMidi (float y) const;
        juce::Rectangle<float> noteBounds (const PitchEdit::Note&) const;
        int noteAt (juce::Point<float>) const;
        double clipOffset() const;   // source seconds where the clip starts playing
    };
}
