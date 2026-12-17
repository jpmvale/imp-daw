#include "Language.h"
#include <mutex>
#include <string>
#include <unordered_map>

namespace imp::Language
{
namespace
{
    struct State
    {
        std::mutex lock;
        juce::String current { "pt" };
        std::unordered_map<std::string, juce::String> table;   // Portuguese UTF-8 -> current
        std::unordered_map<const char*, juce::String> literals;   // cache by literal address
        juce::File settings;
    };

    State& state()   { static State s; return s; }

    bool isLanguageCode (const juce::String& s)
    {
        return s.length() >= 2 && s.length() <= 5 && s.containsOnly ("abcdefghijklmnopqrstuvwxyz_ABCDEFGHIJKLMNOPQRSTUVWXYZ");
    }

    juce::File userFolder()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("Imp").getChildFile ("idiomas");
    }

    /** The table's text: the user's file wins over the built-in one. */
    juce::String loadTableText (const juce::String& code)
    {
        auto file = userFolder().getChildFile (code + ".txt");
        if (file.existsAsFile())
            return file.loadFileAsString();
        for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
            if (juce::String (BinaryData::originalFilenames[i]) == code + ".txt")
            {
                int size = 0;
                if (auto* data = BinaryData::getNamedResource (BinaryData::namedResourceList[i], size))
                    return juce::String::fromUTF8 (data, size);
            }
        return {};
    }

    /** "contexto@@Texto" -> "Texto" */
    juce::String withoutContext (const juce::String& key)
    {
        const int at = key.indexOf ("@@");
        return at < 0 ? key : key.substring (at + 2);
    }

    juce::File settingsFile()
    {
        auto& s = state();
        if (s.settings != juce::File())
            return s.settings;
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("Imp").getChildFile ("idioma.xml");
    }
}

juce::StringPairArray getTable (const juce::String& code)
{
    auto text = loadTableText (code);
    if (text.isEmpty())
        return {};
    juce::LocalisedStrings strings (text, false);
    return strings.getMappings();
}

void setCurrent (const juce::String& code)
{
    auto& s = state();
    const bool source = code.isEmpty() || code == "pt";
    std::unordered_map<std::string, juce::String> table;
    if (! source)
    {
        auto pairs = getTable (code);
        for (int i = 0; i < pairs.size(); ++i)
            table[pairs.getAllKeys()[i].toStdString()] = pairs.getAllValues()[i];
    }

    const std::scoped_lock sl (s.lock);
    s.current = source || table.empty() ? juce::String ("pt") : code;
    s.table = std::move (table);
    s.literals.clear();
}

juce::String getCurrent()
{
    auto& s = state();
    const std::scoped_lock sl (s.lock);
    return s.current;
}

bool isSource()   { return getCurrent() == "pt"; }

juce::String getPreferred()
{
    if (auto xml = juce::parseXML (settingsFile()))
        if (auto code = xml->getStringAttribute ("language"); isLanguageCode (code))
            return code;
    // First run: the system's language if there is a table for it, else English
    const auto system = juce::SystemStats::getUserLanguage().toLowerCase().substring (0, 2);
    if (system == "pt")
        return "pt";
    return getAvailable().contains (system) ? system : juce::String ("en");
}

void setPreferred (const juce::String& code)
{
    juce::XmlElement xml ("IDIOMA");
    xml.setAttribute ("language", code);
    settingsFile().getParentDirectory().createDirectory();
    xml.writeTo (settingsFile());
}

void setSettingsFile (const juce::File& f)   { state().settings = f; }

void initialise()
{
    auto code = juce::SystemStats::getEnvironmentVariable ("IMP_LANGUAGE", {});
    if (! isLanguageCode (code))
        code = getPreferred();
    setCurrent (code);
}

juce::StringArray getAvailable()
{
    juce::StringArray codes { "pt" };
    for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
    {
        const juce::String name (BinaryData::originalFilenames[i]);
        if (name.endsWith (".txt") && isLanguageCode (name.dropLastCharacters (4)))
            codes.addIfNotAlreadyThere (name.dropLastCharacters (4));
    }
    for (auto& f : userFolder().findChildFiles (juce::File::findFiles, false, "*.txt"))
        if (isLanguageCode (f.getFileNameWithoutExtension()))
            codes.addIfNotAlreadyThere (f.getFileNameWithoutExtension());
    return codes;
}

juce::String getDisplayName (const juce::String& code)
{
    if (code == "pt")
        return juce::String::fromUTF8 ("Português");
    // "language: English" at the top of its table
    for (auto line : juce::StringArray::fromLines (loadTableText (code).substring (0, 2000)))
        if (line.trim().startsWithIgnoreCase ("language:"))
            return line.fromFirstOccurrenceOf (":", false, false).trim();
    return code;
}

juce::String translate (const juce::String& portuguese)
{
    auto& s = state();
    const std::scoped_lock sl (s.lock);
    auto it = s.table.find (portuguese.toStdString());
    return it != s.table.end() ? it->second : withoutContext (portuguese);
}

juce::StringArray translateAll (const juce::StringArray& portuguese)
{
    juce::StringArray out;
    for (auto& text : portuguese)
        out.add (Language::translate (text));
    return out;
}

juce::String translateLiteral (const char* utf8, size_t numBytes)
{
    auto& s = state();
    const std::scoped_lock sl (s.lock);
    if (auto it = s.literals.find (utf8); it != s.literals.end())
        return it->second;
    auto found = s.table.find (std::string (utf8, numBytes));
    auto text = found != s.table.end() ? found->second : withoutContext (juce::String::fromUTF8 (utf8, (int) numBytes));
    s.literals.emplace (utf8, text);
    return text;
}
}
