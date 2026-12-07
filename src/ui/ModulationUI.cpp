#include "ui/ModulationUI.h"
#include "ui/MidiLearnUI.h"
#include "ui/Theme.h"
#include "model/Modulation.h"
#include "model/Racks.h"

namespace imp::ModulationUI
{
namespace
{
    void beginUndo (te::Edit& edit)   { edit.getUndoManager().beginNewTransaction(); }

    constexpr float defaultAmount = 0.5f;
}

juce::String amountText (float amount)
{
    const int pct = juce::roundToInt (amount * 100.0f);
    return (pct > 0 ? "+" : "") + juce::String (pct) + "%";
}

te::RackType* findRack (te::AutomatableParameter& param)
{
    if (auto macro = dynamic_cast<te::MacroParameter*> (&param))
        return Racks::getRackOfMacro (macro->edit, *macro);
    if (auto plugin = param.getPlugin(); plugin != nullptr && plugin->isInRack())
        return plugin->getOwnerRackType().get();
    return nullptr;
}

te::Track* findTrack (te::AutomatableParameter& param)
{
    auto& edit = param.getEdit();
    if (auto rack = findRack (param))
    {
        for (auto t : te::getAllTracks (edit))
            for (auto p : t->pluginList.getPlugins())
                if (Racks::getType (*p) == rack)
                    return t;
        return nullptr;
    }
    if (auto lfo = dynamic_cast<te::LFOModifier*> (&param.automatableEditElement))
        return Modulation::getTrackOf (*lfo);
    if (auto plugin = param.getPlugin())
        return plugin->getOwnerTrack();
    return param.getTrack();
}

void askForName (const juce::String& title, const juce::String& current, std::function<void (juce::String)> done)
{
    auto w = std::make_shared<juce::AlertWindow> (title, "", juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("name", current);
    w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancelar", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([w, done] (int r)
    {
        if (r == 1 && done != nullptr)
            done (w->getTextEditorContents ("name").trim());
    }));
}

void addParameterMenu (juce::PopupMenu& menu, te::Track& track,
                       std::function<void (te::AutomatableParameter&)> onChosen,
                       std::function<bool (te::AutomatableParameter&)> isTicked,
                       const te::AutomatableParameter* exclude)
{
    // One submenu per plugin (or per rack's macros), in the order they come
    juce::StringArray groups;
    std::vector<juce::PopupMenu> menus;
    for (auto param : Modulation::getParameters (track))
    {
        if (param == exclude)
            continue;
        const auto full = Modulation::describeParameter (*param);
        const auto group = full.upToLastOccurrenceOf (": ", false, false);
        int g = groups.indexOf (group);
        if (g < 0)
        {
            groups.add (group);
            menus.emplace_back();
            g = groups.size() - 1;
        }
        te::AutomatableParameter::Ptr keep (param);
        menus[(size_t) g].addItem (param->getParameterName(), true, isTicked != nullptr && isTicked (*param),
                                   [keep, onChosen] { if (onChosen) onChosen (*keep); });
    }
    for (int i = 0; i < groups.size(); ++i)
        menu.addSubMenu (groups[i], menus[(size_t) i]);
    if (groups.isEmpty())
        menu.addItem (juce::String::fromUTF8 ("Nenhum parâmetro nesta faixa"), false, false, nullptr);
}

