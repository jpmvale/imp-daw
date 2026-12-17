#pragma once
#include <JuceHeader.h>

namespace imp::Language
{
    /** The Imp's texts are written in Portuguese ("pt"); other languages come from
        translation tables: resources/lang/<code>.txt (built in) or <app data>/Imp/idiomas/
        <code>.txt (added by the user). A table is in JUCE's LocalisedStrings format:
            language: English
            "Gravar" = "Record"
        Texts without an entry stay in Portuguese.
        A word that needs a different translation in one place carries a context before "@@":
        "arpejador@@Velocidade"_t shows "Velocidade" in Portuguese and looks up the whole key. */

    /** Picks the language for this run: IMP_LANGUAGE, then the saved choice, then the
        system's language. Call once at startup, before any window is made. */
    void initialise();

    /** The language in use now ("pt", "en", ...). */
    juce::String getCurrent();
    bool isSource();   // Portuguese: no table

    /** The saved choice; it takes effect the next time the Imp opens. */
    juce::String getPreferred();
    void setPreferred (const juce::String& code);
    void setSettingsFile (const juce::File&);   // tests

    /** Codes with a table, plus "pt". */
    juce::StringArray getAvailable();
    /** Its name in its own language ("English", "Português"). */
    juce::String getDisplayName (const juce::String& code);

    /** Switches now (tests; the app only switches at startup). */
    void setCurrent (const juce::String& code);

    /** The text in the current language (names kept in Portuguese in the data, such as presets). */
    juce::String translate (const juce::String& portuguese);
    juce::StringArray translateAll (const juce::StringArray& portuguese);
    juce::String translateLiteral (const char* utf8, size_t numBytes);

    /** The whole table of a language (tests, translators). */
    juce::StringPairArray getTable (const juce::String& code);
}

/** UI text, written in Portuguese and shown in the current language: "Gravar"_t */
inline juce::String operator""_t (const char* text, size_t length)
{
    return imp::Language::translateLiteral (text, length);
}
