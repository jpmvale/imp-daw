#include "model/Manual.h"
#include "model/Language.h"
#include "model/SampleLibrary.h"
#include "BinaryData.h"

namespace imp::Manual
{
juce::String plain (const juce::String& marked)
{
    return marked.replace ("**", {}).replace ("`", {});
}

std::vector<Chapter> parse (const juce::String& markdown)
{
    std::vector<Chapter> chapters;
    juce::StringArray paragraph;
    auto flush = [&]
    {
        if (! paragraph.isEmpty() && ! chapters.empty())
            chapters.back().blocks.push_back ({ Block::Type::paragraph, paragraph.joinIntoString (" "), {}, 0 });
        paragraph.clear();
    };

    for (auto line : juce::StringArray::fromLines (markdown))
    {
        line = line.trimEnd();
        const auto trimmed = line.trimStart();
        if (trimmed.isEmpty())
        {
            flush();
            continue;
        }
        if (line.startsWith ("# "))
        {
            flush();
            chapters.push_back ({ line.substring (2).trim(), {} });
            continue;
        }
        if (chapters.empty())   // text before the first chapter is ignored
            continue;
        auto& blocks = chapters.back().blocks;
        if (line.startsWith ("## ") || line.startsWith ("### "))
        {
            flush();
            blocks.push_back ({ Block::Type::heading, line.fromFirstOccurrenceOf (" ", false, false).trim(), {}, 0 });
        }
        else if (trimmed.startsWith ("- ") || trimmed.startsWith ("* "))
        {
            flush();
            blocks.push_back ({ Block::Type::bullet, trimmed.substring (2).trim(), {}, 0 });
        }
        else if (const auto digits = trimmed.initialSectionContainingOnly ("0123456789");
                 digits.isNotEmpty() && trimmed.substring (digits.length()).startsWith (". "))
        {
            flush();
            blocks.push_back ({ Block::Type::numbered, trimmed.substring (digits.length() + 2).trim(), {}, digits.getIntValue() });
        }
        else if (trimmed.startsWithChar ('|'))
        {
            flush();
            auto cells = juce::StringArray::fromTokens (trimmed.substring (1, trimmed.endsWithChar ('|') ? trimmed.length() - 1 : trimmed.length()), "|", {});
            cells.trim();
            if (cells.joinIntoString ({}).containsOnly ("-: "))   // the line under the header
            {
                if (! blocks.empty() && blocks.back().type == Block::Type::tableRow)
                    blocks.back().type = Block::Type::tableHeader;
                continue;
            }
            blocks.push_back ({ Block::Type::tableRow, cells.joinIntoString (" "), cells, 0 });
        }
        else
        {
            // A line right after a list item continues it
            if (paragraph.isEmpty() && ! blocks.empty() && line.startsWithChar (' ')
                && (blocks.back().type == Block::Type::bullet || blocks.back().type == Block::Type::numbered))
                blocks.back().text << " " << trimmed;
            else
                paragraph.add (trimmed);
        }
    }
    flush();
    return chapters;
}

static juce::File userFile (const juce::String& code)
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
             .getChildFile ("Imp").getChildFile ("idiomas").getChildFile ("manual-" + code + ".md");
}

static juce::String builtIn (const juce::String& code)
{
    const auto wanted = "manual-" + code + ".md";
    for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
        if (juce::String (BinaryData::originalFilenames[i]) == wanted)
        {
            int size = 0;
            if (auto* data = BinaryData::getNamedResource (BinaryData::namedResourceList[i], size))
                return juce::String::fromUTF8 (data, size);
        }
    return {};
}

juce::String getText (const juce::String& code)
{
    if (auto f = userFile (code); f.existsAsFile())
        if (auto text = f.loadFileAsString(); text.isNotEmpty())
            return text;
    if (auto text = builtIn (code); text.isNotEmpty())
        return text;
    return builtIn (code == "pt" ? "pt" : "en");
}

const std::vector<Chapter>& get()
{
    static juce::CriticalSection lock;
    static juce::String language;
    static std::vector<Chapter> chapters;
    const juce::ScopedLock sl (lock);
    if (language != Language::getCurrent() || chapters.empty())
    {
        language = Language::getCurrent();
        chapters = parse (getText (language));
    }
    return chapters;
}

std::vector<Hit> search (const std::vector<Chapter>& chapters, const juce::String& query)
{
    auto words = juce::StringArray::fromTokens (SampleLibrary::normalise (query), " ,.;:!?\"'()", {});
    words.removeEmptyStrings();
    std::vector<Hit> hits;
    if (words.isEmpty())
        return hits;

    for (int c = 0; c < (int) chapters.size(); ++c)
    {
        const auto& chapter = chapters[(size_t) c];
        const auto title = SampleLibrary::normalise (chapter.title);
        juce::String all = title;
        for (auto& b : chapter.blocks)
            all << "\n" << SampleLibrary::normalise (plain (b.text));

        bool every = true;
        for (auto& w : words)
            every = every && all.contains (w);
        if (! every)
            continue;

        Hit hit { c, -1, 0 };
        for (auto& w : words)
            hit.score += (title.contains (w) ? 10 : 0) + juce::jmin (5, all.length() > 0 ? (all.length() - all.replace (w, {}).length()) / w.length() : 0);
        int best = 0;
        for (int b = 0; b < (int) chapter.blocks.size(); ++b)
        {
            const auto text = SampleLibrary::normalise (plain (chapter.blocks[(size_t) b].text));
            int n = 0;
            for (auto& w : words)
                n += text.contains (w) ? 1 : 0;
            if (n > best)
            {
                best = n;
                hit.block = b;
            }
        }
        hits.push_back (hit);
    }
    std::stable_sort (hits.begin(), hits.end(), [] (const Hit& a, const Hit& b) { return a.score > b.score; });
    return hits;
}
}
