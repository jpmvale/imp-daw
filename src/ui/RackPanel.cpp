#include "ui/RackPanel.h"
#include "ui/DeviceChainView.h"
#include "ui/ModulationUI.h"
#include "ui/Theme.h"
#include "ui/Strings.h"
#include "model/Racks.h"
#include "model/Modulation.h"
#include "model/MidiEffects.h"
#include "model/WavetableSynth.h"
#include "model/GranularSynth.h"
#include "model/SamplerInstrument.h"
#include "model/InstrumentLibrary.h"

namespace imp
{
namespace
{
    juce::String noteName (int n)    { return juce::MidiMessage::getMidiNoteName (n, true, true, 4); }

    juce::String rangeText (const Racks::Chain& c)
    {
        auto r = c.getRange();
        if (r == nullptr) return {};
        const int lo = juce::roundToInt (r->lowParam->getCurrentValue()), hi = juce::roundToInt (r->highParam->getCurrentValue());
        juce::String text = noteName (std::min (lo, hi)) + juce::String::fromUTF8 ("–") + noteName (std::max (lo, hi));
        if (const int t = juce::roundToInt (r->transposeParam->getCurrentValue()); t != 0)
            text << " " << (t > 0 ? "+" : "") << t;
        return text;
    }
}

//==============================================================================
/** One chain in the list: click to show its plugins, M/S, volume, right-click for more. */
class RackPanel::ChainRow : public juce::Component
{
public:
    ChainRow (RackPanel& o, const Racks::Chain& c) : owner (o), index (c.index), fader (c.fader)
    {
        name.setText (c.name, juce::dontSendNotification);
        name.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        name.setInterceptsMouseClicks (false, false);
        name.setMinimumHorizontalScale (0.7f);
        addAndMakeVisible (name);
        range.setFont (juce::FontOptions (10.0f));
        range.setColour (juce::Label::textColourId, Colours::textDim);
        range.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (range);

        for (auto* b : { &mute, &solo })
        {
            b->setClickingTogglesState (true);
            addAndMakeVisible (b);
        }
        mute.setColour (juce::TextButton::buttonOnColourId, Colours::mute.darker (0.3f));
        solo.setColour (juce::TextButton::buttonOnColourId, Colours::solo.darker (0.3f));
        mute.setToggleState (c.muted, juce::dontSendNotification);
        solo.setToggleState (c.soloed, juce::dontSendNotification);
        mute.setTooltip ("Calar esta cadeia");
        solo.setTooltip (juce::String::fromUTF8 ("Ouvir só esta cadeia"));
        mute.onClick = [this]
        {
            owner.state.edit().getUndoManager().beginNewTransaction();
            Racks::setMuted (*owner.type, index, mute.getToggleState());
        };
        solo.onClick = [this]
        {
            owner.state.edit().getUndoManager().beginNewTransaction();
            Racks::setSoloed (*owner.type, index, solo.getToggleState());
        };

        volume.setSliderStyle (juce::Slider::LinearBar);
        volume.setRange (0.0, 1.0);
        // The text says how loud the chain really is (a macro or LFO may be moving it)
        volume.textFromValueFunction = [this] (double v)
        {
            if (fader != nullptr && fader->volParam->hasActiveModifierAssignments())
                v = fader->volParam->getCurrentValue();
            const float db = te::volumeFaderPositionToDB ((float) v);
            return db <= -96.0f ? juce::String ("-inf dB") : juce::String (db, 1) + " dB";
        };
        volume.updateText();
        volume.setDoubleClickReturnValue (true, te::decibelsToVolumeFaderPosition (0.0f));
        volume.setColour (juce::Slider::trackColourId, Colours::accent.withAlpha (0.35f));
        volume.onDragStart = [this] { owner.state.edit().getUndoManager().beginNewTransaction(); };
        volume.onValueChange = [this] { if (fader != nullptr) fader->volParam->setParameter ((float) volume.getValue(), juce::sendNotification); };
        volume.setTooltip ("Volume da cadeia");
        addAndMakeVisible (volume);
        update (c);
    }

