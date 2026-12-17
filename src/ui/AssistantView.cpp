#include "ui/AssistantView.h"
#include "ui/ManualView.h"
#include "ui/Theme.h"
#include "model/Language.h"

namespace imp
{
using Type = Assistant::Entry::Type;

//==============================================================================
void AssistantTranscript::setEntries (const std::vector<Assistant::Entry>& entries, int width)
{
    laid.clear();
    const float pad = 12.0f, inner = 10.0f;
    const float maxText = std::max (120.0f, (float) width * 0.84f - 2.0f * inner);
    float y = pad;
    for (auto& e : entries)
    {
        Laid l;
        l.type = e.type;
        const bool small = e.type == Type::action || e.type == Type::notice;
        auto colour = e.type == Type::action ? Colours::accentBlue : e.type == Type::notice ? Colours::textDim : Colours::text;
        auto text = e.type == Type::action ? juce::String::fromUTF8 ("\xe2\x9c\x93 ") + e.text : e.text;
        auto attributed = formatMarked (text, small ? 13.0f : 14.5f, colour, Colours::text);
        if (e.type == Type::notice)
            attributed.setJustification (juce::Justification::centred);
        l.text.createLayout (attributed, small ? (float) width - 2.0f * pad : maxText);

        const float w = l.text.getWidth(), h = l.text.getHeight();
        if (small)
        {
            const float x = e.type == Type::notice ? ((float) width - w) * 0.5f : pad + 4.0f;
            l.bubble = { x, y, w, h };
            y += h + 8.0f;
        }
        else
        {
            const float bw = w + 2.0f * inner, bh = h + 2.0f * inner * 0.8f;
            const float x = e.type == Type::user ? (float) width - pad - bw : pad;
            l.bubble = { x, y, bw, bh };
            y += bh + 10.0f;
        }
        laid.push_back (std::move (l));
    }
    setSize (width, (int) std::ceil (y + pad));
    repaint();
}

void AssistantTranscript::paint (juce::Graphics& g)
{
    for (auto& l : laid)
    {
        if (l.type == Type::action || l.type == Type::notice)
        {
            l.text.draw (g, l.bubble);
            continue;
        }
        auto fill = l.type == Type::user  ? Colours::accent.withAlpha (0.18f)
                  : l.type == Type::error ? Colours::record.withAlpha (0.2f)
                                          : Colours::panelLight;
        g.setColour (fill);
        g.fillRoundedRectangle (l.bubble, 8.0f);
        if (l.type == Type::user)
        {
            g.setColour (Colours::accent.withAlpha (0.45f));
            g.drawRoundedRectangle (l.bubble.reduced (0.5f), 8.0f, 1.0f);
        }
        l.text.draw (g, l.bubble.reduced (10.0f, 8.0f));
    }
}

//==============================================================================
AssistantView::AssistantView (Assistant& a) : assistant (a)
{
    title.setText ("Assistente de produção"_t, juce::dontSendNotification);
    title.setFont (juce::FontOptions (17.0f, juce::Font::bold));
    addAndMakeVisible (title);

    newButton.setButtonText ("Nova conversa"_t);
    newButton.setTooltip ("Começa do zero (o assistente esquece a conversa, o projeto fica como está)"_t);
    newButton.onClick = [this] { assistant.reset(); input.grabKeyboardFocus(); };
    addAndMakeVisible (newButton);

    keyButton.setButtonText ("Chave da API"_t);
    keyButton.setTooltip ("A chave da sua conta da Anthropic, que o assistente usa"_t);
    keyButton.onClick = [this] { showKeyPanel (! keyPanelShown); };
    addAndMakeVisible (keyButton);

    keyInfo.setText ("O assistente usa o Claude, da Anthropic, com a sua chave da API. Cada pedido é cobrado na sua conta "
                     "da Anthropic. A chave fica salva só neste computador.\n"
                     "Quando você envia uma mensagem, ela vai para a Anthropic junto com o que o assistente lê do projeto "
                     "(faixas, notas, efeitos e nomes dos sons). O áudio não é enviado."_t, juce::dontSendNotification);
    keyInfo.setFont (juce::FontOptions (13.5f));
    keyInfo.setColour (juce::Label::textColourId, Colours::text);
    keyInfo.setJustificationType (juce::Justification::topLeft);
    addChildComponent (keyInfo);

    keyBox.setPasswordCharacter ((juce::juce_wchar) 0x2022);
    keyBox.setTextToShowWhenEmpty ("Cole aqui a chave (sk-ant-...)"_t, Colours::textDim);
    keyBox.onReturnKey = [this] { saveKeyButton.triggerClick(); };
    addChildComponent (keyBox);

    saveKeyButton.setButtonText ("Salvar a chave"_t);
    saveKeyButton.onClick = [this]
    {
        if (keyBox.getText().trim().isEmpty())
            return;
        Assistant::Settings::setApiKey (keyBox.getText());
        keyBox.clear();
        showKeyPanel (false);
        input.grabKeyboardFocus();
    };
    addChildComponent (saveKeyButton);

    forgetKeyButton.setButtonText ("Apagar a chave salva"_t);
    forgetKeyButton.onClick = [this]
    {
        Assistant::Settings::setApiKey ({});
        update();
    };
    addChildComponent (forgetKeyButton);

    keyLink.setButtonText ("Criar uma chave no site da Anthropic"_t);
    keyLink.setURL (juce::URL ("https://console.anthropic.com/settings/keys"));
    keyLink.setFont (juce::FontOptions (13.5f), false, juce::Justification::centredLeft);
    addChildComponent (keyLink);

    viewport.setViewedComponent (&transcript, false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);

    for (auto text : { "Faça uma batida de hip-hop a 90 BPM"_t,
                       "Escreva uma linha de baixo para as minhas faixas"_t,
                       "Sugira acordes tristes e coloque num sintetizador"_t,
                       "Como exporto a música em MP3?"_t })
    {
        auto b = examples.add (new juce::TextButton (text));
        b->onClick = [this, text] { input.setText (text, false); sendInput(); };
        addChildComponent (b);
    }

    status.setFont (juce::FontOptions (13.0f));
    status.setColour (juce::Label::textColourId, Colours::textDim);
    addAndMakeVisible (status);

    retryButton.setButtonText ("Tentar de novo"_t);
    retryButton.onClick = [this] { assistant.retry(); };
    addChildComponent (retryButton);

    input.setMultiLine (true, true);
    input.setReturnKeyStartsNewLine (false);
    input.setTextToShowWhenEmpty ("Peça algo para a sua música ou pergunte como fazer..."_t, Colours::textDim);
    input.setFont (juce::FontOptions (14.5f));
    input.onReturnKey = [this] { sendInput(); };
    addAndMakeVisible (input);

    sendButton.onClick = [this]
    {
        if (assistant.isBusy())
            assistant.stop();
        else
            sendInput();
    };
    addAndMakeVisible (sendButton);

    assistant.onChange = [this] { update(); };
    setSize (440, 640);
    update();
    if (Assistant::Settings::getApiKey().isEmpty())
        showKeyPanel (true);
}

AssistantView::~AssistantView()
{
    assistant.onChange = nullptr;
}

void AssistantView::sendInput()
{
    const auto text = input.getText().trim();
    if (text.isEmpty() || assistant.isBusy())
        return;
    if (Assistant::Settings::getApiKey().isEmpty() && ! keyPanelShown)
        showKeyPanel (true);
    input.clear();
    assistant.send (text);
}

void AssistantView::showKeyPanel (bool show)
{
    keyPanelShown = show;
    for (auto c : std::initializer_list<juce::Component*> { &keyInfo, &keyBox, &saveKeyButton, &keyLink })
        c->setVisible (show);
    forgetKeyButton.setVisible (show && Assistant::Settings::hasSavedKey());
    if (show)
        keyBox.grabKeyboardFocus();
    resized();
}

void AssistantView::update()
{
    const bool busy = assistant.isBusy();
    sendButton.setButtonText (busy ? "Parar"_t : "Enviar"_t);
    retryButton.setVisible (assistant.canRetry());
    forgetKeyButton.setVisible (keyPanelShown && Assistant::Settings::hasSavedKey());
    const bool empty = assistant.getEntries().empty() && ! busy;
    for (auto b : examples)
        b->setVisible (empty);
    if (busy) startTimer (400); else stopTimer();
    timerCallback();
    resized();
}

void AssistantView::timerCallback()
{
    dots = (dots + 1) % 4;
    if (assistant.isBusy())
        status.setText ("Pensando"_t + juce::String::repeatedString (".", dots), juce::dontSendNotification);
    else if (assistant.getEntries().empty())
        status.setText (Assistant::Settings::getApiKey().isEmpty() ? "Falta a chave da API."_t
                                                                    : "Exemplos para começar:"_t, juce::dontSendNotification);
    else
        status.setText ("Tudo que o assistente muda se desfaz com "_t + (juce::SystemStats::getOperatingSystemType() & juce::SystemStats::MacOSX ? "Cmd+Z." : "Ctrl+Z."),
                        juce::dontSendNotification);
}

void AssistantView::layoutTranscript()
{
    const int width = viewport.getMaximumVisibleWidth();
    transcript.setEntries (assistant.getEntries(), width > 0 ? width : viewport.getWidth());
    viewport.setViewPosition (0, std::max (0, transcript.getHeight() - viewport.getHeight()));
}

void AssistantView::paint (juce::Graphics& g)
{
    g.fillAll (Colours::panel);
    g.setColour (Colours::background);
    g.fillRect (viewport.getBounds());
}

void AssistantView::resized()
{
    auto r = getLocalBounds().reduced (12);
    auto top = r.removeFromTop (30);
    keyButton.setBounds (top.removeFromRight (120));
    top.removeFromRight (6);
    newButton.setBounds (top.removeFromRight (120));
    title.setBounds (top);
    r.removeFromTop (8);

    if (keyPanelShown)
    {
        // As tall as its text at this width
        juce::AttributedString text;
        text.setWordWrap (juce::AttributedString::byWord);
        text.append (keyInfo.getText(), juce::Font (juce::FontOptions (13.5f)));
        juce::TextLayout measure;
        measure.createLayout (text, (float) r.getWidth() - 12.0f);
        keyInfo.setBounds (r.removeFromTop ((int) std::ceil (measure.getHeight()) + 16));
        keyBox.setBounds (r.removeFromTop (28));
        r.removeFromTop (6);
        auto row = r.removeFromTop (28);
        saveKeyButton.setBounds (row.removeFromLeft (130));
        row.removeFromLeft (6);
        if (forgetKeyButton.isVisible())
        {
            forgetKeyButton.setBounds (row.removeFromLeft (170));
            row.removeFromLeft (6);
        }
        keyLink.setBounds (r.removeFromTop (24));
        r.removeFromTop (8);
    }

    auto bottom = r.removeFromBottom (70);
    sendButton.setBounds (bottom.removeFromRight (90).withTrimmedTop (18));
    bottom.removeFromRight (6);
    auto statusRow = bottom.removeFromTop (18);
    if (retryButton.isVisible())
        retryButton.setBounds (statusRow.removeFromRight (120));
    status.setBounds (statusRow);
    input.setBounds (bottom);
    r.removeFromBottom (8);

    viewport.setBounds (r);
    auto ex = r.reduced (16).withHeight (34);
    for (auto b : examples)
    {
        b->setBounds (ex);
        ex.translate (0, 42);
    }
    layoutTranscript();
}

//==============================================================================
AssistantWindow::AssistantWindow (Assistant& a)
    : DocumentWindow ("Assistente de produção"_t, Colours::panel, DocumentWindow::allButtons, true)
{
    auto content = std::make_unique<AssistantView> (a);
    view = content.get();
    setContentOwned (content.release(), true);
    setUsingNativeTitleBar (true);
    setResizable (true, false);
    setResizeLimits (360, 420, 2000, 3000);
}
}
