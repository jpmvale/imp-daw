#include "ui/DeviceChainView.h"
#include "model/MidiEffects.h"
#include "model/VocalTuner.h"
#include "model/PitchDetect.h"
#include "model/InstrumentLibrary.h"
#include "ui/Theme.h"
#include "ui/Strings.h"
#include "model/SynthPresets.h"
#include "ui/BrowserPanel.h"

namespace imp
{
ParamKnob::ParamKnob (te::AutomatableParameter& p, MidiLearn& ml) : param (&p), midiLearn (ml)
{
    slider.onPopupMenu = [this] { MidiLearnUI::showMenu (midiLearn, *param, this); };
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    auto range = p.getValueRange();
    slider.setRange (range.getStart(), range.getEnd(), (double) p.valueRange.interval);
    if (auto def = p.getDefaultValue())
        slider.setDoubleClickReturnValue (true, *def);
    slider.onValueChange = [this]
    {
        param->setParameter ((float) slider.getValue(), juce::sendNotification);
        value.setText (param->getCurrentValueAsString(), juce::dontSendNotification);
    };
    slider.onDragStart = [this] { param->parameterChangeGestureBegin(); };
    slider.onDragEnd = [this] { param->parameterChangeGestureEnd(); };
    addAndMakeVisible (slider);

    name.setText (p.getParameterName(), juce::dontSendNotification);
    name.setFont (juce::FontOptions (10.5f));
    name.setJustificationType (juce::Justification::centred);
    name.setColour (juce::Label::textColourId, Colours::textDim);
    name.setMinimumHorizontalScale (0.6f);
    addAndMakeVisible (name);

    value.setFont (juce::FontOptions (10.0f));
    value.setJustificationType (juce::Justification::centred);
    value.setMinimumHorizontalScale (0.6f);
    addAndMakeVisible (value);
    update();
}

void ParamKnob::update()
{
    if (! slider.isMouseButtonDown() && std::abs (slider.getValue() - param->getCurrentValue()) > 1e-6)
        slider.setValue (param->getCurrentValue(), juce::dontSendNotification);
    value.setText (param->getCurrentValueAsString(), juce::dontSendNotification);

    juce::String text;
    const auto status = MidiLearnUI::getStatus (midiLearn, *param, text);
    if (status != learnStatus || text != learnText)
    {
        learnStatus = status;
        learnText = text;
        slider.setTooltip (status == MidiLearnUI::Status::mapped ? "MIDI: " + text + juce::String::fromUTF8 (" (botão direito para remover)")
                                                                 : juce::String::fromUTF8 ("Botão direito: aprender MIDI"));
        repaint();
    }
}

void ParamKnob::paintOverChildren (juce::Graphics& g)
{
    MidiLearnUI::drawBadge (g, value.getBounds(), learnStatus, learnText);
}

void ParamKnob::resized()
{
    auto r = getLocalBounds();
    name.setBounds (r.removeFromTop (14));
    value.setBounds (r.removeFromBottom (13));
    slider.setBounds (r.reduced (4, 0));
}

//==============================================================================
PluginCard::PluginCard (AppState& s, te::Plugin& p) : plugin (&p), state (s)
{
    enableButton.setClickingTogglesState (true);
    enableButton.setToggleState (p.isEnabled(), juce::dontSendNotification);
    enableButton.onClick = [this] { plugin->setEnabled (enableButton.getToggleState()); repaint(); };
    removeButton.setTooltip ("Remover");
    removeButton.onClick = [this]
    {
        state.edit().getUndoManager().beginNewTransaction();
        plugin->deleteFromParent();
    };
    editorButton.setTooltip ("Abrir a interface do plugin");
    editorButton.onClick = [this] { plugin->showWindowExplicitly(); };

    auto move = [this] (int delta)
    {
        auto list = plugin->getOwnerList();
        if (list == nullptr) return;
        auto track = plugin->getOwnerTrack();
        auto plugins = list->getPlugins();
        const int index = plugins.indexOf (plugin.get());
        const int target = index + delta;
        if (track == nullptr || ! juce::isPositiveAndBelow (target, plugins.size())) return;
        auto other = plugins[target];
        if (other == Project::getVolumePlugin (*track) || other == Project::getLevelMeter (*track)
            || dynamic_cast<te::VCAPlugin*> (other.get()) != nullptr) return;
        state.edit().getUndoManager().beginNewTransaction();
        te::Plugin::Ptr keep = plugin;
        keep->removeFromParent();
        list->insertPlugin (keep, target, nullptr);
    };
    leftButton.onClick = [move] { move (-1); };
    rightButton.onClick = [move] { move (1); };

    for (auto* b : { &enableButton, &removeButton, &leftButton, &rightButton })
        addAndMakeVisible (b);

    if (dynamic_cast<te::ExternalPlugin*> (&p) != nullptr)
        addAndMakeVisible (editorButton);

    if (auto fourOsc = dynamic_cast<te::FourOscPlugin*> (&p))
        addFourOscControls (*fourOsc);

    if (dynamic_cast<te::CompressorPlugin*> (&p) != nullptr)
        addSidechainControl();

    if (auto sampler = dynamic_cast<SamplerInstrument*> (&p))
        addSamplerControls (*sampler);

    auto tuner = dynamic_cast<VocalTunerPlugin*> (&p);
    if (tuner != nullptr)
        addTunerControls (*tuner);

    // Built-in plugins get knobs for their parameters; external plugins show their own UI
    auto params = p.getAutomatableParameters();
    const int maxKnobs = dynamic_cast<te::ExternalPlugin*> (&p) != nullptr ? 16 : 200;
    for (auto param : params)
    {
        if (knobs.size() >= maxKnobs) break;
        if (tuner != nullptr && (param == tuner->keyParam || param == tuner->scaleParam)) continue;   // menus instead
        addAndMakeVisible (knobs.add (new ParamKnob (*param, state.project.getMidiLearn())));
    }
}

int PluginCard::getPreferredWidth() const
{
    const int cols = (knobs.size() + rows - 1) / std::max (1, rows);
    const int extra = dynamic_cast<VocalTunerPlugin*> (plugin.get()) != nullptr ? 190
                    : waveform != nullptr ? 110 + 280 : 0;
    return std::max (combos.isEmpty() ? 250 : std::max (combos.size(), 2) * 118 + 16 + extra, cols * knobW + 16);
}

namespace
{
    /** The sampler's sound: peaks, the start/end range and the loop, and a drop target for files. */
    class SamplerWaveform : public juce::Component, public juce::FileDragAndDropTarget, public juce::DragAndDropTarget
    {
    public:
        explicit SamplerWaveform (SamplerInstrument& s) : sampler (&s) {}

        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds().toFloat();
            g.setColour (Colours::background);
            g.fillRoundedRectangle (r, 4.0f);

