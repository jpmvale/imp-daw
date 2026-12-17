#include "ui/ManualView.h"
#include "ui/Theme.h"
#include "model/Language.h"
#include "model/SampleLibrary.h"

namespace imp
{
juce::AttributedString formatMarked (const juce::String& marked, float fontSize, juce::Colour colour, juce::Colour strong)
{
    juce::AttributedString s;
    s.setWordWrap (juce::AttributedString::byWord);
    bool bold = false, code = false;
    juce::String run;
    auto flush = [&]
    {
        if (run.isEmpty())
            return;
        auto font = juce::FontOptions (fontSize, bold ? juce::Font::bold : juce::Font::plain);
        if (code)
            font = juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), fontSize * 0.95f, juce::Font::plain);
        s.append (run, juce::Font (font), bold || code ? strong : colour);
        run.clear();
    };
    for (int i = 0; i < marked.length(); ++i)
    {
        if (marked[i] == '*' && marked[i + 1] == '*')
        {
            flush();
            bold = ! bold;
            ++i;
        }
        else if (marked[i] == '`')
        {
            flush();
            code = ! code;
        }
        else
            run += marked[i];
    }
    flush();
    return s;
}

//==============================================================================
static constexpr float margin = 28.0f, bodySize = 15.0f;

void ManualPage::setChapter (const Manual::Chapter* c, const juce::StringArray& highlight)
{
    chapter = c;
    highlightWords = highlight;
    layout (getWidth() > 0 ? getWidth() : 600);
}

void ManualPage::layout (int width)
{
    laid.clear();
    const float textWidth = juce::jmax (200.0f, (float) width - 2.0f * margin);
    float y = 22.0f;
    if (chapter == nullptr)
    {
        setSize (width, 100);
        return;
    }
    title.createLayout (formatMarked (chapter->title, 26.0f, Colours::text, Colours::text), textWidth);
    y += title.getHeight() + 14.0f;

    auto matches = [this] (const juce::String& text)
    {
        if (highlightWords.isEmpty())
            return false;
        const auto t = SampleLibrary::normalise (Manual::plain (text));
        for (auto& w : highlightWords)
            if (! t.contains (w))
                return false;
        return true;
    };

    for (auto& b : chapter->blocks)
    {
        Laid l;
        l.block = &b;
        l.highlighted = matches (b.text);
        using T = Manual::Block::Type;
        if (b.type == T::heading)
        {
            y += 10.0f;
            l.text.createLayout (formatMarked (b.text, 18.0f, Colours::accent, Colours::accent), textWidth);
            l.area = { margin, y, textWidth, l.text.getHeight() };
            y += l.text.getHeight() + 8.0f;
        }
        else if (b.type == T::tableHeader || b.type == T::tableRow)
        {
            const float first = juce::jmin (220.0f, textWidth * 0.35f);
            const bool header = b.type == T::tableHeader;
            float h = 0.0f;
            for (int i = 0; i < b.cells.size(); ++i)
            {
                juce::TextLayout cell;
                const auto colour = header ? Colours::textDim : (i == 0 ? Colours::accentBlue : Colours::text);
                cell.createLayout (formatMarked (b.cells[i], bodySize - 1.0f, colour, Colours::text),
                                   i == 0 ? first - 12.0f : textWidth - first);
                h = juce::jmax (h, cell.getHeight());
                l.cells.push_back (std::move (cell));
            }
            l.area = { margin, y, textWidth, h + 8.0f };
            y += h + 8.0f;
        }
        else
        {
            const float indent = b.type == T::paragraph ? 0.0f : 22.0f;
            l.text.createLayout (formatMarked (b.text, bodySize, Colours::text.withAlpha (0.92f), Colours::text), textWidth - indent);
            l.area = { margin + indent, y, textWidth - indent, l.text.getHeight() };
            y += l.text.getHeight() + (b.type == T::paragraph ? 12.0f : 7.0f);
        }
        laid.push_back (std::move (l));
    }
    setSize (width, (int) y + 30);
    repaint();
}

int ManualPage::getBlockY (int block) const
{
    if (juce::isPositiveAndBelow (block, (int) laid.size()))
        return (int) laid[(size_t) block].area.getY();
    return 0;
}

void ManualPage::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);
    if (chapter == nullptr)
        return;
    title.draw (g, { margin, 22.0f, (float) getWidth() - 2.0f * margin, title.getHeight() });

    using T = Manual::Block::Type;
    for (auto& l : laid)
    {
        if (l.highlighted)
        {
            g.setColour (Colours::accent.withAlpha (0.14f));
            g.fillRoundedRectangle (l.area.expanded (8.0f, 3.0f), 4.0f);
        }
        if (l.block->type == T::bullet)
        {
            g.setColour (Colours::accent);
            g.fillEllipse (l.area.getX() - 14.0f, l.area.getY() + bodySize * 0.5f - 2.0f, 5.0f, 5.0f);
        }
        else if (l.block->type == T::numbered)
        {
            g.setColour (Colours::accent);
            g.setFont (juce::FontOptions (bodySize, juce::Font::bold));
            g.drawText (juce::String (l.block->number) + ".", juce::Rectangle<float> (l.area.getX() - 22.0f, l.area.getY(), 20.0f, bodySize + 4.0f),
                        juce::Justification::topLeft);
        }
        if (l.block->type == T::tableHeader || l.block->type == T::tableRow)
        {
            const float first = juce::jmin (220.0f, l.area.getWidth() * 0.35f);
            for (size_t i = 0; i < l.cells.size(); ++i)
                l.cells[i].draw (g, { l.area.getX() + (i == 0 ? 0.0f : first), l.area.getY() + 4.0f,
                                      i == 0 ? first - 12.0f : l.area.getWidth() - first, l.cells[i].getHeight() });
            g.setColour (Colours::outline);
            g.drawHorizontalLine ((int) l.area.getBottom(), l.area.getX(), l.area.getRight());
        }
        else
            l.text.draw (g, l.area);
    }
}

