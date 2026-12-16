#include "ui/DeviceChainView.h"
#include "ui/SurroundUI.h"
#include "ui/ModulationUI.h"
#include "ui/RackPanel.h"
#include "ui/LfoCard.h"
#include "model/Racks.h"
#include "model/Modulation.h"
#include "model/VocalEffects.h"
#include "model/MidiEffects.h"
#include "model/VocalTuner.h"
#include "model/ConvolutionReverb.h"
#include "model/Vocoder.h"
#include "model/PitchDetect.h"
#include "model/InstrumentLibrary.h"
#include "ui/Theme.h"
#include "ui/Strings.h"
#include "ui/CpuMenu.h"
#include "model/SynthPresets.h"
#include "ui/BrowserPanel.h"
#include "model/WavetableSynth.h"
#include "model/GranularSynth.h"
#include "model/Spectrum.h"
#include "ui/SpectrumView.h"
#include "model/PluginSandbox.h"

namespace imp
{
ParamKnob::ParamKnob (te::AutomatableParameter& p, MidiLearn& ml) : param (&p), midiLearn (ml)
{
    slider.onPopupMenu = [this] { ModulationUI::showMenu (*param, midiLearn, this); };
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
    // The knob shows the value the user set; modulation is drawn as a ring around it
    const auto base = param->getCurrentBaseValue();
    if (! slider.isMouseButtonDown() && std::abs (slider.getValue() - base) > 1e-6)
        slider.setValue (base, juce::dontSendNotification);
    if (dynamic_cast<te::MacroParameter*> (param.get()) != nullptr)   // macros go from 0 to 100%
        value.setText (juce::String (juce::roundToInt (param->getCurrentValue() * 100.0f)) + "%", juce::dontSendNotification);
    else
        value.setText (param->getCurrentValueAsString(), juce::dontSendNotification);
    if (name.getText() != param->getParameterName())   // macros can be renamed
        name.setText (param->getParameterName(), juce::dontSendNotification);

    const float modulated = param->hasActiveModifierAssignments() ? param->getCurrentValue() : std::numeric_limits<float>::lowest();
    if (! juce::exactlyEqual (modulated, lastModulated))
    {
        lastModulated = modulated;
        repaint();
    }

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
    ModulationUI::drawIndicator (g, slider, *param);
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
static std::unique_ptr<juce::Component> makeEqGraph (te::EqualiserPlugin&, juce::UndoManager&);

PluginCard::PluginCard (AppState& s, te::Plugin& p) : plugin (&p), state (s)
{
    enableButton.setClickingTogglesState (true);
    enableButton.setToggleState (p.isEnabled(), juce::dontSendNotification);
    enableButton.onClick = [this] { plugin->setEnabled (enableButton.getToggleState()); repaint(); };
    removeButton.setTooltip ("Remover");
    removeButton.onClick = [this]
    {
        state.edit().getUndoManager().beginNewTransaction();
        if (auto rack = dynamic_cast<te::RackInstance*> (plugin.get()))
            Racks::remove (*rack);
        else if (plugin->isInRack())
            Racks::removePlugin (*plugin);
        else
            plugin->deleteFromParent();
    };
    editorButton.setTooltip ("Abrir a interface do plugin");
    editorButton.onClick = [this]
    {
        if (auto s = dynamic_cast<SandboxedPlugin*> (plugin.get()))
            s->isEditorShowing() ? s->hideEditor() : s->showEditor();
        else
            plugin->showWindowExplicitly();
    };

    auto move = [this] (int delta)
    {
        if (plugin->isInRack())
        {
            state.edit().getUndoManager().beginNewTransaction();
            Racks::movePlugin (*plugin, delta);
            return;
        }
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

    if (PluginSandbox::isThirdParty (p))
        addAndMakeVisible (editorButton);

    if (auto s = dynamic_cast<SandboxedPlugin*> (&p))
    {
        // A crashed or hung plugin: the card says so and offers to reload it
        reloadButton = std::make_unique<juce::TextButton> ("Recarregar");
        reloadButton->setTooltip (juce::String::fromUTF8 ("Abre o plugin de novo num processo novo, com o último ajuste salvo"));
        reloadButton->onClick = [this]
        {
            if (auto sp = dynamic_cast<SandboxedPlugin*> (plugin.get()))
                sp->restart();
        };
        addChildComponent (*reloadButton);
        sandboxStatus = (int) s->getStatus();
    }

    if (auto fourOsc = dynamic_cast<te::FourOscPlugin*> (&p))
        addFourOscControls (*fourOsc);

    if (dynamic_cast<te::CompressorPlugin*> (&p) != nullptr || dynamic_cast<VocoderPlugin*> (&p) != nullptr)
        addSidechainControl();

    if (auto conv = dynamic_cast<ConvolutionReverbPlugin*> (&p))
        addConvolutionControls (*conv);

    if (auto sampler = dynamic_cast<SamplerInstrument*> (&p))
        addSamplerControls (*sampler);

    if (auto wavetable = dynamic_cast<WavetableSynth*> (&p))
        addWavetableControls (*wavetable);

    if (auto granular = dynamic_cast<GranularSynth*> (&p))
        addGranularControls (*granular);

    if (auto eq = dynamic_cast<te::EqualiserPlugin*> (&p))
    {
        eqGraph = makeEqGraph (*eq, state.edit().getUndoManager());
        addAndMakeVisible (*eqGraph);
    }

    if (auto analyser = dynamic_cast<SpectrumPlugin*> (&p))
    {
        spectrumView = std::make_unique<SpectrumCard> (state, *analyser);
        addAndMakeVisible (*spectrumView);
    }

    auto tuner = dynamic_cast<VocalTunerPlugin*> (&p);
    if (tuner != nullptr)
        addTunerControls (*tuner);

    // A rack shows its macros, chains and the plugins of one chain instead of knobs
    if (auto rack = dynamic_cast<te::RackInstance*> (&p))
    {
        rackPanel = std::make_unique<RackPanel> (state, *rack);
        addAndMakeVisible (*rackPanel);
        rows = 3;
        return;
    }

    addParamKnobs();
}

void PluginCard::addParamKnobs()
{
    // Built-in plugins get knobs for their parameters; external plugins show their own UI
    auto tuner = dynamic_cast<VocalTunerPlugin*> (plugin.get());
    auto params = plugin->getAutomatableParameters();
    const int maxKnobs = PluginSandbox::isThirdParty (*plugin) ? 16 : 200;
    for (auto param : params)
    {
        if (knobs.size() >= maxKnobs) break;
        if (tuner != nullptr && (param == tuner->keyParam || param == tuner->scaleParam)) continue;   // menus instead
        addAndMakeVisible (knobs.add (new ParamKnob (*param, state.project.getMidiLearn())));
    }
}

PluginCard::~PluginCard() = default;

void PluginCard::mouseDown (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu() || e.y > 30)
        return;

    // Right-click on the title: put the plugin in a rack, or rename a rack
    juce::PopupMenu m;
    if (auto rack = dynamic_cast<te::RackInstance*> (plugin.get()))
    {
        te::RackType::Ptr type = rack->type;
        m.addItem ("Renomear rack", [type]
        {
            ModulationUI::askForName ("Renomear rack", type->rackName.get(), [type] (juce::String n) { if (n.isNotEmpty()) type->rackName = n; });
        });
    }
    else if (! plugin->isInRack() && plugin->getOwnerTrack() != nullptr && te::RackType::isPluginAllowed (plugin))
    {
        m.addItem (juce::String::fromUTF8 ("Colocar num rack (para somar outras cadeias em paralelo)"), [this]
        {
            state.edit().getUndoManager().beginNewTransaction();
            Racks::wrap (state.project, *plugin);
        });
    }
    if (PluginSandbox::isThirdParty (*plugin) && plugin->getOwnerList() != nullptr)
    {
        const bool isolated = PluginSandbox::isIsolated (*plugin);
        m.addItem (juce::String::fromUTF8 ("Rodar isolado (se o plugin travar, o Imp continua)"), true, isolated, [this, isolated]
        {
            state.edit().getUndoManager().beginNewTransaction();
            PluginSandbox::setIsolated (*plugin, ! isolated);
        });
    }
    if (m.getNumItems() > 0)
        m.showMenuAsync ({});
}

int PluginCard::getPreferredWidth() const
{
    if (rackPanel != nullptr)
        return rackPanel->getPreferredWidth() + 16;
    const int cols = (knobs.size() + rows - 1) / std::max (1, rows);
    const int extra = dynamic_cast<VocalTunerPlugin*> (plugin.get()) != nullptr ? 190
                    : waveform != nullptr ? 110 + 280 : 0;
    if (spectrumView != nullptr)
        return spectrumW + 12;
    return std::max (combos.isEmpty() ? 250 : std::max (combos.size(), 2) * 118 + 16 + extra,
                     cols * knobW + 16 + (eqGraph != nullptr ? eqGraphW + 8 : 0));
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

    /** The equaliser's response: four draggable points (low shelf, two bells, high shelf).
        Drag to change frequency and gain, scroll to change the width (Q), double-click to flatten. */
    class EqGraph : public juce::Component, public juce::SettableTooltipClient, private UiTimer
    {
    public:
        EqGraph (te::EqualiserPlugin& e, juce::UndoManager& u) : eq (&e), um (u)
        {
            setTooltip ("Arraste os pontos; role para a largura (Q); duplo clique zera"_u);

            // The spectrum of what comes out of the EQ, from an analyser right after it
            spectrumButton.setClickingTogglesState (true);
            spectrumButton.setTooltip ("Mostrar o espectro da faixa atrás da curva (põe um analisador logo depois do EQ)"_u);
            spectrumButton.setToggleState (Spectrum::getAfter (e) != nullptr, juce::dontSendNotification);
            spectrumButton.onClick = [this]
            {
                um.beginNewTransaction();
                if (auto existing = Spectrum::getAfter (*eq))
                    existing->deleteFromParent();
                else
                    Spectrum::addAfter (*eq);
            };
            addAndMakeVisible (spectrumButton);
            startUiTimer (30);
        }

        void resized() override
        {
            spectrumButton.setBounds (4, 4, 62, 18);
        }

        void timerCallback() override
        {
            auto tap = Spectrum::getAfter (*eq);
            spectrumButton.setToggleState (tap != nullptr, juce::dontSendNotification);
            if (tap == nullptr || ! isShowing())
                return;
            if (! analyser.pull (*tap) && ! eq->edit.getTransport().isPlaying())
                analyser.decay();
            repaint();
        }

        struct Band { te::AutomatableParameter* freq; te::AutomatableParameter* gain; te::AutomatableParameter* q; };

        juce::Array<Band> getBands() const
        {
            auto e = dynamic_cast<te::EqualiserPlugin*> (eq.get());
            juce::Array<Band> bands;
            if (e == nullptr) return bands;
            bands.add ({ e->loFreq.get(), e->loGain.get(), e->loQ.get() });
            bands.add ({ e->midFreq1.get(), e->midGain1.get(), e->midQ1.get() });
            bands.add ({ e->midFreq2.get(), e->midGain2.get(), e->midQ2.get() });
            bands.add ({ e->hiFreq.get(), e->hiGain.get(), e->hiQ.get() });
            return bands;
        }

        /** Gain in dB of the whole EQ at a frequency (same RBJ filters as the plugin). */
        static double dbAt (const juce::Array<Band>& bands, double hz)
        {
            constexpr double sr = 48000.0;
            double db = 0.0;
            for (int i = 0; i < bands.size(); ++i)
            {
                const auto& b = bands.getReference (i);
                const float g = b.gain->getCurrentValue();
                if (g == 0.0f) continue;
                const double f = juce::jlimit (20.0, sr * 0.45, (double) b.freq->getCurrentValue());
                const double q = std::max (0.1f, b.q->getCurrentValue());
                const float lin = juce::Decibels::decibelsToGain (g);
                auto c = i == 0 ? juce::dsp::IIR::Coefficients<double>::makeLowShelf (sr, f, q, lin)
                       : i == 3 ? juce::dsp::IIR::Coefficients<double>::makeHighShelf (sr, f, q, lin)
                                : juce::dsp::IIR::Coefficients<double>::makePeakFilter (sr, f, q, lin);
                db += juce::Decibels::gainToDecibels (c->getMagnitudeForFrequency (std::min (hz, sr * 0.49), sr), -60.0);
            }
            return db;
        }

        float xFor (double hz) const    { return (float) (std::log (hz / 20.0) / std::log (1000.0)) * (float) getWidth(); }
        double hzFor (float x) const    { return 20.0 * std::pow (1000.0, juce::jlimit (0.0f, 1.0f, x / (float) std::max (1, getWidth()))); }
        float yFor (double db) const    { return (float) getHeight() * 0.5f - (float) db / 24.0f * ((float) getHeight() * 0.5f); }
        double dbFor (float y) const    { return ((float) getHeight() * 0.5f - y) / ((float) getHeight() * 0.5f) * 24.0; }

        juce::Point<float> pointFor (const Band& b) const
        {
            return { xFor (b.freq->getCurrentValue()), yFor (b.gain->getCurrentValue()) };
        }

        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds().toFloat();
            g.setColour (Colours::background);
            g.fillRoundedRectangle (r, 4.0f);

            g.setFont (juce::FontOptions (9.5f));
            for (double hz : { 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 })
            {
                const float x = xFor (hz);
                const bool major = hz == 100.0 || hz == 1000.0 || hz == 10000.0;
                g.setColour (major ? Colours::gridStrong : Colours::gridWeak);
                g.drawVerticalLine ((int) x, 0.0f, r.getBottom());
                if (major)
                {
                    g.setColour (Colours::textDim);
                    g.drawText (hz >= 1000.0 ? juce::String ((int) (hz / 1000.0)) + "k" : juce::String ((int) hz), (int) x + 2, getHeight() - 13, 30, 12, juce::Justification::left);
                }
            }
            for (double db : { -12.0, 0.0, 12.0 })
            {
                g.setColour (db == 0.0 ? Colours::gridStrong : Colours::gridWeak);
                g.drawHorizontalLine ((int) yFor (db), 0.0f, r.getRight());
                g.setColour (Colours::textDim);
                g.drawText ((db > 0 ? "+" : "") + juce::String ((int) db), 2, (int) yFor (db) - 12, 30, 12, juce::Justification::left);
            }

            if (Spectrum::getAfter (*eq) != nullptr)
            {
                SpectrumDraw::Range range;
                range.minHz = 20.0f;
                range.topDb = 0.0f;
                range.bottomDb = -96.0f;
                SpectrumDraw::paintCurve (g, r.withTrimmedBottom (12.0f), analyser, range, Colours::accentBlue.withAlpha (0.55f), 0.14f, 1.0f);
            }

            const auto bands = getBands();
            if (bands.isEmpty()) return;
            const bool on = eq->isEnabled();

            juce::Path curve;
            for (int x = 0; x <= getWidth(); ++x)
            {
                const float y = juce::jlimit (0.0f, (float) getHeight(), yFor (dbAt (bands, hzFor ((float) x))));
                if (x == 0) curve.startNewSubPath (0.0f, y); else curve.lineTo ((float) x, y);
            }
            juce::Path fill (curve);
            fill.lineTo ((float) getWidth(), yFor (0.0));
            fill.lineTo (0.0f, yFor (0.0));
            fill.closeSubPath();
            const auto colour = on ? Colours::accent : Colours::textDim;
            g.setColour (colour.withAlpha (0.18f));
            g.fillPath (fill);
            g.setColour (colour);
            g.strokePath (curve, juce::PathStrokeType (1.8f));

            for (int i = 0; i < bands.size(); ++i)
            {
                const auto p = pointFor (bands.getReference (i));
                const bool active = i == dragging || i == hovered;
                g.setColour (bandColour (i).withAlpha (on ? 1.0f : 0.5f));
                g.fillEllipse (p.x - 7.0f, p.y - 7.0f, 14.0f, 14.0f);
                g.setColour (active ? Colours::text : Colours::background);
                g.drawEllipse (p.x - 7.0f, p.y - 7.0f, 14.0f, 14.0f, active ? 2.0f : 1.0f);
                g.setColour (Colours::background);
                g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
                g.drawText (juce::String (i + 1), juce::Rectangle<float> (p.x - 7.0f, p.y - 7.0f, 14.0f, 14.0f), juce::Justification::centred);
            }

            // Readout of the band under the mouse
            const int shown = dragging >= 0 ? dragging : hovered;
            if (shown >= 0)
            {
                const auto& b = bands.getReference (shown);
                const float hz = b.freq->getCurrentValue();
                const auto text = juce::String (shown + 1) + ": " + (hz >= 1000.0f ? juce::String (hz / 1000.0f, 2) + " kHz" : juce::String (juce::roundToInt (hz)) + " Hz")
                                + "  " + (b.gain->getCurrentValue() >= 0.0f ? "+" : "") + juce::String (b.gain->getCurrentValue(), 1) + " dB"
                                + "  Q " + juce::String (b.q->getCurrentValue(), 2);
                g.setColour (Colours::text);
                g.setFont (juce::FontOptions (10.5f));
                g.drawText (text, getLocalBounds().reduced (6, 3), juce::Justification::topRight);
            }
        }

        int bandAt (juce::Point<float> pos) const
        {
            const auto bands = getBands();
            int best = -1;
            float bestDist = 14.0f;
            for (int i = 0; i < bands.size(); ++i)
            {
                const float d = pointFor (bands.getReference (i)).getDistanceFrom (pos);
                if (d < bestDist) { best = i; bestDist = d; }
            }
            return best;
        }

        void mouseMove (const juce::MouseEvent& e) override
        {
            const int b = bandAt (e.position);
            if (b != hovered) { hovered = b; repaint(); }
        }
        void mouseExit (const juce::MouseEvent&) override   { hovered = -1; repaint(); }

        void mouseDown (const juce::MouseEvent& e) override
        {
            dragging = bandAt (e.position);
            if (dragging < 0) return;
            um.beginNewTransaction();
            const auto b = getBands()[dragging];
            b.freq->parameterChangeGestureBegin();
            b.gain->parameterChangeGestureBegin();
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (dragging < 0) return;
            const auto b = getBands()[dragging];
            b.freq->setParameter ((float) juce::jlimit (20.0, 20000.0, hzFor (e.position.x)), juce::sendNotification);
            b.gain->setParameter ((float) juce::jlimit (-20.0, 20.0, dbFor (e.position.y)), juce::sendNotification);
            repaint();
        }

        void mouseUp (const juce::MouseEvent&) override
        {
            if (dragging < 0) return;
            const auto b = getBands()[dragging];
            b.freq->parameterChangeGestureEnd();
            b.gain->parameterChangeGestureEnd();
            dragging = -1;
            repaint();
        }

        void mouseDoubleClick (const juce::MouseEvent& e) override
        {
            const int i = bandAt (e.position);
            if (i < 0) return;
            um.beginNewTransaction();
            getBands()[i].gain->setParameter (0.0f, juce::sendNotification);
            repaint();
        }

        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
        {
            const int i = bandAt (e.position);
            if (i < 0) { juce::Component::mouseWheelMove (e, w); return; }
            auto q = getBands()[i].q;
            const float factor = std::pow (1.25f, (w.isReversed ? -w.deltaY : w.deltaY) * 4.0f);
            q->setParameter (juce::jlimit (0.1f, 4.0f, q->getCurrentValue() * factor), juce::sendNotification);
            repaint();
        }

        static juce::Colour bandColour (int i)
        {
            const juce::Colour c[] { juce::Colour (0xffef5350), juce::Colour (0xffffca28), juce::Colour (0xff66bb6a), juce::Colour (0xff4fc3f7) };
            return c[juce::jlimit (0, 3, i)];
        }

    private:
        te::Plugin::Ptr eq;
        juce::UndoManager& um;
        int dragging = -1, hovered = -1;
        juce::TextButton spectrumButton { "Espectro" };
        Spectrum::Analyser analyser;
    };
}

static std::unique_ptr<juce::Component> makeEqGraph (te::EqualiserPlugin& eq, juce::UndoManager& um)
{
    return std::make_unique<EqGraph> (eq, um);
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
    if (eqGraph != nullptr) eqGraph->repaint();
        for (auto k : knobs) k->update();
    });
    combos.getLast()->setTooltip ("Os instrumentos do Imp (teclas, cordas, guitarras, baixos, sopros, coral e percussão melódica), ou o som que você carregar"_u);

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

