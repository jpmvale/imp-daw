#pragma once
#include <JuceHeader.h>

/** Crash reports, kept on the computer. When the Imp crashes, a text file with the version, the
    system and where in the code it happened is written to <appdata>/Imp/Travamentos. At the next
    start the Imp shows it and where it is; nothing is sent anywhere: the person sends the file
    themselves, wherever they like, if they want to. */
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

    /** Reports not shown yet, oldest first. */
    juce::Array<juce::File> pending();
    /** Shown to the person: moved to the "vistos" folder (the last 10 are kept there, in case
        they want to send one later). Returns where it is now, or {} if it couldn't be kept. */
    juce::File markSeen (const juce::File&);

    /** "Não mostrar de novo": nothing shown after a crash (the reports are still written). */
    bool shouldShow();
    void setShouldShow (bool);
}
