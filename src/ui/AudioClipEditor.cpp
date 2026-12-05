#include "ui/AudioClipEditor.h"
#include "ui/Theme.h"
#include "ui/Strings.h"
#include "model/AudioClips.h"
#include "model/ClipEdit.h"
#include "model/AudioQuantize.h"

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

    watcher.onChange = [this] { refresh(); repaint(); };
    state.addChangeListener (this);
    changeListenerCallback (nullptr);
}

AudioClipEditor::~AudioClipEditor()
{
    state.removeChangeListener (this);
}

void AudioClipEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    auto selected = dynamic_cast<te::WaveAudioClip*> (state.getSelectedClip());
    if (selected != clip.get())
        setClip (selected);
}

juce::Array<juce::Component*> AudioClipEditor::selectionControls()
{
    return { &selectionLabel, &cutButton, &silenceButton, &keepButton, &quieterButton, &louderButton,
             &normaliseButton, &reverseRangeButton, &stripButton, &quantizeButton };
}

bool AudioClipEditor::canSelect() const
{
    return clip != nullptr && ! A::isLooping (*clip) && ! A::isReversed (*clip);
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
    dragAnchor = -1.0;
    if (! canSelect() || ! waveformArea().contains (e.getPosition()))
        return;
    dragAnchor = sourceTimeAt ((float) e.x);
    selection = {};
    repaint();
}

void AudioClipEditor::mouseDrag (const juce::MouseEvent& e)
{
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
    emptyLabel.setVisible (! has);
    selection = {};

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
    juce::String sel;
    if (! selectable)
        sel = juce::String::fromUTF8 ("Desligue Repetir e Tocar ao contrário para editar trechos");
    else if (hasSelection)
        sel = juce::String::fromUTF8 ("Seleção: ") + juce::String (selectionInEditTime().getLength().inSeconds(), 2) + " s";
    else
        sel = juce::String::fromUTF8 ("Arraste na forma de onda para selecionar um trecho");
    selectionLabel.setText (sel, juce::dontSendNotification);
}

juce::Rectangle<int> AudioClipEditor::waveformArea() const
{
    return getLocalBounds().reduced (10).withTrimmedTop (32).withHeight (std::max (60, getHeight() - 206));
}

void AudioClipEditor::paint (juce::Graphics& g)
{
    g.fillAll (Colours::panel);
    if (clip == nullptr || thumbnail == nullptr)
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
}

void AudioClipEditor::resized()
{
    auto r = getLocalBounds().reduced (10);
    auto top = r.removeFromTop (26);
    infoLabel.setBounds (top.removeFromRight (360));
    titleLabel.setBounds (top);
    emptyLabel.setBounds (getLocalBounds());

    r.removeFromTop (6 + waveformArea().getHeight() + 8);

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