namespace
{
    /** The wavetable's frames stacked in depth, the frame now playing in front. */
    class WavetableView : public juce::Component
    {
    public:
        explicit WavetableView (WavetableSynth& w) : synth (&w) {}

        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds().toFloat();
            g.setColour (Colours::background);
            g.fillRoundedRectangle (r, 4.0f);
            auto w = dynamic_cast<WavetableSynth*> (synth.get());
            if (w == nullptr) return;
            auto table = w->getTable (0);
            if (table == nullptr) return;

            auto area = r.reduced (10.0f, 18.0f);
            const int frames = table->getNumFrames();
            const int shown = std::min (frames, 16);
            const float depthX = area.getWidth() * 0.25f, depthY = area.getHeight() * 0.35f;
            const float waveW = area.getWidth() - depthX, waveH = area.getHeight() - depthY;
            const float pos = juce::jlimit (0.0f, 1.0f, w->posAParam->getCurrentValue());

            auto drawFrame = [&] (float framePos, float depth, juce::Colour colour, float thickness)
            {
                juce::Path path;
                const float x0 = area.getX() + depth * depthX, y0 = area.getBottom() - waveH * 0.5f - depth * depthY;
                for (int i = 0; i <= 128; ++i)
                {
                    const float v = table->read (3, framePos, i / 128.0 * 0.999);
                    const float x = x0 + waveW * (float) i / 128.0f, y = y0 - v * waveH * 0.45f;
                    if (i == 0) path.startNewSubPath (x, y); else path.lineTo (x, y);
                }
                g.setColour (colour);
                g.strokePath (path, juce::PathStrokeType (thickness));
            };

