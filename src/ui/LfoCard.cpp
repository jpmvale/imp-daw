#include "ui/LfoCard.h"
#include "ui/DeviceChainView.h"
#include "ui/ModulationUI.h"
#include "ui/Theme.h"
#include "ui/Strings.h"
#include "model/Modulation.h"

namespace imp
{
//==============================================================================
/** The last two seconds of the LFO, drawn as a trace. */
class LfoCard::Scope : public juce::Component
{
public:
    explicit Scope (te::LFOModifier& l) : lfo (&l) {}

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (Colours::background);
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (Colours::gridWeak);
        g.drawHorizontalLine (getHeight() / 2, r.getX() + 2, r.getRight() - 2);

        const bool bipolar = lfo->bipolarParam->getCurrentValue() > 0.5f;
        auto values = lfo->getValues (te::TimeDuration::fromSeconds (2.0));
        auto yFor = [&] (float v)
        {
            const float norm = bipolar ? (v + 1.0f) * 0.5f : v;
            return r.getBottom() - 3.0f - juce::jlimit (0.0f, 1.0f, norm) * (r.getHeight() - 6.0f);
        };

        juce::Path trace;
        if (values.size() > 1)
        {
            for (size_t i = 0; i < values.size(); ++i)
            {
                const float x = r.getX() + 2.0f + (r.getWidth() - 4.0f) * (float) i / (float) (values.size() - 1);
                if (i == 0) trace.startNewSubPath (x, yFor (values[i]));
                else        trace.lineTo (x, yFor (values[i]));
            }
            g.setColour (Colours::modulation);
            g.strokePath (trace, juce::PathStrokeType (1.6f));
        }
        else
        {
            g.setColour (Colours::textDim);
            g.setFont (juce::FontOptions (10.5f));
            g.drawText (juce::String::fromUTF8 ("dê play para ver"), getLocalBounds(), juce::Justification::centred);
        }
    }

    te::LFOModifier::Ptr lfo;
};

//==============================================================================
/** A parameter the LFO moves: its name, how much (-100..100%) and a button to unlink. */
class LfoCard::TargetRow : public juce::Component
{
public:
    TargetRow (LfoCard& o, te::AutomatableParameter& p) : owner (o), param (&p)
    {
        name.setText (Modulation::describeParameter (p), juce::dontSendNotification);
        name.setFont (juce::FontOptions (10.5f));
        name.setMinimumHorizontalScale (0.6f);
        name.setTooltip (name.getText());
        addAndMakeVisible (name);

        amount.setSliderStyle (juce::Slider::LinearBar);
        amount.setRange (-1.0, 1.0, 0.01);
        amount.textFromValueFunction = [] (double v) { return ModulationUI::amountText ((float) v); };
        amount.setDoubleClickReturnValue (true, 0.5);
        amount.setColour (juce::Slider::trackColourId, Colours::modulation.withAlpha (0.45f));
        amount.setTooltip ("Quanto o LFO move este parâmetro (negativo inverte)"_u);
        amount.onDragStart = [this] { owner.state.edit().getUndoManager().beginNewTransaction(); };
        amount.onValueChange = [this] { Modulation::link (*param, *owner.lfo, (float) amount.getValue()); };
        addAndMakeVisible (amount);

        remove.setTooltip ("Desligar");
        remove.onClick = [this]
        {
            owner.state.edit().getUndoManager().beginNewTransaction();
            Modulation::unlink (*param, *owner.lfo);
        };
        addAndMakeVisible (remove);
        update();
    }

    void update()
    {
        if (! amount.isMouseButtonDown())
            amount.setValue (Modulation::getAmount (*param, *owner.lfo), juce::dontSendNotification);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        name.setBounds (r.removeFromTop (14));
        r.removeFromTop (1);
        remove.setBounds (r.removeFromRight (22));
        r.removeFromRight (3);
        amount.setBounds (r);
    }

