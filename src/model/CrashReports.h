#pragma once
#include <JuceHeader.h>

/** Crash reports the user chooses to send. When the Imp crashes, a text file with the version,
    the system and where in the code it happened is written to <appdata>/Imp/Travamentos. At the
    next start the Imp shows it and asks; nothing leaves the computer unless the person sends it
    (a GitHub issue opened in the browser, already filled in, that they can read and change). */
namespace imp::CrashReports
{
    /** Where the reports live (tests use a temp folder). */
    void setFolder (const juce::File&);
    juce::File getFolder();

    /** Catches crashes of this process from now on (the main Imp, not its helper processes). */
    void install (const juce::String& version);

    /** The text of a report: version, system, time and the stack (home folder hidden). */
    juce::String makeReport (const juce::String& version, const juce::String& stack, juce::Time when = juce::Time::getCurrentTime());
    /** Writes a report now (what the crash handler does). Returns the file. */
    juce::File write (const juce::String& version, const juce::String& stack);

    /** Reports not answered yet, oldest first. */
    juce::Array<juce::File> pending();
    /** The person answered (sent or not): it won't be asked again. */
    void markAnswered (const juce::File&);

    /** The GitHub page for a new issue with the report. `cut` is set when the report was too
        long for a link and only its start went in (the whole text goes to the clipboard). */
    juce::URL issueUrl (const juce::String& report, bool& cut);

    /** "Não perguntar de novo": no question after a crash (the reports are still written). */
    bool shouldAsk();
    void setShouldAsk (bool);
}