            for (int k = shown - 1; k >= 0; --k)
            {
                const float t = shown > 1 ? (float) k / (float) (shown - 1) : 0.0f;
                drawFrame (t * (float) (frames - 1), t, Colours::accentBlue.withAlpha (0.25f), 1.0f);
            }
            drawFrame (pos * (float) (frames - 1), pos, Colours::accent, 2.0f);

            g.setColour (Colours::text);
            g.setFont (juce::FontOptions (10.5f));
            g.drawText ("A: " + table->name, getLocalBounds().reduced (6, 2), juce::Justification::topLeft);
            if (w->levelBParam->getCurrentValue() > 0.001f)
                if (auto b = w->getTable (1))
                    g.drawText ("B: " + b->name, getLocalBounds().reduced (6, 2), juce::Justification::bottomRight);
        }

    private:
        te::Plugin::Ptr synth;
    };

    /** The granular sound: where the grains come from (position and spray), where the cloud
        is now, and a drop target for sound files. */
    class GranularView : public juce::Component, public juce::FileDragAndDropTarget, public juce::DragAndDropTarget,
                         public juce::SettableTooltipClient
    {
    public:
        explicit GranularView (GranularSynth& s) : synth (&s)
        {
            setTooltip ("Arraste para mudar a posição; solte um som aqui para usá-lo"_u);
        }

        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds().toFloat();
            g.setColour (Colours::background);
            g.fillRoundedRectangle (r, 4.0f);
            auto s = dynamic_cast<GranularSynth*> (synth.get());
            if (s == nullptr || ! s->hasSound()) return;

            const int w = std::max (1, getWidth());
            const auto name = s->getSoundName();
            if (cachedName != name || peaks.getNumSamples() != w)
            {
                peaks = s->getWaveformForDisplay (w);
                cachedName = name;
            }
            const float mid = r.getCentreY(), half = r.getHeight() * 0.4f;
            g.setColour (Colours::accentBlue.withAlpha (0.8f));
            for (int x = 0; x < w; ++x)
            {
                const float v = std::min (1.0f, peaks.getSample (0, x)) * half;
                g.drawVerticalLine (x, mid - v, mid + v);
            }

            // Where grains come from: position +- spray, wrapping around
            const float pos = s->positionParam->getCurrentValue(), spray = s->sprayParam->getCurrentValue() * 0.5f;
            g.setColour (Colours::accent.withAlpha (0.18f));
            for (float offset : { -1.0f, 0.0f, 1.0f })
            {
                const float a = (pos - spray + offset) * r.getWidth(), b = (pos + spray + offset) * r.getWidth();
                g.fillRect (juce::Rectangle<float>::leftTopRightBottom (std::max (0.0f, a), r.getY(), std::min (r.getRight(), b), r.getBottom()));
            }
            g.setColour (Colours::accent);
            g.fillRect (pos * r.getWidth() - 1.0f, r.getY(), 2.0f, r.getHeight());
            if (const float now = s->getPlayPosition(); now >= 0.0f)
            {
                g.setColour (Colours::text);
                g.drawVerticalLine ((int) (now * r.getWidth()), r.getY(), r.getBottom());
            }

            g.setColour (Colours::text);
            g.setFont (juce::FontOptions (10.5f));
            g.drawText (name + "  (" + juce::MidiMessage::getMidiNoteName (s->rootNote.get(), true, true, 4) + ")",
                        getLocalBounds().reduced (6, 2), juce::Justification::topLeft);
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            if (auto s = dynamic_cast<GranularSynth*> (synth.get()))
                s->edit.getUndoManager().beginNewTransaction();
            mouseDrag (e);
        }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (auto s = dynamic_cast<GranularSynth*> (synth.get()))
                s->positionParam->setParameter (juce::jlimit (0.0f, 1.0f, (float) e.x / (float) std::max (1, getWidth())), juce::sendNotification);
            repaint();
        }

        bool isInterestedInFileDrag (const juce::StringArray& files) override   { return BrowserPanel::isAudioFile (juce::File (files[0])); }
        void filesDropped (const juce::StringArray& files, int, int) override   { load (juce::File (files[0])); }
        bool isInterestedInDragSource (const SourceDetails& d) override         { return BrowserPanel::isAudioFile (BrowserPanel::getDraggedFile (d)); }
        void itemDropped (const SourceDetails& d) override                     { load (BrowserPanel::getDraggedFile (d)); }

        void load (const juce::File& f)
        {
            if (auto s = dynamic_cast<GranularSynth*> (synth.get()))
            {
                s->edit.getUndoManager().beginNewTransaction();
                s->loadSound (f, s->rootNote.get());
                if (onLoaded) onLoaded();
                repaint();
            }
        }
        std::function<void()> onLoaded;

    private:
        te::Plugin::Ptr synth;
        juce::AudioBuffer<float> peaks;
        juce::String cachedName;
    };

    juce::Label* makeComboLabel (juce::OwnedArray<juce::Label>& labels, juce::Component& parent, const juce::String& text)
    {
        auto l = labels.add (new juce::Label ({}, text));
        l->setFont (juce::FontOptions (10.5f));
        l->setColour (juce::Label::textColourId, Colours::textDim);
        parent.addAndMakeVisible (l);
        return l;
    }

    /** Fills a table menu: the built-in tables, the loaded file (if any), then "load a file". */
    void fillTableBox (juce::ComboBox& box, const juce::String& current)
    {
        box.clear (juce::dontSendNotification);
        int selected = -1, id = 1;
        for (auto& info : Wavetables::getBuiltIn())
        {
            if (info.id == current) selected = id;
            box.addItem (info.name, id++);
        }
        if (juce::File::isAbsolutePath (current))
        {
            box.addItem (juce::File (current).getFileNameWithoutExtension(), id);
            selected = id;
        }
        box.addItem ("Carregar arquivo WAV..."_u, 1000);
        box.setSelectedId (selected, juce::dontSendNotification);
    }

    void fillSourceBox (juce::ComboBox& box, GranularSynth& s)
    {
        box.clear (juce::dontSendNotification);
        int selected = -1, id = 1;
        for (auto& src : GranularSynth::getSources())
        {
            if (src.id == s.sourceId.get()) selected = id;
            box.addItem (src.name, id++);
        }
        if (s.sourceId.get().isEmpty() && s.hasSound())
        {
            box.addItem (s.getSoundName(), id);
            selected = id;
        }
        box.addItem ("Carregar som..."_u, 1000);
        box.setSelectedId (selected, juce::dontSendNotification);
    }
}

