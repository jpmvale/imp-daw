#include "ui/Tutorial.h"
#include "ui/Theme.h"
#include "ui/ManualView.h"
#include "model/Language.h"

namespace imp
{
juce::Component* findComponentById (juce::Component& root, const juce::String& id)
{
    if (root.getComponentID() == id && root.isShowing())
        return &root;
    for (auto* child : root.getChildren())
        if (auto* found = findComponentById (*child, id))
            return found;
    return nullptr;
}

//==============================================================================
TutorialOverlay::Bubble::Bubble()
{
    nextButton.setButtonText ("Próximo"_t);
    closeButton.setButtonText ("Sair do tutorial"_t);
    addAndMakeVisible (nextButton);
    addAndMakeVisible (closeButton);
}

int TutorialOverlay::Bubble::getHeightFor (int width) const
{
    juce::TextLayout l;
    l.createLayout (formatMarked (text, 15.0f, Colours::text, Colours::accent), (float) width - 28.0f);
    return (int) l.getHeight() + 24 + 22 + 40;
}

void TutorialOverlay::Bubble::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (Colours::panelLight);
    g.fillRoundedRectangle (r, 8.0f);
    g.setColour (Colours::accent);
    g.drawRoundedRectangle (r, 8.0f, 2.0f);
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText (counter, 14, 8, getWidth() - 28, 16, juce::Justification::centredLeft);
    layout.draw (g, { 14.0f, 30.0f, (float) getWidth() - 28.0f, layout.getHeight() });
}

void TutorialOverlay::Bubble::resized()
{
    layout.createLayout (formatMarked (text, 15.0f, Colours::text, Colours::accent), (float) getWidth() - 28.0f);
    auto row = getLocalBounds().reduced (12, 10).removeFromBottom (28);
    nextButton.setBounds (row.removeFromRight (110));
    row.removeFromRight (8);
    closeButton.setBounds (row.removeFromLeft (juce::jmin (150, row.getWidth())));
}

//==============================================================================
TutorialOverlay::TutorialOverlay (Tutorial t) : tutorial (std::move (t))
{
    setInterceptsMouseClicks (false, true);
    setWantsKeyboardFocus (false);
    addAndMakeVisible (bubble);
    bubble.nextButton.onClick = [this] { next(); };
    bubble.closeButton.onClick = [this] { close(); };
    showStep();
    startTimerHz (10);
}

TutorialOverlay::~TutorialOverlay()
{
    stopTimer();
}

juce::String TutorialOverlay::getStepText() const
{
    return juce::isPositiveAndBelow (step, (int) tutorial.steps.size()) ? tutorial.steps[(size_t) step].text : juce::String();
}

void TutorialOverlay::showStep()
{
    const auto& s = tutorial.steps[(size_t) step];
    const bool last = step == (int) tutorial.steps.size() - 1;
    bubble.text = s.text;
    bubble.counter = tutorial.title + "  " + juce::String (step + 1) + "/" + juce::String ((int) tutorial.steps.size());
    // A step with a condition moves on by itself; Next stays to skip it
    bubble.nextButton.setButtonText (last ? "Terminar"_t : s.done != nullptr ? "Pular"_t : "Próximo"_t);
    bubble.closeButton.setVisible (! last);
    target = s.target != nullptr ? s.target() : nullptr;
    placeBubble();
    repaint();
}

void TutorialOverlay::next()
{
    if (step + 1 >= (int) tutorial.steps.size())
    {
        close();
        return;
    }
    ++step;
    showStep();
}

void TutorialOverlay::close()
{
    if (finished)
        return;
    finished = true;
    stopTimer();
    setVisible (false);
    if (auto callback = onClose)   // may delete this
        callback();
}

void TutorialOverlay::resized()
{
    placeBubble();
}

void TutorialOverlay::placeBubble()
{
    const auto bounds = getLocalBounds().reduced (10);
    targetArea = {};
    if (target != nullptr && target->isShowing() && getParentComponent() != nullptr)
        targetArea = getLocalArea (target.getComponent(), target->getLocalBounds()).getIntersection (getLocalBounds());

    const int w = juce::jmin (360, juce::jmax (200, bounds.getWidth()));
    bubble.text = getStepText();
    const int h = bubble.getHeightFor (w);
    juce::Rectangle<int> r (w, h);
    if (targetArea.isEmpty())
        r = r.withCentre (bounds.getCentre());
    else if (bounds.getBottom() - targetArea.getBottom() >= h + 14)
        r = r.withPosition (targetArea.getCentreX() - w / 2, targetArea.getBottom() + 14);
    else if (targetArea.getY() - bounds.getY() >= h + 14)
        r = r.withPosition (targetArea.getCentreX() - w / 2, targetArea.getY() - 14 - h);
    else if (bounds.getRight() - targetArea.getRight() >= w + 14)
        r = r.withPosition (targetArea.getRight() + 14, targetArea.getCentreY() - h / 2);
    else if (targetArea.getX() - bounds.getX() >= w + 14)
        r = r.withPosition (targetArea.getX() - 14 - w, targetArea.getCentreY() - h / 2);
    else   // a big target (a whole view): the bubble goes inside it, at the bottom right
        r = r.withPosition (targetArea.getRight() - w - 14, targetArea.getBottom() - h - 14);
    bubble.setBounds (r.constrainedWithin (bounds));
    bubble.resized();
    bubble.repaint();
}

void TutorialOverlay::paint (juce::Graphics& g)
{
    juce::Path dim;
    dim.addRectangle (getLocalBounds().toFloat());
    if (! targetArea.isEmpty())
    {
        dim.addRoundedRectangle (targetArea.toFloat().expanded (4.0f), 6.0f);
        dim.setUsingNonZeroWinding (false);
    }
    g.setColour (juce::Colours::black.withAlpha (0.38f));
    g.fillPath (dim);
    if (! targetArea.isEmpty())
    {
        g.setColour (Colours::accent);
        g.drawRoundedRectangle (targetArea.toFloat().expanded (4.0f), 6.0f, 2.5f);
    }
}

void TutorialOverlay::timerCallback()
{
    if (finished)
        return;
    const auto& s = tutorial.steps[(size_t) step];
    if (s.done != nullptr && s.done())
    {
        next();
        return;
    }
    // The target can change (a view rebuilt, a tab opened): follow it
    auto* now = s.target != nullptr ? s.target() : nullptr;
    juce::Rectangle<int> area;
    if (now != nullptr && now->isShowing())
        area = getLocalArea (now, now->getLocalBounds()).getIntersection (getLocalBounds());
    if (now != target.getComponent() || area != targetArea)
    {
        target = now;
        placeBubble();
        repaint();
    }
}
}
