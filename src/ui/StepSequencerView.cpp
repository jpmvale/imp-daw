#include "ui/StepSequencerView.h"
#include "model/DrumKit.h"
#include "model/DrumPads.h"
#include "ui/BrowserPanel.h"
#include "ui/GrooveMenu.h"
#include "model/Session.h"
#include "ui/Theme.h"
#include "ui/Strings.h"
#include "model/Patterns.h"
#include "model/Language.h"

namespace imp
{
StepSequencerView::StepSequencerView (AppState& s) : state (s)
{
    stepsBox.addItem ("16 passos"_t, 16);
    stepsBox.addItem ("32 passos"_t, 32);
    stepsBox.addItem ("8 passos"_t, 8);
    stepsBox.onChange = [this]
    {
        if (clip == nullptr) return;
        state.edit().getUndoManager().beginNewTransaction();
        auto pattern = clip->getPattern (0);
        const int n = stepsBox.getSelectedId();
        pattern.setNumNotes (n);
        clip->setLoopRangeBeats (te::BeatRange (te::BeatPosition(), te::BeatDuration::fromBeats (pattern.getNoteLength().inBeats() * n)));
        repaint();
    };
    addAndMakeVisible (stepsBox);

    kitBox.addItemList (DrumKit::getKitNames(), 1);
    kitBox.setTooltip ("Troca os sons de todas as linhas pelo kit escolhido (os padrões continuam)"_t);
    kitBox.onChange = [this]
    {
        auto t = clip != nullptr ? dynamic_cast<te::AudioTrack*> (clip->getTrack()) : nullptr;
        const int i = kitBox.getSelectedItemIndex();
        if (t == nullptr || i < 0) return;
        juce::MouseCursor::showWaitCursor();
        state.edit().getUndoManager().beginNewTransaction();
        state.project.setDrumKit (*t, DrumKit::getKitIds()[i]);
        juce::MouseCursor::hideWaitCursor();
        previewChannel (0);
    };
    addAndMakeVisible (kitBox);

    clearButton.onClick = [this] { if (clip != nullptr) { state.edit().getUndoManager().beginNewTransaction(); clip->getPattern (0).clear(); } };
    randomButton.setButtonText ("Aleatório"_t);
    randomButton.onClick = [this] { if (clip != nullptr) { state.edit().getUndoManager().beginNewTransaction(); clip->getPattern (0).randomiseSteps(); } };
    newPatternButton.setButtonText ("Novo padrão"_t);
    newPatternButton.setTooltip ("Cria outro clipe de bateria depois do último"_t);
    newPatternButton.onClick = [this]
    {
        if (clip == nullptr) return;
        if (auto t = dynamic_cast<te::AudioTrack*> (clip->getTrack()))
        {
            state.edit().getUndoManager().beginNewTransaction();
            auto end = clip->getEndBeat();
            for (auto c : t->getClips())
                end = std::max (end, c->getEndBeat());
            if (auto c = state.project.addStepClip (*t, end, te::BeatDuration::fromBeats (4.0)))
                state.selectClip (c);
        }
    };

    grooveButton.setTooltip ("Batidas prontas: troca os passos deste clipe por um groove"_t);
    grooveButton.onClick = [this]
    {
        if (clip == nullptr) return;
        juce::PopupMenu m;
        auto names = Language::translateAll (Patterns::getDrumPatternNames());
        for (int i = 0; i < names.size(); ++i)
            m.addItem (names[i] + " (" + juce::String (Patterns::getDrumPatternBpm (i)) + " BPM)", [this, i, c = te::StepClip::Ptr (clip)]
            {
                state.edit().getUndoManager().beginNewTransaction();
                Patterns::applyDrumPattern (*c, i);
                stepsBox.setSelectedId (16, juce::dontSendNotification);
                repaint();
            });
        m.addSeparator();
        juce::PopupMenu withTempo;
        for (int i = 0; i < names.size(); ++i)
            withTempo.addItem (names[i] + " (" + juce::String (Patterns::getDrumPatternBpm (i)) + " BPM)", [this, i, c = te::StepClip::Ptr (clip)]
            {
                state.edit().getUndoManager().beginNewTransaction();
                Patterns::applyDrumPattern (*c, i);
                state.project.setBpm (Patterns::getDrumPatternBpm (i));
                stepsBox.setSelectedId (16, juce::dontSendNotification);
                repaint();
            });
        m.addSubMenu ("Groove e o BPM dele"_t, withTempo);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (grooveButton));
    };

