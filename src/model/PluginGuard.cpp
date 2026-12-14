#include "model/PluginGuard.h"

namespace imp::PluginGuard
{
namespace
{
    juce::CriticalSection lock;
    juce::File folder;
    std::atomic<bool> safeMode { false };

    juce::File loadingFile()  { return getFolder().getChildFile ("plugin-carregando.txt"); }
    juce::File blockedFile()  { return getFolder().getChildFile ("plugins-desligados.txt"); }

    juce::Array<Entry> read (const juce::File& f)
    {
        juce::Array<Entry> out;
        juce::StringArray lines;
        lines.addLines (f.loadFileAsString());
        for (auto& l : lines)
            if (auto id = l.upToFirstOccurrenceOf ("\t", false, false).trim(); id.isNotEmpty())
                out.add ({ id, l.fromFirstOccurrenceOf ("\t", false, false).trim() });
        return out;
    }

    void write (const juce::File& f, const juce::Array<Entry>& entries)
    {
        if (entries.isEmpty()) { f.deleteFile(); return; }
        juce::String text;
        for (auto& e : entries)
            text << e.id << "\t" << e.name << "\n";
        f.getParentDirectory().createDirectory();
        f.replaceWithText (text);
    }
}

void setFolder (const juce::File& f)   { const juce::ScopedLock sl (lock); folder = f; }

juce::File getFolder()
{
    const juce::ScopedLock sl (lock);
    if (folder == juce::File())
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Imp");
    return folder;
}

bool shouldLoad (const juce::String& id, const juce::String& name)
{
    if (safeMode.load() || isBlocked (id))
        return false;

    markLoading ({ id, name });
    // Creating the plugin happens right after this; if Imp is still alive a few seconds
    // later, it loaded fine
    juce::Timer::callAfterDelay (6000, [id] { markLoaded (id); });
    return true;
}

void markLoading (const Entry& e)
{
    const juce::ScopedLock sl (lock);
    auto list = read (loadingFile());
    for (auto& x : list) if (x.id == e.id) return;
    list.add (e);
    write (loadingFile(), list);
}

void markLoaded (const juce::String& id)
{
    const juce::ScopedLock sl (lock);
    auto list = read (loadingFile());
    list.removeIf ([&] (const Entry& x) { return x.id == id; });
    write (loadingFile(), list);
}

juce::Array<Entry> takeCrashedWhileLoading()
{
    const juce::ScopedLock sl (lock);
    auto crashed = read (loadingFile());
    loadingFile().deleteFile();
    for (auto& e : crashed)
        block (e);
    return crashed;
}

juce::Array<Entry> getBlocked()        { const juce::ScopedLock sl (lock); return read (blockedFile()); }

bool isBlocked (const juce::String& id)
{
    for (auto& e : getBlocked())
        if (e.id == id) return true;
    return false;
}

void block (const Entry& e)
{
    const juce::ScopedLock sl (lock);
    auto list = read (blockedFile());
    for (auto& x : list) if (x.id == e.id) return;
    list.add (e);
    write (blockedFile(), list);
}

void unblock (const juce::String& id)
{
    const juce::ScopedLock sl (lock);
    auto list = read (blockedFile());
    list.removeIf ([&] (const Entry& x) { return x.id == id; });
    write (blockedFile(), list);
}

void setSafeMode (bool on)   { safeMode = on; }
bool isSafeMode()            { return safeMode.load(); }

juce::Array<Entry>& crashedAtStartup()
{
    static juce::Array<Entry> list;
    return list;
}
}
