#pragma once
#include <JuceHeader.h>

/** Updates from inside the app: asks GitHub for the latest release of the Imp, downloads the
    file for this system, checks it and puts the new Imp where the running one is (the old one
    stays beside it until the next start), then starts the new one.

    What gets replaced: the Imp.app bundle on macOS, Imp.exe on Windows, the Imp binary on Linux
    (~/.local/bin/Imp when installed with instalar.sh). */
namespace imp::Updater
{
    /** Where the releases are (owner/name on GitHub). */
    juce::String repository();
    /** GitHub's API for the latest release. IMP_UPDATE_URL replaces it (tests: a file:// JSON). */
    juce::URL latestReleaseUrl();
    void setLatestReleaseUrl (const juce::URL&);   // tests (empty = GitHub again)
    /** The page with every download, for when the update can't be done from here. */
    juce::URL releasesPage();

    /** <0, 0 or >0. Numbers compare as numbers ("0.10" > "0.9"), a leading "v" is ignored and a
        suffix ("0.3.0-beta") comes before the version without it. */
    int compareVersions (const juce::String& a, const juce::String& b);

    struct Asset
    {
        juce::String name;
        juce::URL url;
        juce::int64 size = 0;
        juce::String sha256;   // lowercase hex, empty when GitHub doesn't say
    };

    struct Release
    {
        juce::String version;   // "0.3.0" (the tag without the v)
        juce::String title, notes;
        juce::URL page;
        bool prerelease = false;
        std::vector<Asset> assets;
    };

    /** A release from GitHub's JSON (releases/latest). False if the text isn't one. */
    bool parseRelease (const juce::String& json, Release& out);

    enum class Platform { macOS, windowsOS, linuxOS };
    Platform currentPlatform();
    /** The file of each system in a release, as the CI names them. */
    juce::String assetName (Platform);
    const Asset* findAsset (const Release&, Platform = currentPlatform());

    /** Asks for the latest release (blocking: call it from a thread). */
    juce::Result fetchLatest (Release& out, const juce::String& currentVersion);

    /** Downloads an asset to `dest`, checking its size and SHA-256 when GitHub gives them.
        `progress` gets 0..1 and returns false to stop. */
    using Progress = std::function<bool (float)>;
    juce::Result download (const Asset&, const juce::File& dest, const Progress& progress = {});

    /** The running Imp, as it gets replaced: the .app on macOS, the executable elsewhere. */
    juce::File installedApp();

    /** Unpacks `archive` and puts the new Imp at `app`. The old one is renamed beside it (and
        put back if anything fails); cleanUp removes it at the next start. */
    juce::Result install (const juce::File& archive, const juce::File& app, Platform = currentPlatform());

    /** The old Imp that install() keeps beside `app`. */
    juce::File backupOf (const juce::File& app, Platform = currentPlatform());

    /** Starts the Imp at `app` (it waits for this process to end before it opens), with the
        project to open, if any. Quit right after. */
    bool relaunch (const juce::File& app, const juce::File& project = {});

    /** The command line of an Imp started by relaunch(). */
    bool isRelaunch (const juce::String& commandLine);
    /** Waits (up to 20 s) for the Imp that started this one to close. */
    void waitForPreviousInstance (const juce::String& commandLine);
    /** The command line without what relaunch() added (the project to open). */
    juce::String withoutRelaunchFlag (const juce::String& commandLine);

    /** At start-up: removes what the last update left (the old app and the download). */
    void cleanUp (const juce::File& app = installedApp());

    /** The choices kept in <appdata>/Imp/atualizacoes.xml. */
    struct Settings
    {
        bool checkOnStart = true;
        juce::String skipped;      // "Pular esta versão"
        juce::String lastOffered;  // shown once a day at most
        juce::Time lastOfferedAt;
    };
    Settings loadSettings();
    void saveSettings (const Settings&);
    void setSettingsFile (const juce::File&);   // tests

    /** True if `release` should be offered at start-up (newer, not skipped, not offered today). */
    bool shouldOfferAtStart (const Release&, const juce::String& currentVersion, const Settings&, juce::Time now = juce::Time::getCurrentTime());
}