void PluginCard::addWavetableControls (WavetableSynth& synth)
{
    te::Plugin::Ptr keep = &synth;
    auto add = [this] (const juce::String& label) -> juce::ComboBox&
    {
        auto c = combos.add (new juce::ComboBox());
        addAndMakeVisible (c);
        makeComboLabel (comboLabels, *this, label);
        return *c;
    };

    auto& preset = add ("Preset");
    preset.addItemList (WavetableSynth::getPresetNames(), 1);
    preset.setTextWhenNothingSelected ("Escolher...");
    preset.onChange = [this, keep, &preset]
    {
        if (auto w = dynamic_cast<WavetableSynth*> (keep.get()); w != nullptr && preset.getSelectedItemIndex() >= 0)
        {
            state.edit().getUndoManager().beginNewTransaction();
            w->applyPreset (preset.getSelectedItemIndex());
            juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<PluginCard> (this)] { if (sp != nullptr) sp->update(); });
        }
    };

    for (int osc = 0; osc < 2; ++osc)
    {
        auto& box = add (osc == 0 ? "Tabela A" : "Tabela B");
        fillTableBox (box, osc == 0 ? synth.tableA.get() : synth.tableB.get());
        box.setTooltip ("As tabelas do Imp, ou um WAV de wavetable (quadros de 2048 amostras, como os do Serum e do Vital)"_u);
        box.onChange = [this, keep, &box, osc]
        {
            auto w = dynamic_cast<WavetableSynth*> (keep.get());
            if (w == nullptr) return;
            auto& value = osc == 0 ? w->tableA : w->tableB;
            const int id = box.getSelectedId();
            if (id == 1000)
            {
                fillTableBox (box, value.get());
                chooser = std::make_shared<juce::FileChooser> ("Wavetable (WAV)", juce::File::getSpecialLocation (juce::File::userMusicDirectory), "*.wav;*.aif;*.aiff;*.flac");
                chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                      [this, keep, osc] (const juce::FileChooser& fc)
                {
                    auto ws = dynamic_cast<WavetableSynth*> (keep.get());
                    if (ws == nullptr || ! fc.getResult().existsAsFile()) return;
                    juce::String why;
                    if (Wavetable::fromFile (fc.getResult(), &why) == nullptr)
                    {
                        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Wavetable", why);
                        return;
                    }
                    state.edit().getUndoManager().beginNewTransaction();
                    (osc == 0 ? ws->tableA : ws->tableB) = fc.getResult().getFullPathName();
                    update();
                });
                return;
            }
            const auto& builtIn = Wavetables::getBuiltIn();
            if (id >= 1 && id <= (int) builtIn.size())
            {
                state.edit().getUndoManager().beginNewTransaction();
                value = builtIn[(size_t) id - 1].id;
            }
        };
    }

    auto& filter = add ("Filtro");
    filter.addItemList (WavetableSynth::getFilterNames(), 1);
    filter.setSelectedItemIndex (synth.filterType.get(), juce::dontSendNotification);
    filter.onChange = [keep, &filter] { if (auto w = dynamic_cast<WavetableSynth*> (keep.get())) w->filterType = filter.getSelectedItemIndex(); };

    auto& voices = add ("Vozes");
    voices.addItemList ({ "Poli", "Mono (glide)" }, 1);
    voices.setSelectedItemIndex (synth.voiceMode.get(), juce::dontSendNotification);
    voices.onChange = [keep, &voices] { if (auto w = dynamic_cast<WavetableSynth*> (keep.get())) w->voiceMode = voices.getSelectedItemIndex(); };

    eqGraph = std::make_unique<WavetableView> (synth);
    addAndMakeVisible (*eqGraph);
}