    LfoCard& owner;
    te::AutomatableParameter::Ptr param;
    juce::Label name;
    juce::Slider amount;
    juce::TextButton remove { "X" };
};

//==============================================================================
LfoCard::LfoCard (AppState& s, te::Track& t, te::LFOModifier& l) : lfo (&l), state (s), track (&t)
{
    auto setupBox = [this] (juce::ComboBox& box, juce::Label& label, const juce::String& text, const juce::StringArray& items,
                            te::AutomatableParameter::Ptr param)
    {
        label.setText (text, juce::dontSendNotification);
        label.setFont (juce::FontOptions (10.5f));
        label.setColour (juce::Label::textColourId, Colours::textDim);
        addAndMakeVisible (label);
        box.addItemList (items, 1);
        box.onChange = [this, &box, param]
        {
            state.edit().getUndoManager().beginNewTransaction();
            param->setParameter ((float) box.getSelectedItemIndex(), juce::sendNotification);
        };
        addAndMakeVisible (box);
    };
    setupBox (waveBox, waveLabel, "Forma", Modulation::getWaveNames(), lfo->waveParam);
    setupBox (syncBox, syncLabel, "Tempo", Modulation::getSyncNames(), lfo->syncTypeParam);
    setupBox (rateBox, rateLabel, "Ciclo", Modulation::getRateNames(), lfo->rateTypeParam);
    syncBox.setTooltip (juce::String::fromUTF8 ("Preso à música: o LFO acompanha a posição da música. "
                                                "Reinicia a cada nota: volta ao começo quando uma nota toca."));
    rateBox.setTooltip (juce::String::fromUTF8 ("Duração de um ciclo, em notas da música, ou Hz (use o knob Velocidade)."));

    bipolarButton.onClick = [this]
    {
        state.edit().getUndoManager().beginNewTransaction();
        lfo->bipolarParam->setParameter (bipolarButton.getToggleState() ? 1.0f : 0.0f, juce::sendNotification);
    };
    addAndMakeVisible (bipolarButton);

    for (auto p : { lfo->rateParam, lfo->phaseParam })
        addAndMakeVisible (knobs.add (new ParamKnob (*p, state.project.getMidiLearn())));

    scope = std::make_unique<Scope> (*lfo);
    addAndMakeVisible (*scope);

    removeButton.setTooltip ("Apagar este LFO");
    removeButton.onClick = [this]
    {
        state.edit().getUndoManager().beginNewTransaction();
        Modulation::removeLfo (*lfo);
    };
    addAndMakeVisible (removeButton);

    targetsLabel.setText ("O QUE ELE MOVE", juce::dontSendNotification);
    targetsLabel.setFont (juce::FontOptions (10.5f, juce::Font::bold));
    targetsLabel.setColour (juce::Label::textColourId, Colours::textDim);
    addAndMakeVisible (targetsLabel);
    targetsView.setViewedComponent (&targetsContent, false);
    targetsView.setScrollBarsShown (true, false);
    addAndMakeVisible (targetsView);
    addTargetButton.setTooltip (juce::String::fromUTF8 ("Escolher um parâmetro para o LFO mover. "
                                                        "Ou clique com o botão direito em qualquer knob > Modular com."));
    addTargetButton.onClick = [this] { showTargetMenu(); };
    addAndMakeVisible (addTargetButton);

    update();
}

LfoCard::~LfoCard() = default;

void LfoCard::refreshTargets()
{
    auto links = Modulation::getLinks (state.edit(), *lfo);
    juce::String sig;
    for (auto& l : links) sig << l.param->paramID << "@" << Modulation::describeParameter (*l.param) << ";";
    if (sig == targetsSignature)
    {
        for (auto t : targets) t->update();
        return;
    }
    targetsSignature = sig;
    targets.clear();
    for (auto& l : links)
        targetsContent.addAndMakeVisible (targets.add (new TargetRow (*this, *l.param)));
    resized();
}

