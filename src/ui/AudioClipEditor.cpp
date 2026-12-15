#include "ui/AudioClipEditor.h"
#include "ui/Theme.h"
#include "ui/Strings.h"
#include "model/AudioClips.h"
#include "model/ClipEdit.h"
#include "model/AudioQuantize.h"
#include "model/AudioWarp.h"
#include "model/ClipEnvelopes.h"
#include "ui/WarpView.h"

namespace imp
{
namespace A = AudioClips;

static void setupLabel (juce::Label& l, const juce::String& text)
{
    l.setText (text, juce::dontSendNotification);
    l.setColour (juce::Label::textColourId, Colours::textDim);
    l.setJustificationType (juce::Justification::centredLeft);
}

static void setupSlider (juce::Slider& s, double min, double max, double step, const juce::String& suffix)
{
    s.setSliderStyle (juce::Slider::LinearHorizontal);
    s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 70, 22);
    s.setRange (min, max, step);
    s.setTextValueSuffix (suffix);
}

AudioClipEditor::AudioClipEditor (AppState& s) : state (s)
{
    titleLabel.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    addAndMakeVisible (titleLabel);

    emptyLabel.setText ("Selecione um clipe de áudio na linha do tempo ou na Session View.\n"
                        "Para trazer um áudio, arraste um arquivo WAV/AIFF/FLAC/MP3 para uma faixa de áudio."_u,
                        juce::dontSendNotification);
    emptyLabel.setJustificationType (juce::Justification::centred);
    emptyLabel.setColour (juce::Label::textColourId, Colours::textDim);
    addAndMakeVisible (emptyLabel);

    setupLabel (bpmLabel, "BPM do áudio"_u);
    setupLabel (transposeLabel, "Transpor");
    setupLabel (gainLabel, "Ganho");
    setupLabel (fadeInLabel, "Fade in");
    setupLabel (fadeOutLabel, "Fade out");
    setupLabel (qualityLabel, "Qualidade");
    infoLabel.setColour (juce::Label::textColourId, Colours::textDim);
    infoLabel.setJustificationType (juce::Justification::centredRight);

    bpmSlider.setSliderStyle (juce::Slider::IncDecButtons);
    bpmSlider.setIncDecButtonsMode (juce::Slider::incDecButtonsDraggable_Vertical);
    bpmSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 70, 24);
    bpmSlider.setRange (40.0, 250.0, 0.01);
    bpmSlider.setTooltip ("Andamento original do arquivo. As linhas na forma de onda mostram as batidas.");

    setupSlider (transposeSlider, -24.0, 24.0, 1.0, " st");
    setupSlider (gainSlider, -30.0, 12.0, 0.1, " dB");
    setupSlider (fadeInSlider, 0.0, 4.0, 0.01, " s");
    setupSlider (fadeOutSlider, 0.0, 4.0, 0.01, " s");
    transposeSlider.setDoubleClickReturnValue (true, 0.0);
    gainSlider.setDoubleClickReturnValue (true, 0.0);

    detectButton.setButtonText ("Detectar");
    detectButton.setTooltip ("Analisa o áudio e estima o BPM"_u);
    halfButton.setTooltip ("Metade do BPM");
    doubleButton.setTooltip ("Dobro do BPM");

    qualityBox.addItem ("Alta (Signalsmith)", 1);
    qualityBox.addItem ("Leve (SoundTouch)", 2);
    qualityBox.setTooltip ("Algoritmo usado para esticar e transpor: o leve usa menos processador");

    followButton.setTooltip ("Estica o áudio para acompanhar o BPM do projeto sem mudar a altura (warp)"_u);
    loopButton.setTooltip ("Ao aumentar o clipe na linha do tempo, o áudio se repete"_u);

    for (juce::Component* c : std::initializer_list<juce::Component*> {
             &bpmLabel, &transposeLabel, &gainLabel, &fadeInLabel, &fadeOutLabel, &qualityLabel, &infoLabel,
             &followButton, &loopButton, &reverseButton, &bpmSlider, &transposeSlider, &gainSlider,
             &fadeInSlider, &fadeOutSlider, &detectButton, &halfButton, &doubleButton, &qualityBox })
        addChildComponent (c);

    auto edit = [this] (std::function<void (te::WaveAudioClip&)> fn)
    {
        if (clip == nullptr) return;
        state.edit().getUndoManager().beginNewTransaction();
        fn (*clip);
        refresh();
        repaint();
    };

    followButton.onClick   = [this, edit] { edit ([this] (auto& c) { A::setFollowTempo (c, followButton.getToggleState()); }); };
    loopButton.onClick     = [this, edit] { edit ([this] (auto& c) { A::setLooping (c, loopButton.getToggleState()); }); };
    reverseButton.onClick  = [this, edit] { edit ([this] (auto& c) { A::setReversed (c, reverseButton.getToggleState()); }); };
    bpmSlider.onValueChange = [this, edit] { edit ([this] (auto& c) { A::setSourceBpm (c, bpmSlider.getValue()); }); };
    detectButton.onClick   = [this, edit] { edit ([] (auto& c) { A::setSourceBpm (c, A::guessLoopBpm (c.edit.engine, c.getOriginalFile())); }); };
    halfButton.onClick     = [this, edit] { edit ([] (auto& c) { A::setSourceBpm (c, A::getSourceBpm (c) / 2.0); }); };
    doubleButton.onClick   = [this, edit] { edit ([] (auto& c) { A::setSourceBpm (c, A::getSourceBpm (c) * 2.0); }); };
    transposeSlider.onValueChange = [this, edit] { edit ([this] (auto& c) { A::setTranspose (c, (float) transposeSlider.getValue()); }); };
    gainSlider.onValueChange   = [this, edit] { edit ([this] (auto& c) { A::setGainDb (c, (float) gainSlider.getValue()); }); };
    fadeInSlider.onValueChange = [this, edit] { edit ([this] (auto& c) { A::setFadeIn (c, fadeInSlider.getValue()); }); };
    fadeOutSlider.onValueChange = [this, edit] { edit ([this] (auto& c) { A::setFadeOut (c, fadeOutSlider.getValue()); }); };
    qualityBox.onChange = [this, edit] { edit ([this] (auto& c) { A::setQuality (c, qualityBox.getSelectedId() == 2 ? A::Quality::light : A::Quality::high); }); };

    setupLabel (selectionLabel, {});
    cutButton.setTooltip (juce::String::fromUTF8 ("Tira o trecho selecionado e junta o resto"));
    silenceButton.setTooltip (juce::String::fromUTF8 ("Tira o trecho selecionado e deixa o espaço vazio"));
    keepButton.setTooltip (juce::String::fromUTF8 ("Fica só com o trecho selecionado"));
    normaliseButton.setTooltip (juce::String::fromUTF8 ("Leva o pico do trecho a -0,3 dB"));
    reverseRangeButton.setTooltip (juce::String::fromUTF8 ("Toca o trecho de trás para frente"));
    stripButton.setTooltip (juce::String::fromUTF8 ("Corta as partes quietas do clipe inteiro (abaixo de -45 dB por mais de 0,3 s)"));
    for (auto c : selectionControls())
        addChildComponent (c);

    cutButton.onClick       = [this] { applyToSelection ([] (auto& c, auto r) { return ClipEdit::removeRange (c, r, true); }); };
    silenceButton.onClick   = [this] { applyToSelection ([] (auto& c, auto r) { return ClipEdit::removeRange (c, r, false); }); };
    keepButton.onClick      = [this] { applyToSelection ([] (auto& c, auto r) { return ClipEdit::keepRange (c, r); }); };
    quieterButton.onClick   = [this] { applyToSelection ([] (auto& c, auto r) { return ClipEdit::changeGainInRange (c, r, -3.0f); }); };
    louderButton.onClick    = [this] { applyToSelection ([] (auto& c, auto r) { return ClipEdit::changeGainInRange (c, r, 3.0f); }); };
    normaliseButton.onClick = [this] { applyToSelection ([] (auto& c, auto r) { return ClipEdit::normaliseRange (c, r); }); };
    reverseRangeButton.onClick = [this] { applyToSelection ([] (auto& c, auto r) { return ClipEdit::reverseRange (c, r); }); };
    stripButton.onClick = [this]
    {
        if (clip == nullptr) return;
        state.edit().getUndoManager().beginNewTransaction();
        auto keep = clip;
        const int n = ClipEdit::removeSilences (*keep);
        if (n == 0)
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, juce::String::fromUTF8 ("Remover silêncios"),
                                                    juce::String::fromUTF8 ("Não achei partes quietas neste clipe."));
        selection = {};
        setClip (keep->getParent() != nullptr ? keep.get() : nullptr);
    };

    quantizeButton.setTooltip (juce::String::fromUTF8 ("Corta o clipe em cada batida e põe cada pedaço na grade"));
    quantizeButton.onClick = [this]
    {
        if (clip == nullptr) return;
        juce::PopupMenu m;
        struct Grid { const char* label; double beats; };
        static const Grid grids[] = { { "1/4", 1.0 }, { "1/8", 0.5 }, { "1/16", 0.25 } };
        for (auto& g : grids)
            m.addItem (juce::String ("Nas batidas de ") + g.label, [this, grid = g.beats]
            {
                if (clip == nullptr) return;
                state.edit().getUndoManager().beginNewTransaction();
                te::WaveAudioClip::Ptr keep = clip;
                auto pieces = AudioQuantize::quantize (*keep, grid);
                if (pieces.size() <= 1)
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, juce::String::fromUTF8 ("Quantizar áudio"),
                                                            juce::String::fromUTF8 ("Não achei batidas para alinhar neste clipe."));
                refresh();
                repaint();
            });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&quantizeButton));
    };

    // Warp markers
    warpView = std::make_unique<WarpView> (state);
    addChildComponent (*warpView);
    warpButton.setClickingTogglesState (true);
    warpButton.setTooltip ("Marcadores de warp: prenda cada batida do áudio no seu tempo e arraste para corrigir o ritmo sem cortar"_u);
    warpButton.onClick = [this] { setWarpMode (warpButton.getToggleState()); };
    warpGridButton.setTooltip ("Põe um marcador em cada batida do áudio e puxa para a grade (quantizar esticando, sem cortes)"_u);
    warpGridButton.onClick = [this]
    {
        if (clip == nullptr) return;
        juce::PopupMenu m;
        struct Grid { const char* label; double beats; };
        static const Grid grids[] = { { "1/4", 1.0 }, { "1/8", 0.5 }, { "1/16", 0.25 } };
        for (auto& g : grids)
            for (float strength : { 1.0f, 0.5f })
                m.addItem (juce::String ("Grade de ") + g.label + (strength < 1.0f ? juce::String::fromUTF8 (" (metade do caminho)") : juce::String()),
                           [this, grid = g.beats, strength]
                {
                    if (clip == nullptr) return;
                    juce::MouseCursor::showWaitCursor();
                    state.edit().getUndoManager().beginNewTransaction();
                    te::WaveAudioClip::Ptr keep = clip;
                    const bool ok = AudioWarp::warpToGrid (*keep, grid, strength, state.project.getAudioFolder());
                    juce::MouseCursor::hideWaitCursor();
                    if (! ok)
                        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Warp na grade",
                                                                juce::String::fromUTF8 ("Não achei batidas para alinhar neste clipe."));
                    warpView->syncFromClip();
                    refresh();
                    repaint();
                });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&warpGridButton));
    };
    warpRevertButton.setTooltip ("Volta ao áudio original, sem marcadores"_u);
    warpRevertButton.onClick = [this]
    {
        if (clip == nullptr) return;
        state.edit().getUndoManager().beginNewTransaction();
        AudioWarp::revert (*clip);
        warpView->syncFromClip();
        refresh();
        repaint();
    };
    for (auto b : { &warpButton, &warpGridButton, &warpRevertButton })
        addChildComponent (b);

    // Clip envelopes
    envelopeBox.setTooltip ("Envelope do clipe: um movimento de volume, pan ou de um botão dos efeitos que fica dentro do clipe e anda com ele"_u);
    envelopeBox.onChange = [this]
    {
        const int i = envelopeBox.getSelectedId() - 1000;
        envelopeTarget = juce::isPositiveAndBelow (i, envelopeTargets.size()) ? envelopeTargets[i] : ClipEnvelopes::Target();
        repaint();
    };
    addChildComponent (envelopeBox);

    watcher.onChange = [this] { refresh(); if (warpMode) warpView->syncFromClip(); repaint(); };
    state.addChangeListener (this);
    changeListenerCallback (nullptr);
    startTimerHz (4);
}