    feelButton.setTooltip ("Groove: o balanço com que os passos tocam (swing, boom bap, lo-fi...). Uma intensidade para a música toda"_t);
    feelButton.onClick = [this] { if (clip != nullptr) showGrooveMenu (*clip, feelButton, [this] { repaint(); }); };
    humanButton.setButtonText ("Humanizar"_t);
    humanButton.setTooltip ("Varia um pouco a força de cada passo ligado, para soar tocado"_t);
    humanButton.onClick = [this]
    {
        if (clip == nullptr) return;
        state.edit().getUndoManager().beginNewTransaction();
        auto pattern = clip->getPattern (0);
        auto& r = juce::Random::getSystemRandom();
        for (int c = 0; c < clip->getChannels().size(); ++c)
            for (int st = 0; st < pattern.getNumNotes(); ++st)
                if (pattern.getNote (c, st))
                    pattern.setVelocity (c, st, juce::jlimit (1, 127, pattern.getVelocity (c, st) + r.nextInt (25) - 12));
        repaint();
    };

    for (auto* b : { &clearButton, &randomButton, &newPatternButton, &grooveButton, &feelButton, &humanButton })
        addAndMakeVisible (b);
    setComponentID ("stepSequencer");   // tutorial targets
    grooveButton.setComponentID ("drumPatterns");

    titleLabel.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    addAndMakeVisible (titleLabel);

    emptyLabel.setText ("Selecione um clipe de bateria (ou uma faixa de bateria) para editar os passos."_t, juce::dontSendNotification);
    emptyLabel.setJustificationType (juce::Justification::centred);
    emptyLabel.setColour (juce::Label::textColourId, Colours::textDim);
    addChildComponent (emptyLabel);

    watcher.onChange = [this]
    {
        if (clip != nullptr && clip->getTrack() == nullptr) setClip (nullptr);
        repaint();
    };

    state.addChangeListener (this);
    setClip (nullptr);
    changeListenerCallback (nullptr);
    startUiTimer (30);
}

StepSequencerView::~StepSequencerView()
{
    state.removeChangeListener (this);
}

void StepSequencerView::setClip (te::StepClip* c)
{
    clip = c;
    const bool has = c != nullptr;
    emptyLabel.setVisible (! has);
    for (auto* comp : std::initializer_list<juce::Component*> { &stepsBox, &kitBox, &clearButton, &randomButton, &newPatternButton, &grooveButton, &feelButton, &humanButton })
        comp->setEnabled (has);

    if (has)
    {
        watcher.watch (c->state);
        stepsBox.setSelectedId (c->getPattern (0).getNumNotes(), juce::dontSendNotification);
        if (auto t = dynamic_cast<te::AudioTrack*> (c->getTrack()))
            kitBox.setSelectedItemIndex (DrumKit::getKitIds().indexOf (state.project.getDrumKit (*t)), juce::dontSendNotification);
        titleLabel.setText ((c->getTrack() != nullptr ? c->getTrack()->getName() : juce::String()) + juce::String::fromUTF8 (" \xe2\x80\x94 ") + c->getName(), juce::dontSendNotification);
    }
    else
    {
        watcher.watch ({});
        titleLabel.setText ({}, juce::dontSendNotification);
    }
    repaint();
}

