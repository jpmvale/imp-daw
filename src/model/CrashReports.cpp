#include "CrashReports.h"
#include "SandboxOS.h"

namespace imp::CrashReports
{
namespace
{
    juce::File& folderOverride()
    {
        static juce::File f;
        return f;
    }

    juce::File settingsFile()   { return getFolder().getChildFile ("mostrar.txt"); }

    // Ready before a crash: the handler should do as little as it can
    juce::String& installedVersion()
    {
        static juce::String v;
        return v;
    }

    std::atomic<bool> writing { false };

    void crashed()
    {
        if (writing.exchange (true))
            return;
        write (installedVersion(), juce::SystemStats::getStackBacktrace());
    }

    void crashHandler (void*)   { crashed(); }
}

void setFolder (const juce::File& f)   { folderOverride() = f; }

juce::File getFolder()
{
    if (folderOverride() != juce::File())
        return folderOverride();
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Imp").getChildFile ("Travamentos");
}

void install (const juce::String& version)
{
    installedVersion() = version;
    getFolder().createDirectory();
    juce::SystemStats::setApplicationCrashHandler (crashHandler);
    sandbox::installFatalHandlers (crashed);
}

juce::String makeReport (const juce::String& version, const juce::String& stack, juce::Time when)
{
    juce::String r;
    r << "Imp " << version << "\n"
      << "OS: " << juce::SystemStats::getOperatingSystemName() << (juce::SystemStats::isOperatingSystem64Bit() ? " (64-bit)" : "") << "\n"
      << "CPU: " << juce::SystemStats::getCpuModel().trim() << ", " << juce::SystemStats::getNumCpus() << " threads\n"
      << "Memory: " << juce::SystemStats::getMemorySizeInMegabytes() << " MB\n"
      << "Time: " << when.toISO8601 (true) << "\n"
      << "\nStack:\n" << stack.trim() << "\n";
    // The person's folder names stay on their computer
    auto home = juce::File::getSpecialLocation (juce::File::userHomeDirectory).getFullPathName();
    if (home.length() > 3)
    {
        r = r.replace (home, "~", true);
        r = r.replace (home.replaceCharacter ('\\', '/'), "~", true);
    }
    return r;
}

juce::File write (const juce::String& version, const juce::String& stack)
{
    auto folder = getFolder();
    folder.createDirectory();
    auto now = juce::Time::getCurrentTime();
    // Names sort in time order (pending() relies on it)
    auto f = folder.getChildFile ("travamento-" + now.formatted ("%Y-%m-%d-%H%M%S") + juce::String::formatted ("%03d", now.getMilliseconds()) + ".txt");
    while (f.exists())
        f = f.getSiblingFile (f.getFileNameWithoutExtension() + "z.txt");
    f.replaceWithText (makeReport (version, stack, now));
    return f;
}

juce::Array<juce::File> pending()
{
    auto files = getFolder().findChildFiles (juce::File::findFiles, false, "travamento-*.txt");
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b) { return a.getFileName() < b.getFileName(); });
    return files;
}

juce::File markSeen (const juce::File& f)
{
    // Kept for a while (the person may want to send it later), the last 10
    auto seen = getFolder().getChildFile ("vistos");
    seen.createDirectory();
    auto target = seen.getChildFile (f.getFileName());
    while (target.exists())
        target = target.getSiblingFile (target.getFileNameWithoutExtension() + "z.txt");
    if (! f.moveFileTo (target))
    {
        f.deleteFile();
        target = juce::File();
    }
    auto old = seen.findChildFiles (juce::File::findFiles, false, "travamento-*.txt");
    std::sort (old.begin(), old.end(), [] (const juce::File& a, const juce::File& b) { return a.getFileName() > b.getFileName(); });
    for (int i = 10; i < old.size(); ++i)
        old.getReference (i).deleteFile();
    return target.existsAsFile() ? target : juce::File();
}

bool shouldShow()            { return settingsFile().loadFileAsString().trim() != "0"; }
void setShouldShow (bool a)  { getFolder().createDirectory(); settingsFile().replaceWithText (a ? "1" : "0"); }
}