void AudioClipEditor::followSelection()
{
    auto selected = dynamic_cast<te::WaveAudioClip*> (state.getSelectedClip());
    if (selected != clip.get())
        setClip (selected);
}

void AudioClipEditor::visibilityChanged()
{
    if (isShowing())
        followSelection();
}

void AudioClipEditor::timerCallback()
{
    // Always show the selected audio clip, even if a selection message was missed
    // (seen on Windows, as in the piano roll: the tab showed no clip while one was selected)
    if (isShowing())
        if (auto selected = dynamic_cast<te::WaveAudioClip*> (state.getSelectedClip()); selected != nullptr && selected != clip.get())
            setClip (selected);
}

void AudioClipEditor::setWarpMode (bool on)
{
    warpMode = on && clip != nullptr;
    warpButton.setToggleState (warpMode, juce::dontSendNotification);
    warpView->setClip (warpMode ? clip.get() : nullptr);
    warpView->setVisible (warpMode);
    selection = {};
    refresh();
    resized();
    repaint();
}

//==============================================================================
te::AutomatableParameter* AudioClipEditor::getEnvelopeParam() const
{
    return clip != nullptr ? ClipEnvelopes::find (*clip, envelopeTarget) : nullptr;
}

void AudioClipEditor::refreshEnvelopeBox()
{
    const auto shown = envelopeTarget;
    envelopeBox.clear (juce::dontSendNotification);
    envelopeTargets.clear();
    envelopeBox.addItem ("Envelope do clipe: nenhum"_u, 1);
    if (clip != nullptr)
    {
        auto targets = ClipEnvelopes::getTargets (*clip);
        for (int i = 0; i < targets.size(); ++i)
        {
            envelopeTargets.add (ClipEnvelopes::Target::of (*targets[i]));
            const bool used = ClipEnvelopes::has (*clip, *targets[i]);
            envelopeBox.addItem (("Envelope: "_u) + (used ? juce::String::fromUTF8 ("\xe2\x97\x8f ") : juce::String()) + ClipEnvelopes::getName (*targets[i]), 1000 + i);
        }
    }
    envelopeTarget = {};
    int id = 1;
    for (int i = 0; i < envelopeTargets.size(); ++i)
        if (shown.paramID.isNotEmpty() && envelopeTargets[i] == shown) { id = 1000 + i; envelopeTarget = shown; }
    envelopeBox.setSelectedId (id, juce::dontSendNotification);
}

