#include "model/Shortcuts.h"

namespace imp
{
using KP = juce::KeyPress;
static const auto cmd = juce::ModifierKeys::commandModifier, shift = juce::ModifierKeys::shiftModifier;

const std::vector<Shortcuts::Command>& Shortcuts::getCommands()
{
    auto u = [] (const char* s) { return juce::String::fromUTF8 (s); };
    static const std::vector<Command> commands
    {
        { "play",         u ("Tocar / pausar"),                    "Transporte", KP (KP::spaceKey) },
        { "toStart",      u ("Voltar ao início"),                  "Transporte", KP (KP::homeKey) },
        { "record",       u ("Gravar"),                            "Transporte", KP ('r') },
        { "loop",         u ("Loop liga/desliga"),                 "Transporte", KP ('l') },
        { "punch",        u ("Punch in/out"),                      "Transporte", KP ('p') },
        { "metronome",    u ("Metrônomo"),                         "Transporte", KP ('m') },
        { "addMarker",    u ("Marcador de seção na agulha"),       "Transporte", KP ('k') },
        { "prevMarker",   u ("Marcador anterior"),                 "Transporte", KP (KP::pageUpKey) },
        { "nextMarker",   u ("Próximo marcador"),                  "Transporte", KP (KP::pageDownKey) },

        { "undo",         u ("Desfazer"),                          "Editar",     KP ('z', cmd, 0) },
        { "redo",         u ("Refazer"),                           "Editar",     KP ('z', cmd | shift, 0) },
        { "history",      u ("Histórico de ações"),                "Editar",     KP ('h', cmd | shift, 0) },
        { "copy",         u ("Copiar"),                            "Editar",     KP ('c', cmd, 0) },
        { "cut",          u ("Recortar"),                          "Editar",     KP ('x', cmd, 0) },
        { "paste",        u ("Colar na agulha"),                   "Editar",     KP ('v', cmd, 0) },
        { "selectAll",    u ("Selecionar tudo"),                   "Editar",     KP ('a', cmd, 0) },
        { "duplicate",    u ("Duplicar"),                          "Editar",     KP ('d', cmd, 0) },
        { "split",        u ("Dividir na agulha"),                 "Editar",     KP ('s') },
        { "join",         u ("Juntar com o próximo clipe"),        "Editar",     KP ('j', cmd, 0) },
        { "delete",       u ("Apagar"),                            "Editar",     KP (KP::deleteKey) },
        { "bounce",       u ("Renderizar em áudio"),               "Editar",     KP ('b', cmd, 0) },

        { "new",          u ("Novo projeto"),                      "Arquivo",    KP ('n', cmd, 0) },
        { "open",         u ("Abrir"),                             "Arquivo",    KP ('o', cmd, 0) },
        { "save",         u ("Salvar"),                            "Arquivo",    KP ('s', cmd, 0) },
        { "saveAs",       u ("Salvar como"),                       "Arquivo",    KP ('s', cmd | shift, 0) },
        { "export",       u ("Exportar"),                          "Arquivo",    KP ('e', cmd, 0) },

        { "addTrack",     u ("Nova faixa"),                        "Exibir",     KP ('t', cmd, 0) },
        { "browser",      u ("Mostrar/esconder o navegador"),      "Exibir",     KP ('b') },
        { "zoomFit",      u ("Zoom para caber"),                   "Exibir",     KP ('z') },
        { "session",      u ("Arranjo / Session View"),            "Exibir",     KP (KP::tabKey) },
        { "tabPiano",     u ("Aba Piano roll"),                    "Exibir",     KP ('1') },
        { "tabSteps",     u ("Aba Step sequencer"),                "Exibir",     KP ('2') },
        { "tabAudio",     u ("Aba Áudio"),                         "Exibir",     KP ('3') },
        { "tabMixer",     u ("Aba Mixer"),                         "Exibir",     KP ('4') },
        { "tabDevices",   u ("Aba Instrumento e efeitos"),         "Exibir",     KP ('5') },
        { "tabPitch",     u ("Aba Afinação"),                       "Exibir",     KP ('6') },
        { "tabMaster",    u ("Aba Master"),                         "Exibir",     KP ('7') },
        { "tabScore",     u ("Aba Partitura"),                      "Exibir",     KP ('8') },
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
    if (code == KP::spaceKey)          name = juce::String::fromUTF8 ("Espaço");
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