void LfoCard::update()
{
    auto pick = [] (juce::ComboBox& box, te::AutomatableParameter& p)
    {
        if (! box.isPopupActive())
            box.setSelectedItemIndex (juce::roundToInt (p.getCurrentValue()), juce::dontSendNotification);
    };
    pick (waveBox, *lfo->waveParam);
    pick (syncBox, *lfo->syncTypeParam);
    pick (rateBox, *lfo->rateTypeParam);
    bipolarButton.setToggleState (lfo->bipolarParam->getCurrentValue() > 0.5f, juce::dontSendNotification);
    for (auto k : knobs) k->update();
    // The speed knob is for Hz; the note values set the speed themselves
    if (! knobs.isEmpty())
        knobs[0]->setAlpha (juce::roundToInt (lfo->rateTypeParam->getCurrentValue()) == te::ModifierCommon::hertz ? 1.0f : 0.45f);
    refreshTargets();
    scope->repaint();
    repaint (getLocalBounds().removeFromTop (30));
}

void LfoCard::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (2.0f);
    g.setColour (Colours::panelLight);
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (Colours::modulation);
    g.drawRoundedRectangle (r, 6.0f, 1.0f);

    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    g.drawText (Modulation::getLfoName (*track, *lfo), getLocalBounds().removeFromTop (30).reduced (10, 0), juce::Justification::centredLeft);

    // A dot that pulses with the LFO's value
    const bool bipolar = lfo->bipolarParam->getCurrentValue() > 0.5f;
    const float v = lfo->getCurrentValue(), norm = juce::jlimit (0.0f, 1.0f, bipolar ? (v + 1.0f) * 0.5f : v);
    g.setColour (Colours::modulation.withAlpha (0.25f + 0.75f * norm));
    g.fillEllipse (62.0f, 10.0f, 10.0f, 10.0f);
}

void LfoCard::resized()
{
    auto r = getLocalBounds().reduced (6);
    auto top = r.removeFromTop (22);
    removeButton.setBounds (top.removeFromRight (24));
    r.removeFromTop (6);

    auto left = r.removeFromLeft (140);
    for (auto [label, box] : { std::pair { &waveLabel, &waveBox }, { &syncLabel, &syncBox }, { &rateLabel, &rateBox } })
    {
        label->setBounds (left.removeFromTop (14));
        box->setBounds (left.removeFromTop (24));
        left.removeFromTop (4);
    }
    bipolarButton.setBounds (left.removeFromTop (34));
    r.removeFromLeft (8);

    auto middle = r.removeFromLeft (132);
    for (int i = 0; i < knobs.size(); ++i)
        knobs[i]->setBounds (middle.getX() + i * 66, middle.getY(), 66, 78);
    middle.removeFromTop (82);
    scope->setBounds (middle.removeFromTop (std::min (70, middle.getHeight())));
    r.removeFromLeft (8);

    targetsLabel.setBounds (r.removeFromTop (14));
    addTargetButton.setBounds (r.removeFromBottom (24).withWidth (100));
    r.removeFromBottom (4);
    targetsView.setBounds (r);
    const int rowH = 38;
    targetsContent.setSize (r.getWidth() - (targets.size() * rowH > r.getHeight() ? 8 : 0), targets.size() * rowH);
    for (int i = 0; i < targets.size(); ++i)
        targets[i]->setBounds (0, i * rowH, targetsContent.getWidth(), rowH - 4);
}

void LfoCard::showTargetMenu()
{
    juce::PopupMenu m;
    te::LFOModifier::Ptr l = lfo;
    auto& edit = state.edit();
    ModulationUI::addParameterMenu (m, *track,
                                    [l, &edit] (te::AutomatableParameter& p)
                                    {
                                        edit.getUndoManager().beginNewTransaction();
                                        if (Modulation::isLinked (p, *l)) Modulation::unlink (p, *l);
                                        else                              Modulation::link (p, *l, 0.5f);
                                    },
                                    [l] (te::AutomatableParameter& p) { return Modulation::isLinked (p, *l); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (addTargetButton));
}
}
