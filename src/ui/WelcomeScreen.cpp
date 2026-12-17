#include "ui/WelcomeScreen.h"
#include "ui/Theme.h"
#include "ui/Strings.h"
#include <BinaryData.h>
#include "model/Language.h"

namespace imp
{
static juce::Colour colourFor (Templates::Kind k)
{
    switch (k)
    {
        case Templates::Kind::beat:    return juce::Colour (0xffff7a59);
        case Templates::Kind::song:    return juce::Colour (0xff4fc3f7);
        case Templates::Kind::example: return juce::Colour (0xff9ccc65);
        case Templates::Kind::empty:   break;
    }
    return Colours::textDim;
}

struct WelcomeScreen::Card : public juce::Button
{
    Card (const Templates::Info& i) : juce::Button (i.name), info (i)
    {
        setTooltip (i.description);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (down ? Colours::panelLight.brighter (0.1f) : over ? Colours::panelLight : Colours::panel);
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (over ? Colours::accent : Colours::outline);
        g.drawRoundedRectangle (r, 8.0f, over ? 2.0f : 1.0f);

        auto inner = getLocalBounds().reduced (12, 10);
        // A little picture of what's inside: coloured lanes, a different shape for each style
        auto pic = inner.removeFromTop (18).toFloat();
        const auto c = colourFor (info.kind);
        if (info.kind == Templates::Kind::empty)
        {
            g.setColour (Colours::outline);
            g.drawRoundedRectangle (pic.withWidth (40.0f).reduced (0.0f, 1.0f), 3.0f, 1.0f);
            g.setFont (juce::FontOptions (14.0f));
            g.drawText ("+", pic.withWidth (40.0f), juce::Justification::centred);
        }
        else
        {
            juce::Random rnd ((juce::int64) (info.variant * 31 + (int) info.kind * 7 + 3));
            float x = pic.getX();
            for (int i = 0; i < 6 && x < pic.getRight(); ++i)
            {
                const float w = 10.0f + 22.0f * rnd.nextFloat();
                const float h = pic.getHeight() * (0.35f + 0.65f * rnd.nextFloat());
                g.setColour (c.withAlpha (0.45f + 0.4f * rnd.nextFloat()));
                g.fillRoundedRectangle (x, pic.getBottom() - h, w, h, 2.5f);
                x += w + 4.0f;
            }
        }

        inner.removeFromTop (8);
        g.setColour (Colours::text);
        g.setFont (juce::FontOptions (15.0f, juce::Font::bold));
        g.drawText (info.name, inner.removeFromTop (20), juce::Justification::left);
        g.setColour (Colours::textDim);
        g.setFont (juce::FontOptions (11.5f));
        g.drawFittedText (info.description, inner, juce::Justification::topLeft, 3, 1.0f);
    }

