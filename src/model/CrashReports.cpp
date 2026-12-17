#include "CrashReports.h"
#include "SandboxOS.h"
#include "Updater.h"
#include "model/Language.h"

namespace imp::CrashReports
{
namespace
{
    juce::File& folderOverride()
    {
        static juce::File f;
        return f;
    }

    juce::File settingsFile()   { return getFolder().getChildFile ("perguntar.txt"); }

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

void markAnswered (const juce::File& f)
{
    // Kept for a while (the person may want to send it later), the last 10
    auto answered = getFolder().getChildFile ("respondidos");
    answered.createDirectory();
    if (! f.moveFileTo (answered.getChildFile (f.getFileName()).getNonexistentSibling()))
        f.deleteFile();
    auto old = answered.findChildFiles (juce::File::findFiles, false, "travamento-*.txt");
    std::sort (old.begin(), old.end(), [] (const juce::File& a, const juce::File& b) { return a.getFileName() > b.getFileName(); });
    for (int i = 10; i < old.size(); ++i)
        old.getReference (i).deleteFile();
}

juce::URL issueUrl (const juce::String& report, bool& cut)
{
    const auto version = report.upToFirstOccurrenceOf ("\n", false, false).fromFirstOccurrenceOf ("Imp ", false, false);
    const auto os = report.fromFirstOccurrenceOf ("OS: ", false, false).upToFirstOccurrenceOf ("\n", false, false);
    const auto title = "Travamento: Imp " + version + " (" + os + ")";
    const auto base = juce::URL ("https://github.com/" + Updater::repository() + "/issues/new");
    auto make = [&] (const juce::String& text, bool wasCut)
    {
        juce::String body;
        body << "O que eu estava fazendo quando o Imp fechou:"_t << "\n\n\n"
             << "```\n" << text.trim() << "\n```\n";
        if (wasCut)
            body << "\n" << "(O relatório era longo demais para o link: o texto inteiro foi copiado, cole aqui embaixo.)"_t << "\n";
        return base.withParameter ("title", title).withParameter ("body", body);
    };
    cut = false;
    auto url = make (report, false);
    // Browsers and GitHub take links of about 8000 characters: the top of the stack matters most
    auto lines = juce::StringArray::fromLines (report);
    while (url.toString (true).length() > 7500 && lines.size() > 8)
    {
        lines.removeRange (lines.size() - std::max (1, lines.size() / 8), lines.size());
        cut = true;
        url = make (lines.joinIntoString ("\n") + "\n...", true);
    }
    return url;
}

bool shouldAsk()            { return settingsFile().loadFileAsString().trim() != "0"; }
void setShouldAsk (bool a)  { getFolder().createDirectory(); settingsFile().replaceWithText (a ? "1" : "0"); }
}