// The waveform and, under it, the clip envelope lane (when there is room for both)
static int envelopeLaneHeight (int total)
{
    return total >= 100 ? juce::jlimit (36, 64, total * 2 / 5) : 0;
}

bool AudioClipEditor::envelopeOverWaveform() const
{
    // Short screens (768 px tall laptops) have no room for a lane: the envelope is drawn over the waveform
    return envelopeLaneHeight (std::max (60, getHeight() - 206)) == 0;
}

juce::Rectangle<int> AudioClipEditor::envelopeArea() const
{
    auto r = getLocalBounds().reduced (10).withTrimmedTop (32).withHeight (std::max (60, getHeight() - 206));
    if (envelopeOverWaveform())
        return getEnvelopeParam() != nullptr ? r : juce::Rectangle<int>();
    return r.removeFromBottom (envelopeLaneHeight (r.getHeight()));
}

double AudioClipEditor::beatAtSource (double src) const
{
    if (clip == nullptr) return 0.0;
    auto& ts = state.edit().tempoSequence;
    const double ratio = A::getSourceSecondsPerEditSecond (*clip);
    const auto pos = clip->getPosition();
    const double from = pos.getOffset().inSeconds() * ratio;
    const auto editTime = pos.getStart() + te::TimeDuration::fromSeconds ((src - from) / ratio);
    const auto contentStart = pos.getStart() - pos.getOffset();
    return ts.toBeats (editTime).inBeats() - ts.toBeats (contentStart).inBeats();
}

