#include "ui/SpectrumView.h"
#include "ui/Theme.h"
#include "ui/Strings.h"
#include "model/Language.h"

namespace imp
{
namespace SpectrumDraw
{
float Range::xOf (juce::Rectangle<float> plot, float hz) const
{
    return plot.getX() + plot.getWidth() * std::log (std::max (hz, 1.0f) / minHz) / std::log (maxHz / minHz);
}

float Range::yOf (juce::Rectangle<float> plot, float db) const
{
    return plot.getY() + plot.getHeight() * juce::jlimit (0.0f, 1.0f, (topDb - db) / (topDb - bottomDb));
}

void paintGrid (juce::Graphics& g, juce::Rectangle<float> plot, const Range& range, bool labels)
{
    g.setFont (juce::FontOptions (11.0f));
    for (float hz : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
    {
        const float x = range.xOf (plot, hz);
        g.setColour (Colours::gridWeak);
        g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
        if (labels)
        {
            g.setColour (Colours::textDim);
            g.drawText (hz >= 1000.0f ? juce::String ((int) (hz / 1000.0f)) + "k" : juce::String ((int) hz),
                        juce::Rectangle<float> (x - 20.0f, plot.getBottom() + 1.0f, 40.0f, 13.0f), juce::Justification::centred);
        }
    }
    for (float db = range.topDb - 15.0f; db > range.bottomDb; db -= 15.0f)
    {
        g.setColour (Colours::gridWeak);
        g.drawHorizontalLine ((int) range.yOf (plot, db), plot.getX(), plot.getRight());
    }
}

void paintCurve (juce::Graphics& g, juce::Rectangle<float> plot, const Spectrum::Analyser& analyser, const Range& range,
                 juce::Colour colour, float fillAlpha, float lineWidth)
{
    if (plot.getWidth() < 4.0f)
        return;
    juce::Path path, line;
    bool started = false;
    for (int px = 0; px <= (int) plot.getWidth(); px += 2)
    {
        const float hz = range.minHz * std::pow (range.maxHz / range.minHz, (float) px / plot.getWidth());
        const float x = plot.getX() + (float) px, y = range.yOf (plot, analyser.levelAt (hz));
        if (! started) { path.startNewSubPath (x, plot.getBottom()); line.startNewSubPath (x, y); started = true; }
        path.lineTo (x, y);
        line.lineTo (x, y);
    }
    path.lineTo (plot.getRight(), plot.getBottom());
    path.closeSubPath();

    if (fillAlpha > 0.0f)
    {
        g.setColour (colour.withAlpha (fillAlpha));
        g.fillPath (path);
    }
    g.setColour (colour);
    g.strokePath (line, juce::PathStrokeType (lineWidth));
}
}

//==============================================================================
SpectrumCard::SpectrumCard (AppState& s, SpectrumPlugin& p) : state (s), plugin (&p)
{
    compareBox.setTooltip ("Mostra o espectro de outra faixa (que também tenha um analisador) por cima deste"_t);
    compareBox.onChange = [this]
    {
        auto sp = getPlugin();
        if (sp == nullptr) return;
        const int i = compareBox.getSelectedItemIndex() - 1;
        state.edit().getUndoManager().beginNewTransaction();
        sp->compareTrack = juce::isPositiveAndBelow (i, compareTracks.size()) ? compareTracks[i]->itemID.toString() : juce::String();
        other.clear();
    };
    addAndMakeVisible (compareBox);
    refreshCompareBox();
    startUiTimer (30);
}

SpectrumCard::~SpectrumCard() = default;

SpectrumPlugin* SpectrumCard::getOther() const
{
    auto sp = getPlugin();
    if (sp == nullptr || sp->compareTrack.get().isEmpty())
        return nullptr;
    for (auto t : te::getAllTracks (state.edit()))
        if (t->itemID.toString() == sp->compareTrack.get())
            return Spectrum::getOnTrack (*t);
    return nullptr;
}

void SpectrumCard::refreshCompareBox()
{
    auto sp = getPlugin();
    if (sp == nullptr) return;
    auto tracks = Spectrum::getTracksWithAnalyser (state.edit(), sp->getOwnerTrack());
    bool same = tracks.size() == compareTracks.size();
    for (int i = 0; same && i < tracks.size(); ++i)
        same = compareTracks[i].get() == tracks[i];
    if (! same)
    {
        compareTracks.clear();
        compareBox.clear (juce::dontSendNotification);
        compareBox.addItem ("Comparar com..."_t, 1);
        for (int i = 0; i < tracks.size(); ++i)
        {
            compareTracks.add (tracks[i]);
            compareBox.addItem (tracks[i]->getName(), i + 2);
        }
    }
    int selected = 0;
    otherName = {};
    for (int i = 0; i < compareTracks.size(); ++i)
        if (compareTracks[i]->itemID.toString() == sp->compareTrack.get())
        {
            selected = i + 1;
            otherName = compareTracks[i]->getName();
        }
    compareBox.setSelectedItemIndex (selected, juce::dontSendNotification);
    compareBox.setEnabled (! compareTracks.isEmpty());
}

void SpectrumCard::timerCallback()
{
    auto sp = getPlugin();
    if (sp == nullptr || ! isShowing())
        return;
    refreshCompareBox();
    const bool playing = state.edit().getTransport().isPlaying();
    if (! own.pull (*sp) && ! playing)
        own.decay();
    if (auto o = getOther())
    {
        if (! other.pull (*o) && ! playing)
            other.decay();
    }
    repaint();
}

void SpectrumCard::resized()
{
    compareBox.setBounds (getLocalBounds().removeFromTop (24).removeFromRight (170).reduced (0, 1));
}

void SpectrumCard::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().withTrimmedTop (28).toFloat();
    g.setColour (Colours::background);
    g.fillRoundedRectangle (area, 4.0f);
    auto plot = area.reduced (6.0f).withTrimmedBottom (14.0f);

    SpectrumDraw::Range range;
    SpectrumDraw::paintGrid (g, plot, range);
    if (getOther() != nullptr)
        SpectrumDraw::paintCurve (g, plot, other, range, Colours::accent, 0.12f, 1.2f);
    SpectrumDraw::paintCurve (g, plot, own, range, Colours::accentBlue);

    g.setFont (juce::FontOptions (11.0f));
    auto legend = getLocalBounds().removeFromTop (24).toFloat();
    g.setColour (Colours::accentBlue);
    auto sp = getPlugin();
    g.drawText (sp != nullptr && sp->getOwnerTrack() != nullptr ? sp->getOwnerTrack()->getName() : juce::String(),
                legend.removeFromLeft (110.0f), juce::Justification::centredLeft);
    if (otherName.isNotEmpty())
    {
        g.setColour (Colours::accent);
        g.drawText (otherName, legend.removeFromLeft (110.0f), juce::Justification::centredLeft);
    }
}
}
