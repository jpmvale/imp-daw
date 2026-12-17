#pragma once
#include <JuceHeader.h>
#include "ui/UiTimer.h"
#include "ui/AppState.h"
#include "ui/EditWatcher.h"
#include "model/ScoreLayout.h"
#include "model/Language.h"

namespace imp
{
    /** The "Partitura" tab: the selected MIDI clip (or the whole track) as sheet music.
        Click on the staff to write notes with the chosen value, click a note to select it,
        drag it or use the arrows to move it, Delete to remove. Exports PDF and MusicXML. */
    class NotationView : public juce::Component,
                         private juce::ChangeListener,
                         private UiTimer
    {
    public:
        explicit NotationView (AppState&);
        ~NotationView() override;

        void resized() override;
        void paint (juce::Graphics&) override;
        bool keyPressed (const juce::KeyPress&) override;

        /** Opens a MusicXML score as new tracks (also used by Arquivo > Importar partitura). */
        static void importScore (AppState&, const juce::File&);
        static void chooseScoreToImport (AppState&, std::shared_ptr<juce::FileChooser>&);

    private:
        class Canvas;
        class FigureButton;

        AppState& state;
        te::MidiClip::Ptr clip;
        te::StepClip::Ptr stepClip;   ///< shown, edited in the step sequencer
        te::EditItemID trackID;
        bool wholeTrack = false;
        double grid = 0.25;
        Notation::Value inputValue = Notation::Value::quarter;
        bool inputDot = false;
        float zoom = 1.0f;

        Notation::Score score;
        std::unique_ptr<Notation::ScoreLayout> layout;
        juce::Array<te::MidiNote*> selected;
        juce::String signature;   // song settings the score depends on

        std::unique_ptr<Canvas> canvas;
        juce::Viewport viewport;
        juce::Label titleLabel, keyLabel, emptyLabel, hintLabel;
        juce::ComboBox modeBox, clefBox, gridBox;
        juce::OwnedArray<FigureButton> figures;
        juce::TextButton zoomOut { "-" }, zoomIn { "+" }, exportButton { "Exportar"_t };
        TreeWatcher watcher;
        std::shared_ptr<juce::FileChooser> chooser;
        int lastPlayheadSystem = -1;

        te::AudioTrack* getTrack() const;
        te::MidiClip* getClip() const;
        bool canEdit() const   { return ! wholeTrack && getClip() != nullptr; }
        void setClip (te::Clip*);
        void rebuild();
        juce::String currentSignature() const;
        void updateControls();
        void layoutCanvas();
        double playheadBeat() const;

        // Editing
        void clicked (juce::Point<float>, const juce::ModifierKeys&);
        void dragged (juce::Point<float>);
        void released();
        te::MidiNote* noteForSource (int source) const;
        void addNote (const Notation::ScoreLayout::Place&);
        void moveSelected (int diatonicSteps, int semitones, double beats);
        void deleteSelected();
        void preview (int pitch);
        te::MidiNote* dragNote = nullptr;
        int dragPitch = -1;

        void showExportMenu();
        void exportPdf();
        void exportMusicXml (bool wholeSong);

        int clefSetting() const;
        void setClefSetting (int);

        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        void timerCallback() override;
        friend class Canvas;
    };
}