            auto s = dynamic_cast<SamplerInstrument*> (sampler.get());
            if (s == nullptr) return;

            if (! s->hasSound())
            {
                g.setColour (Colours::textDim);
                g.setFont (juce::FontOptions (11.5f));
                g.drawFittedText ("Arraste um som do navegador ou do computador para cá"_u, getLocalBounds().reduced (6), juce::Justification::centred, 2);
                return;
            }

            const int w = std::max (1, getWidth());
            if (cachedPath != s->soundPath.get() || peaks.getNumSamples() != w)
            {
                peaks = s->getWaveformForDisplay (w);
                cachedPath = s->soundPath.get();
            }

            const float mid = r.getCentreY(), half = r.getHeight() * 0.45f;
            g.setColour (Colours::accentBlue);
            for (int x = 0; x < w; ++x)
            {
                const float v = std::min (1.0f, peaks.getSample (0, x)) * half;
                g.drawVerticalLine (x, mid - v, mid + v);
            }

            // Shade what is outside start..end
            const float x0 = s->startParam->getCurrentValue() * r.getWidth();
            const float x1 = s->endParam->getCurrentValue() * r.getWidth();
            g.setColour (juce::Colours::black.withAlpha (0.55f));
            g.fillRect (r.withRight (x0));
            g.fillRect (r.withLeft (x1));
            g.setColour (s->loopOn.get() ? Colours::accent : Colours::text);
            g.drawVerticalLine ((int) x0, r.getY(), r.getBottom());
            g.drawVerticalLine ((int) std::min (x1, r.getRight() - 1.0f), r.getY(), r.getBottom());

