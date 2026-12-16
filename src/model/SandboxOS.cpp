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
#endif
}