    Templates::Info info;
};

WelcomeScreen::~WelcomeScreen() = default;

static juce::StringArray getTips()
{
    return {
        "Espaço toca e para; R grava nas faixas armadas."_t,
        "B mostra o navegador: arraste sons e loops para as faixas."_t,
        "Dois cliques numa faixa de instrumento criam um clipe MIDI."_t,
        "Botão direito num clipe ou knob mostra mais opções."_t,
        "Toque com o teclado do computador (A, W, S, E, D...) ou com um teclado MIDI."_t,
        "Na aba Master, Masterizar deixa a música no volume do Spotify com um clique."_t,
        "Em + Efeito > Cadeia de voz pronta, a voz já sai tratada."_t,
        "Faixa > Nova faixa com instrumento do Imp tem 25 instrumentos."_t,
    };
}

WelcomeScreen::WelcomeScreen (const juce::StringArray& recentFiles, bool showOnStartup) : recent (recentFiles)
{
    setWantsKeyboardFocus (true);
    icon = juce::ImageCache::getFromMemory (BinaryData::icon_png, BinaryData::icon_pngSize);
    const auto tips = getTips();
    tip = tips[juce::Random::getSystemRandom().nextInt (tips.size())];

    for (auto& i : Templates::getAll())
    {
        auto c = cards.add (new Card (i));
        c->onClick = [this, kind = i.kind, variant = i.variant] { if (onTemplate) onTemplate (kind, variant); };
        addAndMakeVisible (c);
    }

    for (int i = 0; i < std::min (3, recent.size()); ++i)
    {
        const juce::File f (recent[i]);
        auto b = recentButtons.add (new juce::TextButton (f.getFileNameWithoutExtension()));
        b->setTooltip (f.getFullPathName());
        b->setColour (juce::TextButton::buttonColourId, Colours::panel);
        b->onClick = [this, f] { if (onOpenRecent) onOpenRecent (f); };
        b->setEnabled (f.existsAsFile());
        addAndMakeVisible (b);
    }

    openButton.onClick = [this] { if (onOpen) onOpen(); };
    learnButton.onClick = [this] { if (onLearn) onLearn(); };
    learnButton.setTooltip ("Um tutorial passo a passo: sua primeira batida em 2 minutos (outros em Ajuda > Tutoriais)"_t);
    closeButton.onClick = [this] { if (onClose) onClose(); };
    closeButton.setTooltip ("Continuar com o projeto aberto (Esc)"_t);
    showToggle.setToggleState (showOnStartup, juce::dontSendNotification);
    showToggle.onClick = [this] { if (onShowOnStartupChanged) onShowOnStartupChanged (showToggle.getToggleState()); };
    for (auto c : std::initializer_list<juce::Component*> { &openButton, &closeButton, &learnButton, &showToggle })
        addAndMakeVisible (c);
}

juce::Rectangle<int> WelcomeScreen::panel() const
{
    return getLocalBounds().withSizeKeepingCentre (std::min (getWidth() - 40, 1060), std::min (getHeight() - 40, 585));
}

// Layout shared by paint and resized
namespace
{
    constexpr int titleH = 44, labelH = 22, rowH = 104, gap = 12;
}

void WelcomeScreen::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black.withAlpha (0.55f));
    auto p = panel();
    g.setColour (Colours::background);
    g.fillRoundedRectangle (p.toFloat(), 12.0f);
    g.setColour (Colours::outline);
    g.drawRoundedRectangle (p.toFloat(), 12.0f, 1.0f);

    auto r = p.reduced (26, 20);
    auto title = r.removeFromTop (titleH);
    if (icon.isValid())
        g.drawImage (icon, title.removeFromLeft (titleH).toFloat(), juce::RectanglePlacement::centred);
    title.removeFromLeft (8);
    g.setColour (Colours::accent);
    g.setFont (juce::FontOptions (30.0f, juce::Font::bold));
    g.drawText ("imp", title.removeFromLeft (64), juce::Justification::centredLeft);
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (20.0f));
    g.drawText ("Bem-vindo! Como quer começar?"_t, title, juce::Justification::centredLeft);

    g.setFont (juce::FontOptions (12.5f, juce::Font::bold));
    g.setColour (Colours::textDim);
    r.removeFromTop (gap);
    g.drawText ("BEATS", r.removeFromTop (labelH), juce::Justification::left);
    r.removeFromTop (rowH + gap);
    g.drawText ("MÚSICAS COM VOZ"_t, r.removeFromTop (labelH), juce::Justification::left);
    r.removeFromTop (rowH + gap);
    auto lastLabels = r.removeFromTop (labelH);
    const int w = (lastLabels.getWidth() - 4 * gap) / 5;
    g.drawText ("OUTROS", lastLabels.removeFromLeft (2 * w + gap), juce::Justification::left);
    lastLabels.removeFromLeft (gap);
    g.drawText ("PROJETOS RECENTES"_t, lastLabels, juce::Justification::left);
    auto lastRow = r.removeFromTop (rowH);
    if (recent.isEmpty())
    {
        g.setFont (juce::FontOptions (13.0f));
        g.drawText ("Os projetos que você salvar aparecem aqui."_t, lastRow.withTrimmedLeft (2 * w + 2 * gap).removeFromTop (24),
                    juce::Justification::left);
    }

    // One tip, above the buttons
    r.removeFromTop (gap);
    auto tipLine = r.removeFromTop (22);
    g.setColour (Colours::accent);
    g.fillEllipse ((float) tipLine.getX(), (float) tipLine.getCentreY() - 2.5f, 5.0f, 5.0f);
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (13.0f));
    g.drawFittedText ("Dica: "_t + tip, tipLine.withTrimmedLeft (12), juce::Justification::centredLeft, 1, 0.9f);
}

void WelcomeScreen::resized()
{
    auto r = panel().reduced (26, 20);
    r.removeFromTop (titleH + gap + labelH);
    const int w = (r.getWidth() - 4 * gap) / 5;

    auto placeRow = [&] (juce::Rectangle<int> row, Templates::Kind kind)
    {
        for (auto c : cards)
            if (c->info.kind == kind)
            {
                c->setBounds (row.removeFromLeft (w));
                row.removeFromLeft (gap);
            }
    };
    placeRow (r.removeFromTop (rowH), Templates::Kind::beat);
    r.removeFromTop (gap + labelH);
    placeRow (r.removeFromTop (rowH), Templates::Kind::song);
    r.removeFromTop (gap + labelH);

    auto last = r.removeFromTop (rowH);
    for (auto c : cards)
        if (c->info.kind == Templates::Kind::example || c->info.kind == Templates::Kind::empty)
        {
            c->setBounds (last.removeFromLeft (w));
            last.removeFromLeft (gap);
        }
    for (auto b : recentButtons)
    {
        b->setBounds (last.removeFromTop (28).withWidth (std::min (last.getWidth(), 2 * w)));
        last.removeFromTop (6);
    }

    auto bottom = panel().reduced (26, 20).removeFromBottom (32);
    closeButton.setBounds (bottom.removeFromRight (110));
    bottom.removeFromRight (10);
    openButton.setBounds (bottom.removeFromRight (150));
    bottom.removeFromRight (10);
    learnButton.setBounds (bottom.removeFromRight (170));
    showToggle.setBounds (bottom.removeFromLeft (240));
}

bool WelcomeScreen::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::escapeKey)
    {
        if (onClose) onClose();
        return true;
    }
    return false;
}

void WelcomeScreen::mouseUp (const juce::MouseEvent& e)
{
    // A click outside the panel closes it
    if (! panel().contains (e.getPosition()) && onClose)
        onClose();
}
}