double AudioClipEditor::sourceAtBeat (double beat) const
{
    if (clip == nullptr) return 0.0;
    auto& ts = state.edit().tempoSequence;
    const double ratio = A::getSourceSecondsPerEditSecond (*clip);
    const auto pos = clip->getPosition();
    const double from = pos.getOffset().inSeconds() * ratio;
    const auto contentStart = pos.getStart() - pos.getOffset();
    const auto editTime = ts.toTime (te::BeatPosition::fromBeats (ts.toBeats (contentStart).inBeats() + beat));
    return from + (editTime - pos.getStart()).inSeconds() * ratio;
}

void AudioClipEditor::paintEnvelope (juce::Graphics& g)
{
    auto lane = envelopeArea();
    if (lane.isEmpty() || clip == nullptr)
        return;
    if (! envelopeOverWaveform())
    {
        g.setColour (Colours::background);
        g.fillRoundedRectangle (lane.toFloat(), 4.0f);
    }
    auto envelopeParam = getEnvelopeParam();
    if (envelopeParam == nullptr)
    {
        g.setColour (Colours::textDim);
        g.setFont (juce::FontOptions (10.5f));
        g.drawText ("Escolha ao lado o que o envelope do clipe move (volume, pan, um efeito) e desenhe aqui"_u, lane.reduced (8, 4), juce::Justification::centredLeft);
        return;
    }

    auto area = lane.toFloat().reduced (0.0f, 6.0f);
    const auto wave = waveformArea();
    const double secs = A::getSourceSeconds (*clip);
    if (secs <= 0.0) return;
    auto xForSource = [&] (double t) { return (float) wave.getX() + (float) (t / secs) * (float) wave.getWidth(); };
    auto yFor = [&] (float v) { return area.getBottom() - area.getHeight() * v; };

    // Only over the part of the file that plays
    const double ratio = A::getSourceSecondsPerEditSecond (*clip);
    const double from = clip->getPosition().getOffset().inSeconds() * ratio;
    const double to = std::min (secs, from + clip->getPosition().getLength().inSeconds() * ratio);
    const bool has = ClipEnvelopes::has (*clip, *envelopeParam);
    const auto colour = has ? Colours::modulation : Colours::textDim;
    juce::Path p;
    bool started = false;
    for (float x = xForSource (from); x <= xForSource (to); x += 3.0f)
    {
        const double src = (x - (float) wave.getX()) / (float) wave.getWidth() * secs;
        const float y = yFor (ClipEnvelopes::getValueAt (*clip, *envelopeParam, beatAtSource (src)));
        if (! started) { p.startNewSubPath (x, y); started = true; } else p.lineTo (x, y);
    }
    g.setColour (colour);
    if (started)
    {
        juce::Path fill (p);
        fill.lineTo (xForSource (to), area.getBottom());
        fill.lineTo (xForSource (from), area.getBottom());
        fill.closeSubPath();
        g.setColour (colour.withAlpha (0.18f));
        g.fillPath (fill);
        g.setColour (colour);
        g.strokePath (p, juce::PathStrokeType (1.5f));
    }
    for (auto& pt : ClipEnvelopes::getPoints (*clip, *envelopeParam))
        g.fillEllipse (xForSource (sourceAtBeat (pt.first)) - 2.5f, yFor (pt.second) - 2.5f, 5.0f, 5.0f);

    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (10.0f));
    g.drawText (has ? ClipEnvelopes::getName (*envelopeParam) : ClipEnvelopes::getName (*envelopeParam) + juce::String::fromUTF8 ("  (desenhe com o mouse; botão direito apaga)"),
                lane.reduced (6, 2), juce::Justification::topLeft);
}