    void update (const Racks::Chain& c)
    {
        range.setText (rangeText (c), juce::dontSendNotification);
        if (fader == nullptr || volume.isMouseButtonDown())
            return;
        volume.setValue (fader->volParam->getCurrentBaseValue(), juce::dontSendNotification);
        const bool modulated = fader->volParam->hasActiveModifierAssignments();
        if (modulated != wasModulated)
        {
            wasModulated = modulated;
            volume.setColour (juce::Slider::trackColourId, (modulated ? Colours::modulation : Colours::accent).withAlpha (0.35f));
            juce::StringArray by;
            for (auto src : fader->volParam->getModifiers())
                by.add (Modulation::describe (fader->edit, *src));
            volume.setTooltip (modulated ? "Volume da cadeia, movido por " + by.joinIntoString (", ") : juce::String ("Volume da cadeia"));
        }
        volume.updateText();
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (selected ? Colours::accent.withAlpha (0.22f) : Colours::panel);
        g.fillRoundedRectangle (r, 4.0f);
        if (selected)
        {
            g.setColour (Colours::accent);
            g.drawRoundedRectangle (r, 4.0f, 1.0f);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (4, 3);
        solo.setBounds (r.removeFromRight (24));
        r.removeFromRight (2);
        mute.setBounds (r.removeFromRight (24));
        r.removeFromRight (4);
        volume.setBounds (r.removeFromRight (66));
        r.removeFromRight (4);
        name.setBounds (r.removeFromTop (r.getHeight() * 3 / 5));
        range.setBounds (r);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) owner.showChainMenu (index);
        else owner.select (index);
    }

    void mouseDoubleClick (const juce::MouseEvent&) override   { rename(); }

    void rename()
    {
        auto* o = &owner;
        const int i = index;
        te::RackType::Ptr type = owner.type;
        ModulationUI::askForName ("Renomear cadeia", name.getText(), [o, i, type] (juce::String n)
        {
            if (n.isNotEmpty())
            {
                o->state.edit().getUndoManager().beginNewTransaction();
                Racks::renameChain (*type, i, n);
            }
        });
    }