            g.setColour (Colours::text);
            g.setFont (juce::FontOptions (10.5f));
            g.drawText (s->isInstrument() ? s->getInstrumentName() + juce::String::fromUTF8 ("  (instrumento do Imp, Dó4)")
                                          : s->getSoundFile().getFileName() + (s->loopOn.get() ? "  (loop)" : ""),
                        getLocalBounds().reduced (5, 2), juce::Justification::topLeft);
        }

        bool isInterestedInFileDrag (const juce::StringArray& files) override   { return BrowserPanel::isAudioFile (juce::File (files[0])); }
        void filesDropped (const juce::StringArray& files, int, int) override   { load (juce::File (files[0])); }
        bool isInterestedInDragSource (const SourceDetails& d) override         { return BrowserPanel::isAudioFile (BrowserPanel::getDraggedFile (d)); }
        void itemDropped (const SourceDetails& d) override                     { load (BrowserPanel::getDraggedFile (d)); }

        void load (const juce::File& f)
        {
            if (auto s = dynamic_cast<SamplerInstrument*> (sampler.get()))
            {
                s->edit.getUndoManager().beginNewTransaction();
                s->loadSound (f, s->rootNote.get());
                repaint();
            }
        }

    private:
        te::Plugin::Ptr sampler;
        juce::AudioBuffer<float> peaks;
        juce::String cachedPath;
    };

    juce::StringArray noteNames()
    {
        juce::StringArray names;
        for (int n = 0; n < 128; ++n)
            names.add (juce::MidiMessage::getMidiNoteName (n, true, true, 4));
        return names;
    }
}

namespace
{
    /** What the tuner hears: the sung note, how far off it is, and the note it goes to. */
    class TunerMeter : public juce::Component
    {
    public:
        explicit TunerMeter (VocalTunerPlugin& t) : tuner (&t) {}

        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds().toFloat();
            g.setColour (Colours::background);
            g.fillRoundedRectangle (r, 4.0f);
            auto t = dynamic_cast<VocalTunerPlugin*> (tuner.get());
            if (t == nullptr) return;

            const float heard = t->getDetectedMidi();
            const int target = t->getTargetMidi();
            auto text = r.reduced (6.0f, 2.0f);
            g.setFont (juce::FontOptions (10.5f));
            if (heard < 0.0f || target < 0)
            {
                g.setColour (Colours::textDim);
                g.drawText ("Esperando a voz..."_u, text, juce::Justification::centred);
                return;
            }

            const int heardNote = juce::roundToInt (heard);
            const int cents = juce::roundToInt ((heard - (float) heardNote) * 100.0f);
            auto name = [] (int n) { return juce::MidiMessage::getMidiNoteName (n, true, true, 4); };
            g.setColour (Colours::text);
            g.drawText ("Ouvindo " + name (heardNote) + (cents >= 0 ? " +" : " ") + juce::String (cents) + " cents", text.removeFromTop (14), juce::Justification::left);
            g.setColour (Colours::accent);
            g.drawText (juce::String::fromUTF8 ("→ ") + name (target), text.removeFromTop (14), juce::Justification::left);

            // Needle: distance to the target note, +-100 cents
            auto bar = text.removeFromBottom (6.0f);
            g.setColour (Colours::panel.brighter (0.1f));
            g.fillRoundedRectangle (bar, 2.0f);
            g.setColour (Colours::textDim);
            g.drawVerticalLine ((int) bar.getCentreX(), bar.getY() - 2, bar.getBottom() + 2);
            const float off = juce::jlimit (-1.0f, 1.0f, heard - (float) target);
            g.setColour (std::abs (off) < 0.1f ? juce::Colours::lightgreen : Colours::accent);
            g.fillEllipse (bar.getCentreX() + off * bar.getWidth() * 0.5f - 4.0f, bar.getCentreY() - 4.0f, 8.0f, 8.0f);
        }

