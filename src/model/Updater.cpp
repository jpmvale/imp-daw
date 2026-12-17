#include "Updater.h"
#include "SandboxOS.h"
#include "model/Language.h"

namespace imp::Updater
{
namespace
{
    juce::File& settingsFileOverride()
    {
        static juce::File f;
        return f;
    }

    juce::File settingsFile()
    {
        if (settingsFileOverride() != juce::File())
            return settingsFileOverride();
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
            .getChildFile ("Imp").getChildFile ("atualizacoes.xml");
    }

    const juce::String relaunchFlag = "--imp-atualizado:";

    // "0.3.0-beta.1" -> numbers {0, 3, 0} and suffix "beta.1"
    void splitVersion (juce::String v, juce::Array<int>& numbers, juce::String& suffix)
    {
        v = v.trim();
        if (v.startsWithIgnoreCase ("v"))
            v = v.substring (1);
        const int dash = v.indexOfAnyOf ("-+ ");
        suffix = dash >= 0 ? v.substring (dash + 1) : juce::String();
        if (dash >= 0)
            v = v.substring (0, dash);
        for (auto& part : juce::StringArray::fromTokens (v, ".", {}))
            numbers.add (part.getIntValue());
    }

    juce::File findInside (const juce::File& folder, const std::function<bool (const juce::File&)>& match, int depth = 3)
    {
        for (const auto& entry : juce::RangedDirectoryIterator (folder, false, "*", juce::File::findFilesAndDirectories))
        {
            auto f = entry.getFile();
            if (match (f))
                return f;
        }
        if (depth > 1)
            for (const auto& entry : juce::RangedDirectoryIterator (folder, false, "*", juce::File::findDirectories))
                if (auto f = findInside (entry.getFile(), match, depth - 1); f != juce::File())
                    return f;
        return {};
    }

    juce::Result run (const juce::StringArray& args)
    {
        juce::ChildProcess p;
        if (! p.start (args, juce::ChildProcess::wantStdErr | juce::ChildProcess::wantStdOut))
            return juce::Result::fail ("Não deu para rodar "_t + args[0]);
        auto output = p.readAllProcessOutput();   // reads until it ends
        p.waitForProcessToFinish (120000);
        if (p.getExitCode() != 0)
            return juce::Result::fail (args[0] + ": " + output.trim().substring (0, 300));
        return juce::Result::ok();
    }

    juce::Result unpack (const juce::File& archive, const juce::File& folder, Platform platform)
    {
        if (platform == Platform::windowsOS)
        {
            juce::ZipFile zip (archive);
            if (zip.getNumEntries() == 0)
                return juce::Result::fail ("O arquivo baixado não é um zip."_t);
            return zip.uncompressTo (folder);
        }
        // ditto and tar keep what the app needs (permissions, links inside the .app)
        if (platform == Platform::macOS)
            return run ({ "/usr/bin/ditto", "-x", "-k", archive.getFullPathName(), folder.getFullPathName() });
        return run ({ "tar", "-xzf", archive.getFullPathName(), "-C", folder.getFullPathName() });
    }

    juce::File stagingFolder (const juce::File& app)
    {
        return app.getParentDirectory().getChildFile (".imp-atualizacao");
    }

