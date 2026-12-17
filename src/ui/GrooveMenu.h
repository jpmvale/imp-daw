#pragma once
#include <JuceHeader.h>
#include "model/Grooves.h"
#include "ui/Strings.h"
#include "model/Language.h"

namespace imp
{
    /** The groove pool as a menu on a clip's "Groove" button: pick the clip's groove, set how
        strongly all grooves are felt, extract the feel of a played clip and fix it in the notes. */
    inline void showGrooveMenu (te::Clip& clip, juce::Component& target, std::function<void()> changed)
    {
        auto& edit = clip.edit;
        auto um = &edit.getUndoManager();
        const auto current = Grooves::getClipGroove (clip);
        auto uses = Grooves::countUses (edit);
        te::Clip::Ptr ptr (&clip);

        auto pick = [ptr, um, changed] (juce::String id)
        {
            return [ptr, um, changed, id]
            {
                um->beginNewTransaction();
                Grooves::setClipGroove (*ptr, id);
                if (changed) changed();
            };
        };

        juce::PopupMenu m;
        m.addSectionHeader ("Groove deste clipe (o jeito de tocar, sem mexer nas notas)"_t);
        m.addItem ("Nenhum (reto)"_t, true, current.isEmpty(), pick ({}));

        juce::PopupMenu swing16, swing8, styles, song;
        for (auto& g : Grooves::getAll (edit))
        {
            auto label = g.name + (uses.count (g.id) > 0 ? "  \xc2\xb7 "_u + juce::String (uses[g.id]) + (uses[g.id] == 1 ? " clipe"_t : " clipes"_t) : juce::String());
            auto& menu = g.id.startsWith ("sw16") ? swing16 : g.id.startsWith ("sw8") ? swing8 : g.id.startsWith ("c") ? song : styles;
            menu.addItem (label, true, g.id == current, pick (g.id));
        }
        m.addSubMenu ("Swing 1/16", swing16);
        m.addSubMenu ("Swing 1/8", swing8);
        m.addSubMenu ("Estilos"_t, styles);
        if (song.getNumItems() > 0)
            m.addSubMenu ("Tirados desta música"_t, song);

        m.addSeparator();
        juce::PopupMenu amount;
        const float now = Grooves::getAmount (edit);
        for (int pct : { 0, 25, 50, 75, 100 })
            amount.addItem (juce::String (pct) + "%", true, std::abs (now * 100.0f - (float) pct) < 1.0f, [ptr, um, pct, changed]
            {
                um->beginNewTransaction();
                Grooves::setAmount (ptr->edit, (float) pct / 100.0f);
                if (changed) changed();
            });
        m.addSubMenu ("Intensidade dos grooves (música inteira): "_t + juce::String (juce::roundToInt (now * 100.0f)) + "%", amount);

        if (auto midi = dynamic_cast<te::MidiClip*> (&clip))
        {
            m.addItem ("Tirar o groove deste clipe (para usar em outros)"_t, midi->getSequence().getNumNotes() >= 4, false, [ptr, um, changed]
            {
                if (auto mc = dynamic_cast<te::MidiClip*> (ptr.get()))
                {
                    um->beginNewTransaction();
                    auto id = Grooves::addToSong (mc->edit, Grooves::extract (*mc, "Groove de "_t + mc->getName()));
                    juce::ignoreUnused (id);
                    if (changed) changed();
                }
            });
            m.addItem ("Fixar o groove nas notas (move as notas e aplica os acentos)"_t, current.isNotEmpty(), false, [ptr, um, changed]
            {
                if (auto mc = dynamic_cast<te::MidiClip*> (ptr.get()))
                {
                    um->beginNewTransaction();
                    Grooves::commit (*mc, um);
                    if (changed) changed();
                }
            });
        }
        else if (dynamic_cast<te::StepClip*> (&clip) != nullptr)
        {
            m.addItem ("Aplicar os acentos do groove nos passos"_t, current.isNotEmpty(), false, [ptr, um, changed]
            {
                if (auto sc = dynamic_cast<te::StepClip*> (ptr.get()))
                {
                    um->beginNewTransaction();
                    Grooves::commit (*sc, um);
                    if (changed) changed();
                }
            });
        }
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target));
    }
}