void PluginCard::addGranularControls (GranularSynth& synth)
{
    te::Plugin::Ptr keep = &synth;
    auto add = [this] (const juce::String& label) -> juce::ComboBox&
    {
        auto c = combos.add (new juce::ComboBox());
        addAndMakeVisible (c);
        makeComboLabel (comboLabels, *this, label);
        return *c;
    };

    auto& preset = add ("Preset");
    preset.addItemList (GranularSynth::getPresetNames(), 1);
    preset.setTextWhenNothingSelected ("Escolher...");
    preset.onChange = [this, keep, &preset]
    {
        if (auto g = dynamic_cast<GranularSynth*> (keep.get()); g != nullptr && preset.getSelectedItemIndex() >= 0)
        {
            juce::MouseCursor::showWaitCursor();
            state.edit().getUndoManager().beginNewTransaction();
            g->applyPreset (preset.getSelectedItemIndex());
            juce::MouseCursor::hideWaitCursor();
            juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<PluginCard> (this)] { if (sp != nullptr) sp->update(); });
        }
    };

    auto& source = add ("Som");
    fillSourceBox (source, synth);
    source.setTooltip ("Os grãos saem deste som: um instrumento do Imp ou qualquer arquivo (solte um som no desenho)"_u);
    source.onChange = [this, keep, &source]
    {
        auto g = dynamic_cast<GranularSynth*> (keep.get());
        if (g == nullptr) return;
        const int id = source.getSelectedId();
        if (id == 1000)
        {
            fillSourceBox (source, *g);
            chooser = std::make_shared<juce::FileChooser> ("Som para o granular", juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                           "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [this, keep] (const juce::FileChooser& fc)
            {
                auto gs = dynamic_cast<GranularSynth*> (keep.get());
                if (gs == nullptr || ! fc.getResult().existsAsFile()) return;
                state.edit().getUndoManager().beginNewTransaction();
                gs->loadSound (fc.getResult(), gs->rootNote.get());
                update();
            });
            return;
        }
        const auto& sources = GranularSynth::getSources();
        if (id >= 1 && id <= (int) sources.size())
        {
            juce::MouseCursor::showWaitCursor();
            state.edit().getUndoManager().beginNewTransaction();
            g->loadSource (sources[(size_t) id - 1].id);
            juce::MouseCursor::hideWaitCursor();
            update();
        }
    };

    auto& root = add ("Nota base");
    root.addItemList (noteNames(), 1);
    root.setSelectedItemIndex (synth.rootNote.get(), juce::dontSendNotification);
    root.setTooltip ("A nota em que o som toca na altura original");
    root.onChange = [keep, &root] { if (auto g = dynamic_cast<GranularSynth*> (keep.get()); g != nullptr && root.getSelectedItemIndex() >= 0) g->rootNote = root.getSelectedItemIndex(); };

    auto& voices = add ("Vozes");
    voices.addItemList ({ "Poli", "Mono (glide)" }, 1);
    voices.setSelectedItemIndex (synth.voiceMode.get(), juce::dontSendNotification);
    voices.onChange = [keep, &voices] { if (auto g = dynamic_cast<GranularSynth*> (keep.get())) g->voiceMode = voices.getSelectedItemIndex(); };

    auto view = std::make_unique<GranularView> (synth);
    view->onLoaded = [sp = juce::Component::SafePointer<PluginCard> (this)] { if (sp != nullptr) sp->update(); };
    eqGraph = std::move (view);
    addAndMakeVisible (*eqGraph);
}