void AudioClipEditor::drawEnvelopeTo (const juce::MouseEvent& e)
{
    auto envelopeParam = getEnvelopeParam();
    if (clip == nullptr || envelopeParam == nullptr) return;
    auto lane = envelopeArea().toFloat().reduced (0.0f, 6.0f);
    const double beat = std::max (0.0, beatAtSource (sourceTimeAt ((float) e.x)));
    const float value = juce::jlimit (0.0f, 1.0f, (lane.getBottom() - e.position.y) / std::max (1.0f, lane.getHeight()));
    auto* um = &state.edit().getUndoManager();
    if (erasingEnvelope)
    {
        const double slop = 0.05;
        ClipEnvelopes::erase (*clip, *envelopeParam, std::min (lastEnvBeat, beat) - slop, std::max (lastEnvBeat, beat) + slop, um);
    }
    else
    {
        ClipEnvelopes::drawLine (*clip, *envelopeParam, lastEnvBeat, lastEnvValue, beat, value, um);
        lastEnvValue = value;
    }
    lastEnvBeat = beat;
    repaint();
}

AudioClipEditor::~AudioClipEditor()
{
    state.removeChangeListener (this);
}

void AudioClipEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    followSelection();
}

juce::Array<juce::Component*> AudioClipEditor::selectionControls()
{
    return { &selectionLabel, &cutButton, &silenceButton, &keepButton, &quieterButton, &louderButton,
             &normaliseButton, &reverseRangeButton, &stripButton, &quantizeButton };
}

bool AudioClipEditor::canSelect() const
{
    return clip != nullptr && ! warpMode && ! A::isLooping (*clip) && ! A::isReversed (*clip);
}

double AudioClipEditor::sourceTimeAt (float x) const
{
    auto area = waveformArea();
    const double secs = clip != nullptr ? A::getSourceSeconds (*clip) : 0.0;
    return juce::jlimit (0.0, secs, (x - (float) area.getX()) / (double) std::max (1, area.getWidth()) * secs);
}

te::TimeRange AudioClipEditor::selectionInEditTime() const
{
    if (clip == nullptr || selection.isEmpty())
        return {};
    const double ratio = A::getSourceSecondsPerEditSecond (*clip);
    const auto pos = clip->getPosition();
    const double from = pos.getOffset().inSeconds() * ratio;
    auto toEdit = [&] (double src) { return pos.getStart() + te::TimeDuration::fromSeconds ((src - from) / ratio); };
    return te::TimeRange (toEdit (selection.getStart()), toEdit (selection.getEnd())).getIntersectionWith (pos.time);
}

