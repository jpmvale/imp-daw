#include "SandboxOS.h"
#include <cstdlib>
#include <string>

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #include <csignal>
#else
 #include <cerrno>
 #include <csignal>
 #include <fcntl.h>
 #include <semaphore.h>
 #include <sys/stat.h>
 #include <sys/types.h>
 #include <sys/wait.h>
 #include <unistd.h>
#endif

namespace imp::sandbox
{
#if defined (_WIN32)
    static std::wstring windowsName (const char* name)
    {
        std::wstring s = L"Local\\ImpSandbox-";
        for (auto* c = name; *c != 0; ++c)
            if (*c != '/')
                s += (wchar_t) *c;
        return s;
    }

    Signal::~Signal()                       { close(); }

    bool Signal::create (const char* name)
    {
        close();
        auto h = CreateSemaphoreW (nullptr, 0, 0x7fffffff, windowsName (name).c_str());
        if (h != nullptr && GetLastError() == ERROR_ALREADY_EXISTS)
        {
            CloseHandle (h);
            return false;
        }
        handle = h;
        return handle != nullptr;
    }

    bool Signal::open (const char* name)
    {
        close();
        handle = OpenSemaphoreW (SEMAPHORE_MODIFY_STATE | SYNCHRONIZE, FALSE, windowsName (name).c_str());
        return handle != nullptr;
    }

    void Signal::close()
    {
        if (handle != nullptr)
            CloseHandle ((HANDLE) handle);
        handle = nullptr;
    }

    void Signal::post() noexcept            { if (handle != nullptr) ReleaseSemaphore ((HANDLE) handle, 1, nullptr); }
    void Signal::wait() noexcept            { if (handle != nullptr) WaitForSingleObject ((HANDLE) handle, INFINITE); }
    void Signal::unlink (const char*)       {}

    int currentProcessId()                  { return (int) GetCurrentProcessId(); }

    void killProcess (int pid)
    {
        if (auto h = OpenProcess (PROCESS_TERMINATE | SYNCHRONIZE, FALSE, (DWORD) pid))
        {
            TerminateProcess (h, 9);
            WaitForSingleObject (h, 2000);
            CloseHandle (h);
        }
    }

    bool isProcessRunning (int pid)
    {
        auto h = OpenProcess (SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD) pid);
        if (h == nullptr)
            return false;
        const bool running = WaitForSingleObject (h, 0) == WAIT_TIMEOUT;
        CloseHandle (h);
        return running;
    }

    void exitNow (int code)                 { TerminateProcess (GetCurrentProcess(), (UINT) code); std::_Exit (code); }

    static std::wstring wide (const std::string& utf8)
    {
        if (utf8.empty()) return {};
        const int n = MultiByteToWideChar (CP_UTF8, 0, utf8.data(), (int) utf8.size(), nullptr, 0);
        std::wstring w ((size_t) n, L'\0');
        MultiByteToWideChar (CP_UTF8, 0, utf8.data(), (int) utf8.size(), w.data(), n);
        return w;
    }

    bool launchDetached (const std::vector<std::string>& args)
    {
        if (args.empty()) return false;
        std::wstring commandLine;
        for (auto& a : args)
        {
            if (! commandLine.empty()) commandLine += L' ';
            commandLine += L'"' + wide (a) + L'"';
        }
        STARTUPINFOW si {};
        si.cb = sizeof (si);
        PROCESS_INFORMATION pi {};
        if (! CreateProcessW (nullptr, commandLine.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi))
            return false;
        CloseHandle (pi.hThread);
        CloseHandle (pi.hProcess);
        return true;
    }

    static void (*fatalCallback)() = nullptr;

    static LONG WINAPI fatalException (EXCEPTION_POINTERS* ep)
    {
        // Heap corruption never reaches the unhandled-exception filter; first-chance access
        // violations do (when nothing handles them), so only this one is taken here
        static volatile LONG seen = 0;
        if (ep->ExceptionRecord->ExceptionCode == 0xC0000374 && InterlockedExchange (&seen, 1) == 0 && fatalCallback != nullptr)
            fatalCallback();
        return EXCEPTION_CONTINUE_SEARCH;
    }

    void installFatalHandlers (void (*onCrash)())
    {
        fatalCallback = onCrash;
        AddVectoredExceptionHandler (1, fatalException);
        std::signal (SIGABRT, [] (int) { if (fatalCallback != nullptr) fatalCallback(); std::_Exit (3); });
    }