void PluginCard::addSidechainControl()
{
    const bool vocoder = dynamic_cast<VocoderPlugin*> (plugin.get()) != nullptr;
    sidechainBox = combos.add (new juce::ComboBox());
    sidechainBox->setTooltip (vocoder ? juce::String::fromUTF8 ("Faixa que dá o som: ela \"fala\" com a voz desta faixa (ex.: um sintetizador tocando acordes)")
                                      : juce::String ("Faixa que comanda o compressor: quando ela toca, esta faixa abaixa (ex.: o bumbo abaixando o baixo)"));
    sidechainBox->onChange = [this]
    {
        const int i = sidechainBox->getSelectedItemIndex();
        state.edit().getUndoManager().beginNewTransaction();
        state.project.setSidechainSource (*plugin, i > 0 ? sidechainTracks[i - 1].get() : nullptr);
    };
    addAndMakeVisible (sidechainBox);

    auto l = comboLabels.add (new juce::Label ({}, vocoder ? "Portadora (faixa)" : "Sidechain"));
    l->setFont (juce::FontOptions (10.5f));
    l->setColour (juce::Label::textColourId, Colours::textDim);
    addAndMakeVisible (l);
    refreshSidechainBox();
}

void PluginCard::addConvolutionControls (ConvolutionReverbPlugin& conv)
{
    te::Plugin::Ptr keep = &conv;
    roomBox = combos.add (new juce::ComboBox());
    roomBox->setTooltip (juce::String::fromUTF8 ("O espaço da reverb. \"Carregar IR...\" usa a resposta de impulso de um lugar real (arquivo wav/aiff/flac)"));
    roomBox->onChange = [this, keep]
    {
        auto c = dynamic_cast<ConvolutionReverbPlugin*> (keep.get());
        const int id = roomBox->getSelectedId();
        if (c == nullptr || id <= 0)
            return;
        if (id <= ConvolutionReverbPlugin::getRoomNames().size())
        {
            if (c->getRoom() != id - 1)
            {
                state.edit().getUndoManager().beginNewTransaction();
                c->setRoom (id - 1);
            }
            return;
        }
        if (id == 100)
        {
            refreshConvolutionBox();   // keep showing the current space while the file chooser is open
            chooser = std::make_shared<juce::FileChooser> ("Resposta de impulso (IR)", juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                           "*.wav;*.aif;*.aiff;*.flac");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [this, keep] (const juce::FileChooser& fc)
            {
                auto cr = dynamic_cast<ConvolutionReverbPlugin*> (keep.get());
                if (cr == nullptr || ! fc.getResult().existsAsFile())
                    return;
                state.edit().getUndoManager().beginNewTransaction();
                if (! cr->setIrFile (fc.getResult()))
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Reverb",
                                                            juce::String::fromUTF8 ("Não deu para ler esse arquivo como resposta de impulso."));
                refreshConvolutionBox();
            });
        }
    };
    addAndMakeVisible (roomBox);

    auto l = comboLabels.add (new juce::Label ({}, juce::String::fromUTF8 ("Espaço")));
    l->setFont (juce::FontOptions (10.5f));
    l->setColour (juce::Label::textColourId, Colours::textDim);
    addAndMakeVisible (l);
    refreshConvolutionBox();
}

