#pragma once
#include <JuceHeader.h>
#include "ui/AppState.h"
#include "ui/Strings.h"
#include "ui/Theme.h"
#include "ui/UiTimer.h"
#include "model/CpuUsage.h"
#include "model/Language.h"

namespace imp
{
    /** Turns power saving on or off and redraws the screens at the new rate. */
    inline void setPowerSaving (te::Engine& engine, bool on)
    {
        PowerSaving::setOn (engine, on);
        UiTimer::updateRates();
    }

    inline juce::Colour cpuColour (double usage)
    {
        switch (CpuUsage::severity (usage))
        {
            case 2:  return Colours::record;
            case 1:  return Colours::accent;
            default: return Colours::textDim;
        }
    }

    /** What weighs on the CPU now (heaviest plugins, click one to open its track) and the
        power saving switch. */
    inline void showCpuMenu (AppState& state, juce::Component& target)
    {
        auto& engine = state.project.getEdit().engine;
        juce::PopupMenu m;
        const auto total = CpuUsage::total (engine);
        m.addSectionHeader ("CPU do áudio agora: "_t + (total > 0.0 ? CpuUsage::describe (total) : juce::String ("-")));
        const auto loads = CpuUsage::heaviest (state.edit(), 8);
        if (loads.empty())
            m.addItem ("Nenhum plugin pesando agora"_t, false, false, nullptr);
        for (auto& l : loads)
        {
            te::Track::Ptr track = l.track;
            const auto text = l.track->getName() + ": " + l.plugin->getName() + "   " + CpuUsage::describe (l.usage);
            m.addItem (text, [&state, track]
            {
                if (auto at = dynamic_cast<te::AudioTrack*> (track.get()))
                    state.selectTrack (at);
            });
        }
        m.addSeparator();
        m.addItem ("Dica: congelar a faixa (botão direito no nome dela) tira o peso dos plugins"_t, false, false, nullptr);
        m.addSeparator();
        m.addItem ("Modo econômico: buffer maior, metade dos núcleos e telas mais leves"_t, true, PowerSaving::isOn(),
                   [&engine] { setPowerSaving (engine, ! PowerSaving::isOn()); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target));
    }
}