    private:
        te::Plugin::Ptr tuner;
    };
}

void PluginCard::addTunerControls (VocalTunerPlugin& tuner)
{
    te::Plugin::Ptr keep = &tuner;
    auto addCombo = [this] (const juce::String& label, const juce::StringArray& items, int selected, std::function<void (int)> onChange)
    {
        auto c = combos.add (new juce::ComboBox());
        c->addItemList (items, 1);
        c->setSelectedItemIndex (selected, juce::dontSendNotification);
        c->onChange = [c, onChange] { onChange (c->getSelectedItemIndex()); };
        addAndMakeVisible (c);
        auto l = comboLabels.add (new juce::Label ({}, label));
        l->setFont (juce::FontOptions (10.5f));
        l->setColour (juce::Label::textColourId, Colours::textDim);
        addAndMakeVisible (l);
    };
    addCombo ("Tom", ChordPlugin::getKeyNames(), juce::roundToInt (tuner.keyParam->getCurrentValue()), [this, keep] (int i)
    {
        if (auto t = dynamic_cast<VocalTunerPlugin*> (keep.get()); t != nullptr && i >= 0)
        {
            state.edit().getUndoManager().beginNewTransaction();
            t->keyParam->setParameter ((float) i, juce::sendNotification);
        }
    });
    addCombo ("Escala", PitchDetect::getScaleNames(), juce::roundToInt (tuner.scaleParam->getCurrentValue()), [this, keep] (int i)
    {
        if (auto t = dynamic_cast<VocalTunerPlugin*> (keep.get()); t != nullptr && i >= 0)
        {
            state.edit().getUndoManager().beginNewTransaction();
            t->scaleParam->setParameter ((float) i, juce::sendNotification);
        }
    });
    waveform = std::make_unique<TunerMeter> (tuner);
    addAndMakeVisible (*waveform);
}

void PluginCard::addSamplerControls (SamplerInstrument& sampler)
{
    te::Plugin::Ptr keep = &sampler;
    auto addCombo = [this] (const juce::String& label, const juce::StringArray& items, int selected, std::function<void (int)> onChange)
    {
        auto c = combos.add (new juce::ComboBox());
        c->addItemList (items, 1);
        c->setSelectedItemIndex (selected, juce::dontSendNotification);
        c->onChange = [c, onChange] { onChange (c->getSelectedItemIndex()); };
        addAndMakeVisible (c);
        auto l = comboLabels.add (new juce::Label ({}, label));
        l->setFont (juce::FontOptions (10.5f));
        l->setColour (juce::Label::textColourId, Colours::textDim);
        addAndMakeVisible (l);
    };

    juce::StringArray instruments { "Som do arquivo" };
    int current = 0;
    for (auto& info : InstrumentLibrary::getInstruments())
    {
        instruments.add (info.name);
        if (sampler.isInstrument() && info.id == sampler.instrumentId.get()) current = instruments.size() - 1;
    }
    addCombo ("Instrumento", instruments, current, [this, keep] (int i)
    {
        auto s = dynamic_cast<SamplerInstrument*> (keep.get());
        if (s == nullptr || i <= 0) return;
        juce::MouseCursor::showWaitCursor();
        state.edit().getUndoManager().beginNewTransaction();
        s->loadInstrument (InstrumentLibrary::getInstruments()[(size_t) i - 1].id);
        juce::MouseCursor::hideWaitCursor();
        if (waveform != nullptr) waveform->repaint();
        for (auto k : knobs) k->update();
    });
    combos.getLast()->setTooltip ("Piano, cordas, violão, baixo e marimba do Imp, ou o som que você carregar"_u);

    addCombo ("Vozes", { "Poli", "Mono (glide)" }, sampler.voiceMode.get(), [keep] (int i)
    {
        if (auto s = dynamic_cast<SamplerInstrument*> (keep.get())) s->voiceMode = i;
    });
    addCombo ("Loop", { "Desligado", "Ligado (entre início e fim)"_u }, sampler.loopOn.get() ? 1 : 0, [keep] (int i)
    {
        if (auto s = dynamic_cast<SamplerInstrument*> (keep.get())) s->loopOn = i == 1;
    });
    addCombo ("Nota raiz", noteNames(), sampler.rootNote.get(), [keep] (int i)
    {
        if (auto s = dynamic_cast<SamplerInstrument*> (keep.get()); s != nullptr && i >= 0) s->rootNote = i;
    });
    combos.getLast()->setTooltip ("A nota em que o som toca na altura original");

    loadSoundButton = std::make_unique<juce::TextButton> ("Carregar som...");
    loadSoundButton->onClick = [this, keep]
    {
        chooser = std::make_shared<juce::FileChooser> ("Som para o sampler", juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                       "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this, keep] (const juce::FileChooser& fc)
        {
            if (auto s = dynamic_cast<SamplerInstrument*> (keep.get()); s != nullptr && fc.getResult().existsAsFile())
            {
                state.edit().getUndoManager().beginNewTransaction();
                s->loadSound (fc.getResult(), s->rootNote.get());
                if (waveform != nullptr) waveform->repaint();
            }
        });
    };
    addAndMakeVisible (*loadSoundButton);

    waveform = std::make_unique<SamplerWaveform> (sampler);
    addAndMakeVisible (*waveform);
}

