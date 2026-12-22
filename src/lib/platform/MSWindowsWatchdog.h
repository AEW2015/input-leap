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

#pragma once

#include "platform/MSWindowsSession.h"
#include "platform/MSWindowsWatchdogChild.h"
#include "base/Fwd.h"
#include "inputleap/Exceptions.h"
#include "arch/IArchMultithread.h"

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <string>
#include <atomic>
#include <condition_variable>
#include <mutex>

namespace inputleap {

class Thread;
class IpcLogOutputter;
class IpcServer;

class MSWindowsWatchdog {
public:
    MSWindowsWatchdog(
        bool daemonized,
        bool autoDetectCommand,
        IpcServer& ipcServer,
        IpcLogOutputter& ipcLogOutputter);

    void startAsync();
    void setCommand(const std::string& command, bool elevate);
    void stop();
    bool isProcessActive();
    void setFileLogOutputter(FileLogOutputter* outputter);

private:
    void main_loop();
    void output_loop();
    std::string getCommand() const;
    bool shutdownProcess();
    HANDLE duplicateProcessToken(HANDLE process, LPSECURITY_ATTRIBUTES security);
    HANDLE getUserToken(LPSECURITY_ATTRIBUTES security, bool elevated);
    void startProcess(std::string command, bool elevate);
    BOOL doStartProcessAsUser(std::string& command, HANDLE userToken, LPSECURITY_ATTRIBUTES sa,
                              PROCESS_INFORMATION& info);
    BOOL doStartProcessAsSelf(std::string& command, PROCESS_INFORMATION& info);

private:
    Thread* m_thread;
    bool m_autoDetectCommand;
    std::string m_command;
    std::mutex m_commandMutex;
    std::condition_variable m_commandReady;
    std::atomic<bool> m_monitoring;
    std::atomic<bool> m_readOutput{true};
    bool m_commandChanged;
    HANDLE m_stdOutWrite;
    HANDLE m_stdOutRead;
    Thread* m_outputThread;
    IpcServer& m_ipcServer;
    IpcLogOutputter& m_ipcLogOutputter;
    bool m_elevateProcess;
    MSWindowsSession m_session;
    MSWindowsWatchdogChild m_child;
    std::atomic<FileLogOutputter*> m_fileLogOutputter;
    bool m_daemonized;
};

//! Relauncher error
/*!
An error occurred in the process watchdog.
*/
class XMSWindowsWatchdogError : public XBase {
public:
    XMSWindowsWatchdogError(const std::string& msg) : XBase(msg) { }

    // XBase overrides
    virtual std::string getWhat() const noexcept { return what(); }
};

} // namespace inputleap
