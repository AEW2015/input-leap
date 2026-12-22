// Distributed under the terms in LICENSE, including the OpenSSL exception.

#include <gtest/gtest.h>
#include "platform/MSWindowsWatchdogChild.h"

namespace inputleap {

// Manual-reset events have the same wait semantics as process handles. Tests
// can simulate an exit without starting a service or touching a user's session.
TEST(MSWindowsWatchdogTests, idleWatchdogHasNoActiveChild)
{
    MSWindowsWatchdogChild child;
    EXPECT_FALSE(child.active());
    EXPECT_TRUE(child.waitForExit(0));
    EXPECT_EQ(0u, child.pid());
}

TEST(MSWindowsWatchdogTests, timeoutRetainsChildUntilExit)
{
    MSWindowsWatchdogChild child;
    PROCESS_INFORMATION info{};
    info.dwProcessId = 42;
    info.hProcess = CreateEvent(nullptr, TRUE, FALSE, nullptr);
    info.hThread = CreateEvent(nullptr, TRUE, FALSE, nullptr);
    ASSERT_NE(nullptr, info.hProcess);
    ASSERT_NE(nullptr, info.hThread);
    child.adopt(info);

    EXPECT_TRUE(child.active());
    EXPECT_FALSE(child.waitForExit(1));
    EXPECT_EQ(info.hProcess, child.handle());
    EXPECT_EQ(info.dwProcessId, child.pid());

    ASSERT_TRUE(SetEvent(info.hProcess));
    EXPECT_FALSE(child.active());
    EXPECT_TRUE(child.waitForExit(0));
    EXPECT_EQ(nullptr, child.handle());
    EXPECT_EQ(0u, child.pid());
    EXPECT_TRUE(child.waitForExit(0));
}

TEST(MSWindowsWatchdogTests, canReplaceExitedChild)
{
    MSWindowsWatchdogChild child;
    for (DWORD pid = 1; pid <= 3; ++pid) {
        PROCESS_INFORMATION info{};
        info.dwProcessId = pid;
        info.hProcess = CreateEvent(nullptr, TRUE, TRUE, nullptr);
        info.hThread = CreateEvent(nullptr, TRUE, TRUE, nullptr);
        ASSERT_NE(nullptr, info.hProcess);
        ASSERT_NE(nullptr, info.hThread);
        child.adopt(info);
        EXPECT_EQ(pid, child.pid());
        EXPECT_FALSE(child.active());
        EXPECT_TRUE(child.waitForExit(0));
    }
}

} // namespace inputleap
