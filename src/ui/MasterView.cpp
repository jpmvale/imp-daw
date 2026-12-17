#include "ui/MasterView.h"
#include "ui/SpectrumView.h"
#include "ui/Theme.h"
#include "ui/Strings.h"
#include "model/Mastering.h"
#include "ui/SurroundUI.h"
#include "model/Language.h"

namespace imp
{
static const juce::Identifier targetProperty ("impLoudnessTarget");

static juce::String num (float v, int decimals = 1)
{
    return juce::String (v, decimals).replaceCharacter ('.', ',');
}

static juce::String signedDb (float v)
{
    return (v > 0.05f ? "+" : "") + num (v) + " dB";
}

MasterView::MasterView (AppState& s) : state (s)
{
    titleLabel.setText ("Master", juce::dontSendNotification);
    titleLabel.setFont (juce::FontOptions (18.0f, juce::Font::bold));
    addAndMakeVisible (titleLabel);

    targetLabel.setText ("Meta de loudness"_t, juce::dontSendNotification);
    targetLabel.setColour (juce::Label::textColourId, Colours::textDim);
    addAndMakeVisible (targetLabel);

    int id = 1;
    for (auto& t : Loudness::getTargets())
        targetBox.addItem (t.name, id++);
    targetBox.setSelectedItemIndex (juce::jlimit (0, targetBox.getNumItems() - 1,
                                                  (int) state.edit().state.getProperty (targetProperty, 0)),
                                    juce::dontSendNotification);
    targetBox.onChange = [this]
    {
        state.edit().state.setProperty (targetProperty, targetBox.getSelectedItemIndex(), nullptr);
        repaint();
    };
    addAndMakeVisible (targetBox);

    masterButton.setTooltip ("Ouve a mixagem e coloca no master um EQ suave, um compressor de mix e o limiter, "
                             "até a música chegar na meta escolhida."_t);
    masterButton.onClick = [this] { runMastering(); };
    addAndMakeVisible (masterButton);
    masterButton.setComponentID ("masterize");   // tutorial target

    removeButton.setButtonText ("Tirar masterização"_t);
    removeButton.onClick = [this]
    {
        Mastering::remove (state.project);
        resultLabel.setText ("Masterização retirada. O limiter voltou ao ganho de 0 dB."_t, juce::dontSendNotification);
        updateButtons();
    };
    addAndMakeVisible (removeButton);

    resetButton.setButtonText ("Zerar medição"_t);
    resetButton.setTooltip ("Começa a medir o loudness integrado de novo (também zera ao dar play)."_t);
    resetButton.onClick = [this]
    {
        if (auto m = state.project.getLoudnessMeter())
            m->requestReset();
    };
    addAndMakeVisible (resetButton);

    resultLabel.setJustificationType (juce::Justification::topLeft);
    resultLabel.setColour (juce::Label::textColourId, Colours::textDim);
    resultLabel.setText ("Dê play para medir. O integrado é o número que os serviços de streaming usam."_t,
                         juce::dontSendNotification);
    addAndMakeVisible (resultLabel);

    surroundPanel = std::make_unique<SurroundMasterPanel> (state);
    addAndMakeVisible (*surroundPanel);

    updateButtons();
    startUiTimer (30);
}

MasterView::~MasterView() = default;

const Loudness::Target& MasterView::currentTarget() const
{
    const auto& targets = Loudness::getTargets();
    return targets[(size_t) juce::jlimit (0, (int) targets.size() - 1, targetBox.getSelectedItemIndex())];
}

void MasterView::updateButtons()
{
    wasMastered = Mastering::isMastered (state.project);
    removeButton.setEnabled (wasMastered);
    masterButton.setButtonText (wasMastered ? "Masterizar de novo"_t : "Masterizar"_t);
}

void MasterView::runMastering()
{
    const auto& target = currentTarget();
    state.edit().getTransport().stop (false, false);
    juce::MouseCursor::showWaitCursor();
    Mastering::Report r;
    auto result = Mastering::master (state.project, target, &r);
    juce::MouseCursor::hideWaitCursor();

    if (result.failed())
        resultLabel.setText (result.getErrorMessage(), juce::dontSendNotification);
    else
        resultLabel.setText ("Mixagem: "_t + num (r.mixLufs) + " LUFS. Agora: "_t + num (r.finalLufs) + " LUFS, pico "_t
                               + num (r.finalPeakDb) + " dB.\n"
                             + (Surround::isOn (state.edit())
                                    ? "Em surround entra só o limiter (o EQ e o compressor do master são estéreo): "_t + signedDb (r.limiterGainDb) + ".\n"
                                    : "Graves "_t + signedDb (r.lowShelfDb) + ", agudos "_t + signedDb (r.highShelfDb)
                                        + ", limiter "_t + signedDb (r.limiterGainDb) + ".\n")
                             + "Mudou a mixagem? Masterize de novo para acertar a meta."_t,
                             juce::dontSendNotification);
    updateButtons();
}

void MasterView::timerCallback()
{
    if (Mastering::isMastered (state.project) != wasMastered)
        updateButtons();

    // The project may have been replaced (new/open): read the target again
    const int stored = juce::jlimit (0, targetBox.getNumItems() - 1, (int) state.edit().state.getProperty (targetProperty, 0));
    if (stored != targetBox.getSelectedItemIndex())
        targetBox.setSelectedItemIndex (stored, juce::dontSendNotification);

    auto meter = state.project.getLoudnessMeter();
    int numNew = 0;
    if (meter != nullptr)
    {
        // The meter sits before the master fader (Tracktion applies it last): add the fader's gain
        auto fader = state.edit().getMasterVolumePlugin();
        const float offset = fader != nullptr ? fader->getVolumeDb() : 0.0f;
        auto shifted = [offset] (float v) { return v <= -99.0f ? v : v + offset; };
        momentary = shifted (meter->getMomentary());
        shortTerm = shifted (meter->getShortTerm());
        integrated = shifted (meter->getIntegrated());
        peak = shifted (meter->getPeakDb());
        seconds = meter->getSecondsMeasured();
        sampleRate = meter->getSampleRate();
        numNew = meter->readSamples (incoming.data(), (int) incoming.size());
    }

    if (! isShowing())
        return;

    updateSpectrum (numNew);
    repaint();
}

void MasterView::updateSpectrum (int numNew)
{
    if (numNew > 0)
        analyser.push (incoming.data(), numNew, sampleRate);
    else if (! state.edit().getTransport().isPlaying())
        analyser.decay();
}

juce::Rectangle<int> MasterView::readoutArea() const
{
    return getLocalBounds().reduced (12).withTrimmedTop (40).withWidth (240);
}

juce::Rectangle<int> MasterView::surroundArea() const
{
    auto r = getLocalBounds().reduced (12).withTrimmedTop (40);
    r.removeFromLeft (252);
    return r.removeFromLeft (surroundPanel != nullptr ? surroundPanel->getPreferredWidth() : 220);
}

juce::Rectangle<int> MasterView::spectrumArea() const
{
    auto r = getLocalBounds().reduced (12).withTrimmedTop (40);
    r.removeFromLeft (252 + surroundArea().getWidth() + 12);
    r.removeFromRight (312);
    return r;
}

void MasterView::resized()
{
    auto r = getLocalBounds().reduced (12);
    auto top = r.removeFromTop (30);
    titleLabel.setBounds (top.removeFromLeft (200));
    resetButton.setBounds (readoutArea().withTrimmedTop (196).removeFromTop (26).withWidth (140));
    surroundPanel->setBounds (surroundArea());

    auto side = r.withTrimmedTop (28).removeFromRight (300);
    targetLabel.setBounds (side.removeFromTop (22));
    targetBox.setBounds (side.removeFromTop (28));
    side.removeFromTop (10);
    auto buttons = side.removeFromTop (32);
    masterButton.setBounds (buttons.removeFromLeft (140));
    buttons.removeFromLeft (8);
    removeButton.setBounds (buttons);
    side.removeFromTop (10);
    resultLabel.setBounds (side);
}

void MasterView::paint (juce::Graphics& g)
{
    g.fillAll (Colours::panel);
    paintReadouts (g, readoutArea());
    paintSpectrum (g, spectrumArea());
}

void MasterView::paintReadouts (juce::Graphics& g, juce::Rectangle<int> area)
{
    const auto& target = currentTarget();
    auto text = [] (float v, const char* unit) { return (v <= -99.0f ? juce::String ("--") : num (v)) + " " + unit; };
    auto value = [&g] (juce::Rectangle<int> r, const juce::String& name, const juce::String& v, juce::Colour c, float size)
    {
        g.setColour (Colours::textDim);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (name, r.removeFromTop (16), juce::Justification::left);
        g.setColour (c);
        g.setFont (juce::FontOptions (size, juce::Font::bold));
        g.drawText (v, r, juce::Justification::topLeft);
    };

    auto r = area;
    juce::Colour intColour = Colours::text;
    if (integrated > -99.0f)
        intColour = std::abs (integrated - target.lufs) <= 1.0f ? juce::Colour (0xff66bb6a)
                  : integrated > target.lufs ? Colours::accent : Colours::text;
    value (r.removeFromTop (58), "Integrado"_t, text (integrated, "LUFS"), intColour, 34.0f);

    auto pair = r.removeFromTop (42);
    value (pair.removeFromLeft (pair.getWidth() / 2), "Curto prazo (3 s)"_t, text (shortTerm, "LUFS"), Colours::text, 18.0f);
    value (pair, "Momentâneo"_t, text (momentary, "LUFS"), Colours::text, 18.0f);

    const int secs = (int) seconds;
    pair = r.removeFromTop (42);
    value (pair.removeFromLeft (pair.getWidth() / 2), "Pico"_t, text (peak, "dB"),
           peak > target.ceilingDb ? Colours::record : Colours::text, 18.0f);
    value (pair, "Medido"_t, juce::String (secs / 60) + ":" + juce::String (secs % 60).paddedLeft ('0', 2), Colours::text, 18.0f);

    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText ("Meta "_t + num (target.lufs) + " LUFS, teto "_t + num (target.ceilingDb) + " dB",
                r.removeFromTop (18), juce::Justification::left);

    // Short-term against the target, as a bar from -40 to 0 LUFS
    auto bar = r.removeFromTop (18).withTrimmedTop (6).toFloat();
    g.setColour (Colours::panelLight);
    g.fillRoundedRectangle (bar, 3.0f);
    auto toX = [bar] (float lufs) { return bar.getX() + bar.getWidth() * juce::jlimit (0.0f, 1.0f, (lufs + 40.0f) / 40.0f); };
    if (shortTerm > -99.0f)
    {
        g.setColour (Colours::accentBlue);
        g.fillRoundedRectangle (bar.withRight (toX (shortTerm)), 3.0f);
    }
    g.setColour (Colours::text);
    g.fillRect (juce::Rectangle<float> (toX (target.lufs) - 1.0f, bar.getY() - 3.0f, 2.0f, bar.getHeight() + 6.0f));
}

void MasterView::paintSpectrum (juce::Graphics& g, juce::Rectangle<int> area)
{
    if (area.getWidth() < 60 || area.getHeight() < 60)
        return;

    g.setColour (Colours::background);
    g.fillRoundedRectangle (area.toFloat(), 4.0f);
    auto plot = area.reduced (8).withTrimmedBottom (14).toFloat();

    SpectrumDraw::Range range;
    SpectrumDraw::paintGrid (g, plot, range);
    SpectrumDraw::paintCurve (g, plot, analyser, range, Colours::accentBlue);

    g.setColour (Colours::textDim);
    g.drawText ("Espectro do master"_t, area.reduced (10, 6), juce::Justification::topRight);
}
}