void showMenu (te::AutomatableParameter& p, MidiLearn& learn, juce::Component* target)
{
    te::AutomatableParameter::Ptr param (&p);
    auto& edit = p.getEdit();
    auto track = findTrack (p);
    auto rack = findRack (p);
    auto macro = dynamic_cast<te::MacroParameter*> (&p);

    juce::PopupMenu m;
    m.addSectionHeader (Modulation::describeParameter (p));

    // MIDI learn
    int ch = 0, cc = 0;
    const bool mapped = learn.getMapping (p, ch, cc);
    if (learn.getLearningParameter() == &p)
        m.addItem ("Cancelar aprendizado MIDI", [&learn] { learn.cancelLearning(); });
    else
        m.addItem (mapped ? juce::String::fromUTF8 ("Aprender outro controle MIDI…")
                          : juce::String::fromUTF8 ("Aprender MIDI (depois mova um knob do controlador)"),
                   [&learn, param] { learn.startLearning (*param); });
    if (mapped)
        m.addItem ("Remover mapeamento (CC " + juce::String (cc) + ", canal " + juce::String (ch) + ")",
                   [&learn, param] { learn.removeMapping (*param); });

    // Modulate this knob with an LFO of the track or a macro of its rack
    juce::PopupMenu modulate;
    if (track != nullptr)
    {
        te::Track::Ptr t (track);
        for (auto l : Modulation::getLfos (*track))
        {
            te::LFOModifier::Ptr lfo (l);
            const bool linked = Modulation::isLinked (p, *lfo);
            modulate.addItem (Modulation::getLfoName (*track, *lfo), true, linked, [&edit, param, lfo, linked]
            {
                beginUndo (edit);
                if (linked) Modulation::unlink (*param, *lfo);
                else        Modulation::link (*param, *lfo, defaultAmount);
            });
        }
        if (dynamic_cast<te::LFOModifier*> (&p.automatableEditElement) == nullptr)
            modulate.addItem ("Novo LFO", [&edit, param, t]
            {
                beginUndo (edit);
                if (auto lfo = Modulation::addLfo (*t))
                    Modulation::link (*param, *lfo, defaultAmount);
            });
    }
    if (rack != nullptr && macro == nullptr)
    {
        modulate.addSeparator();
        for (auto mp : Racks::getMacros (*rack))
        {
            const bool linked = Modulation::isLinked (p, *mp);
            te::MacroParameter::Ptr keep (mp);
            modulate.addItem (mp->macroName.get(), true, linked, [&edit, param, keep, linked]
            {
                beginUndo (edit);
                if (linked) Modulation::unlink (*param, *keep);
                else        Modulation::link (*param, *keep, defaultAmount);
            });
        }
    }
    const auto sources = Modulation::getSources (p);
    if (! sources.isEmpty())
    {
        modulate.addSeparator();
        modulate.addItem (juce::String::fromUTF8 ("Tirar toda a modulação"), [&edit, param]
        {
            beginUndo (edit);
            for (auto s : Modulation::getSources (*param))
                Modulation::unlink (*param, *s);
        });
    }
    if (modulate.getNumItems() > 0)
    {
        m.addSeparator();
        m.addSubMenu (sources.isEmpty() ? juce::String ("Modular com") : "Modular com (" + juce::String (sources.size()) + ")", modulate);
    }

    // A macro: its name and what it moves
    if (macro != nullptr && track != nullptr)
    {
        te::MacroParameter::Ptr keep (macro);
        te::Track::Ptr t (track);
        m.addSeparator();
        m.addItem ("Renomear macro", [keep]
        {
            askForName ("Renomear macro", keep->macroName.get(), [keep] (juce::String name)
            {
                if (name.isNotEmpty()) keep->macroName = name;
            });
        });
        juce::PopupMenu targets;
        addParameterMenu (targets, *track,
                          [&edit, keep] (te::AutomatableParameter& other)
                          {
                              beginUndo (edit);
                              if (Modulation::isLinked (other, *keep)) Modulation::unlink (other, *keep);
                              else                                     Modulation::link (other, *keep, defaultAmount);
                          },
                          [keep] (te::AutomatableParameter& other) { return Modulation::isLinked (other, *keep); },
                          macro);
        m.addSubMenu (juce::String::fromUTF8 ("Este macro move…"), targets);

        const auto links = Modulation::getLinks (edit, *macro);
        if (! links.isEmpty())
        {
            juce::PopupMenu amounts;
            for (auto& l : links)
            {
                juce::PopupMenu each;
                for (int pct : { 100, 75, 50, 25, -25, -50, -100 })
                    each.addItem (amountText (pct / 100.0f), true, juce::roundToInt (l.amount * 100.0f) == pct,
                                  [&edit, keep, target = l.param, pct]
                                  {
                                      beginUndo (edit);
                                      Modulation::link (*target, *keep, pct / 100.0f);
                                  });
                each.addSeparator();
                each.addItem (juce::String::fromUTF8 ("Desligar"), [&edit, keep, target = l.param]
                {
                    beginUndo (edit);
                    Modulation::unlink (*target, *keep);
                });
                amounts.addSubMenu (Modulation::describeParameter (*l.param) + "  " + amountText (l.amount), each);
            }
            m.addSubMenu ("Quanto move (" + juce::String (links.size()) + ")", amounts);
        }
    }

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target));
}

void drawIndicator (juce::Graphics& g, juce::Slider& slider, te::AutomatableParameter& param)
{
    if (! param.hasActiveModifierAssignments())
        return;

    const auto rotary = slider.getRotaryParameters();
    auto bounds = slider.getBounds().toFloat().reduced (1.0f);
    const float radius = std::min (bounds.getWidth(), bounds.getHeight()) / 2.0f;
    const auto centre = bounds.getCentre();
    auto angleOf = [&] (double value)
    {
        const auto pos = (float) juce::jlimit (0.0, 1.0, slider.valueToProportionOfLength (juce::jlimit (slider.getMinimum(), slider.getMaximum(), value)));
        return rotary.startAngleRadians + pos * (rotary.endAngleRadians - rotary.startAngleRadians);
    };
    const float from = angleOf (param.getCurrentBaseValue()), to = angleOf (param.getCurrentValue());

    juce::Path arc;
    arc.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, std::min (from, to), std::max (from, to) + 0.001f, true);
    g.setColour (Colours::modulation);
    g.strokePath (arc, juce::PathStrokeType (2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    const juce::Point<float> tip (centre.x + radius * std::sin (to), centre.y - radius * std::cos (to));
    g.fillEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre (tip));
}
}
