#include "model/Shortcuts.h"
#include "model/Language.h"

namespace imp
{
using KP = juce::KeyPress;
static const auto cmd = juce::ModifierKeys::commandModifier, shift = juce::ModifierKeys::shiftModifier;

const std::vector<Shortcuts::Command>& Shortcuts::getCommands()
{
    auto u = [] (const char* s) { return juce::String::fromUTF8 (s); };
    static const std::vector<Command> commands
    {
        { "play",         "Tocar / pausar"_t,                    "Transporte"_t, KP (KP::spaceKey) },
        { "toStart",      "Voltar ao início"_t,                  "Transporte"_t, KP (KP::homeKey) },
        { "record",       "Gravar"_t,                            "Transporte"_t, KP ('r') },
        { "loop",         "Loop liga/desliga"_t,                 "Transporte"_t, KP ('l') },
        { "punch",        u ("Punch in/out"),                      "Transporte"_t, KP ('p') },
        { "metronome",    "Metrônomo"_t,                         "Transporte"_t, KP ('m') },
        { "addMarker",    "Marcador de seção na agulha"_t,       "Transporte"_t, KP ('k') },
        { "prevMarker",   "Marcador anterior"_t,                 "Transporte"_t, KP (KP::pageUpKey) },
        { "nextMarker",   "Próximo marcador"_t,                  "Transporte"_t, KP (KP::pageDownKey) },

        { "undo",         "Desfazer"_t,                          "Editar"_t,     KP ('z', cmd, 0) },
        { "redo",         "Refazer"_t,                           "Editar"_t,     KP ('z', cmd | shift, 0) },
        { "history",      "Histórico de ações"_t,                "Editar"_t,     KP ('h', cmd | shift, 0) },
        { "copy",         "Copiar"_t,                            "Editar"_t,     KP ('c', cmd, 0) },
        { "cut",          "Recortar"_t,                          "Editar"_t,     KP ('x', cmd, 0) },
        { "paste",        "Colar na agulha"_t,                   "Editar"_t,     KP ('v', cmd, 0) },
        { "selectAll",    "Selecionar tudo"_t,                   "Editar"_t,     KP ('a', cmd, 0) },
        { "duplicate",    "Duplicar"_t,                          "Editar"_t,     KP ('d', cmd, 0) },
        { "split",        "Dividir na agulha"_t,                 "Editar"_t,     KP ('s') },
        { "join",         "Juntar com o próximo clipe"_t,        "Editar"_t,     KP ('j', cmd, 0) },
        { "delete",       "Apagar"_t,                            "Editar"_t,     KP (KP::deleteKey) },
        { "bounce",       "Renderizar em áudio"_t,               "Editar"_t,     KP ('b', cmd, 0) },

        { "new",          "Novo projeto"_t,                      "Arquivo"_t,    KP ('n', cmd, 0) },
        { "open",         "Abrir"_t,                             "Arquivo"_t,    KP ('o', cmd, 0) },
        { "save",         "Salvar"_t,                            "Arquivo"_t,    KP ('s', cmd, 0) },
        { "saveAs",       "Salvar como"_t,                       "Arquivo"_t,    KP ('s', cmd | shift, 0) },
        { "export",       "Exportar"_t,                          "Arquivo"_t,    KP ('e', cmd, 0) },

        { "addTrack",     "Nova faixa"_t,                        "Exibir"_t,     KP ('t', cmd, 0) },
        { "browser",      "Mostrar/esconder o navegador"_t,      "Exibir"_t,     KP ('b') },
        { "zoomFit",      "Zoom para caber"_t,                   "Exibir"_t,     KP ('z') },
        { "session",      "Arranjo / Session View"_t,            "Exibir"_t,     KP (KP::tabKey) },
        { "tabPiano",     "Aba Piano roll"_t,                    "Exibir"_t,     KP ('1') },
        { "tabSteps",     "Aba Step sequencer"_t,                "Exibir"_t,     KP ('2') },
        { "tabAudio",     "Aba Áudio"_t,                         "Exibir"_t,     KP ('3') },
        { "tabMixer",     "Aba Mixer"_t,                         "Exibir"_t,     KP ('4') },
        { "tabDevices",   "Aba Instrumento e efeitos"_t,         "Exibir"_t,     KP ('5') },
        { "tabPitch",     "Aba Afinação"_t,                       "Exibir"_t,     KP ('6') },
        { "tabMaster",    "Aba Master"_t,                         "Exibir"_t,     KP ('7') },
        { "tabScore",     "Aba Partitura"_t,                      "Exibir"_t,     KP ('8') },
        { "manual",       "Manual"_t,                            "Ajuda"_t,      KP (KP::F1Key) },
        { "assistant",    "Assistente de produção"_t,             "Ajuda"_t,      KP ('a', cmd | shift, 0) },
    };
    return commands;
}

const Shortcuts::Command* Shortcuts::findCommand (const juce::String& id)
{
    for (auto& c : getCommands())
        if (c.id == id) return &c;
    return nullptr;
}

juce::File Shortcuts::getDefaultFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Imp").getChildFile ("atalhos.xml");
}

Shortcuts::Shortcuts (juce::File f) : file (std::move (f))
{
    load();
}