void PluginCard::addSidechainControl()
{
    sidechainBox = combos.add (new juce::ComboBox());
    sidechainBox->setTooltip ("Faixa que comanda o compressor: quando ela toca, esta faixa abaixa (ex.: o bumbo abaixando o baixo)");
    sidechainBox->onChange = [this]
    {
        const int i = sidechainBox->getSelectedItemIndex();
        state.edit().getUndoManager().beginNewTransaction();
        state.project.setSidechainSource (*plugin, i > 0 ? sidechainTracks[i - 1].get() : nullptr);
    };
    addAndMakeVisible (sidechainBox);

    auto l = comboLabels.add (new juce::Label ({}, "Sidechain"));
    l->setFont (juce::FontOptions (10.5f));
    l->setColour (juce::Label::textColourId, Colours::textDim);
    addAndMakeVisible (l);
    refreshSidechainBox();
}

void PluginCard::refreshSidechainBox()
{
    if (sidechainBox == nullptr || sidechainBox->isPopupActive())
        return;

    juce::Array<te::AudioTrack::Ptr> candidates;
    for (auto t : state.project.getTracks())
        if (t != plugin->getOwnerTrack() && getTrackKind (*t) != TrackKind::returnBus)
            candidates.add (t);

    bool same = candidates.size() == sidechainTracks.size() && sidechainBox->getNumItems() == candidates.size() + 1;
    for (int i = 0; same && i < candidates.size(); ++i)
        same = candidates[i] == sidechainTracks[i] && sidechainBox->getItemText (i + 1) == candidates[i]->getName();

    if (! same)
    {
        sidechainTracks = candidates;
        sidechainBox->clear (juce::dontSendNotification);
        sidechainBox->addItem ("Nenhum (normal)", 1);
        for (int i = 0; i < candidates.size(); ++i)
            sidechainBox->addItem (candidates[i]->getName(), i + 2);
    }

    auto source = state.project.getSidechainSource (*plugin);
    const int index = source != nullptr ? sidechainTracks.indexOf (te::AudioTrack::Ptr (source)) + 1 : 0;
    sidechainBox->setSelectedItemIndex (juce::jmax (0, index), juce::dontSendNotification);
}