    juce::File downloadFolder()
    {
        return juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Imp-atualizacao");
    }
}

juce::String repository()   { return "jpmvale/imp-daw"; }

static juce::URL& latestUrlOverride()
{
    static juce::URL u;
    return u;
}

void setLatestReleaseUrl (const juce::URL& u)   { latestUrlOverride() = u; }

juce::URL latestReleaseUrl()
{
    if (! latestUrlOverride().isEmpty())
        return latestUrlOverride();
    auto env = juce::SystemStats::getEnvironmentVariable ("IMP_UPDATE_URL", {});
    if (env.isNotEmpty())
        return env.contains ("://") ? juce::URL (env) : juce::URL (juce::File::getCurrentWorkingDirectory().getChildFile (env));
    return juce::URL ("https://api.github.com/repos/" + repository() + "/releases/latest");
}

juce::URL releasesPage()    { return juce::URL ("https://github.com/" + repository() + "/releases/latest"); }

int compareVersions (const juce::String& a, const juce::String& b)
{
    juce::Array<int> na, nb;
    juce::String sa, sb;
    splitVersion (a, na, sa);
    splitVersion (b, nb, sb);
    for (int i = 0; i < std::max (na.size(), nb.size()); ++i)
    {
        const int x = na[i], y = nb[i];   // missing parts are 0
        if (x != y)
            return x < y ? -1 : 1;
    }
    if (sa.isEmpty() != sb.isEmpty())
        return sa.isEmpty() ? 1 : -1;     // 0.3.0 > 0.3.0-beta
    return sa.compareNatural (sb) < 0 ? -1 : (sa == sb ? 0 : 1);
}

bool parseRelease (const juce::String& json, Release& out)
{
    auto v = juce::JSON::parse (json);
    auto* o = v.getDynamicObject();
    if (o == nullptr || ! o->hasProperty ("tag_name") || (bool) o->getProperty ("draft"))
        return false;
    Release r;
    r.version = o->getProperty ("tag_name").toString().trim();
    if (r.version.startsWithIgnoreCase ("v"))
        r.version = r.version.substring (1);
    if (r.version.isEmpty() || ! juce::CharacterFunctions::isDigit (r.version[0]))
        return false;
    r.title = o->getProperty ("name").toString();
    r.notes = o->getProperty ("body").toString().replace ("\r\n", "\n");
    r.page = juce::URL (o->getProperty ("html_url").toString());
    r.prerelease = (bool) o->getProperty ("prerelease");
    if (auto* assets = o->getProperty ("assets").getArray())
        for (auto& a : *assets)
        {
            Asset asset;
            asset.name = a["name"].toString();
            asset.url = juce::URL (a["browser_download_url"].toString());
            asset.size = (juce::int64) a["size"];
            auto digest = a["digest"].toString();
            if (digest.startsWithIgnoreCase ("sha256:"))
                asset.sha256 = digest.substring (7).toLowerCase();
            if (asset.name.isNotEmpty())
                r.assets.push_back (asset);
        }
    out = std::move (r);
    return true;
}

Platform currentPlatform()
{
   #if JUCE_MAC
    return Platform::macOS;
   #elif JUCE_WINDOWS
    return Platform::windowsOS;
   #else
    return Platform::linuxOS;
   #endif
}

juce::String assetName (Platform p)
{
    switch (p)
    {
        case Platform::macOS:     return "Imp-macOS.zip";
        case Platform::windowsOS: return "Imp-Windows.zip";
        case Platform::linuxOS:   return "Imp-Linux.tar.gz";
    }
    return {};
}

const Asset* findAsset (const Release& r, Platform p)
{
    for (auto& a : r.assets)
        if (a.name.equalsIgnoreCase (assetName (p)))
            return &a;
    return nullptr;
}

juce::Result fetchLatest (Release& out, const juce::String& currentVersion)
{
    auto url = latestReleaseUrl();
    int status = 0;
    juce::String text;
    if (url.isLocalFile())
    {
        text = url.getLocalFile().loadFileAsString();
    }
    else
    {
        auto stream = url.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                 .withExtraHeaders ("Accept: application/vnd.github+json\r\nUser-Agent: Imp/" + currentVersion
                                                                    + "\r\nX-GitHub-Api-Version: 2022-11-28")
                                                 .withConnectionTimeoutMs (15000)
                                                 .withNumRedirectsToFollow (5)
                                                 .withStatusCode (&status));
        if (stream == nullptr)
            return juce::Result::fail ("Não deu para falar com o GitHub (sem internet?)."_t);
        text = stream->readEntireStreamAsString();
        if (status == 404)
            return juce::Result::fail ("Ainda não há nenhuma versão publicada."_t);
        if (status == 403 || status == 429)
            return juce::Result::fail ("O GitHub pediu para esperar um pouco. Tente de novo mais tarde."_t);
        if (status != 0 && status != 200)
            return juce::Result::fail ("O GitHub respondeu com erro "_t + juce::String (status) + ".");
    }
    if (! parseRelease (text, out))
        return juce::Result::fail ("A resposta do GitHub veio estranha."_t);
    return juce::Result::ok();
}