#else
    static std::string posixName (const char* name)
    {
        std::string s = "/";
        for (auto* c = name; *c != 0; ++c)
            if (*c != '/')
                s += *c;
        return s;
    }

    Signal::~Signal()                       { close(); }

    bool Signal::create (const char* name)
    {
        close();
        auto s = sem_open (posixName (name).c_str(), O_CREAT | O_EXCL, 0600, 0);
        if (s == SEM_FAILED)
            return false;
        handle = s;
        return true;
    }

    bool Signal::open (const char* name)
    {
        close();
        auto s = sem_open (posixName (name).c_str(), 0);
        if (s == SEM_FAILED)
            return false;
        handle = s;
        return true;
    }

    void Signal::close()
    {
        if (handle != nullptr)
            sem_close ((sem_t*) handle);
        handle = nullptr;
    }

    void Signal::post() noexcept            { if (handle != nullptr) sem_post ((sem_t*) handle); }

    void Signal::wait() noexcept
    {
        if (handle != nullptr)
            while (sem_wait ((sem_t*) handle) != 0 && errno == EINTR)
                {}
    }

    void Signal::unlink (const char* name)  { sem_unlink (posixName (name).c_str()); }

    int currentProcessId()                  { return (int) getpid(); }

    void killProcess (int pid)
    {
        if (pid <= 0)
            return;
        ::kill ((pid_t) pid, SIGKILL);
        // Reap it if it is our child (JUCE's own child-process bookkeeping may get there first)
        for (int i = 0; i < 200; ++i)
        {
            const auto r = waitpid ((pid_t) pid, nullptr, WNOHANG);
            if (r == (pid_t) pid || (r < 0 && errno == ECHILD))
                break;
            usleep (5000);
        }
    }

    bool isProcessRunning (int pid)
    {
        if (pid <= 0)
            return false;
        const auto r = waitpid ((pid_t) pid, nullptr, WNOHANG);
        if (r == (pid_t) pid)
            return false;                           // just ended: reaped
        if (r < 0 && errno == ECHILD)
            return ::kill ((pid_t) pid, 0) == 0;    // not our child (or already reaped)
        return true;
    }

    void exitNow (int code)                 { std::_Exit (code); }

    bool launchDetached (const std::vector<std::string>& args)
    {
        if (args.empty()) return false;
        std::vector<char*> argv;
        for (auto& a : args)
            argv.push_back (const_cast<char*> (a.c_str()));
        argv.push_back (nullptr);
        const long maxFd = sysconf (_SC_OPEN_MAX);
        const pid_t pid = fork();
        if (pid < 0)
            return false;
        if (pid == 0)
        {
            // A grandchild, so it isn't our child (nothing to reap) and runs on after we quit
            setsid();
            if (fork() != 0)
                _exit (0);
            for (long fd = 3; fd < (maxFd > 0 && maxFd < 65536 ? maxFd : 4096); ++fd)
                close ((int) fd);
            const int null = open ("/dev/null", O_RDWR);
            if (null >= 0) { dup2 (null, 0); dup2 (null, 1); dup2 (null, 2); }
            execvp (argv[0], argv.data());
            _exit (127);
        }
        int status = 0;
        waitpid (pid, &status, 0);
        return WIFEXITED (status) && WEXITSTATUS (status) == 0;
    }

    void installFatalHandlers (void (*)()) {}
#endif
}