    RackPanel& owner;
    const int index;
    te::VolumeAndPanPlugin::Ptr fader;
    bool selected = false, wasModulated = false;
    juce::Label name, range;
    juce::TextButton mute { "M" }, solo { "S" };
    juce::Slider volume;
};

//==============================================================================
RackPanel::RackPanel (AppState& s, te::RackInstance& r) : state (s), rack (&r), type (r.type)
{
    addChainButton.setTooltip (juce::String::fromUTF8 ("Nova cadeia em paralelo"));
    addChainButton.onClick = [this]
    {
        if (type == nullptr) return;
        state.edit().getUndoManager().beginNewTransaction();
        const int c = Racks::addChain (*type);
        if (c >= 0) selected = c;
    };
    addAndMakeVisible (addChainButton);

    addPluginButton.setTooltip ("Adicionar um instrumento ou efeito a esta cadeia");
    addPluginButton.onClick = [this] { showAddPluginMenu(); };
    addAndMakeVisible (addPluginButton);

    emptyLabel.setText (juce::String::fromUTF8 ("Cadeia vazia: o som passa direto.\nUse \"+ Na cadeia\"."), juce::dontSendNotification);
    emptyLabel.setColour (juce::Label::textColourId, Colours::textDim);
    emptyLabel.setFont (juce::FontOptions (11.5f));
    emptyLabel.setJustificationType (juce::Justification::centredLeft);
    addChildComponent (emptyLabel);

    if (type != nullptr)
    {
        for (auto m : Racks::getMacros (*type))
            addAndMakeVisible (macroKnobs.add (new ParamKnob (*m, state.project.getMidiLearn())));
        watcher.watch (type->state);
    }
    watcher.onChange = [this] { refresh(); };
    refresh();
}

RackPanel::~RackPanel() = default;

juce::String RackPanel::describeStructure() const
{
    if (type == nullptr) return {};
    juce::String s;
    s << selected << "|";
    for (auto& c : Racks::getChains (*type))
    {
        s << c.index << ":" << c.name << ":" << (int) c.muted << (int) c.soloed;
        for (auto p : c.plugins) s << "," << p->itemID.toString();
        s << ";";
    }
    return s;
}

void RackPanel::refresh()
{
    if (type == nullptr) return;
    auto chains = Racks::getChains (*type);
    selected = juce::jlimit (0, std::max (0, chains.size() - 1), selected);

    const auto now = describeStructure();
    if (now == structure)
        return;
    structure = now;

    rows.clear();
    for (auto& c : chains)
    {
        auto row = rows.add (new ChainRow (*this, c));
        row->selected = c.index == selected;
        addAndMakeVisible (row);
    }

    // The selected chain's plugins (rebuilt only when they change)
    juce::Array<te::Plugin*> plugins;
    if (juce::isPositiveAndBelow (selected, chains.size()))
        plugins = chains[selected].plugins;
    bool same = plugins.size() == cards.size();
    for (int i = 0; same && i < plugins.size(); ++i)
        same = cards[i]->plugin.get() == plugins[i];
    if (! same)
    {
        cards.clear();
        for (auto p : plugins)
            addAndMakeVisible (cards.add (new PluginCard (state, *p)));
    }
    emptyLabel.setVisible (plugins.isEmpty());

    // The card around us grows or shrinks with the chain
    if (auto view = findParentComponentOfClass<DeviceChainView>())
        view->resized();
    resized();
}

void RackPanel::select (int chain)
{
    selected = chain;
    structure.clear();
    refresh();
}

void RackPanel::update()
{
    for (auto k : macroKnobs) k->update();
    for (auto c : cards) c->update();
    if (type == nullptr) return;
    auto chains = Racks::getChains (*type);
    for (int i = 0; i < rows.size() && i < chains.size(); ++i)
        rows[i]->update (chains[i]);
}

int RackPanel::getPreferredWidth() const
{
    int w = 4 * macroW + 10 + chainsW + 10 + addW + 6;
    for (auto c : cards)
        w += c->getPreferredWidth() + 6;
    if (cards.isEmpty())
        w += 150;
    return w;
}

void RackPanel::paint (juce::Graphics& g)
{
    auto r = getLocalBounds();
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
    g.drawText ("MACROS", r.getX(), 0, 4 * macroW, 14, juce::Justification::centredLeft);
    g.drawText ("CADEIAS", 4 * macroW + 10, 0, chainsW, 14, juce::Justification::centredLeft);
    const int pluginsX = 4 * macroW + 10 + chainsW + 10;
    juce::String chainName;
    if (juce::isPositiveAndBelow (selected, rows.size())) chainName = rows[selected]->name.getText();
    g.drawText (chainName.toUpperCase(), pluginsX, 0, getWidth() - pluginsX, 14, juce::Justification::centredLeft);

    // A thin line between the parts
    g.setColour (Colours::outline);
    g.fillRect (4 * macroW + 4, 2, 1, getHeight() - 4);
    g.fillRect (pluginsX - 6, 2, 1, getHeight() - 4);

    if (macroKnobs.size() > 0)
    {
        g.setColour (Colours::textDim.withAlpha (0.8f));
        g.setFont (juce::FontOptions (10.0f));
        g.drawFittedText (juce::String::fromUTF8 ("Botão direito num macro: escolher o que ele move."),
                          0, 16 + 2 * macroH + 4, 4 * macroW - 4, 28, juce::Justification::topLeft, 2);
    }
}

void RackPanel::resized()
{
    auto r = getLocalBounds();
    auto macros = r.removeFromLeft (4 * macroW);
    macros.removeFromTop (16);
    for (int i = 0; i < macroKnobs.size(); ++i)
        macroKnobs[i]->setBounds (macros.getX() + (i % 4) * macroW, macros.getY() + (i / 4) * macroH, macroW, macroH);
    r.removeFromLeft (10);

    auto chains = r.removeFromLeft (chainsW);
    chains.removeFromTop (16);
    auto buttonArea = chains.removeFromBottom (26);
    addChainButton.setBounds (buttonArea.removeFromLeft (90).reduced (0, 1));
    for (auto row : rows)
        row->setBounds (chains.removeFromTop (rowH));
    r.removeFromLeft (10);

    r.removeFromTop (16);
    addPluginButton.setBounds (r.removeFromLeft (addW - 6).withHeight (26));
    r.removeFromLeft (6);
    emptyLabel.setBounds (r.withWidth (150).withHeight (60));
    for (auto c : cards)
    {
        c->setBounds (r.getX(), r.getY(), 300, r.getHeight());
        const int w = c->getPreferredWidth();
        c->setBounds (r.removeFromLeft (w));
        r.removeFromLeft (6);
    }
}

void RackPanel::mouseDown (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu() || type == nullptr) return;
    juce::PopupMenu m;
    m.addItem ("Renomear rack", [this]
    {
        te::RackType::Ptr t = type;
        ModulationUI::askForName ("Renomear rack", t->rackName.get(), [t] (juce::String n) { if (n.isNotEmpty()) t->rackName = n; });
    });
    m.addItem ("Nova cadeia", [this] { addChainButton.triggerClick(); });
    m.showMenuAsync ({});
}