void AudioClipEditor::applyToSelection (std::function<te::WaveAudioClip* (te::WaveAudioClip&, te::TimeRange)> fn)
{
    if (clip == nullptr || ! canSelect())
        return;
    const auto range = selectionInEditTime();
    if (range.getLength().inSeconds() < 0.005)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, juce::String::fromUTF8 ("Seleção"),
                                                juce::String::fromUTF8 ("Arraste na forma de onda, dentro da parte que toca, para escolher um trecho."));
        return;
    }
    state.edit().getUndoManager().beginNewTransaction();
    te::WaveAudioClip::Ptr keep = clip;
    auto result = fn (*keep, range);
    selection = {};
    if (result != nullptr)
        state.selectClip (result);
    else if (keep->getParent() == nullptr)
        state.selectClip (nullptr);
    refresh();
    repaint();
}

void AudioClipEditor::mouseDown (const juce::MouseEvent& e)
{
    drawingEnvelope = erasingEnvelope = false;
    if (clip != nullptr && getEnvelopeParam() != nullptr && envelopeArea().contains (e.getPosition()))
    {
        state.edit().getUndoManager().beginNewTransaction();
        erasingEnvelope = e.mods.isPopupMenu() || e.mods.isCommandDown();
        drawingEnvelope = true;
        auto lane = envelopeArea().toFloat().reduced (0.0f, 6.0f);
        lastEnvBeat = std::max (0.0, beatAtSource (sourceTimeAt ((float) e.x)));
        lastEnvValue = juce::jlimit (0.0f, 1.0f, (lane.getBottom() - e.position.y) / std::max (1.0f, lane.getHeight()));
        drawEnvelopeTo (e);
        return;
    }
    dragAnchor = -1.0;
    if (! canSelect() || ! waveformArea().contains (e.getPosition()))
        return;
    dragAnchor = sourceTimeAt ((float) e.x);
    selection = {};
    repaint();
}

void AudioClipEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (drawingEnvelope)
    {
        drawEnvelopeTo (e);
        return;
    }
    if (dragAnchor < 0.0 || clip == nullptr)
        return;
    // Only the part of the file that plays can be selected
    const double ratio = A::getSourceSecondsPerEditSecond (*clip);
    const double from = clip->getPosition().getOffset().inSeconds() * ratio;
    const double to = from + clip->getPosition().getLength().inSeconds() * ratio;
    const double t = sourceTimeAt ((float) e.x);
    selection = juce::Range<double>::between (dragAnchor, t).getIntersectionWith ({ from, to });
    refresh();
    repaint();
}

void AudioClipEditor::mouseUp (const juce::MouseEvent&)
{
    if (drawingEnvelope)
        refreshEnvelopeBox();
    drawingEnvelope = erasingEnvelope = false;
    dragAnchor = -1.0;
}

void AudioClipEditor::setClip (te::WaveAudioClip* c)
{
    clip = c;
    thumbnail.reset();

    if (clip != nullptr)
    {
        watcher.watch (clip->state);
        thumbnail = std::make_unique<te::SmartThumbnail> (state.edit().engine, clip->getAudioFile(), *this, &state.edit());
    }
    else
    {
        watcher.watch ({});
    }

    const bool has = clip != nullptr;
    for (juce::Component* comp : std::initializer_list<juce::Component*> {
             &bpmLabel, &transposeLabel, &gainLabel, &fadeInLabel, &fadeOutLabel, &qualityLabel, &infoLabel,
             &followButton, &loopButton, &reverseButton, &bpmSlider, &transposeSlider, &gainSlider,
             &fadeInSlider, &fadeOutSlider, &detectButton, &halfButton, &doubleButton, &qualityBox })
        comp->setVisible (has);
    for (auto comp : selectionControls())
        comp->setVisible (has);
    for (juce::Component* comp : std::initializer_list<juce::Component*> { &warpButton, &warpGridButton, &warpRevertButton, &envelopeBox })
        comp->setVisible (has);
    emptyLabel.setVisible (! has);
    selection = {};
    if (! has)
        warpMode = false;
    warpButton.setToggleState (warpMode, juce::dontSendNotification);
    warpView->setClip (warpMode ? clip.get() : nullptr);
    warpView->setVisible (warpMode);
    refreshEnvelopeBox();

    refresh();
    resized();
    repaint();
}