void StepSequencerView::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (auto c = dynamic_cast<te::StepClip*> (state.getSelectedClip()))
        return setClip (c);

    // A drum track selected without a clip: show its first pattern
    if (auto t = state.getSelectedTrack())
        if (getTrackKind (*t) == TrackKind::drums)
            for (auto c : t->getClips())
                if (auto sc = dynamic_cast<te::StepClip*> (c))
                    return setClip (sc);

    if (clip != nullptr && clip->getTrack() != nullptr)
        return;

    // Otherwise the first drum pattern in the song
    for (auto t : state.project.getTracks())
        if (getTrackKind (*t) == TrackKind::drums)
            for (auto c : t->getClips())
                if (auto sc = dynamic_cast<te::StepClip*> (c))
                    return setClip (sc);

    setClip (nullptr);
}

int StepSequencerView::rowHeight() const
{
    const int rows = clip != nullptr ? clip->getChannels().size() + 1 : 9;   // + the "+ Som" row
    const int available = getHeight() - topBar - 8 - 18;
    return juce::jlimit (14, maxRowHeight, available / std::max (1, rows));
}

juce::Rectangle<int> StepSequencerView::gridArea() const
{
    auto r = getLocalBounds().withTrimmedTop (topBar).reduced (8, 4);
    r.removeFromLeft (nameWidth);
    return r;
}

bool StepSequencerView::cellAt (juce::Point<int> p, int& channel, int& step) const
{
    if (clip == nullptr) return false;
    auto area = gridArea();
    const int numSteps = clip->getPattern (0).getNumNotes();
    const int numChans = clip->getChannels().size();
    if (! area.contains (p)) return false;
    channel = (p.y - area.getY()) / rowHeight();
    step = (int) ((p.x - area.getX()) * numSteps / (float) area.getWidth());
    return juce::isPositiveAndBelow (channel, numChans) && juce::isPositiveAndBelow (step, numSteps);
}

int StepSequencerView::currentStep() const
{
    if (clip == nullptr || ! state.project.getTransport().isPlaying()) return -1;
    if (clip->getClipSlot() != nullptr)
    {
        auto beat = Session::getContentBeat (*clip);
        if (! beat) return -1;
        auto pattern = clip->getPattern (0);
        return (int) std::floor (*beat / pattern.getNoteLength().inBeats()) % std::max (1, pattern.getNumNotes());
    }
    auto pos = state.edit().tempoSequence.toBeats (state.project.getTransport().getPosition()).inBeats();
    auto start = clip->getStartBeat().inBeats(), end = clip->getEndBeat().inBeats();
    if (pos < start || pos >= end) return -1;
    auto pattern = clip->getPattern (0);
    const double stepLen = pattern.getNoteLength().inBeats();
    return (int) std::floor ((pos - start) / stepLen) % pattern.getNumNotes();
}