//==============================================================================
ManualView::ManualView (std::vector<TutorialInfo> t) : tutorials (std::move (t))
{
    searchBox.setTextToShowWhenEmpty ("Buscar no manual"_t, Colours::textDim);
    searchBox.setFont (juce::FontOptions (14.0f));
    searchBox.setColour (juce::TextEditor::backgroundColourId, Colours::panelLight);
    searchBox.setColour (juce::TextEditor::outlineColourId, Colours::outline);
    searchBox.onTextChange = [this] { updateSearch(); };
    addAndMakeVisible (searchBox);

    list.setModel (this);
    list.setRowHeight (30);
    list.setColour (juce::ListBox::backgroundColourId, Colours::panel);
    addAndMakeVisible (list);

    tutorialsLabel.setText ("Tutoriais (passo a passo, no próprio Imp)"_t, juce::dontSendNotification);
    tutorialsLabel.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    tutorialsLabel.setColour (juce::Label::textColourId, Colours::textDim);
    addAndMakeVisible (tutorialsLabel);
    for (auto& info : tutorials)
    {
        auto b = tutorialButtons.add (new juce::TextButton (info.title));
        b->setTooltip (info.description);
        b->onClick = [this, id = info.id] { if (onStartTutorial) onStartTutorial (id); };
        addAndMakeVisible (b);
    }

    viewport.setViewedComponent (&page, false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);

    updateSearch();
    showChapter (0);
}

ManualView::~ManualView()
{
    list.setModel (nullptr);
}

void ManualView::updateSearch()
{
    const auto& chapters = Manual::get();
    listed.clear();
    if (searchBox.getText().trim().isEmpty())
    {
        for (int i = 0; i < (int) chapters.size(); ++i)
            listed.push_back ({ i, -1, 0 });
    }
    else
        listed = Manual::search (chapters, searchBox.getText());
    list.updateContent();
    list.repaint();

    // Searching shows the best chapter right away, at the first place that has the words
    if (! listed.empty() && searchBox.getText().trim().isNotEmpty())
        showChapter (listed[0].chapter, listed[0].block);
    else if (! listed.empty())
        for (int row = 0; row < (int) listed.size(); ++row)
            if (listed[(size_t) row].chapter == current)
                list.selectRow (row, true, true);
}

void ManualView::showChapter (int chapter, int block)
{
    const auto& chapters = Manual::get();
    if (! juce::isPositiveAndBelow (chapter, (int) chapters.size()))
        return;
    current = chapter;
    auto words = juce::StringArray::fromTokens (SampleLibrary::normalise (searchBox.getText()), " ,.;:!?\"'()", {});
    words.removeEmptyStrings();
    page.setChapter (&chapters[(size_t) chapter], words);
    page.layout (viewport.getMaximumVisibleWidth() > 0 ? viewport.getMaximumVisibleWidth() : 600);
    viewport.setViewPosition (0, block >= 0 ? juce::jmax (0, page.getBlockY (block) - 40) : 0);
    for (int row = 0; row < (int) listed.size(); ++row)
        if (listed[(size_t) row].chapter == chapter)
        {
            list.selectRow (row, true, true);
            break;
        }
}

void ManualView::resized()
{
    auto r = getLocalBounds();
    auto left = r.removeFromLeft (240).reduced (8);
    searchBox.setBounds (left.removeFromTop (30));
    left.removeFromTop (6);
    auto bottom = left.removeFromBottom (24 + 34 * (int) tutorials.size());
    tutorialsLabel.setBounds (bottom.removeFromTop (22));
    for (auto* b : tutorialButtons)
        b->setBounds (bottom.removeFromTop (34).reduced (0, 3));
    list.setBounds (left.withTrimmedBottom (6));
    viewport.setBounds (r);
    page.layout (viewport.getMaximumVisibleWidth());
}

void ManualView::paint (juce::Graphics& g)
{
    g.fillAll (Colours::panel);
    g.setColour (Colours::background);   // under a short chapter too
    g.fillRect (viewport.getBounds());
}

int ManualView::getNumRows()   { return (int) listed.size(); }

void ManualView::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (! juce::isPositiveAndBelow (row, (int) listed.size()))
        return;
    const auto& chapters = Manual::get();
    const auto c = listed[(size_t) row].chapter;
    if (selected)
        g.fillAll (Colours::accent.withAlpha (0.3f));
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (14.0f));
    g.drawText (chapters[(size_t) c].title, 10, 0, width - 14, height, juce::Justification::centredLeft, true);
}

void ManualView::selectedRowsChanged (int row)
{
    if (juce::isPositiveAndBelow (row, (int) listed.size()) && listed[(size_t) row].chapter != current)
        showChapter (listed[(size_t) row].chapter, listed[(size_t) row].block);
}

//==============================================================================
ManualWindow::ManualWindow (std::vector<TutorialInfo> tutorials)
    : DocumentWindow ("Manual do Imp"_t, Colours::panel, DocumentWindow::allButtons, true)
{
    auto content = std::make_unique<ManualView> (std::move (tutorials));
    view = content.get();
    setContentOwned (content.release(), false);
    setUsingNativeTitleBar (true);
    setResizable (true, false);
    setResizeLimits (640, 400, 4000, 4000);
    centreWithSize (960, 680);
}
}
