#include "ui/WelcomeScreen.h"
#include "ui/Theme.h"
#include "ui/Strings.h"

namespace imp
{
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

        auto inner = getLocalBounds().reduced (14, 12);
        // A little picture of what's inside: coloured lanes
        auto pic = inner.removeFromTop (46).toFloat();
        const juce::Colour lanes[] { juce::Colour (0xffff7a59), juce::Colour (0xff4fc3f7), juce::Colour (0xff9ccc65), juce::Colour (0xffffca28) };
        const int n = info.kind == Templates::Kind::empty ? 0 : info.kind == Templates::Kind::song ? 4 : 3;
        for (int i = 0; i < n; ++i)
        {
            auto lane = pic.removeFromTop (pic.getHeight() / (float) (n - i)).reduced (0.0f, 2.0f);
            g.setColour (lanes[i].withAlpha (0.8f));
            g.fillRoundedRectangle (lane.withWidth (lane.getWidth() * (0.55f + 0.1f * (float) i)), 3.0f);
        }
        if (n == 0)
        {
            g.setColour (Colours::outline);
            g.drawRoundedRectangle (pic.reduced (0.0f, 4.0f), 3.0f, 1.0f);
            g.setFont (juce::FontOptions (22.0f));
            g.drawText ("+", pic, juce::Justification::centred);
        }

        inner.removeFromTop (10);
        g.setColour (Colours::text);
        g.setFont (juce::FontOptions (16.0f, juce::Font::bold));
        g.drawText (info.name, inner.removeFromTop (22), juce::Justification::left);
        g.setColour (Colours::textDim);
        g.setFont (juce::FontOptions (12.5f));
        g.drawFittedText (info.description, inner, juce::Justification::topLeft, 4, 1.0f);
    }

    Templates::Info info;
};

WelcomeScreen::~WelcomeScreen() = default;

WelcomeScreen::WelcomeScreen (const juce::StringArray& recentFiles, bool showOnStartup) : recent (recentFiles)
{
    setWantsKeyboardFocus (true);
    for (auto& i : Templates::getAll())
    {
        auto c = cards.add (new Card (i));
        c->onClick = [this, kind = i.kind] { if (onTemplate) onTemplate (kind); };
        addAndMakeVisible (c);
    }

    for (int i = 0; i < std::min (6, recent.size()); ++i)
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
    closeButton.onClick = [this] { if (onClose) onClose(); };
    closeButton.setTooltip ("Continuar com o projeto aberto (Esc)");
    showToggle.setToggleState (showOnStartup, juce::dontSendNotification);
    showToggle.onClick = [this] { if (onShowOnStartupChanged) onShowOnStartupChanged (showToggle.getToggleState()); };
    for (auto c : std::initializer_list<juce::Component*> { &openButton, &closeButton, &showToggle })
        addAndMakeVisible (c);
}

juce::Rectangle<int> WelcomeScreen::panel() const
{
    return getLocalBounds().withSizeKeepingCentre (std::min (getWidth() - 40, 900), std::min (getHeight() - 40, 600));
}

void WelcomeScreen::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black.withAlpha (0.55f));
    auto p = panel();
    g.setColour (Colours::background);
    g.fillRoundedRectangle (p.toFloat(), 12.0f);
    g.setColour (Colours::outline);
    g.drawRoundedRectangle (p.toFloat(), 12.0f, 1.0f);

    auto r = p.reduced (28, 22);
    auto title = r.removeFromTop (40);
    g.setColour (Colours::accent);
    g.setFont (juce::FontOptions (30.0f, juce::Font::bold));
    g.drawText ("imp", title.removeFromLeft (70), juce::Justification::centredLeft);
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (20.0f));
    g.drawText ("Bem-vindo! Como quer começar?"_u, title, juce::Justification::centredLeft);

    // Section titles and tips (the layout matches resized)
    auto body = r.withTrimmedTop (14 + 200 + 18);
    auto left = body.removeFromLeft (body.getWidth() / 2 - 10);
    auto right = body.withTrimmedLeft (20);
    g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    g.setColour (Colours::textDim);
    g.drawText ("PROJETOS RECENTES", left.removeFromTop (20), juce::Justification::left);
    if (recent.isEmpty())
    {
        g.setFont (juce::FontOptions (13.0f));
        g.drawText ("Os projetos que você salvar aparecem aqui."_u, left.removeFromTop (24), juce::Justification::left);
    }
    g.drawText ("DICAS", right.removeFromTop (20), juce::Justification::left);
    const char* tips[] = {
        "Espaço toca e para; R grava nas faixas armadas.",
        "B mostra o navegador: arraste sons e loops para as faixas.",
        "Dois cliques numa faixa de instrumento criam um clipe MIDI.",
        "Botão direito num clipe ou knob mostra mais opções.",
        "Toque com o teclado do computador (A, W, S, E, D...) ou com um teclado MIDI.",
        "Ajuda > Atalhos do teclado muda as teclas."
    };
    g.setFont (juce::FontOptions (13.0f));
    for (auto t : tips)
    {
        auto line = right.removeFromTop (24);
        g.setColour (Colours::accent);
        g.fillEllipse ((float) line.getX(), (float) line.getCentreY() - 2.5f, 5.0f, 5.0f);
        g.setColour (Colours::text);
        g.drawFittedText (juce::String::fromUTF8 (t), line.withTrimmedLeft (12), juce::Justification::centredLeft, 1, 0.9f);
    }
}

void WelcomeScreen::resized()
{
    auto r = panel().reduced (28, 22);
    r.removeFromTop (40 + 14);
    auto row = r.removeFromTop (200);
    const int gap = 14;
    const int w = (row.getWidth() - gap * (cards.size() - 1)) / std::max (1, cards.size());
    for (auto c : cards)
    {
        c->setBounds (row.removeFromLeft (w));
        row.removeFromLeft (gap);
    }

    r.removeFromTop (18);
    auto bottom = r.removeFromBottom (32);
    closeButton.setBounds (bottom.removeFromRight (110));
    bottom.removeFromRight (10);
    openButton.setBounds (bottom.removeFromRight (150));
    showToggle.setBounds (bottom.removeFromLeft (240));

    auto left = r.removeFromLeft (r.getWidth() / 2 - 10);
    left.removeFromTop (22);
    for (auto b : recentButtons)
    {
        b->setBounds (left.removeFromTop (26));
        left.removeFromTop (4);
    }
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