void PluginCard::addFourOscControls (te::FourOscPlugin& synth)
{
    te::Plugin::Ptr keep = &synth;
    auto addCombo = [this] (const juce::String& label, const juce::StringArray& items, int selectedIndex, std::function<void (int)> onChange)
    {
        auto c = combos.add (new juce::ComboBox());
        c->addItemList (items, 1);
        c->setSelectedItemIndex (selectedIndex, juce::dontSendNotification);
        c->onChange = [c, onChange] { onChange (c->getSelectedItemIndex()); };
        addAndMakeVisible (c);
        auto l = comboLabels.add (new juce::Label ({}, label));
        l->setFont (juce::FontOptions (10.5f));
        l->setColour (juce::Label::textColourId, Colours::textDim);
        addAndMakeVisible (l);
        return c;
    };

    auto presetBox = addCombo ("Preset", SynthPresets::getNames(), -1, [this, keep] (int i)
    {
        if (i < 0) return;
        state.edit().getUndoManager().beginNewTransaction();
        if (auto s = dynamic_cast<te::FourOscPlugin*> (keep.get()))
            SynthPresets::apply (*s, i);
        // Refresh the other combos
        juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<PluginCard> (this)] { if (sp != nullptr) sp->update(); });
    });
    presetBox->setTextWhenNothingSelected ("Escolher...");

    for (int i = 0; i < synth.oscParams.size(); ++i)
        addCombo ("Osc " + juce::String (i + 1), SynthPresets::getWaveNames(), synth.oscParams[i]->waveShapeValue.get(), [keep, i] (int v)
        {
            if (auto s = dynamic_cast<te::FourOscPlugin*> (keep.get())) s->oscParams[i]->waveShapeValue = v;
        });

    addCombo ("Filtro", SynthPresets::getFilterNames(), synth.filterTypeValue.get(), [keep] (int v)
    {
        if (auto s = dynamic_cast<te::FourOscPlugin*> (keep.get())) s->filterTypeValue = v;
    });
    addCombo ("Vozes", { "Mono", "Legato", "Poli" }, synth.voiceModeValue.get(), [keep] (int v)
    {
        if (auto s = dynamic_cast<te::FourOscPlugin*> (keep.get())) s->voiceModeValue = v;
    });

    // Built-in effects of the synth as toggles
    juce::StringArray fx { juce::String::fromUTF8 ("Nenhum"), juce::String::fromUTF8 ("Reverb"), juce::String::fromUTF8 ("Delay"), juce::String::fromUTF8 ("Chorus"), juce::String::fromUTF8 ("Distorção") };
    juce::ignoreUnused (fx);
}

void PluginCard::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (2.0f);
    g.setColour (Colours::panelLight);
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (plugin->isEnabled() ? Colours::accent : Colours::outline);
    g.drawRoundedRectangle (r, 6.0f, 1.0f);

    g.setColour (plugin->isEnabled() ? Colours::text : Colours::textDim);
    g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    g.drawText (plugin->getName(), getLocalBounds().removeFromTop (30).reduced (10, 0).withTrimmedRight (150), juce::Justification::centredLeft);

    if (knobs.isEmpty())
    {
        g.setColour (Colours::textDim);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText ("Sem parâmetros"_u, getLocalBounds().withTrimmedTop (30), juce::Justification::centred);
    }
}

void PluginCard::resized()
{
    auto r = getLocalBounds().reduced (6);
    auto top = r.removeFromTop (22);
    removeButton.setBounds (top.removeFromRight (24));
    top.removeFromRight (3);
    rightButton.setBounds (top.removeFromRight (22));
    leftButton.setBounds (top.removeFromRight (22));
    top.removeFromRight (3);
    enableButton.setBounds (top.removeFromRight (36));
    if (editorButton.isVisible())
    {
        top.removeFromRight (3);
        editorButton.setBounds (top.removeFromRight (50));
    }
    r.removeFromTop (6);

    if (! combos.isEmpty())
    {
        auto row = r.removeFromTop (40);
        for (int i = 0; i < combos.size(); ++i)
        {
            auto cell = row.removeFromLeft (114);
            row.removeFromLeft (4);
            comboLabels[i]->setBounds (cell.removeFromTop (14));
            combos[i]->setBounds (cell.withHeight (24));
        }
        if (loadSoundButton != nullptr)
        {
            loadSoundButton->setBounds (row.removeFromLeft (104).withTrimmedTop (14).withHeight (24));
            row.removeFromLeft (6);
        }
        if (waveform != nullptr)
            waveform->setBounds (row.withHeight (40));
        r.removeFromTop (6);
    }

    rows = std::max (1, r.getHeight() / knobH);
    for (int i = 0; i < knobs.size(); ++i)
        knobs[i]->setBounds (r.getX() + (i / rows) * knobW, r.getY() + (i % rows) * knobH, knobW, knobH);
}