void StepSequencerView::paint (juce::Graphics& g)
{
    g.fillAll (Colours::panel);
    if (clip == nullptr) return;

    auto pattern = clip->getPattern (0);
    auto area = gridArea();
    const int numSteps = pattern.getNumNotes();
    const int numChans = clip->getChannels().size();
    const float cellW = area.getWidth() / (float) numSteps;
    const int playing = currentStep();
    // Its track was just deleted: the watcher drops the clip soon, but a repaint can come
    // first (stopping the transport repaints the playing step)
    auto track = clip->getTrack();
    if (track == nullptr) return;
    auto colour = track->getColour();

    for (int c = 0; c < numChans; ++c)
    {
        auto y = area.getY() + c * rowHeight();
        auto nameR = juce::Rectangle<int> (8, y, nameWidth - 8, rowHeight()).reduced (0, 2);
        g.setColour (Colours::panelLight);
        g.fillRoundedRectangle (nameR.toFloat(), 4.0f);
        if (dropRow == c)
        {
            g.setColour (colour.withAlpha (0.5f));
            g.drawRoundedRectangle (nameR.toFloat().reduced (0.5f), 4.0f, 2.0f);
        }
        g.setColour (Colours::text);
        g.setFont (juce::FontOptions (13.0f));
        auto textR = nameR.reduced (8, 0).withTrimmedRight (20);
        if (auto t = getTrack())
        {
            // Choke group badge (C1...) and a dot for pads that stop at the end of the step
            const auto pad = DrumPads::getPad (*t, clip->getChannels()[c]->noteNumber.get());
            if (pad.chokeGroup > 0)
            {
                auto badge = textR.removeFromRight (24).reduced (1, 6).toFloat();
                g.setColour (colour.withAlpha (0.6f));
                g.fillRoundedRectangle (badge, 3.0f);
                g.setColour (Colours::text);
                g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
                g.drawText ("C" + juce::String (pad.chokeGroup), badge, juce::Justification::centred);
                g.setFont (juce::FontOptions (13.0f));
            }
        }
        g.drawText (clip->getChannels()[c]->name.get(), textR, juce::Justification::centredLeft);
        g.setColour (Colours::textDim);
        g.drawText ("...", nameR.removeFromRight (22), juce::Justification::centred);

        for (int s = 0; s < numSteps; ++s)
        {
            auto cell = juce::Rectangle<float> (area.getX() + s * cellW, (float) y, cellW, (float) rowHeight()).reduced (2.0f, 3.0f);
            const bool group = (s / 4) % 2 == 0;
            g.setColour (group ? Colours::panelLight : Colours::panelLight.darker (0.25f));
            g.fillRoundedRectangle (cell, 3.0f);

            if (pattern.getNote (c, s))
            {
                const float vel = (float) pattern.getVelocity (c, s) / 127.0f;
                g.setColour (colour.withAlpha (0.35f + 0.65f * vel));
                g.fillRoundedRectangle (cell, 3.0f);
            }
            if (s == playing)
            {
                g.setColour (juce::Colours::white.withAlpha (0.25f));
                g.fillRoundedRectangle (cell, 3.0f);
            }
        }
    }

    // "+ Som" row: click to choose a sample, or drop one here
    {
        auto y = area.getY() + numChans * rowHeight();
        auto addR = juce::Rectangle<int> (8, y, nameWidth - 8, rowHeight()).reduced (0, 2);
        g.setColour (dropRow == numChans ? colour.withAlpha (0.4f) : Colours::panelLight.withAlpha (0.5f));
        g.fillRoundedRectangle (addR.toFloat(), 4.0f);
        g.setColour (Colours::textDim);
        g.setFont (juce::FontOptions (13.0f));
        g.drawText ("+ Som"_t, addR.reduced (8, 0), juce::Justification::centredLeft);
        if (dropRow >= 0)
        {
            g.setFont (juce::FontOptions (12.0f));
            g.drawText (dropRow == numChans ? "Solte para criar uma linha nova com este som"_t : "Solte para trocar o som desta linha"_t,
                        juce::Rectangle<int> (area.getX(), y, area.getWidth(), rowHeight()), juce::Justification::centredLeft);
        }
    }

    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText ("Clique para ligar/desligar. Arraste para pintar. Roda do mouse muda a intensidade. Clique no nome para ouvir, em \"...\" para volume, afinação, choke e trocar o som. Arraste samples para as linhas."_t,
                getLocalBounds().removeFromBottom (18).reduced (10, 0), juce::Justification::centredLeft);
}

void StepSequencerView::resized()
{
    auto bar = getLocalBounds().removeFromTop (topBar).reduced (8, 5);
    titleLabel.setBounds (bar.removeFromLeft (200));
    stepsBox.setBounds (bar.removeFromLeft (110));
    bar.removeFromLeft (6);
    clearButton.setBounds (bar.removeFromLeft (70));
    bar.removeFromLeft (6);
    randomButton.setBounds (bar.removeFromLeft (80));
    bar.removeFromLeft (6);
    newPatternButton.setBounds (bar.removeFromLeft (110));
    bar.removeFromLeft (6);
    grooveButton.setBounds (bar.removeFromLeft (76));
    bar.removeFromLeft (6);
    feelButton.setBounds (bar.removeFromLeft (70));
    bar.removeFromLeft (6);
    humanButton.setBounds (bar.removeFromLeft (90));
    bar.removeFromLeft (12);
    kitBox.setBounds (bar.removeFromLeft (130));
    emptyLabel.setBounds (getLocalBounds());
}

