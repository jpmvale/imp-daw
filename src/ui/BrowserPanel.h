#pragma once
#include <JuceHeader.h>
#include "ui/AppState.h"
#include "model/Language.h"
#include "model/SampleLibrary.h"
#include "ui/SampleLibraryView.h"

namespace imp
{
    /** Side panel with the sound library (search, tags, favourites) and the computer's
        folders: click to hear, drag onto a track or a Session View slot, double-click
        to add to the selected track. */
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

        void showLibrary (bool);
        bool isShowingLibrary() const      { return libraryShowing; }
        SampleLibrary::Library* getLibrary() const   { return library.get(); }

        // For the interface test
        std::unique_ptr<SampleLibrary::Library> library;
        std::unique_ptr<SampleLibraryView> libraryView;
        juce::TextButton libraryTab, foldersTab;
        juce::ToggleButton tempoButton;
        bool isPreviewPlaying() const      { return transport.isPlaying(); }
        double getPreviewLengthSeconds() const  { return transport.getLengthInSeconds(); }

    private:
        AppState& state;
        bool libraryShowing = true;
        int previewGeneration = 0;
        std::unique_ptr<juce::MemoryAudioSource> memorySource;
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
        void preview (const juce::File&, double fileBpm = 0.0);
        void playBuffer (juce::AudioBuffer<float>, double sampleRate);
        void stopPreview();

        void selectionChanged() override;
        void fileClicked (const juce::File&, const juce::MouseEvent&) override;
        void fileDoubleClicked (const juce::File&) override;
        void browserRootChanged (const juce::File&) override {}
    };
}
