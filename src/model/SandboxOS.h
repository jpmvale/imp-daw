#pragma once
#include <cstdint>
#include <string>
#include <vector>

// The few operating-system calls the plugin sandbox needs that JUCE doesn't have: a semaphore
// shared between two processes, and the process id / forced kill of a child process.
// Kept apart from JUCE so the Windows headers stay out of every other file.
namespace imp::sandbox
{
    /** A counting semaphore that another process opens by name. The audio thread of the
        parent posts it once per block; the plugin's process waits on it. */
    class Signal
    {
    public:
        Signal() = default;
        ~Signal();
        Signal (const Signal&) = delete;
        Signal& operator= (const Signal&) = delete;

        /** Creates a new one (fails if the name is taken). Names: letters and digits, short. */
        bool create (const char* name);
        /** Opens one created by the other process. */
        bool open (const char* name);
        void close();
        bool isOpen() const noexcept    { return handle != nullptr; }

        void post() noexcept;
        /** Blocks until posted. */
        void wait() noexcept;

        /** Removes the name (POSIX; a no-op on Windows, where it goes with the last handle). */
        static void unlink (const char* name);

    private:
        void* handle = nullptr;
    };

    int currentProcessId();
    /** Ends a process at once (SIGKILL / TerminateProcess). */
    void killProcess (int pid);
    /** False once the process has ended (reaps it on POSIX when it is our child). */
    bool isProcessRunning (int pid);
    /** Exits the current process at once, without running destructors or crash reports. */
    [[noreturn]] void exitNow (int code);

    /** Starts a program that outlives this one and inherits none of its open files or devices
        (the updated Imp must be able to open the audio interface this one had). UTF-8 args,
        the first is the program. */
    bool launchDetached (const std::vector<std::string>& args);

    /** Windows: also calls `onCrash` for the crashes that skip the normal crash handler (heap
        corruption, abort()). Elsewhere the crash handler sees them all: does nothing. */
    void installFatalHandlers (void (*onCrash)());
}
