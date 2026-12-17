#pragma once
#include <JuceHeader.h>

namespace imp
{
    /** The user manual shown inside the app (Ajuda > Manual). It is written in Markdown,
        one file per language (resources/manual/manual-<code>.md, or manual-<code>.md in the
        user's languages folder), and split into chapters at each "# " heading. */
    namespace Manual
    {
        struct Block
        {
            enum class Type { heading, paragraph, bullet, numbered, tableHeader, tableRow };
            Type type = Type::paragraph;
            juce::String text;          ///< with **bold** and `code` marks
            juce::StringArray cells;    ///< table rows
            int number = 0;             ///< numbered items
        };

        struct Chapter
        {
            juce::String title;
            std::vector<Block> blocks;
        };

        /** Splits Markdown into chapters (headings "# "), sub-headings ("## "), paragraphs, lists and tables. */
        std::vector<Chapter> parse (const juce::String& markdown);

        /** The manual's text in a language: the user's file, the built-in one, or English
            (Portuguese for "pt"). */
        juce::String getText (const juce::String& languageCode);

        /** The manual in the interface's current language (parsed once per language). */
        const std::vector<Chapter>& get();

        /** Text without the marks: "**Play**" -> "Play". */
        juce::String plain (const juce::String& marked);

        struct Hit
        {
            int chapter = -1, block = -1, score = 0;
        };

        /** The chapters with every word of the query (accents and case ignored), best first,
            each with the first block that has the most of them. */
        std::vector<Hit> search (const std::vector<Chapter>&, const juce::String& query);
    }
}