void RackPanel::showChainMenu (int chain)
{
    if (type == nullptr) return;
    auto chains = Racks::getChains (*type);
    if (! juce::isPositiveAndBelow (chain, chains.size())) return;
    te::RackType::Ptr t = type;
    auto* um = &state.edit().getUndoManager();

    juce::PopupMenu m;
    m.addSectionHeader (chains[chain].name);
    m.addItem ("Renomear", [this, chain] { if (juce::isPositiveAndBelow (chain, rows.size())) rows[chain]->rename(); });

    if (Racks::getKind (*type) == Racks::Kind::instrument)
    {
        juce::PopupMenu ranges;
        auto setRange = [t, um, chain] (int lo, int hi) { um->beginNewTransaction(); Racks::setKeyRange (*t, chain, lo, hi); };
        ranges.addItem ("Teclado todo", [setRange] { setRange (0, 127); });
        ranges.addItem (juce::String::fromUTF8 ("Mão esquerda (abaixo do C4)"), [setRange] { setRange (0, 59); });
        ranges.addItem (juce::String::fromUTF8 ("Mão direita (C4 para cima)"), [setRange] { setRange (60, 127); });
        ranges.addItem (juce::String::fromUTF8 ("Só graves (até B2)"), [setRange] { setRange (0, 47); });
        ranges.addItem (juce::String::fromUTF8 ("Só agudos (C5 para cima)"), [setRange] { setRange (72, 127); });
        ranges.addSeparator();
        ranges.addItem (juce::String::fromUTF8 ("Ajustar nos knobs (Faixa de notas)…"), [this, setRange, chain]
        {
            setRange (0, 127);
            select (chain);
        });
        m.addSubMenu ("Faixa de notas", ranges);
    }

    m.addSeparator();
    m.addItem ("Apagar cadeia", chains.size() > 1, false, [this, t, um, chain]
    {
        um->beginNewTransaction();
        Racks::removeChain (*t, chain);
        selected = std::max (0, selected - (selected >= chain ? 1 : 0));
    });
    m.showMenuAsync ({});
}

void RackPanel::showAddPluginMenu()
{
    if (type == nullptr) return;
    te::RackType::Ptr t = type;
    const int chain = selected;
    auto& edit = state.edit();
    auto add = [t, chain, &edit] (const juce::String& xmlType) -> te::Plugin*
    {
        edit.getUndoManager().beginNewTransaction();
        return Racks::addPlugin (*t, chain, xmlType);
    };

    juce::PopupMenu m;
    for (auto& e : getBuiltInEffects())
        m.addItem (juce::String::fromUTF8 (e.displayName.toRawUTF8()), [add, type = e.xmlTypeName] { add (type); });

    juce::PopupMenu instruments;
    instruments.addItem ("Sintetizador 4OSC", [add] { add (te::FourOscPlugin::xmlTypeName); });
    instruments.addItem ("Wavetable", [add]
    {
        if (auto w = dynamic_cast<WavetableSynth*> (add (WavetableSynth::xmlTypeName))) w->applyPreset (1);
    });
    instruments.addItem ("Granular", [add] { add (GranularSynth::xmlTypeName); });
    instruments.addItem ("Sampler (um som no teclado)", [add] { add (SamplerInstrument::xmlTypeName); });
    for (auto& category : InstrumentLibrary::getCategories())
    {
        juce::PopupMenu sub;
        for (auto& info : InstrumentLibrary::getInstruments())
            if (info.category == category)
                sub.addItem (info.name, [add, id = info.id]
                {
                    if (auto s = dynamic_cast<SamplerInstrument*> (add (SamplerInstrument::xmlTypeName))) s->loadInstrument (id);
                });
        instruments.addSubMenu (category, sub);
    }

    juce::PopupMenu midiFx;
    midiFx.addItem (juce::String::fromUTF8 ("Faixa de notas (divisão de teclado, camadas de velocity)"), [add] { add (NoteRangePlugin::xmlTypeName); });
    midiFx.addItem ("Arpejador", [add] { add (ArpeggiatorPlugin::xmlTypeName); });
    midiFx.addItem ("Acordes", [add] { add (ChordPlugin::xmlTypeName); });

    m.addSeparator();
    m.addSubMenu ("Instrumentos", instruments);
    m.addSubMenu ("Efeitos MIDI", midiFx);

    auto& known = edit.engine.getPluginManager().knownPluginList;
    juce::PopupMenu external;
    for (auto& desc : known.getTypes())
        external.addItem (desc.manufacturerName + " - " + desc.name + " (" + desc.pluginFormatName + ")", [t, chain, &edit, desc]
        {
            edit.getUndoManager().beginNewTransaction();
            if (auto p = edit.getPluginCache().createNewPlugin (te::ExternalPlugin::xmlTypeName, desc))
                if (Racks::addPlugin (*t, chain, p))
                    p->showWindowExplicitly();
        });
    if (external.getNumItems() == 0)
        external.addItem ("Nenhum plugin encontrado. Use o menu Plugins > Procurar plugins.", false, false, nullptr);
    m.addSubMenu ("Plugins VST3/AU", external);

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (addPluginButton));
}
}
