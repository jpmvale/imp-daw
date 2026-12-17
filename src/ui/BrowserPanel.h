#pragma once
#include <JuceHeader.h>
#include "ui/AppState.h"
#include "model/Language.h"

namespace imp
{
    /** Side panel listing audio and MIDI files: click to hear, drag onto a track
        or a Session View slot, double-click to add to the selected track. */
    class BrowserPanel : public juce::Component,
                         private juce::FileBrowserListener
    {
    public:
        explicit BrowserPanel (AppState&);
        ~BrowserPanel() override;

        void paint (juce::Graphics&) override;
        void resized() override;

        /** Description used for drags that start in the browser. */
        static constexpr const char* dragDescription = "ImpBrowserFile";

        /** The file being dragged, if the drag came from a browser. */
        static juce::File getDraggedFile (const juce::DragAndDropTarget::SourceDetails&);

        static bool isAudioFile (const juce::File&);
        static bool isMidiFile (const juce::File&);

        /** Called on double-click: add the file to the project. */
        std::function<void (const juce::File&)> onFileChosen;

    private:
        AppState& state;
        juce::TimeSliceThread thread { "Imp browser" };
        juce::WildcardFileFilter filter { "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3;*.mid;*.midi", "*", "Audio e MIDI"_t };
        juce::DirectoryContentsList contents { &filter, thread };
        juce::FileTreeComponent tree { contents };
        juce::ComboBox placeBox;
        juce::ToggleButton previewButton;
        juce::Slider previewVolume;
        juce::Label titleLabel;
        juce::Array<juce::File> places;
        std::shared_ptr<juce::FileChooser> chooser;

        // Preview player
        juce::AudioFormatManager formats;
        juce::AudioSourcePlayer player;
        juce::AudioTransportSource transport;
        std::unique_ptr<juce::AudioFormatReaderSource> readerSource;

        void fillPlaces();
        void setFolder (const juce::File&);
        void chooseFolder();
        void preview (const juce::File&);
        void stopPreview();

        void selectionChanged() override;
        void fileClicked (const juce::File&, const juce::MouseEvent&) override;
        void fileDoubleClicked (const juce::File&) override;
        void browserRootChanged (const juce::File&) override {}
    };
}