bool Shortcuts::sameKey (const KP& a, const KP& b)
{
    if (! a.isValid() || ! b.isValid()) return false;
    auto norm = [] (int code) { return (code >= 'a' && code <= 'z') ? code - 'a' + 'A' : code; };
    const auto relevant = juce::ModifierKeys::allKeyboardModifiers;
    return norm (a.getKeyCode()) == norm (b.getKeyCode())
        && (a.getModifiers().getRawFlags() & relevant) == (b.getModifiers().getRawFlags() & relevant);
}

KP Shortcuts::getKey (const juce::String& id) const
{
    if (auto it = keys.find (id); it != keys.end())
        return it->second;
    if (auto c = findCommand (id))
        return c->defaultKey;
    return {};
}

bool Shortcuts::isDefault (const juce::String& id) const   { return keys.find (id) == keys.end(); }

juce::String Shortcuts::findConflict (const KP& key, const juce::String& exceptId) const
{
    for (auto& c : getCommands())
        if (c.id != exceptId && sameKey (getKey (c.id), key))
            return c.id;
    return {};
}

juce::String Shortcuts::setKey (const juce::String& id, const KP& key)
{
    if (findCommand (id) == nullptr) return {};
    auto other = findConflict (key, id);
    if (other.isNotEmpty())
        keys[other] = KP();
    keys[id] = key;
    if (auto c = findCommand (id); c != nullptr && sameKey (c->defaultKey, key))
        keys.erase (id);
    save();
    if (onChange) onChange();
    return other;
}

void Shortcuts::clearKey (const juce::String& id)
{
    keys[id] = KP();
    save();
    if (onChange) onChange();
}

void Shortcuts::resetToDefaults()
{
    keys.clear();
    save();
    if (onChange) onChange();
}

juce::String Shortcuts::getCommandFor (const KP& key) const
{
    return findConflict (key);
}

juce::String Shortcuts::describe (const KP& key)
{
    if (! key.isValid()) return {};
    const bool mac = (juce::SystemStats::getOperatingSystemType() & juce::SystemStats::MacOSX) != 0;
    const auto m = key.getModifiers();
    juce::String s;
    if (mac)
    {
        if (m.isCtrlDown())    s << juce::String::fromUTF8 ("\xe2\x8c\x83");
        if (m.isAltDown())     s << juce::String::fromUTF8 ("\xe2\x8c\xa5");
        if (m.isShiftDown())   s << juce::String::fromUTF8 ("\xe2\x87\xa7");
        if (m.isCommandDown()) s << juce::String::fromUTF8 ("\xe2\x8c\x98");
    }
    else
    {
        if (m.isCtrlDown())  s << "Ctrl+";
        if (m.isAltDown())   s << "Alt+";
        if (m.isShiftDown()) s << "Shift+";
    }

    const int code = key.getKeyCode();
    juce::String name;
    if (code == KP::spaceKey)          name = "Espaço"_t;
    else if (code == KP::homeKey)      name = "Home";
    else if (code == KP::endKey)       name = "End";
    else if (code == KP::pageUpKey)    name = "PgUp";
    else if (code == KP::pageDownKey)  name = "PgDn";
    else if (code == KP::deleteKey)    name = "Delete";
    else if (code == KP::backspaceKey) name = "Backspace";
    else if (code == KP::tabKey)       name = "Tab";
    else if (code == KP::returnKey)    name = "Enter";
    else if (code == KP::escapeKey)    name = "Esc";
    else if (code == KP::leftKey)      name = juce::String::fromUTF8 ("\xe2\x86\x90");
    else if (code == KP::rightKey)     name = juce::String::fromUTF8 ("\xe2\x86\x92");
    else if (code == KP::upKey)        name = juce::String::fromUTF8 ("\xe2\x86\x91");
    else if (code == KP::downKey)      name = juce::String::fromUTF8 ("\xe2\x86\x93");
    else if (code >= KP::F1Key && code <= KP::F12Key) name = "F" + juce::String (code - KP::F1Key + 1);
    else if (code > 32 && code < 127)  name = juce::String::charToString ((juce::juce_wchar) code).toUpperCase();
    else                               name = key.getTextDescription();
    return s + name;
}

bool Shortcuts::save() const
{
    if (file == juce::File()) return false;
    juce::XmlElement xml ("ATALHOS");
    for (auto& [id, key] : keys)
    {
        auto e = xml.createNewChildElement ("ATALHO");
        e->setAttribute ("comando", id);
        e->setAttribute ("tecla", key.isValid() ? key.getTextDescription() : juce::String());
    }
    file.getParentDirectory().createDirectory();
    return xml.writeTo (file);
}

void Shortcuts::load()
{
    keys.clear();
    if (! file.existsAsFile()) return;
    if (auto xml = juce::XmlDocument::parse (file))
        for (auto e : xml->getChildWithTagNameIterator ("ATALHO"))
        {
            const auto id = e->getStringAttribute ("comando");
            if (findCommand (id) == nullptr) continue;
            const auto text = e->getStringAttribute ("tecla");
            keys[id] = text.isEmpty() ? KP() : KP::createFromDescription (text);
        }
}
}
