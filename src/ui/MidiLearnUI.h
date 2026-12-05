#pragma once
#include <JuceHeader.h>
#include "model/MidiLearn.h"
#include "ui/Theme.h"

namespace imp
{
    /** A slider whose right-click opens a menu instead of starting a drag. */
    class LearnableSlider : public juce::Slider
    {
    public:
        using juce::Slider::Slider;
        std::function<void()> onPopupMenu;

        void mouseDown (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu() && onPopupMenu) { onPopupMenu(); return; }
            juce::Slider::mouseDown (e);
        }
        void mouseDrag (const juce::MouseEvent& e) override  { if (! e.mods.isPopupMenu()) juce::Slider::mouseDrag (e); }
        void mouseUp (const juce::MouseEvent& e) override    { if (! e.mods.isPopupMenu()) juce::Slider::mouseUp (e); }
    };

    namespace MidiLearnUI
    {
        enum class Status { none, learning, mapped };

        inline Status getStatus (MidiLearn& learn, te::AutomatableParameter& p, juce::String& text)
        {
            if (learn.getLearningParameter() == &p)
            {
                text = "MIDI?";
                return Status::learning;
            }
            int ch = 0, cc = 0;
            if (learn.getMapping (p, ch, cc))
            {
                text = "CC " + juce::String (cc);
                return Status::mapped;
            }
            text = {};
            return Status::none;
        }

        /** Right-click menu: learn / cancel / remove. */
        inline void showMenu (MidiLearn& learn, te::AutomatableParameter& p, juce::Component* target)
        {
            int ch = 0, cc = 0;
            const bool mapped = learn.getMapping (p, ch, cc);
            const bool learningThis = learn.getLearningParameter() == &p;

            juce::PopupMenu m;
            m.addSectionHeader (p.getParameterName());
            if (learningThis)
                m.addItem (2, "Cancelar aprendizado MIDI");
            else
                m.addItem (1, mapped ? juce::String::fromUTF8 ("Aprender outro controle MIDI…")
                                     : juce::String::fromUTF8 ("Aprender MIDI (depois mova um knob do controlador)"));
            if (mapped)
                m.addItem (3, "Remover mapeamento (CC " + juce::String (cc) + ", canal " + juce::String (ch) + ")");

            te::AutomatableParameter::Ptr param (&p);
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target),
                             [&learn, param] (int r)
                             {
                                 if (r == 1) learn.startLearning (*param);
                                 else if (r == 2) learn.cancelLearning();
                                 else if (r == 3) learn.removeMapping (*param);
                             });
        }

        /** A small tag ("CC 21", or "MIDI?" while learning) drawn over a control. */
        inline void drawBadge (juce::Graphics& g, juce::Rectangle<int> area, Status status, const juce::String& text)
        {
            if (status == Status::none) return;
            const auto colour = status == Status::learning ? Colours::record : Colours::accentBlue;
            juce::Font font (juce::FontOptions (9.5f, juce::Font::bold));
            const int w = std::min (area.getWidth(), juce::GlyphArrangement::getStringWidthInt (font, text) + 8);
            auto r = area.withSizeKeepingCentre (w, std::min (area.getHeight(), 13)).toFloat();
            g.setColour (colour.withAlpha (0.9f));
            g.fillRoundedRectangle (r, 3.0f);
            g.setColour (juce::Colours::white);
            g.setFont (font);
            g.drawFittedText (text, r.toNearestInt(), juce::Justification::centred, 1, 0.7f);
        }
    }
}
