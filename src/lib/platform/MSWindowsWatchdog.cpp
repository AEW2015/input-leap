/*
 * InputLeap -- mouse and keyboard sharing utility
 * Copyright (C) 2012-2016 Symless Ltd.
 * Copyright (C) 2009 Chris Schoeneman
 *
 * This package is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * found in the file LICENSE that should have accompanied this file.
 *
 * This package is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "platform/MSWindowsWatchdog.h"

#include "ipc/IpcLogOutputter.h"
#include "ipc/IpcServer.h"
#include "ipc/IpcMessage.h"
#include "ipc/Ipc.h"
#include "inputleap/App.h"
#include "inputleap/ArgsBase.h"
#include "mt/Thread.h"
#include "arch/win32/ArchDaemonWindows.h"
#include "arch/win32/XArchWindows.h"
#include "arch/Arch.h"
#include "base/log_outputters.h"
#include "base/Log.h"
#include "base/Time.h"

#include <chrono>
#include <memory>
#include <sstream>
#include <UserEnv.h>
#include <Shellapi.h>

namespace inputleap {

enum {
    kOutputBufferSize = 4096
};

typedef VOID (WINAPI *SendSas)(BOOL asUser);

std::string activeDesktopName()
{
    const std::size_t BufferLength = 1024;
    std::string name;
    HDESK desk = OpenInputDesktop(0, FALSE, GENERIC_READ);
    if (desk != nullptr) {
        TCHAR buffer[BufferLength];
        if (GetUserObjectInformation(desk, UOI_NAME, buffer, BufferLength - 1, nullptr) == TRUE)
            name = buffer;
        CloseDesktop(desk);
    }
    LOG_DEBUG("found desktop name: %.64s", name.c_str());
    return name;
}

MSWindowsWatchdog::MSWindowsWatchdog(
    bool daemonized,
    bool autoDetectCommand,
    IpcServer& ipcServer,
    IpcLogOutputter& ipcLogOutputter) :
    m_thread(nullptr),
    m_autoDetectCommand(autoDetectCommand),
    m_monitoring(true),
    m_commandChanged(false),
    m_stdOutWrite(nullptr),
    m_stdOutRead(nullptr),
    m_outputThread(nullptr),
    m_ipcServer(ipcServer),
    m_ipcLogOutputter(ipcLogOutputter),
    m_elevateProcess(false),
    m_fileLogOutputter(nullptr),
    m_daemonized(daemonized)
{
}

void
MSWindowsWatchdog::startAsync()
{
    SECURITY_ATTRIBUTES saAttr;
    saAttr.nLength = sizeof(SECURITY_ATTRIBUTES);
    saAttr.bInheritHandle = TRUE;
    saAttr.lpSecurityDescriptor = nullptr;

    if (!CreatePipe(&m_stdOutRead, &m_stdOutWrite, &saAttr, 0)) {
        throw std::runtime_error(error_code_to_string_windows(GetLastError()));
    }

    try {
        m_outputThread = new Thread([this](){ output_loop(); });
        m_thread = new Thread([this](){ main_loop(); });
    } catch (...) {
        stop();
        throw;
    }
}

void
MSWindowsWatchdog::stop()
{
    {
        std::lock_guard<std::mutex> lock(m_commandMutex);
        m_monitoring = false;
    }
    m_commandReady.notify_one();

    // The watchdog owns the child until Windows signals its process handle.
    // Neither thread may outlive this object or the IPC log outputter.
    if (m_thread) {
        m_thread->wait();
        delete m_thread;
        m_thread = nullptr;
    }

    // Keep draining the pipe until the child has finished logging its exit.
    m_readOutput = false;
    if (m_outputThread) {
        m_outputThread->wait();
        delete m_outputThread;
        m_outputThread = nullptr;
    }
    if (m_stdOutWrite) {
        CloseHandle(m_stdOutWrite);
        m_stdOutWrite = nullptr;
    }
    if (m_stdOutRead) {
        CloseHandle(m_stdOutRead);
        m_stdOutRead = nullptr;
    }
}

HANDLE
MSWindowsWatchdog::duplicateProcessToken(HANDLE process, LPSECURITY_ATTRIBUTES security)
{
    HANDLE sourceToken;

    BOOL tokenRet = OpenProcessToken(
        process,
        TOKEN_ASSIGN_PRIMARY | TOKEN_ALL_ACCESS,
        &sourceToken);

    if (!tokenRet) {
        LOG_ERR("could not open token, process handle: %d", process);
        throw std::runtime_error(error_code_to_string_windows(GetLastError()));
    }

    std::unique_ptr<void, decltype(&CloseHandle)> tokenOwner(sourceToken, CloseHandle);
    LOG_DEBUG("got token %i, duplicating", sourceToken);

    HANDLE newToken;
    BOOL duplicateRet = DuplicateTokenEx(
        sourceToken, TOKEN_ASSIGN_PRIMARY | TOKEN_ALL_ACCESS, security,
        SecurityImpersonation, TokenPrimary, &newToken);

    if (!duplicateRet) {
        LOG_ERR("could not duplicate token %i", sourceToken);
        throw std::runtime_error(error_code_to_string_windows(GetLastError()));
    }

    LOG_DEBUG("duplicated, new token: %i", newToken);
    return newToken;
}

HANDLE
MSWindowsWatchdog::getUserToken(LPSECURITY_ATTRIBUTES security, bool elevated)
{
    // always elevate if we are at the vista/7 login screen. we could also
    // elevate for the uac dialog (consent.exe) but this would be pointless,
    // since InputLeap would re-launch as non-elevated after the desk switch,
    // and so would be unusable with the new elevated process taking focus.
    if (elevated) {
        LOG_DEBUG("getting elevated token");

        HANDLE process;
        if (!m_session.isProcessInSession("winlogon.exe", &process)) {
            throw XMSWindowsWatchdogError("cannot get user token without winlogon.exe");
        }

        std::unique_ptr<void, decltype(&CloseHandle)> processOwner(process, CloseHandle);
        return duplicateProcessToken(process, security);
    } else {
        LOG_DEBUG("getting non-elevated token");
        return m_session.getUserToken(security);
    }
}

void MSWindowsWatchdog::main_loop()
{
    SendSas sendSasFunc = nullptr;
    HINSTANCE sasLib = LoadLibrary("sas.dll");
    if (sasLib) {
        LOG_DEBUG("found sas.dll");
        sendSasFunc = (SendSas)GetProcAddress(sasLib, "SendSAS");
    }

    int failures = 0;
    while (m_monitoring) {
        try {
            std::unique_lock<std::mutex> lock(m_commandMutex);
            if (failures && !m_commandChanged) {
                const int timeout = failures < 5 ? failures * 2 : 10;
                LOG_INFO("backing off, wait=%ds, failures=%d", timeout, failures);
                m_commandReady.wait_for(lock, std::chrono::seconds(timeout),
                                        [this] { return !m_monitoring || m_commandChanged; });
            }
            if (!m_monitoring) {
                break;
            }

            const bool changed = m_commandChanged;
            m_commandChanged = false;
            const auto command = getCommand();
            const bool elevate = m_elevateProcess;
            lock.unlock();

            if (changed) {
                failures = 0;
            }
            if (command.empty() || !m_child.handle() || changed || failures || m_session.hasChanged()) {
                if (!shutdownProcess()) {
                    ++failures;
                    continue;
                }
                if (!command.empty()) {
                    // Another IPC command may have arrived during shutdown.
                    lock.lock();
                    if (!m_monitoring || m_commandChanged) {
                        continue;
                    }
                    lock.unlock();
                    startProcess(command, elevate);
                }
                failures = 0;
            }

            const DWORD pid = m_child.pid();
            if (pid && m_child.waitForExit(0)) {
                ++failures;
                LOG_WARN("detected application not running, pid=%lu", pid);
            }

            if (sendSasFunc != nullptr) {

                HANDLE sendSasEvent = CreateEvent(nullptr, FALSE, FALSE, "Global\\SendSAS");
                if (sendSasEvent != nullptr) {

                    // use SendSAS event to wait for next session (timeout 1 second).
                    if (WaitForSingleObject(sendSasEvent, 1000) == WAIT_OBJECT_0) {
                        LOG_DEBUG("calling SendSAS");
                        sendSasFunc(FALSE);
                    }

                    CloseHandle(sendSasEvent);
                    continue;
                }
            }

            // if the sas event failed, wait by sleeping.
            inputleap::this_thread_sleep(1);

        }
        catch (std::exception& e) {
            LOG_ERR("failed to launch, error: %s", e.what());
            ++failures;
            continue;
        }
        catch (...) {
            LOG_ERR("failed to launch, unknown error.");
            ++failures;
            continue;
        }
    }

    if (!shutdownProcess()) {
        LOG_ERR("process %lu did not exit when service stopped", m_child.pid());
    }
    if (sasLib) {
        FreeLibrary(sasLib);
    }

    LOG_DEBUG("watchdog main thread finished");
}

bool
MSWindowsWatchdog::isProcessActive()
{
    return m_child.active();
}

void
MSWindowsWatchdog::setFileLogOutputter(FileLogOutputter* outputter)
{
    m_fileLogOutputter = outputter;
}

void
MSWindowsWatchdog::startProcess(std::string command, bool elevate)
{
    m_session.updateActiveSession();

    PROCESS_INFORMATION info{};
    if (!m_daemonized) {
        if (!doStartProcessAsSelf(command, info)) {
            throw std::runtime_error(error_code_to_string_windows(GetLastError()));
        }
    } else {
        elevate = elevate || activeDesktopName() != "Default";
        SECURITY_ATTRIBUTES sa{ sizeof(SECURITY_ATTRIBUTES), nullptr, FALSE };
        HANDLE userToken = getUserToken(&sa, elevate);
        std::unique_ptr<void, decltype(&CloseHandle)> tokenOwner(userToken, CloseHandle);

        // patch by Jack Zhou and Henry Tung
        // set UIAccess to fix Windows 8 GUI interaction
        // http://symless.com/spit/issues/details/3338/#c70
        DWORD uiAccess = 1;
        SetTokenInformation(userToken, TokenUIAccess, &uiAccess, sizeof(DWORD));

        if (!doStartProcessAsUser(command, userToken, &sa, info)) {
            throw std::runtime_error(error_code_to_string_windows(GetLastError()));
        }
    }

    m_child.adopt(info);
    if (m_child.waitForExit(1000)) {
        throw XMSWindowsWatchdogError("process immediately stopped");
    }

    LOG_DEBUG("started process, session=%i, elevated: %s, command=%s",
              m_session.getActiveSessionId(), elevate ? "yes" : "no", command.c_str());
}

BOOL MSWindowsWatchdog::doStartProcessAsSelf(std::string& command, PROCESS_INFORMATION& info)
{
    DWORD creationFlags =
        NORMAL_PRIORITY_CLASS |
        CREATE_NO_WINDOW |
        CREATE_UNICODE_ENVIRONMENT;

    STARTUPINFO si;
    ZeroMemory(&si, sizeof(STARTUPINFO));
    si.cb = sizeof(STARTUPINFO);
    si.lpDesktop = const_cast<char*>("winsta0\\Default"); // TODO: maybe this should be \winlogon if we have logonui.exe?
    si.hStdError = m_stdOutWrite;
    si.hStdOutput = m_stdOutWrite;
    si.dwFlags |= STARTF_USESTDHANDLES;

    LOG_INFO("starting new process as self");
    return CreateProcess(nullptr, &command[0], nullptr, nullptr, FALSE, creationFlags, nullptr, nullptr, &si, &info);
}

BOOL MSWindowsWatchdog::doStartProcessAsUser(std::string& command, HANDLE userToken,
                                             LPSECURITY_ATTRIBUTES sa, PROCESS_INFORMATION& info)
{
    STARTUPINFO si;
    ZeroMemory(&si, sizeof(STARTUPINFO));
    si.cb = sizeof(STARTUPINFO);
    si.lpDesktop = const_cast<char*>("winsta0\\Default"); // TODO: maybe this should be \winlogon if we have logonui.exe?
    si.hStdError = m_stdOutWrite;
    si.hStdOutput = m_stdOutWrite;
    si.dwFlags |= STARTF_USESTDHANDLES;

    LPVOID environment;
    BOOL blockRet = CreateEnvironmentBlock(&environment, userToken, FALSE);
    if (!blockRet) {
        LOG_ERR("could not create environment block");
        throw std::runtime_error(error_code_to_string_windows(GetLastError()));
    }

    DWORD creationFlags =
        NORMAL_PRIORITY_CLASS |
        CREATE_NO_WINDOW |
        CREATE_UNICODE_ENVIRONMENT;

    // re-launch in current active user session
    LOG_INFO("starting new process as privileged user");
    BOOL createRet = CreateProcessAsUser(userToken, nullptr, &command[0],
                                         sa, nullptr, TRUE, creationFlags,
                                         environment, nullptr, &si, &info);

    const DWORD error = GetLastError();
    DestroyEnvironmentBlock(environment);
    if (!createRet) {
        SetLastError(error);
    }

    return createRet;
}

void
MSWindowsWatchdog::setCommand(const std::string& command, bool elevate)
{
    LOG_INFO("service command updated");
    {
        std::lock_guard<std::mutex> lock(m_commandMutex);
        m_command = command;
        m_elevateProcess = elevate;
        m_commandChanged = true;
    }
    m_commandReady.notify_one();
}

std::string
MSWindowsWatchdog::getCommand() const
{
    // The worker holds m_commandMutex while taking the command/elevation snapshot.
    if (!m_autoDetectCommand) {
        return m_command;
    }

    // seems like a fairly convoluted way to get the process name
    const char* launchName = App::instance().argsBase().m_exename.c_str();
    std::string args = ARCH->commandLine();

    // build up a full command line
    std::stringstream cmdTemp;
    cmdTemp << launchName << args;

    std::string cmd = cmdTemp.str();

    size_t i;
    std::string find = "--relaunch";
    while ((i = cmd.find(find)) != std::string::npos) {
        cmd.replace(i, find.length(), "");
    }

    return cmd;
}

void MSWindowsWatchdog::output_loop()
{
    // +1 char for \0
    CHAR buffer[kOutputBufferSize + 1];

    while (m_readOutput) {

        // Never block indefinitely in ReadFile on an idle pipe during stop.
        DWORD available = 0;
        if (!PeekNamedPipe(m_stdOutRead, nullptr, 0, nullptr, &available, nullptr) || !available) {
            inputleap::this_thread_sleep(0.05);
            continue;
        }

        DWORD bytesRead;
        BOOL success = ReadFile(m_stdOutRead, buffer, kOutputBufferSize, &bytesRead, nullptr);

        // assume the process has gone away? slow down
        // the reads until another one turns up.
        if (!success || bytesRead == 0) {
            inputleap::this_thread_sleep(1);
        }
        else {
            buffer[bytesRead] = '\0';
            m_ipcLogOutputter.write(kINFO, buffer);
            if (auto* outputter = m_fileLogOutputter.load()) {
                outputter->write(kINFO, buffer);
            }
        }
    }
}

bool MSWindowsWatchdog::shutdownProcess()
{
    // GUI stop, restart and service exit all act on the same owned process.
    // A filename search can miss renamed binaries or target an unrelated session.
    if (m_child.waitForExit(0)) {
        return true;
    }

    const DWORD pid = m_child.pid();
    IpcShutdownMessage shutdown;
    m_ipcServer.send(shutdown, kIpcClientNode);
    if (m_child.waitForExit(20000)) {
        LOG_INFO("process %lu was shutdown gracefully", pid);
        return true;
    }

    LOG_WARN("shutdown timed out for pid=%lu, forcefully terminating", pid);
    TerminateProcess(m_child.handle(), kExitSuccess);
    // TerminateProcess is asynchronous. Keep ownership until exit is confirmed.
    if (!m_child.waitForExit(3000)) {
        LOG_ERR("process %lu still running, deferring restart", pid);
        return false;
    }
    return true;
}

} // namespace inputleap