void StepSequencerView::mouseDown (const juce::MouseEvent& e)
{
    if (clip == nullptr) return;
    int channel, step;

    // Name column: preview or load sample
    auto area = gridArea();
    if (e.x < area.getX() && e.y >= area.getY())
    {
        channel = (e.y - area.getY()) / rowHeight();
        if (channel == clip->getChannels().size()) return addSampleRow();
        if (! juce::isPositiveAndBelow (channel, clip->getChannels().size())) return;
        if (e.x > nameWidth - 22 || e.mods.isPopupMenu()) showPadMenu (channel);
        else previewChannel (channel);
        return;
    }

    if (cellAt (e.getPosition(), channel, step))
    {
        state.edit().getUndoManager().beginNewTransaction();
        auto pattern = clip->getPattern (0);
        paintValue = ! pattern.getNote (channel, step);
        pattern.setNote (channel, step, paintValue);
        lastPaintedChannel = channel;
        lastPaintedStep = step;
        if (paintValue && ! state.project.getTransport().isPlaying())
            previewChannel (channel);
        repaint();
    }
}

void StepSequencerView::mouseDrag (const juce::MouseEvent& e)
{
    int channel, step;
    if (clip != nullptr && cellAt (e.getPosition(), channel, step) && (channel != lastPaintedChannel || step != lastPaintedStep))
    {
        clip->getPattern (0).setNote (channel, step, paintValue);
        lastPaintedChannel = channel;
        lastPaintedStep = step;
        repaint();
    }
}

void StepSequencerView::mouseUp (const juce::MouseEvent&)
{
    lastPaintedChannel = lastPaintedStep = -1;
}

void StepSequencerView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    int channel, step;
    if (clip == nullptr || ! cellAt (e.getPosition(), channel, step)) return;
    auto pattern = clip->getPattern (0);
    if (! pattern.getNote (channel, step)) return;
    auto v = juce::jlimit (1, 127, pattern.getVelocity (channel, step) + (w.deltaY > 0 ? 8 : -8));
    pattern.setVelocity (channel, step, v);
    repaint();
}

te::SamplerPlugin* StepSequencerView::getSampler() const
{
    if (clip == nullptr || clip->getTrack() == nullptr) return nullptr;
    if (auto t = dynamic_cast<te::AudioTrack*> (clip->getTrack()))
        return t->pluginList.findFirstPluginOfType<te::SamplerPlugin>();
    return nullptr;
}

void StepSequencerView::previewChannel (int channel)
{
    auto t = dynamic_cast<te::AudioTrack*> (clip->getTrack());
    if (t == nullptr) return;
    if (state.project.getMidiTargetTrack() != t)
        state.project.routeMidiInputsTo (t);

    const int note = clip->getChannels()[channel]->noteNumber.get();
    if (auto dev = state.project.getOnScreenKeyboardDevice())
    {
        dev->keyboardState.noteOn (1, note, 0.8f);
        juce::Timer::callAfterDelay (150, [this, note]
        {
            if (auto d = state.project.getOnScreenKeyboardDevice())
                d->keyboardState.noteOff (1, note, 0.0f);
        });
    }
}

te::AudioTrack* StepSequencerView::getTrack() const
{
    return clip != nullptr ? dynamic_cast<te::AudioTrack*> (clip->getTrack()) : nullptr;
}

