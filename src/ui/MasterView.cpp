#include "ui/MasterView.h"
#include "ui/Theme.h"
#include "ui/Strings.h"
#include "model/Mastering.h"
#include "ui/SurroundUI.h"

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

    targetLabel.setText ("Meta de loudness", juce::dontSendNotification);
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
                             "até a música chegar na meta escolhida."_u);
    masterButton.onClick = [this] { runMastering(); };
    addAndMakeVisible (masterButton);

    removeButton.setButtonText ("Tirar masterização"_u);
    removeButton.onClick = [this]
    {
        Mastering::remove (state.project);
        resultLabel.setText ("Masterização retirada. O limiter voltou ao ganho de 0 dB."_u, juce::dontSendNotification);
        updateButtons();
    };
    addAndMakeVisible (removeButton);

    resetButton.setButtonText ("Zerar medição"_u);
    resetButton.setTooltip ("Começa a medir o loudness integrado de novo (também zera ao dar play)."_u);
    resetButton.onClick = [this]
    {
        if (auto m = state.project.getLoudnessMeter())
            m->requestReset();
    };
    addAndMakeVisible (resetButton);

    resultLabel.setJustificationType (juce::Justification::topLeft);
    resultLabel.setColour (juce::Label::textColourId, Colours::textDim);
    resultLabel.setText ("Dê play para medir. O integrado é o número que os serviços de streaming usam."_u,
                         juce::dontSendNotification);
    addAndMakeVisible (resultLabel);

    surroundPanel = std::make_unique<SurroundMasterPanel> (state);
    addAndMakeVisible (*surroundPanel);

    updateButtons();
    startTimerHz (30);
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
    masterButton.setButtonText (wasMastered ? "Masterizar de novo" : "Masterizar");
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
        resultLabel.setText ("Mixagem: "_u + num (r.mixLufs) + " LUFS. Agora: " + num (r.finalLufs) + " LUFS, pico "
                               + num (r.finalPeakDb) + " dB.\n"
                             + (Surround::isOn (state.edit())
                                    ? "Em surround entra só o limiter (o EQ e o compressor do master são estéreo): "_u + signedDb (r.limiterGainDb) + ".\n"
                                    : "Graves " + signedDb (r.lowShelfDb) + ", agudos " + signedDb (r.highShelfDb)
                                        + ", limiter " + signedDb (r.limiterGainDb) + ".\n")
                             + "Mudou a mixagem? Masterize de novo para acertar a meta."_u,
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
    const bool playing = state.edit().getTransport().isPlaying();

    if (numNew > 0)
    {
        for (int i = 0; i < numNew; ++i)
        {
            ring[(size_t) ringPos] = incoming[(size_t) i];
            ringPos = (ringPos + 1) % fftSize;
        }

        for (int i = 0; i < fftSize; ++i)
            fftData[(size_t) i] = ring[(size_t) ((ringPos + i) % fftSize)];
        std::fill (fftData.begin() + fftSize, fftData.end(), 0.0f);
        window.multiplyWithWindowingTable (fftData.data(), (size_t) fftSize);
        fft.performFrequencyOnlyForwardTransform (fftData.data());

        // A sine at full scale reads 0 dB; tilted by 3 dB per octave around 1 kHz so a balanced mix looks flat
        const float scale = 4.0f / (float) fftSize;
        for (int k = 1; k < fftSize / 2; ++k)
        {
            const float hz = (float) (k * sampleRate / fftSize);
            const float db = juce::Decibels::gainToDecibels (fftData[(size_t) k] * scale, -120.0f)
                             + 3.0f * std::log2 (std::max (hz, 1.0f) / 1000.0f);
            auto& s = spectrum[(size_t) k];
            s = db > s ? db : s + (db - s) * 0.25f;
        }
    }
    else if (! playing)
    {
        for (auto& s : spectrum)
            s = std::max (-120.0f, s - 2.0f);
    }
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
    value (r.removeFromTop (58), "Integrado", text (integrated, "LUFS"), intColour, 34.0f);

    auto pair = r.removeFromTop (42);
    value (pair.removeFromLeft (pair.getWidth() / 2), "Curto prazo (3 s)", text (shortTerm, "LUFS"), Colours::text, 18.0f);
    value (pair, "Momentâneo"_u, text (momentary, "LUFS"), Colours::text, 18.0f);

    const int secs = (int) seconds;
    pair = r.removeFromTop (42);
    value (pair.removeFromLeft (pair.getWidth() / 2), "Pico", text (peak, "dB"),
           peak > target.ceilingDb ? Colours::record : Colours::text, 18.0f);
    value (pair, "Medido", juce::String (secs / 60) + ":" + juce::String (secs % 60).paddedLeft ('0', 2), Colours::text, 18.0f);

    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText ("Meta " + num (target.lufs) + " LUFS, teto " + num (target.ceilingDb) + " dB",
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

    const float minHz = 20.0f, maxHz = 20000.0f, topDb = 0.0f, bottomDb = -90.0f;
    auto xOf = [&] (float hz) { return plot.getX() + plot.getWidth() * std::log (hz / minHz) / std::log (maxHz / minHz); };
    auto yOf = [&] (float db) { return plot.getY() + plot.getHeight() * juce::jlimit (0.0f, 1.0f, (topDb - db) / (topDb - bottomDb)); };

    g.setFont (juce::FontOptions (11.0f));
    for (float hz : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
    {
        const float x = xOf (hz);
        g.setColour (Colours::gridWeak);
        g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
        g.setColour (Colours::textDim);
        g.drawText (hz >= 1000.0f ? juce::String ((int) (hz / 1000.0f)) + "k" : juce::String ((int) hz),
                    juce::Rectangle<float> (x - 20.0f, plot.getBottom() + 1.0f, 40.0f, 13.0f), juce::Justification::centred);
    }
    for (float db = -15.0f; db > bottomDb; db -= 15.0f)
    {
        g.setColour (Colours::gridWeak);
        g.drawHorizontalLine ((int) yOf (db), plot.getX(), plot.getRight());
    }

    // One point per pixel column: the loudest bin under it
    juce::Path path, line;
    const int bins = fftSize / 2;
    bool started = false;
    for (int px = 0; px <= (int) plot.getWidth(); px += 2)
    {
        const float hz = minHz * std::pow (maxHz / minHz, (float) px / plot.getWidth());
        int k0 = (int) std::floor (hz * 0.944f * fftSize / sampleRate), k1 = (int) std::ceil (hz * 1.059f * fftSize / sampleRate);
        k0 = juce::jlimit (1, bins - 1, k0);
        k1 = juce::jlimit (k0, bins - 1, k1);
        double power = 0.0;
        for (int k = k0; k <= k1; ++k)
            power += std::pow (10.0, spectrum[(size_t) k] / 10.0);
        const float db = (float) (10.0 * std::log10 (std::max (1.0e-12, power / (k1 - k0 + 1))));
        const float x = plot.getX() + (float) px, y = yOf (db);
        if (! started) { path.startNewSubPath (x, plot.getBottom()); line.startNewSubPath (x, y); started = true; }
        path.lineTo (x, y);
        line.lineTo (x, y);
    }
    path.lineTo (plot.getRight(), plot.getBottom());
    path.closeSubPath();

    g.setColour (Colours::accentBlue.withAlpha (0.25f));
    g.fillPath (path);
    g.setColour (Colours::accentBlue);
    g.strokePath (line, juce::PathStrokeType (1.4f));

    g.setColour (Colours::textDim);
    g.drawText ("Espectro do master"_u, area.reduced (10, 6), juce::Justification::topRight);
}
}
