// Distributed under the terms in LICENSE, including the OpenSSL exception.

#pragma once

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <cassert>
#include <mutex>

namespace inputleap {

// The watchdog thread owns the child. The IPC thread can query its status
// while the watchdog is waiting for it to exit.
class MSWindowsWatchdogChild {
public:
    ~MSWindowsWatchdogChild()
    {
        if (process_) {
            CloseHandle(process_);
        }
    }

    void adopt(const PROCESS_INFORMATION& info)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        assert(!process_);
        CloseHandle(info.hThread);
        process_ = info.hProcess;
        pid_ = info.dwProcessId;
    }

    bool active() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return process_ && WaitForSingleObject(process_, 0) == WAIT_TIMEOUT;
    }

    DWORD pid() const { return pid_; }
    HANDLE handle() const { return process_; }

    // Never relinquish ownership on a timeout or a failed wait. Starting a
    // replacement then could leave two instances using the same input hooks.
    bool waitForExit(DWORD timeout)
    {
        if (!process_) {
            return true;
        }
        if (WaitForSingleObject(process_, timeout) != WAIT_OBJECT_0) {
            return false;
        }
        std::lock_guard<std::mutex> lock(mutex_);
        CloseHandle(process_);
        process_ = nullptr;
        pid_ = 0;
        return true;
    }

private:
    mutable std::mutex mutex_;
    HANDLE process_ = nullptr;
    DWORD pid_ = 0;
};

} // namespace inputleap
