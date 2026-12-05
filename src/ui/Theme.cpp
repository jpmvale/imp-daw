#include "ui/Theme.h"

namespace imp
{
Theme::Theme()
{
    auto scheme = getDarkColourScheme();
    scheme.setUIColour (ColourScheme::windowBackground, Colours::background);
    scheme.setUIColour (ColourScheme::widgetBackground, Colours::panelLight);
    scheme.setUIColour (ColourScheme::menuBackground, Colours::panel);
    scheme.setUIColour (ColourScheme::outline, Colours::outline);
    scheme.setUIColour (ColourScheme::defaultText, Colours::text);
    scheme.setUIColour (ColourScheme::defaultFill, Colours::accent);
    scheme.setUIColour (ColourScheme::highlightedText, juce::Colours::black);
    scheme.setUIColour (ColourScheme::highlightedFill, Colours::accent);
    scheme.setUIColour (ColourScheme::menuText, Colours::text);
    setColourScheme (scheme);

    setColour (juce::ResizableWindow::backgroundColourId, Colours::background);
    setColour (juce::TextButton::buttonColourId, Colours::panelLight);
    setColour (juce::TextButton::buttonOnColourId, Colours::accent);
    setColour (juce::TextButton::textColourOffId, Colours::text);
    setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    setColour (juce::Slider::thumbColourId, Colours::accent);
    setColour (juce::Slider::rotarySliderFillColourId, Colours::accent);
    setColour (juce::Slider::rotarySliderOutlineColourId, Colours::outline);
    setColour (juce::Slider::trackColourId, Colours::accent);
    setColour (juce::Slider::backgroundColourId, Colours::outline);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxTextColourId, Colours::text);
    setColour (juce::Label::textColourId, Colours::text);
    setColour (juce::ComboBox::backgroundColourId, Colours::panelLight);
    setColour (juce::ComboBox::outlineColourId, Colours::outline);
    setColour (juce::PopupMenu::backgroundColourId, Colours::panel);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, Colours::accent);
    setColour (juce::TabbedComponent::backgroundColourId, Colours::panel);
    setColour (juce::TabbedComponent::outlineColourId, Colours::outline);
    setColour (juce::TabbedButtonBar::tabOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::ScrollBar::thumbColourId, Colours::gridStrong);
    setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, Colours::accent.withAlpha (0.8f));
    setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, Colours::accent.withAlpha (0.3f));
    setColour (juce::AlertWindow::backgroundColourId, Colours::panel);
}

void Theme::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& bg, bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    auto c = bg;
    if (down)      c = c.brighter (0.2f);
    else if (over) c = c.brighter (0.08f);
    g.setColour (c);
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (Colours::outline.withAlpha (b.getToggleState() ? 0.0f : 1.0f));
    g.drawRoundedRectangle (r, 4.0f, 1.0f);
}

juce::Font Theme::getTextButtonFont (juce::TextButton&, int buttonHeight)
{
    return juce::Font (juce::FontOptions (std::min (14.0f, (float) buttonHeight * 0.55f)));
}

void Theme::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                              float start, float end, juce::Slider& s)
{
    auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (3.0f);
    auto radius = std::min (bounds.getWidth(), bounds.getHeight()) / 2.0f;
    auto centre = bounds.getCentre();
    auto angle = start + pos * (end - start);
    const float lineW = std::max (2.0f, radius * 0.18f);

    juce::Path bg;
    bg.addCentredArc (centre.x, centre.y, radius - lineW, radius - lineW, 0.0f, start, end, true);
    g.setColour (Colours::outline);
    g.strokePath (bg, juce::PathStrokeType (lineW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Bipolar parameters (like pan) fill from the centre
    const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
    const float from = bipolar ? (start + end) / 2.0f : start;

    juce::Path arc;
    arc.addCentredArc (centre.x, centre.y, radius - lineW, radius - lineW, 0.0f, std::min (from, angle), std::max (from, angle), true);
    g.setColour (s.findColour (juce::Slider::rotarySliderFillColourId).withMultipliedAlpha (s.isEnabled() ? 1.0f : 0.4f));
    g.strokePath (arc, juce::PathStrokeType (lineW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    juce::Point<float> tip (centre.x + (radius - lineW * 2.2f) * std::sin (angle),
                            centre.y - (radius - lineW * 2.2f) * std::cos (angle));
    g.setColour (Colours::text);
    g.drawLine ({ centre, tip }, lineW * 0.8f);
}

void Theme::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                              float minPos, float maxPos, juce::Slider::SliderStyle style, juce::Slider& s)
{
    if (style != juce::Slider::LinearVertical && style != juce::Slider::LinearHorizontal)
    {
        LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, minPos, maxPos, style, s);
        return;
    }

    const bool vertical = style == juce::Slider::LinearVertical;
    auto r = juce::Rectangle<int> (x, y, w, h).toFloat();
    auto track = vertical ? r.withSizeKeepingCentre (4.0f, r.getHeight()) : r.withSizeKeepingCentre (r.getWidth(), 4.0f);
    g.setColour (Colours::outline);
    g.fillRoundedRectangle (track, 2.0f);

    g.setColour (s.findColour (juce::Slider::trackColourId));
    if (vertical) g.fillRoundedRectangle (track.withTop (pos), 2.0f);
    else          g.fillRoundedRectangle (track.withRight (pos), 2.0f);

    auto thumb = vertical ? juce::Rectangle<float> (std::min (r.getWidth(), 26.0f), 10.0f).withCentre ({ r.getCentreX(), pos })
                          : juce::Rectangle<float> (10.0f, std::min (r.getHeight(), 18.0f)).withCentre ({ pos, r.getCentreY() });
    g.setColour (Colours::text);
    g.fillRoundedRectangle (thumb, 2.0f);
    g.setColour (Colours::background);
    if (vertical) g.drawHorizontalLine ((int) pos, thumb.getX() + 3, thumb.getRight() - 3);
    else          g.drawVerticalLine ((int) pos, thumb.getY() + 3, thumb.getBottom() - 3);
}

int Theme::getTabButtonBestWidth (juce::TabBarButton& b, int depth)
{
    return juce::GlyphArrangement::getStringWidthInt (juce::Font (juce::FontOptions (14.0f)), b.getButtonText()) + depth * 2;
}

void Theme::drawTabButton (juce::TabBarButton& b, juce::Graphics& g, bool over, bool)
{
    auto r = b.getLocalBounds();
    const bool front = b.isFrontTab();
    g.setColour (front ? Colours::panelLight : (over ? Colours::panel.brighter (0.05f) : Colours::panel));
    g.fillRect (r);
    if (front)
    {
        g.setColour (Colours::accent);
        g.fillRect (r.removeFromBottom (2));
    }
    g.setColour (front ? Colours::text : Colours::textDim);
    g.setFont (juce::FontOptions (14.0f));
    g.drawText (b.getButtonText(), b.getLocalBounds(), juce::Justification::centred);
}
}
