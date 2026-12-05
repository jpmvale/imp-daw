#include "ui/StepSequencerView.h"
#include "model/DrumKit.h"
#include "model/Session.h"
#include "ui/Theme.h"
#include "ui/Strings.h"
#include "model/Patterns.h"

namespace imp
{
StepSequencerView::StepSequencerView (AppState& s) : state (s)
{
    stepsBox.addItem ("16 passos", 16);
    stepsBox.addItem ("32 passos", 32);
    stepsBox.addItem ("8 passos", 8);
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
    kitBox.setTooltip ("Troca os sons de todas as linhas pelo kit escolhido (os padrões continuam)"_u);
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
    randomButton.setButtonText ("Aleatório"_u);
    randomButton.onClick = [this] { if (clip != nullptr) { state.edit().getUndoManager().beginNewTransaction(); clip->getPattern (0).randomiseSteps(); } };
    newPatternButton.setButtonText ("Novo padrão"_u);
    newPatternButton.setTooltip ("Cria outro clipe de bateria depois do último"_u);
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

    grooveButton.setTooltip ("Batidas prontas: troca os passos deste clipe por um groove"_u);
    grooveButton.onClick = [this]
    {
        if (clip == nullptr) return;
        juce::PopupMenu m;
        auto names = Patterns::getDrumPatternNames();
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
        m.addSubMenu ("Groove e o BPM dele"_u, withTempo);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (grooveButton));
    };

    for (auto* b : { &clearButton, &randomButton, &newPatternButton, &grooveButton })
        addAndMakeVisible (b);

    titleLabel.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    addAndMakeVisible (titleLabel);

    emptyLabel.setText ("Selecione um clipe de bateria (ou uma faixa de bateria) para editar os passos."_u, juce::dontSendNotification);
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
    startTimerHz (30);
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
    for (auto* comp : std::initializer_list<juce::Component*> { &stepsBox, &kitBox, &clearButton, &randomButton, &newPatternButton, &grooveButton })
        comp->setEnabled (has);

    if (has)
    {
        watcher.watch (c->state);
        stepsBox.setSelectedId (c->getPattern (0).getNumNotes(), juce::dontSendNotification);
        if (auto t = dynamic_cast<te::AudioTrack*> (c->getTrack()))
            kitBox.setSelectedItemIndex (DrumKit::getKitIds().indexOf (state.project.getDrumKit (*t)), juce::dontSendNotification);
        titleLabel.setText (c->getTrack()->getName() + juce::String::fromUTF8 (" \xe2\x80\x94 ") + c->getName(), juce::dontSendNotification);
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
    channel = (p.y - area.getY()) / rowHeight;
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
    auto colour = clip->getTrack()->getColour();

    for (int c = 0; c < numChans; ++c)
    {
        auto y = area.getY() + c * rowHeight;
        auto nameR = juce::Rectangle<int> (8, y, nameWidth - 8, rowHeight).reduced (0, 2);
        g.setColour (Colours::panelLight);
        g.fillRoundedRectangle (nameR.toFloat(), 4.0f);
        g.setColour (Colours::text);
        g.setFont (juce::FontOptions (13.0f));
        g.drawText (clip->getChannels()[c]->name.get(), nameR.reduced (8, 0).withTrimmedRight (20), juce::Justification::centredLeft);
        g.setColour (Colours::textDim);
        g.drawText ("...", nameR.removeFromRight (22), juce::Justification::centred);

        for (int s = 0; s < numSteps; ++s)
        {
            auto cell = juce::Rectangle<float> (area.getX() + s * cellW, (float) y, cellW, (float) rowHeight).reduced (2.0f, 3.0f);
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

    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText ("Clique para ligar/desligar. Arraste para pintar. Roda do mouse muda a intensidade. Clique no nome para ouvir, em \"...\" para trocar o som."_u,
                getLocalBounds().removeFromBottom (18).reduced (10, 0), juce::Justification::centredLeft);
}

void StepSequencerView::resized()
{
    auto bar = getLocalBounds().removeFromTop (topBar).reduced (8, 5);
    titleLabel.setBounds (bar.removeFromLeft (240));
    stepsBox.setBounds (bar.removeFromLeft (110));
    bar.removeFromLeft (6);
    clearButton.setBounds (bar.removeFromLeft (70));
    bar.removeFromLeft (6);
    randomButton.setBounds (bar.removeFromLeft (80));
    bar.removeFromLeft (6);
    newPatternButton.setBounds (bar.removeFromLeft (110));
    bar.removeFromLeft (6);
    grooveButton.setBounds (bar.removeFromLeft (90));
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
        channel = (e.y - area.getY()) / rowHeight;
        if (! juce::isPositiveAndBelow (channel, clip->getChannels().size())) return;
        if (e.x > nameWidth - 22 || e.mods.isPopupMenu()) loadSample (channel);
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

void StepSequencerView::loadSample (int channel)
{
    auto chooser = std::make_shared<juce::FileChooser> ("Escolha um sample", juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                        "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
    te::StepClip::Ptr c = clip;
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this, chooser, c, channel] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (! f.existsAsFile() || c == nullptr) return;
        if (auto sampler = getSampler())
        {
            auto ch = c->getChannels()[channel];
            const int note = ch->noteNumber.get();

            // Find the sound mapped to this channel's note
            for (int i = 0; i < sampler->getNumSounds(); ++i)
                if (sampler->getKeyNote (i) == note)
                {
                    sampler->setSoundMedia (i, f.getFullPathName());
                    ch->name = f.getFileNameWithoutExtension();
                    repaint();
                    return;
                }

            sampler->addSound (f.getFullPathName(), f.getFileNameWithoutExtension(), 0.0, 0.0, 0.0f);
            sampler->setSoundParams (sampler->getNumSounds() - 1, note, note, note);
            ch->name = f.getFileNameWithoutExtension();
            repaint();
        }
    });
}

void StepSequencerView::timerCallback()
{
    static int lastStep = -2;
    auto s = currentStep();
    if (s != lastStep) { lastStep = s; repaint(); }
}
}