juce::Result download (const Asset& asset, const juce::File& dest, const Progress& progress)
{
    if (! dest.getParentDirectory().createDirectory())
        return juce::Result::fail ("Não deu para criar a pasta do download."_t);
    auto part = dest.getSiblingFile (dest.getFileName() + ".baixando");
    part.deleteFile();

    int status = 0;
    auto stream = asset.url.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                   .withConnectionTimeoutMs (20000)
                                                   .withNumRedirectsToFollow (8)
                                                   .withStatusCode (&status));
    if (stream == nullptr || (status != 0 && status != 200))
        return juce::Result::fail ("Não deu para baixar a versão nova (sem internet?)."_t);

    const auto total = asset.size > 0 ? asset.size : stream->getTotalLength();
    {
        std::unique_ptr<juce::FileOutputStream> out (part.createOutputStream());
        if (out == nullptr)
            return juce::Result::fail ("Não deu para gravar o download."_t);
        juce::HeapBlock<char> buffer (1 << 16);
        juce::int64 got = 0;
        for (;;)
        {
            const int n = stream->read (buffer, 1 << 16);
            if (n < 0)
                return juce::Result::fail ("A conexão caiu no meio do download."_t);
            if (n == 0)
                break;
            if (! out->write (buffer, (size_t) n))
                return juce::Result::fail ("O disco encheu durante o download."_t);
            got += n;
            if (progress && ! progress (total > 0 ? juce::jlimit (0.0f, 1.0f, (float) ((double) got / (double) total)) : 0.0f))
            {
                out.reset();
                part.deleteFile();
                return juce::Result::fail ("Cancelado."_t);
            }
        }
    }
    if (asset.size > 0 && part.getSize() != asset.size)
    {
        part.deleteFile();
        return juce::Result::fail ("O download veio incompleto."_t);
    }
    if (asset.sha256.isNotEmpty() && juce::SHA256 (part).toHexString().toLowerCase() != asset.sha256)
    {
        part.deleteFile();
        return juce::Result::fail ("O arquivo baixado não confere com o publicado (SHA-256). Nada foi trocado."_t);
    }
    dest.deleteFile();
    if (! part.moveFileTo (dest))
        return juce::Result::fail ("Não deu para gravar o download."_t);
    return juce::Result::ok();
}

juce::File installedApp()
{
   #if JUCE_MAC
    return juce::File::getSpecialLocation (juce::File::currentApplicationFile);   // the .app
   #else
    return juce::File::getSpecialLocation (juce::File::currentExecutableFile);
   #endif
}

juce::File backupOf (const juce::File& app, Platform p)
{
    if (p == Platform::macOS)
        return app.getSiblingFile ("." + app.getFileNameWithoutExtension() + "-antigo" + app.getFileExtension());
    return app.getSiblingFile (app.getFileName() + ".antigo");
}

juce::Result install (const juce::File& archive, const juce::File& app, Platform platform)
{
    if (! archive.existsAsFile())
        return juce::Result::fail ("O download sumiu."_t);
    if (! app.exists())
        return juce::Result::fail ("Não achei o Imp em "_t + app.getFullPathName());

    // Unpacked beside the app, so the swap is a rename on the same disk
    auto staging = stagingFolder (app);
    staging.deleteRecursively();
    if (! staging.createDirectory())
        return juce::Result::fail ("Sem permissão para trocar o Imp na pasta "_t + app.getParentDirectory().getFullPathName()
                                   + ". " + "Baixe pelo site e instale à mão."_t);
    struct Cleanup { juce::File f; ~Cleanup() { f.deleteRecursively(); } } cleanup { staging };

    if (auto r = unpack (archive, staging, platform); r.failed())
        return juce::Result::fail ("Não deu para abrir o arquivo baixado: "_t + r.getErrorMessage());

    juce::File fresh;
    if (platform == Platform::macOS)
        fresh = findInside (staging, [] (const juce::File& f) { return f.isDirectory() && f.hasFileExtension ("app")
                                                                       && f.getChildFile ("Contents/MacOS").isDirectory(); });
    else
        fresh = findInside (staging, [platform] (const juce::File& f)
                            {
                                return f.existsAsFile() && f.getFileName() == (platform == Platform::windowsOS ? "Imp.exe" : "Imp");
                            });
    if (fresh == juce::File())
        return juce::Result::fail ("O arquivo baixado não tem o Imp dentro."_t);
    if (platform == Platform::linuxOS)
        fresh.setExecutePermission (true);

    // The old one moves aside (a running program can be renamed on every system), the new one
    // takes its place; anything wrong puts the old one back
    auto backup = backupOf (app, platform);
    backup.deleteRecursively();
    if (backup.exists())   // an older one still in use: another name that cleanUp also finds
        backup = platform == Platform::macOS
                   ? backup.getSiblingFile (backup.getFileNameWithoutExtension() + "-" + juce::String (juce::Time::currentTimeMillis()) + backup.getFileExtension())
                   : backup.getSiblingFile (backup.getFileName() + "-" + juce::String (juce::Time::currentTimeMillis()));
    if (! app.moveFileTo (backup))
        return juce::Result::fail ("Sem permissão para trocar o Imp em "_t + app.getFullPathName()
                                   + ". " + "Baixe pelo site e instale à mão."_t);
    if (! fresh.moveFileTo (app))
    {
        app.deleteRecursively();
        backup.moveFileTo (app);
        return juce::Result::fail ("Não deu para pôr a versão nova no lugar. O Imp continua como estava."_t);
    }
    return juce::Result::ok();
}