void PluginCard::update()
{
    for (auto k : knobs) k->update();
    refreshSidechainBox();
    if (waveform != nullptr) waveform->repaint();

    if (auto s = dynamic_cast<te::FourOscPlugin*> (plugin.get()); s != nullptr && combos.size() >= 7)
    {
        for (int i = 0; i < 4; ++i)
            if (! combos[i + 1]->isPopupActive())
                combos[i + 1]->setSelectedItemIndex (s->oscParams[i]->waveShapeValue.get(), juce::dontSendNotification);
        combos[5]->setSelectedItemIndex (s->filterTypeValue.get(), juce::dontSendNotification);
        combos[6]->setSelectedItemIndex (s->voiceModeValue.get(), juce::dontSendNotification);
    }

    if (auto t = dynamic_cast<VocalTunerPlugin*> (plugin.get()); t != nullptr && combos.size() >= 2)
    {
        if (! combos[0]->isPopupActive())
            combos[0]->setSelectedItemIndex (juce::roundToInt (t->keyParam->getCurrentValue()), juce::dontSendNotification);
        if (! combos[1]->isPopupActive())
            combos[1]->setSelectedItemIndex (juce::roundToInt (t->scaleParam->getCurrentValue()), juce::dontSendNotification);
    }
}

//==============================================================================
DeviceChainView::DeviceChainView (AppState& s) : state (s)
{
    viewport.setViewedComponent (&content, false);
    viewport.setScrollBarsShown (false, true);
    addAndMakeVisible (viewport);

    addButton.onClick = [this] { showAddMenu(); };
    addAndMakeVisible (addButton);

    title.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    addAndMakeVisible (title);

    emptyLabel.setText ("Selecione uma faixa para ver o instrumento e os efeitos dela."_u, juce::dontSendNotification);
    emptyLabel.setJustificationType (juce::Justification::centred);
    emptyLabel.setColour (juce::Label::textColourId, Colours::textDim);
    addChildComponent (emptyLabel);

    watcher.onChange = [this] { rebuild(); };
    state.addChangeListener (this);
    rebuild();
    startTimerHz (15);
}

DeviceChainView::~DeviceChainView()
{
    state.removeChangeListener (this);
}

void DeviceChainView::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (state.getChainTrack() != track.get())
        rebuild();
}

void DeviceChainView::rebuild()
{
    track = state.getChainTrack();
    emptyLabel.setVisible (track == nullptr);
    addButton.setEnabled (track != nullptr);

    if (track == nullptr)
    {
        cards.clear();
        watcher.watch ({});
        title.setText ({}, juce::dontSendNotification);
        return;
    }

    watcher.watch (track->pluginList.state);
    title.setText (dynamic_cast<te::FolderTrack*> (track.get()) != nullptr ? "Grupo: " + track->getName() : track->getName(),
                   juce::dontSendNotification);

    auto plugins = state.project.getUserPlugins (*track);
    bool same = plugins.size() == cards.size();
    for (int i = 0; same && i < plugins.size(); ++i)
        same = cards[i]->plugin.get() == plugins[i];

    if (! same)
    {
        cards.clear();
        for (auto p : plugins)
            content.addAndMakeVisible (cards.add (new PluginCard (state, *p)));
    }
    resized();
}