void AudioClipEditor::refresh()
{
    if (clip == nullptr)
    {
        titleLabel.setText ("Clipe de áudio"_u, juce::dontSendNotification);
        return;
    }

    auto& c = *clip;
    titleLabel.setText (("Áudio — "_u) + c.getName(), juce::dontSendNotification);

    const bool following = A::isFollowingTempo (c);
    followButton.setToggleState (following, juce::dontSendNotification);
    loopButton.setToggleState (A::isLooping (c), juce::dontSendNotification);
    reverseButton.setToggleState (A::isReversed (c), juce::dontSendNotification);

    const double bpm = A::getSourceBpm (c);
    if (! bpmSlider.isMouseButtonDown())
        bpmSlider.setValue (bpm > 0.0 ? bpm : 120.0, juce::dontSendNotification);

    for (auto* comp : std::initializer_list<juce::Component*> { &bpmSlider, &detectButton, &halfButton, &doubleButton, &bpmLabel })
        comp->setEnabled (following);

    transposeSlider.setValue (A::getTranspose (c), juce::dontSendNotification);
    gainSlider.setValue (A::getGainDb (c), juce::dontSendNotification);
    fadeInSlider.setValue (A::getFadeIn (c), juce::dontSendNotification);
    fadeOutSlider.setValue (A::getFadeOut (c), juce::dontSendNotification);
    qualityBox.setSelectedId (A::getQuality (c) == A::Quality::light ? 2 : 1, juce::dontSendNotification);

    const double secs = A::getSourceSeconds (c);
    juce::String info = juce::String (secs, 2) + " s";
    if (following && bpm > 0.0)
        info << "  |  " << juce::String (secs * bpm / 60.0, 1) << " tempos  |  velocidade "
             << juce::String (A::getSourceSecondsPerEditSecond (c) * 100.0, 0) << " %";
    infoLabel.setText (info, juce::dontSendNotification);

    const bool selectable = canSelect();
    const bool hasSelection = selectable && selection.getLength() > 0.005;
    for (auto b : { &cutButton, &silenceButton, &keepButton, &quieterButton, &louderButton, &normaliseButton, &reverseRangeButton })
        b->setEnabled (hasSelection);
    stripButton.setEnabled (! A::isLooping (c));
    quantizeButton.setEnabled (selectable);
    warpButton.setEnabled (! A::isReversed (c));
    warpGridButton.setEnabled (! A::isReversed (c));
    warpRevertButton.setEnabled (AudioWarp::isWarped (c));
    juce::String sel;
    if (warpMode)
        sel = juce::String::fromUTF8 ("Modo warp: desligue Warp para selecionar trechos");
    else if (! selectable)
        sel = juce::String::fromUTF8 ("Desligue Repetir e Tocar ao contrário para editar trechos");
    else if (hasSelection)
        sel = juce::String::fromUTF8 ("Seleção: ") + juce::String (selectionInEditTime().getLength().inSeconds(), 2) + " s";
    else
        sel = juce::String::fromUTF8 ("Arraste na forma de onda para selecionar um trecho");
    selectionLabel.setText (sel, juce::dontSendNotification);
}

juce::Rectangle<int> AudioClipEditor::waveformArea() const
{
    auto r = getLocalBounds().reduced (10).withTrimmedTop (32).withHeight (std::max (60, getHeight() - 206));
    if (const int lane = envelopeLaneHeight (r.getHeight()); lane > 0)
        r.removeFromBottom (lane + 6);
    return r;
}

void AudioClipEditor::paint (juce::Graphics& g)
{
    g.fillAll (Colours::panel);
    if (clip == nullptr || thumbnail == nullptr)
        return;

    if (! envelopeOverWaveform())
        paintEnvelope (g);
    if (warpMode)
        return;

    auto area = waveformArea();
    g.setColour (Colours::background);
    g.fillRoundedRectangle (area.toFloat(), 4.0f);

    const double secs = A::getSourceSeconds (*clip);
    if (secs <= 0.0)
        return;

    auto xForTime = [&] (double t) { return (float) area.getX() + (float) (t / secs) * (float) area.getWidth(); };

    // Part of the file that plays
    const double ratio = A::getSourceSecondsPerEditSecond (*clip);
    const double from = clip->getPosition().getOffset().inSeconds() * ratio;
    const double to = std::min (secs, from + clip->getPosition().getLength().inSeconds() * ratio);
    g.setColour (Colours::accentBlue.withAlpha (0.12f));
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (xForTime (from), (float) area.getY(), xForTime (to), (float) area.getBottom()));

    // Beat lines from the source BPM
    const double bpm = A::getSourceBpm (*clip);
    if (A::isFollowingTempo (*clip) && bpm > 0.0)
    {
        const double beat = 60.0 / bpm;
        int n = 0;
        for (double t = 0.0; t < secs; t += beat, ++n)
        {
            g.setColour (n % 4 == 0 ? Colours::gridStrong.brighter (0.3f) : Colours::gridStrong);
            g.drawVerticalLine ((int) xForTime (t), (float) area.getY(), (float) area.getBottom());
        }
    }

    g.setColour (Colours::accentBlue);
    thumbnail->drawChannels (g, area.reduced (0, 6), te::TimeRange (te::TimePosition(), te::TimeDuration::fromSeconds (secs)), 1.0f);

    if (! selection.isEmpty())
    {
        auto sel = juce::Rectangle<float>::leftTopRightBottom (xForTime (selection.getStart()), (float) area.getY(),
                                                              xForTime (selection.getEnd()), (float) area.getBottom());
        g.setColour (Colours::accent.withAlpha (0.25f));
        g.fillRect (sel);
        g.setColour (Colours::accent);
        g.drawVerticalLine ((int) sel.getX(), sel.getY(), sel.getBottom());
        g.drawVerticalLine ((int) sel.getRight(), sel.getY(), sel.getBottom());
    }

    if (thumbnail->isGeneratingProxy())
    {
        g.setColour (Colours::textDim);
        g.drawText ("Lendo o arquivo...", area, juce::Justification::centred);
    }

    if (envelopeOverWaveform())
        paintEnvelope (g);
}

