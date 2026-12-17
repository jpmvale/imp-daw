#pragma once
#include <JuceHeader.h>
#include "model/SampleLibrary.h"

namespace imp
{
    /** The browser's library: search, category, kind and favourites over the Imp's
        sounds and the user's folders. Click to hear, drag to a track, double-click to add. */
    class SampleLibraryView : public juce::Component,
                              private juce::ListBoxModel
    {
    public:
        SampleLibraryView (SampleLibrary::Library&, const juce::String& dragDescription);
        ~SampleLibraryView() override;

        void resized() override;
        void paint (juce::Graphics&) override;

        /** Runs the search again (the library changed, or the text). */
        void update();

        std::function<void (const SampleLibrary::Entry&)> onPreview, onChosen;

        /** The list: a drag that starts here carries its selected file. */
        struct List : public juce::ListBox
        {
            using juce::ListBox::ListBox;
            std::function<juce::File()> getDragFile;
        };

        // For the interface test
        juce::TextEditor searchBox;
        juce::ComboBox categoryBox, kindBox;
        juce::TextButton favouritesButton { juce::String::fromUTF8 ("★") }, foldersButton;
        List list;
        juce::Label statusLabel;
        const juce::Array<SampleLibrary::Entry>& getResults() const   { return results; }

    private:
        SampleLibrary::Library& library;
        juce::String dragDescription;
        juce::Array<SampleLibrary::Entry> results;
        std::shared_ptr<juce::FileChooser> chooser;
        int lastCount = -1;

        SampleLibrary::Query getQuery() const;
        void showFoldersMenu();

        int getNumRows() override;
        void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
        void listBoxItemClicked (int row, const juce::MouseEvent&) override;
        void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;
        juce::var getDragSourceDescription (const juce::SparseSet<int>&) override;
        juce::String getTooltipForRow (int row) override;
    };
}