void StepSequencerView::loadSample (int channel)
{
    auto chooser = std::make_shared<juce::FileChooser> ("Escolha um sample"_t, juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                        "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
    te::StepClip::Ptr c = clip;
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this, chooser, c, channel] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        auto t = getTrack();
        if (! f.existsAsFile() || c == nullptr || c != clip || t == nullptr) return;
        if (auto ch = c->getChannels()[channel])
        {
            state.edit().getUndoManager().beginNewTransaction();
            DrumPads::setSample (*t, ch->noteNumber.get(), f);
            repaint();
            previewChannel (channel);
        }
    });
}

void StepSequencerView::addSampleRow()
{
    auto chooser = std::make_shared<juce::FileChooser> ("Escolha um sample para a linha nova"_t, juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                        "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this, chooser] (const juce::FileChooser& fc)
    {
        if (auto t = getTrack())
            if (fc.getResult().existsAsFile())
            {
                state.edit().getUndoManager().beginNewTransaction();
                if (DrumPads::addPad (*t, fc.getResult()) >= 0 && clip != nullptr)
                    previewChannel (clip->getChannels().size() - 1);
                repaint();
            }
    });
}

void StepSequencerView::showPadMenu (int channel)
{
    auto t = getTrack();
    auto ch = clip != nullptr ? clip->getChannels()[channel] : nullptr;
    if (t == nullptr || ch == nullptr) return;
    const int note = ch->noteNumber.get();
    const auto pad = DrumPads::getPad (*t, note);
    auto change = [this, note, channel] (std::function<void (te::AudioTrack&, int)> f)
    {
        return [this, note, channel, f]
        {
            if (auto tr = getTrack())
            {
                state.edit().getUndoManager().beginNewTransaction();
                f (*tr, note);
                repaint();
                previewChannel (channel);
            }
        };
    };

    juce::PopupMenu m;
    m.addSectionHeader (ch->name.get());
    m.addItem ("Trocar som..."_t, [this, channel] { loadSample (channel); });
    m.addItem ("Ouvir"_t, [this, channel] { previewChannel (channel); });
    m.addSeparator();

    juce::PopupMenu volume;
    for (float db : { 6.0f, 3.0f, 0.0f, -3.0f, -6.0f, -9.0f, -12.0f, -18.0f })
        volume.addItem ((db > 0 ? "+" : "") + juce::String (db, 0) + " dB", true, std::abs (pad.gainDb - db) < 0.1f,
                        change ([db, pan = pad.pan] (te::AudioTrack& tr, int n) { DrumPads::setGain (tr, n, db, pan); }));
    m.addSubMenu ("Volume ("_t + juce::String (pad.gainDb, 0) + " dB)", volume, pad.soundIndex >= 0);

    juce::PopupMenu pan;
    const std::pair<float, juce::String> pans[] = { { -1.0f, "Esquerda"_t }, { -0.5f, "Meio esquerda"_t }, { 0.0f, "Centro"_t }, { 0.5f, "Meio direita"_t }, { 1.0f, "Direita"_t } };
    for (auto& [v, name] : pans)
        pan.addItem (name, true, std::abs (pad.pan - v) < 0.05f,
                     change ([v = v, db = pad.gainDb] (te::AudioTrack& tr, int n) { DrumPads::setGain (tr, n, db, v); }));
    m.addSubMenu ("Pan", pan, pad.soundIndex >= 0);

    juce::PopupMenu tune;
    for (int st : { 12, 7, 5, 3, 2, 1, 0, -1, -2, -3, -5, -7, -12 })
        tune.addItem ((st > 0 ? "+" : "") + juce::String (st) + (std::abs (st) == 1 ? " semitom"_t : " semitons"_t), true, pad.tuneSemitones == st,
                      change ([st] (te::AudioTrack& tr, int n) { DrumPads::setTune (tr, n, st); }));
    m.addSubMenu ("Afinação"_t + (pad.tuneSemitones != 0 ? " (" + juce::String (pad.tuneSemitones > 0 ? "+" : "") + juce::String (pad.tuneSemitones) + ")" : juce::String()),
                  tune, pad.soundIndex >= 0);

    juce::PopupMenu choke;
    choke.addItem ("Nenhum"_t, true, pad.chokeGroup == 0, change ([] (te::AudioTrack& tr, int n) { DrumPads::setChokeGroup (tr, n, 0); }));
    for (int g = 1; g <= 4; ++g)
        choke.addItem ("Grupo "_t + juce::String (g), true, pad.chokeGroup == g,
                       change ([g] (te::AudioTrack& tr, int n) { DrumPads::setChokeGroup (tr, n, g); }));
    choke.addSeparator();
    choke.addItem ("Um som do grupo corta os outros: o chimbal fechado corta o aberto"_t, false, false, nullptr);
    m.addSubMenu ("Grupo de choke"_t + (pad.chokeGroup > 0 ? " (" + juce::String (pad.chokeGroup) + ")" : juce::String()), choke, pad.soundIndex >= 0);

    m.addItem ("Tocar o som inteiro"_t, pad.soundIndex >= 0, pad.oneShot,
               change ([one = pad.oneShot] (te::AudioTrack& tr, int n) { DrumPads::setOneShot (tr, n, ! one); }));
    m.addSeparator();
    m.addItem ("Remover linha"_t, clip->getChannels().size() > 1, false, [this, note]
    {
        if (auto tr = getTrack())
        {
            state.edit().getUndoManager().beginNewTransaction();
            DrumPads::removePad (*tr, note);
            repaint();
        }
    });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (
        juce::Rectangle<int> (nameWidth - 22, gridArea().getY() + channel * rowHeight(), 22, rowHeight()))));
}

