#include "ui/ShortcutEditor.h"
#include "ui/Theme.h"

namespace imp
{
struct ShortcutEditor::Row : public juce::Component
{
    Row (ShortcutEditor& e, const Shortcuts::Command& c) : editor (e), id (c.id)
    {
        name.setText (c.name, juce::dontSendNotification);
        addAndMakeVisible (name);
        addAndMakeVisible (key);
        addAndMakeVisible (clear);
        clear.setTooltip ("Tirar o atalho");
        key.setTooltip ("Clique e aperte a nova tecla (Esc cancela)");
        key.onClick = [this] { editor.startListening (id); };
        clear.onClick = [this] { editor.shortcuts.clearKey (id); editor.refresh(); };
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (4, 2);
        clear.setBounds (r.removeFromRight (28));
        r.removeFromRight (4);
        key.setBounds (r.removeFromRight (150));
        name.setBounds (r);
    }

    ShortcutEditor& editor;
    juce::String id;
    juce::Label name;
    juce::TextButton key, clear { "x" };
};

ShortcutEditor::ShortcutEditor (Shortcuts& s) : shortcuts (s)
{
    juce::String lastCategory;
    for (auto& c : Shortcuts::getCommands())
    {
        if (c.category != lastCategory)
        {
            auto h = headers.add (new juce::Label ({}, c.category));
            h->setFont (juce::FontOptions (13.0f, juce::Font::bold));
            h->setColour (juce::Label::textColourId, Colours::accent);
            list.addAndMakeVisible (h);
            lastCategory = c.category;
        }
        list.addAndMakeVisible (rows.add (new Row (*this, c)));
    }
    viewport.setViewedComponent (&list, false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);

    resetButton.onClick = [this] { shortcuts.resetToDefaults(); note.setText ({}, juce::dontSendNotification); refresh(); };
    addAndMakeVisible (resetButton);
    note.setColour (juce::Label::textColourId, Colours::textDim);
    addAndMakeVisible (note);

    setWantsKeyboardFocus (true);
    refresh();
    setSize (520, 560);
}

ShortcutEditor::~ShortcutEditor() = default;

void ShortcutEditor::refresh()
{
    for (auto r : rows)
    {
        const bool listening = r->id == listeningFor;
        auto text = listening ? juce::String::fromUTF8 ("Aperte a tecla...") : shortcuts.describe (r->id);
        r->key.setButtonText (text.isEmpty() ? juce::String::fromUTF8 ("—") : text);
        r->key.setToggleState (listening, juce::dontSendNotification);
        r->key.setColour (juce::TextButton::buttonOnColourId, Colours::accent);
        r->name.setColour (juce::Label::textColourId, shortcuts.isDefault (r->id) ? Colours::text : Colours::accentBlue);
    }
}

void ShortcutEditor::startListening (const juce::String& id)
{
    listeningFor = id;
    note.setText (juce::String::fromUTF8 ("Aperte a combinação de teclas para \"") + Shortcuts::findCommand (id)->name
                  + juce::String::fromUTF8 ("\". Esc cancela."), juce::dontSendNotification);
    refresh();
    grabKeyboardFocus();
}

bool ShortcutEditor::keyPressed (const juce::KeyPress& k)
{
    if (listeningFor.isEmpty())
        return false;

    const auto id = listeningFor;
    listeningFor = {};
    if (k == juce::KeyPress (juce::KeyPress::escapeKey))
    {
        note.setText ({}, juce::dontSendNotification);
        refresh();
        return true;
    }

    const auto other = shortcuts.setKey (id, k);
    auto text = Shortcuts::findCommand (id)->name + ": " + Shortcuts::describe (k);
    if (other.isNotEmpty())
        text << juce::String::fromUTF8 ("  (\"") << Shortcuts::findCommand (other)->name << juce::String::fromUTF8 ("\" ficou sem atalho)");
    note.setText (text, juce::dontSendNotification);
    refresh();
    return true;
}

void ShortcutEditor::layoutList()
{
    int y = 0;
    const int w = viewport.getWidth() - viewport.getScrollBarThickness();
    int rowIndex = 0, headerIndex = 0;
    juce::String lastCategory;
    for (auto& c : Shortcuts::getCommands())
    {
        if (c.category != lastCategory)
        {
            if (y > 0) y += 6;
            headers[headerIndex++]->setBounds (0, y, w, 24);
            y += 24;
            lastCategory = c.category;
        }
        rows[rowIndex++]->setBounds (0, y, w, 30);
        y += 30;
    }
    list.setSize (w, y);
}

void ShortcutEditor::resized()
{
    auto r = getLocalBounds().reduced (10);
    auto bottom = r.removeFromBottom (30);
    resetButton.setBounds (bottom.removeFromRight (230));
    note.setBounds (r.removeFromBottom (36));
    viewport.setBounds (r);
    layoutList();
}

void ShortcutEditor::paint (juce::Graphics& g)
{
    g.fillAll (Colours::panel);
}
}