void PluginCard::refreshConvolutionBox()
{
    auto c = dynamic_cast<ConvolutionReverbPlugin*> (plugin.get());
    if (roomBox == nullptr || c == nullptr || roomBox->isPopupActive())
        return;

    const auto rooms = ConvolutionReverbPlugin::getRoomNames();
    const auto file = c->getIrFile();
    const juce::String fileText = file == juce::File() ? juce::String()
                                : file.getFileNameWithoutExtension() + (c->isIrFileMissing() ? juce::String::fromUTF8 (" (não encontrado)") : juce::String());
    const int fileItems = fileText.isNotEmpty() ? 1 : 0;
    if (roomBox->getNumItems() != rooms.size() + 1 + fileItems || (fileItems > 0 && roomBox->getItemText (rooms.size()) != fileText))
    {
        roomBox->clear (juce::dontSendNotification);
        for (int i = 0; i < rooms.size(); ++i)
            roomBox->addItem (rooms[i], i + 1);
        if (fileItems > 0)
            roomBox->addItem (fileText, 99);
        roomBox->addItem ("Carregar IR...", 100);
    }
    roomBox->setSelectedId (c->getRoom() >= 0 ? c->getRoom() + 1 : 99, juce::dontSendNotification);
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
        sidechainBox->addItem (dynamic_cast<VocoderPlugin*> (plugin.get()) != nullptr ? juce::String::fromUTF8 ("Nenhuma (serra ou ruído)")
                                                                                     : juce::String ("Nenhum (normal)"), 1);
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

    auto header = getLocalBounds().removeFromTop (30).reduced (10, 0).withTrimmedRight (150);
    if (cpuText.isNotEmpty())
    {
        g.setColour (cpuColour (cpuUsage));
        g.setFont (juce::FontOptions (11.0f));
        g.drawText (cpuText, header.removeFromRight (34), juce::Justification::centredRight);
    }
    g.setColour (plugin->isEnabled() ? Colours::text : Colours::textDim);
    g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    g.drawText (plugin->getName(), header, juce::Justification::centredLeft);

    if (auto s = dynamic_cast<SandboxedPlugin*> (plugin.get()))
    {
        const auto st = s->getStatus();
        const bool running = st == SandboxedPlugin::Status::running;
        auto body = getLocalBounds().withTrimmedTop (30).reduced (10, 6);
        if (st == SandboxedPlugin::Status::starting)
        {
            g.setColour (Colours::textDim);
            g.setFont (juce::FontOptions (12.0f));
            g.drawFittedText (juce::String::fromUTF8 ("Abrindo o plugin num processo próprio..."), body, juce::Justification::centred, 2);
            return;
        }
        if (running)
        {
            // Below the knobs, when there is room
            int lowest = 0;
            for (auto k : knobs)
                lowest = std::max (lowest, k->getBottom());
            if (lowest < getHeight() - 22)
            {
                g.setColour (Colours::textDim);
                g.setFont (juce::FontOptions (11.0f));
                g.drawText (juce::String::fromUTF8 ("Isolado: se travar, o Imp continua"), body.removeFromBottom (14), juce::Justification::centredLeft);
            }
        }
        else
        {
            body.removeFromBottom (30);   // the reload button
            g.setColour (st == SandboxedPlugin::Status::off ? Colours::textDim : juce::Colour (0xffe07a5f));
            g.setFont (juce::FontOptions (12.0f));
            g.drawFittedText (s->getProblem(), body, juce::Justification::centredLeft, 4);
            return;
        }
    }

    if (knobs.isEmpty() && rackPanel == nullptr)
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

    if (rackPanel != nullptr)
    {
        rackPanel->setBounds (r);
        return;
    }

    if (spectrumView != nullptr)
    {
        spectrumView->setBounds (r.withHeight (std::min (r.getHeight(), 2 * knobH)));
        return;
    }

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

    if (eqGraph != nullptr)
    {
        eqGraph->setBounds (r.removeFromLeft (eqGraphW).withHeight (std::min (r.getHeight(), 2 * knobH)));
        r.removeFromLeft (8);
    }

    if (reloadButton != nullptr)
        reloadButton->setBounds (r.getX(), r.getBottom() - 26, 100, 24);

    rows = std::max (1, r.getHeight() / knobH);
    for (int i = 0; i < knobs.size(); ++i)
        knobs[i]->setBounds (r.getX() + (i / rows) * knobW, r.getY() + (i % rows) * knobH, knobW, knobH);
}