bool relaunch (const juce::File& app, const juce::File& project)
{
    const auto flag = relaunchFlag + juce::String (sandbox::currentProcessId());
    juce::StringArray args;
    if (currentPlatform() == Platform::macOS && app.isDirectory())
        args = { "/usr/bin/open", "-n", app.getFullPathName(), "--args", flag };
    else
        args = { app.getFullPathName(), flag };
    if (project.existsAsFile())
        args.add (project.getFullPathName());
    std::vector<std::string> utf8;
    for (auto& a : args)
        utf8.push_back (a.toStdString());
    return sandbox::launchDetached (utf8);
}

bool isRelaunch (const juce::String& commandLine)
{
    return commandLine.contains (relaunchFlag);
}

void waitForPreviousInstance (const juce::String& commandLine)
{
    const int pid = commandLine.fromFirstOccurrenceOf (relaunchFlag, false, false).getIntValue();
    const auto until = juce::Time::getMillisecondCounter() + 20000;
    while (pid > 0 && sandbox::isProcessRunning (pid) && juce::Time::getMillisecondCounter() < until)
        juce::Thread::sleep (100);
}

juce::String withoutRelaunchFlag (const juce::String& commandLine)
{
    auto args = juce::StringArray::fromTokens (commandLine, true);
    for (int i = args.size(); --i >= 0;)
        if (args[i].unquoted().startsWith (relaunchFlag))
            args.remove (i);
    return args.size() == 1 ? args[0] : args.joinIntoString (" ");
}

void cleanUp (const juce::File& app)
{
    stagingFolder (app).deleteRecursively();
    downloadFolder().deleteRecursively();
    // The old app, and any older one that couldn't be removed then (still running on Windows)
    const auto backup = backupOf (app);
    const auto pattern = currentPlatform() == Platform::macOS ? backup.getFileNameWithoutExtension() + "*" : backup.getFileName() + "*";
    for (const auto& entry : juce::RangedDirectoryIterator (app.getParentDirectory(), false, pattern, juce::File::findFilesAndDirectories))
        if (entry.getFile() != app)
            entry.getFile().deleteRecursively();
}

Settings loadSettings()
{
    Settings s;
    if (auto xml = juce::parseXML (settingsFile()))
    {
        s.checkOnStart = xml->getBoolAttribute ("checkOnStart", true);
        s.skipped = xml->getStringAttribute ("skipped");
        s.lastOffered = xml->getStringAttribute ("lastOffered");
        s.lastOfferedAt = juce::Time (xml->getStringAttribute ("lastOfferedAt").getLargeIntValue());
    }
    return s;
}

void saveSettings (const Settings& s)
{
    juce::XmlElement xml ("ATUALIZACOES");
    xml.setAttribute ("checkOnStart", s.checkOnStart);
    xml.setAttribute ("skipped", s.skipped);
    xml.setAttribute ("lastOffered", s.lastOffered);
    xml.setAttribute ("lastOfferedAt", juce::String (s.lastOfferedAt.toMilliseconds()));
    settingsFile().getParentDirectory().createDirectory();
    xml.writeTo (settingsFile());
}

void setSettingsFile (const juce::File& f)   { settingsFileOverride() = f; }

bool shouldOfferAtStart (const Release& r, const juce::String& currentVersion, const Settings& s, juce::Time now)
{
    if (! s.checkOnStart || r.prerelease || compareVersions (r.version, currentVersion) <= 0)
        return false;
    if (s.skipped.isNotEmpty() && compareVersions (r.version, s.skipped) <= 0)
        return false;
    return ! (s.lastOffered == r.version && now - s.lastOfferedAt < juce::RelativeTime::hours (20));
}
}
