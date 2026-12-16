#include "ui/UndoHistoryPanel.h"
#include "ui/Theme.h"
#include "model/UndoHistory.h"

namespace imp
{
UndoHistoryPanel::UndoHistoryPanel (Project& p) : project (p)
{
    title.setText (juce::String::fromUTF8 ("Clique num passo para voltar até ele"), juce::dontSendNotification);
    title.setColour (juce::Label::textColourId, Colours::textDim);
    title.setFont (juce::FontOptions (13.0f));
    addAndMakeVisible (title);

    list.setRowHeight (24);
    list.setColour (juce::ListBox::backgroundColourId, Colours::background);
    list.setColour (juce::ListBox::outlineColourId, Colours::outline);
    list.setOutlineThickness (1);
    addAndMakeVisible (list);

    refresh();
    startTimerHz (5);
}

void UndoHistoryPanel::paint (juce::Graphics& g)
{
    g.fillAll (Colours::panel);
}

void UndoHistoryPanel::resized()
{
    auto r = getLocalBounds().reduced (8);
    title.setBounds (r.removeFromTop (22));
    r.removeFromTop (4);
    list.setBounds (r);
}

void UndoHistoryPanel::refresh()
{
    if (! project.hasUndoHistory())   // between two projects
        return;
    auto& history = project.getUndoHistory();
    auto now = history.getSteps();
    const int index = history.getCurrentIndex();
    if (now == steps && index == current)
        return;
    steps = std::move (now);
    current = index;
    list.updateContent();
    list.repaint();
    list.scrollToEnsureRowIsOnscreen (current + 1);
}

int UndoHistoryPanel::getNumRows()
{
    return steps.size() + 1;
}

void UndoHistoryPanel::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool)
{
    const bool isCurrent = row == current + 1;
    const bool ahead = row > current + 1;
    if (isCurrent)
    {
        g.setColour (Colours::accent.withAlpha (0.22f));
        g.fillRect (0, 0, width, height);
        g.setColour (Colours::accent);
        g.fillRect (0, 0, 3, height);
    }

    auto r = juce::Rectangle<int> (0, 0, width, height).reduced (10, 0);
    g.setFont (juce::FontOptions (11.0f));
    g.setColour (Colours::textDim.withAlpha (ahead ? 0.5f : 0.9f));
    g.drawText (row == 0 ? juce::String() : juce::String (row), r.removeFromLeft (28), juce::Justification::centredLeft);

    const auto text = row == 0 ? juce::String::fromUTF8 ("Início") : steps[row - 1];
    g.setFont (juce::FontOptions (14.0f, row == 0 ? juce::Font::italic : juce::Font::plain));
    g.setColour (ahead ? Colours::textDim.withAlpha (0.6f) : isCurrent ? Colours::text : Colours::text.withAlpha (0.85f));
    g.drawText (text, r, juce::Justification::centredLeft, true);
}

void UndoHistoryPanel::listBoxItemClicked (int row, const juce::MouseEvent&)
{
    if (! project.hasUndoHistory())
        return;
    project.getUndoHistory().goTo (row - 1);
    refresh();
}

juce::String UndoHistoryPanel::getTooltipForRow (int row)
{
    if (row == current + 1) return juce::String::fromUTF8 ("Você está aqui");
    if (row == 0)           return juce::String::fromUTF8 ("Desfazer tudo o que está na lista");
    return row > current + 1 ? juce::String::fromUTF8 ("Refazer até este passo")
                             : juce::String::fromUTF8 ("Desfazer até este passo");
}

//==============================================================================
UndoHistoryWindow::UndoHistoryWindow (Project& p)
    : DocumentWindow (juce::String::fromUTF8 ("Histórico de ações"), Colours::panel, DocumentWindow::closeButton, true)
{
    auto content = std::make_unique<UndoHistoryPanel> (p);
    panel = content.get();
    setContentOwned (content.release(), false);
    setUsingNativeTitleBar (true);
    setResizable (true, false);
    setResizeLimits (220, 200, 800, 2000);
    centreWithSize (300, 460);
}
}