void PluginCard::update()
{
    if (auto s = dynamic_cast<SandboxedPlugin*> (plugin.get()))
    {
        // The plugin's own process tells its parameters once it has opened
        if (const int st = (int) s->getStatus(); st != sandboxStatus)
        {
            sandboxStatus = st;
            const bool stopped = s->getStatus() != SandboxedPlugin::Status::running && s->getStatus() != SandboxedPlugin::Status::starting;
            if (knobs.isEmpty() && s->getStatus() == SandboxedPlugin::Status::running)
                addParamKnobs();
            for (auto k : knobs)
                k->setVisible (! stopped);
            reloadButton->setVisible (stopped && s->getStatus() != SandboxedPlugin::Status::failed);
            editorButton.setEnabled (! stopped);
            resized();
            repaint();
            if (auto view = findParentComponentOfClass<DeviceChainView>())
                view->resized();   // the card may be wider now
        }
    }

    if (++cpuTicks >= PowerSaving::uiRate (15) / 2)
    {
        cpuTicks = 0;
        cpuUsage = CpuUsage::ofPlugin (*plugin);
        if (auto text = CpuUsage::describe (cpuUsage); text != cpuText)
        {
            cpuText = text;
            repaint (getLocalBounds().removeFromTop (30));
        }
    }
    for (auto k : knobs) k->update();
    if (rackPanel != nullptr) rackPanel->update();
    refreshSidechainBox();
    refreshConvolutionBox();
    if (waveform != nullptr) waveform->repaint();
    if (eqGraph != nullptr) eqGraph->repaint();

    if (auto w = dynamic_cast<WavetableSynth*> (plugin.get()); w != nullptr && combos.size() >= 5)
    {
        if (! combos[1]->isPopupActive()) fillTableBox (*combos[1], w->tableA.get());
        if (! combos[2]->isPopupActive()) fillTableBox (*combos[2], w->tableB.get());
        combos[3]->setSelectedItemIndex (w->filterType.get(), juce::dontSendNotification);
        combos[4]->setSelectedItemIndex (w->voiceMode.get(), juce::dontSendNotification);
    }

    if (auto g = dynamic_cast<GranularSynth*> (plugin.get()); g != nullptr && combos.size() >= 4)
    {
        if (! combos[1]->isPopupActive()) fillSourceBox (*combos[1], *g);
        if (! combos[2]->isPopupActive()) combos[2]->setSelectedItemIndex (g->rootNote.get(), juce::dontSendNotification);
        combos[3]->setSelectedItemIndex (g->voiceMode.get(), juce::dontSendNotification);
    }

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
    addLfoButton.setTooltip (juce::String::fromUTF8 ("Um LFO livre: move qualquer knob desta faixa (volume, filtro, macros…) em ciclos"));
    addLfoButton.onClick = [this]
    {
        if (track == nullptr) return;
        state.edit().getUndoManager().beginNewTransaction();
        Modulation::addLfo (*track);
        syncLfoCards();
    };
    addAndMakeVisible (addLfoButton);

    title.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    addAndMakeVisible (title);

    emptyLabel.setText ("Selecione uma faixa para ver o instrumento e os efeitos dela."_u, juce::dontSendNotification);
    emptyLabel.setJustificationType (juce::Justification::centred);
    emptyLabel.setColour (juce::Label::textColourId, Colours::textDim);
    addChildComponent (emptyLabel);
    cpuLabel.setFont (juce::FontOptions (12.0f));
    cpuLabel.setTooltip ("Quanto esta faixa usa do processador; o número em cada efeito mostra qual pesa mais"_u);
    addAndMakeVisible (cpuLabel);

    watcher.onChange = [this] { rebuild(); };
    state.addChangeListener (this);
    rebuild();
    startUiTimer (15);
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

    addLfoButton.setEnabled (track != nullptr && track->getModifierList() != nullptr);

    if (track == nullptr)
    {
        cards.clear();
        lfoCards.clear();
        surroundCard.reset();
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
    syncLfoCards();
    syncSurroundCard();
    resized();
}

void DeviceChainView::syncSurroundCard()
{
    auto panner = track != nullptr ? Surround::getPanner (*track) : nullptr;
    if (panner != nullptr && ! panner->isEnabled())
        panner = nullptr;
    if (surroundCard != nullptr && surroundCard->plugin.get() == panner)
        return;
    surroundCard.reset();
    if (panner != nullptr)
    {
        surroundCard = std::make_unique<SurroundCard> (state, *panner);
        content.addAndMakeVisible (*surroundCard);
    }
    resized();
}

void DeviceChainView::syncLfoCards()
{
    juce::ReferenceCountedArray<te::LFOModifier> lfos;
    if (track != nullptr)
        lfos = Modulation::getLfos (*track);
    bool same = lfos.size() == lfoCards.size();
    for (int i = 0; same && i < lfos.size(); ++i)
        same = lfoCards[i]->lfo.get() == lfos[i];
    if (same)
        return;

    lfoCards.clear();
    for (auto lfo : lfos)
        content.addAndMakeVisible (lfoCards.add (new LfoCard (state, *track, *lfo)));
    resized();
}

void addEffectsMenu (juce::PopupMenu& menu, std::function<void (const juce::String&)> onPick)
{
    juce::StringArray categories;
    for (auto& e : getBuiltInEffects())
        categories.addIfNotAlreadyThere (e.category);

    for (auto& category : categories)
    {
        juce::PopupMenu sub;
        for (auto& e : getBuiltInEffects())
            if (e.category == category)
                sub.addItem (e.displayName, [onPick, type = e.xmlTypeName] { onPick (type); });
        menu.addSubMenu (category, sub);
    }
}

void DeviceChainView::showAddMenu()
{
    if (track == nullptr) return;
    juce::PopupMenu m;
    te::Track::Ptr t = track;
    const bool isAudioTrack = dynamic_cast<te::AudioTrack*> (t.get()) != nullptr;

    addEffectsMenu (m, [this, t] (const juce::String& type)
    {
        state.edit().getUndoManager().beginNewTransaction();
        state.project.addEffect (*t, type);
    });

    // Ready vocal chains (gate, EQ, compressor, de-esser...)
    if (auto at = dynamic_cast<te::AudioTrack*> (t.get()); at != nullptr && getTrackKind (*at) != TrackKind::returnBus)
    {
        juce::PopupMenu chains;
        const auto names = VocalChains::getNames();
        for (int i = 0; i < names.size(); ++i)
        {
            juce::PopupMenu::Item item (names[i] + juce::String::fromUTF8 (" \xe2\x80\x94 ") + VocalChains::getDescription ((VocalChains::Style) i));
            item.setAction ([this, at = te::AudioTrack::Ptr (at), i]
            {
                state.edit().getUndoManager().beginNewTransaction();
                VocalChains::apply (state.project, *at, (VocalChains::Style) i);
            });
            chains.addItem (item);
        }
        bool hasChain = false;
        for (auto p : at->pluginList.getPlugins()) hasChain = hasChain || VocalChains::isChainPlugin (*p);
        chains.addSeparator();
        chains.addItem (juce::String::fromUTF8 ("Tirar a cadeia de voz"), hasChain, false, [this, at = te::AudioTrack::Ptr (at)]
        {
            state.edit().getUndoManager().beginNewTransaction();
            VocalChains::remove (state.project, *at);
        });
        m.addSeparator();
        m.addSubMenu ("Cadeia de voz pronta", chains);
    }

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

    // Racks: chains side by side, with macros
    {
        juce::PopupMenu racks;
        for (int i = 0; i < (int) Racks::Preset::numPresets; ++i)
        {
            const auto preset = (Racks::Preset) i;
            if (Racks::presetNeedsInstrumentTrack (preset) && ! isAudioTrack)
                continue;
            racks.addItem (Racks::getPresetName (preset) + juce::String::fromUTF8 (" \xe2\x80\x94 ") + Racks::getPresetDescription (preset),
                           [this, t, preset]
                           {
                               state.edit().getUndoManager().beginNewTransaction();
                               Racks::createPreset (state.project, *t, preset);
                           });
        }
        m.addSubMenu ("Rack (cadeias em paralelo, macros)", racks);
    }

    juce::PopupMenu instruments;
    instruments.addItem ("Sintetizador 4OSC", [this, t]
    {
        state.edit().getUndoManager().beginNewTransaction();
        if (auto p = state.edit().getPluginCache().createNewPlugin (te::FourOscPlugin::xmlTypeName, {}))
            t->pluginList.insertPlugin (p, 0, nullptr);
    });
    instruments.addItem ("Wavetable (tabelas de onda que se transformam)", [this, t]
    {
        state.edit().getUndoManager().beginNewTransaction();
        if (auto p = state.edit().getPluginCache().createNewPlugin (WavetableSynth::xmlTypeName, {}))
        {
            t->pluginList.insertPlugin (p, 0, nullptr);
            if (auto w = dynamic_cast<WavetableSynth*> (p.get())) w->applyPreset (1);
        }
    });
    instruments.addItem (juce::String::fromUTF8 ("Granular (nuvem de grãos de um som)"), [this, t]
    {
        state.edit().getUndoManager().beginNewTransaction();
        if (auto p = state.edit().getPluginCache().createNewPlugin (GranularSynth::xmlTypeName, {}))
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
        midiFx.addItem (juce::String::fromUTF8 ("Faixa de notas (só deixa passar um trecho do teclado)"), [this, t]
        {
            state.edit().getUndoManager().beginNewTransaction();
            state.project.addEffect (*t, NoteRangePlugin::xmlTypeName);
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
            if (auto p = PluginSandbox::createPlugin (state.edit(), desc))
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
    if (++cpuTicks >= PowerSaving::uiRate (15) / 2)
    {
        cpuTicks = 0;
        const double usage = track != nullptr ? CpuUsage::ofTrack (*track) : 0.0;
        const auto text = usage > 0.0 ? "CPU da faixa: "_u + CpuUsage::describe (usage) : juce::String();
        if (cpuLabel.getText() != text)
            cpuLabel.setText (text, juce::dontSendNotification);
        cpuLabel.setColour (juce::Label::textColourId, cpuColour (usage));
    }
    for (auto c : cards) c->update();
    syncLfoCards();
    for (auto c : lfoCards) c->update();
    syncSurroundCard();
    if (surroundCard != nullptr) surroundCard->update();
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
    top.removeFromLeft (6);
    addLfoButton.setBounds (top.removeFromLeft (70).reduced (0, 2));
    top.removeFromLeft (10);
    cpuLabel.setBounds (top.removeFromLeft (160));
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
    if (surroundCard != nullptr)
    {
        surroundCard->setBounds (x, 0, 400, h);   // first pass to know the knobs
        const int w = surroundCard->getPreferredWidth();
        surroundCard->setBounds (x, 0, w, h);
        x += w + 6;
    }
    for (auto c : lfoCards)
    {
        c->setBounds (x, 0, LfoCard::preferredWidth, h);
        x += LfoCard::preferredWidth + 6;
    }
    content.setSize (std::max (x, r.getWidth()), h);
}
}