void DeviceChainView::showAddMenu()
{
    if (track == nullptr) return;
    juce::PopupMenu m;
    te::Track::Ptr t = track;
    const bool isAudioTrack = dynamic_cast<te::AudioTrack*> (t.get()) != nullptr;

    for (auto& e : getBuiltInEffects())
        m.addItem (juce::String::fromUTF8 (e.displayName.toRawUTF8()), [this, t, type = e.xmlTypeName]
        {
            state.edit().getUndoManager().beginNewTransaction();
            state.project.addEffect (*t, type);
        });

    // Ducking: a compressor already wired to another track
    juce::PopupMenu sidechain;
    for (auto source : state.project.getTracks())
        if (source != t.get() && getTrackKind (*source) != TrackKind::returnBus)
            sidechain.addItem ("Abaixar quando " + source->getName() + " tocar", [this, t, src = te::AudioTrack::Ptr (source)]
            {
                state.edit().getUndoManager().beginNewTransaction();
                state.project.addSidechainCompressor (*t, *src);
            });
    if (sidechain.getNumItems() == 0)
        sidechain.addItem ("Crie outra faixa primeiro (ex.: a bateria)", false, false, nullptr);
    m.addSubMenu ("Compressor com sidechain", sidechain);

    juce::PopupMenu instruments;
    instruments.addItem ("Sintetizador 4OSC", [this, t]
    {
        state.edit().getUndoManager().beginNewTransaction();
        if (auto p = state.edit().getPluginCache().createNewPlugin (te::FourOscPlugin::xmlTypeName, {}))
            t->pluginList.insertPlugin (p, 0, nullptr);
    });
    instruments.addItem ("Sampler (um som no teclado)", [this, t]
    {
        state.edit().getUndoManager().beginNewTransaction();
        if (auto p = state.edit().getPluginCache().createNewPlugin (SamplerInstrument::xmlTypeName, {}))
            t->pluginList.insertPlugin (p, 0, nullptr);
    });
    if (isAudioTrack)
    {
        juce::PopupMenu midiFx;
        midiFx.addItem (juce::String::fromUTF8 ("Arpejador (segure um acorde, ele toca nota a nota)"), [this, t]
        {
            state.edit().getUndoManager().beginNewTransaction();
            state.project.addEffect (*t, ArpeggiatorPlugin::xmlTypeName);
        });
        midiFx.addItem (juce::String::fromUTF8 ("Acordes (cada nota vira um acorde)"), [this, t]
        {
            state.edit().getUndoManager().beginNewTransaction();
            state.project.addEffect (*t, ChordPlugin::xmlTypeName);
        });
        m.addSeparator();
        m.addSubMenu ("Efeitos MIDI", midiFx);
        m.addSubMenu ("Instrumentos internos", instruments);
    }

    // Third-party plugins found by the scanner
    auto& known = state.edit().engine.getPluginManager().knownPluginList;
    juce::PopupMenu external;
    for (auto& desc : known.getTypes())
        if (isAudioTrack || ! desc.isInstrument)
        external.addItem (desc.manufacturerName + " - " + desc.name + " (" + desc.pluginFormatName + ")", [this, t, desc]
        {
            state.edit().getUndoManager().beginNewTransaction();
            if (auto p = state.edit().getPluginCache().createNewPlugin (te::ExternalPlugin::xmlTypeName, desc))
            {
                // Instruments go first, effects before the volume
                if (desc.isInstrument)
                    t->pluginList.insertPlugin (p, 0, nullptr);
                else
                {
                    int index = t->pluginList.size();
                    if (auto v = Project::getVolumePlugin (*t)) index = t->pluginList.indexOf (v);
                    t->pluginList.insertPlugin (p, index, nullptr);
                }
                p->showWindowExplicitly();
            }
        });

    if (external.getNumItems() == 0)
        external.addItem ("Nenhum plugin encontrado. Use o menu Plugins > Procurar plugins.", false, false, nullptr);
    m.addSubMenu ("Plugins VST3/AU", external);

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (addButton));
}

void DeviceChainView::timerCallback()
{
    for (auto c : cards) c->update();
}

void DeviceChainView::paint (juce::Graphics& g)
{
    g.fillAll (Colours::panel);
}

void DeviceChainView::resized()
{
    auto r = getLocalBounds().reduced (6);
    auto top = r.removeFromTop (28);
    title.setBounds (top.removeFromLeft (200));
    addButton.setBounds (top.removeFromLeft (90).reduced (0, 2));
    r.removeFromTop (4);
    emptyLabel.setBounds (r);
    viewport.setBounds (r);

    const int h = r.getHeight() - 12;
    int x = 0;
    for (auto c : cards)
    {
        c->setBounds (x, 0, 300, h);   // first pass to know rows
        const int w = c->getPreferredWidth();
        c->setBounds (x, 0, w, h);
        x += w + 6;
    }
    content.setSize (std::max (x, r.getWidth()), h);
}
}
