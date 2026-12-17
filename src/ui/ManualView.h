#pragma once
#include <JuceHeader.h>
#include "model/Manual.h"

namespace imp
{
    /** Text with **bold** and `code` marks as an AttributedString. */
    juce::AttributedString formatMarked (const juce::String& marked, float fontSize, juce::Colour colour, juce::Colour strong);

    /** One chapter of the manual, laid out for the page's width. */
    class ManualPage : public juce::Component
    {
    public:
        void setChapter (const Manual::Chapter*, const juce::StringArray& highlight = {});
        void layout (int width);
        void paint (juce::Graphics&) override;
        int getBlockY (int block) const;

    private:
        struct Laid
        {
            const Manual::Block* block = nullptr;
            juce::TextLayout text;
            std::vector<juce::TextLayout> cells;
            juce::Rectangle<float> area;
            bool highlighted = false;
        };
        const Manual::Chapter* chapter = nullptr;
        juce::TextLayout title;
        std::vector<Laid> laid;
        juce::StringArray highlightWords;
    };

    struct TutorialInfo
    {
        juce::String id, title, description;
    };

    /** The manual: chapters on the left (or search results), the chapter on the right,
        and the tutorials under the chapters. */
    class ManualView : public juce::Component,
                       private juce::ListBoxModel
    {
    public:
        explicit ManualView (std::vector<TutorialInfo> tutorials);
        ~ManualView() override;

        void resized() override;
        void paint (juce::Graphics&) override;

        void showChapter (int chapter, int block = -1);
        int getChapterIndex() const            { return current; }
        std::function<void (const juce::String& tutorialId)> onStartTutorial;

        // For the interface test
        juce::TextEditor searchBox;
        juce::ListBox list;
        juce::OwnedArray<juce::TextButton> tutorialButtons;
        int getNumListed() const               { return (int) listed.size(); }
        void updateSearch();

    private:
        std::vector<TutorialInfo> tutorials;
        std::vector<Manual::Hit> listed;
        juce::Label tutorialsLabel;
        juce::Viewport viewport;
        ManualPage page;
        int current = -1;

        int getNumRows() override;
        void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
        void selectedRowsChanged (int row) override;
    };

    class ManualWindow : public juce::DocumentWindow
    {
    public:
        explicit ManualWindow (std::vector<TutorialInfo> tutorials);
        void closeButtonPressed() override   { setVisible (false); }
        ManualView& getView()                { return *view; }

    private:
        ManualView* view = nullptr;
    };
}