void AudioClipEditor::resized()
{
    auto r = getLocalBounds().reduced (10);
    auto top = r.removeFromTop (26);
    if (envelopeOverWaveform())
    {
        envelopeBox.setBounds (top.removeFromRight (230).withSizeKeepingCentre (230, 22));
        top.removeFromRight (10);
    }
    infoLabel.setBounds (top.removeFromRight (std::min (360, top.getWidth() / 2)));
    titleLabel.setBounds (top);
    emptyLabel.setBounds (getLocalBounds());

    warpView->setBounds (waveformArea());
    if (! envelopeOverWaveform())
    {
        auto lane = envelopeArea();
        envelopeBox.setBounds (lane.getRight() - 236, lane.getY() + 3, 230, std::min (22, lane.getHeight() - 6));
    }
    r = getLocalBounds().reduced (10).withTrimmedTop (32 + std::max (60, getHeight() - 206));
    r.removeFromTop (8);

    auto row1 = r.removeFromTop (28);
    followButton.setBounds (row1.removeFromLeft (250));
    row1.removeFromLeft (10);
    bpmLabel.setBounds (row1.removeFromLeft (90));
    bpmSlider.setBounds (row1.removeFromLeft (140));
    row1.removeFromLeft (6);
    halfButton.setBounds (row1.removeFromLeft (34));
    row1.removeFromLeft (4);
    doubleButton.setBounds (row1.removeFromLeft (34));
    row1.removeFromLeft (6);
    detectButton.setBounds (row1.removeFromLeft (80));
    row1.removeFromLeft (20);
    qualityLabel.setBounds (row1.removeFromLeft (70));
    qualityBox.setBounds (row1.removeFromLeft (170));

    r.removeFromTop (8);
    auto row2 = r.removeFromTop (28);
    auto pair = [&row2] (juce::Label& l, juce::Slider& s, int w)
    {
        l.setBounds (row2.removeFromLeft (70));
        s.setBounds (row2.removeFromLeft (w));
        row2.removeFromLeft (16);
    };
    pair (transposeLabel, transposeSlider, 220);
    pair (gainLabel, gainSlider, 220);
    pair (fadeInLabel, fadeInSlider, 190);
    pair (fadeOutLabel, fadeOutSlider, 190);

    r.removeFromTop (8);
    auto row3 = r.removeFromTop (28);
    loopButton.setBounds (row3.removeFromLeft (160));
    reverseButton.setBounds (row3.removeFromLeft (180));
    row3.removeFromLeft (20);
    stripButton.setBounds (row3.removeFromLeft (150).withSizeKeepingCentre (150, 26));
    row3.removeFromLeft (6);
    quantizeButton.setBounds (row3.removeFromLeft (150).withSizeKeepingCentre (150, 26));
    row3.removeFromLeft (20);
    warpButton.setBounds (row3.removeFromLeft (70).withSizeKeepingCentre (70, 26));
    row3.removeFromLeft (6);
    warpGridButton.setBounds (row3.removeFromLeft (120).withSizeKeepingCentre (120, 26));
    row3.removeFromLeft (6);
    warpRevertButton.setBounds (row3.removeFromLeft (120).withSizeKeepingCentre (120, 26));

    r.removeFromTop (8);
    auto row4 = r.removeFromTop (28);
    for (auto b : { &cutButton, &silenceButton, &keepButton, &quieterButton, &louderButton, &normaliseButton, &reverseRangeButton })
    {
        const int w = b == &keepButton ? 110 : (b == &quieterButton || b == &louderButton ? 56 : 90);
        b->setBounds (row4.removeFromLeft (w).withSizeKeepingCentre (w, 26));
        row4.removeFromLeft (6);
    }
    row4.removeFromLeft (10);
    selectionLabel.setBounds (row4);
}
}