int StepSequencerView::rowAt (int y) const
{
    if (clip == nullptr) return -1;
    auto area = gridArea();
    if (y < area.getY()) return -1;
    return std::min ((y - area.getY()) / rowHeight(), clip->getChannels().size());
}

void StepSequencerView::dropSample (const juce::File& f, int y)
{
    auto t = getTrack();
    dropRow = -2;
    if (t == nullptr || ! DrumPads::isAudioFile (f)) return repaint();
    const int row = rowAt (y);
    state.edit().getUndoManager().beginNewTransaction();
    if (row >= 0 && row < clip->getChannels().size())
    {
        DrumPads::setSample (*t, clip->getChannels()[row]->noteNumber.get(), f);
        previewChannel (row);
    }
    else if (DrumPads::addPad (*t, f) >= 0)
    {
        previewChannel (clip->getChannels().size() - 1);
    }
    repaint();
}

bool StepSequencerView::isInterestedInFileDrag (const juce::StringArray& files)
{
    return clip != nullptr && files.size() == 1 && DrumPads::isAudioFile (juce::File (files[0]));
}

void StepSequencerView::filesDropped (const juce::StringArray& files, int, int y)   { dropSample (juce::File (files[0]), y); }
void StepSequencerView::fileDragMove (const juce::StringArray&, int, int y)         { dropRow = rowAt (y); repaint(); }
void StepSequencerView::fileDragExit (const juce::StringArray&)                     { dropRow = -2; repaint(); }

bool StepSequencerView::isInterestedInDragSource (const SourceDetails& d)
{
    return clip != nullptr && BrowserPanel::isAudioFile (BrowserPanel::getDraggedFile (d));
}

void StepSequencerView::itemDropped (const SourceDetails& d)        { dropSample (BrowserPanel::getDraggedFile (d), d.localPosition.y); }
void StepSequencerView::itemDragEnter (const SourceDetails& d)      { dropRow = rowAt (d.localPosition.y); repaint(); }
void StepSequencerView::itemDragMove (const SourceDetails& d)       { dropRow = rowAt (d.localPosition.y); repaint(); }
void StepSequencerView::itemDragExit (const SourceDetails&)         { dropRow = -2; repaint(); }

void StepSequencerView::timerCallback()
{
    static int lastStep = -2;
    auto s = currentStep();
    if (s != lastStep) { lastStep = s; repaint(); }
}
}
