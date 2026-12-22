// Distributed under the terms in LICENSE, including the OpenSSL exception.

#include <gtest/gtest.h>
#include "platform/MSWindowsClipboardAccess.h"

namespace inputleap {

TEST(MSWindowsClipboardAccessTests, onlyNativeClipboardIsShared)
{
    EXPECT_TRUE(MSWindowsClipboardAccess::supports(kClipboardClipboard));
    EXPECT_FALSE(MSWindowsClipboardAccess::supports(kClipboardSelection));
    EXPECT_FALSE(MSWindowsClipboardAccess::supports(kClipboardEnd));
}

TEST(MSWindowsClipboardAccessTests, transientContentionThenSuccess)
{
    int calls = 0;
    DWORD delay = 0;
    const bool opened = MSWindowsClipboardAccess::tryOpen([&] {
        if (++calls == 2) {
            return true;
        }
        SetLastError(ERROR_ACCESS_DENIED);
        return false;
    }, [&](DWORD ms) { delay += ms; });

    EXPECT_TRUE(opened);
    EXPECT_EQ(2, calls);
    EXPECT_EQ(5u, delay);
}

TEST(MSWindowsClipboardAccessTests, persistentContentionReturnsFailure)
{
    int calls = 0;
    DWORD delay = 0;
    const bool opened = MSWindowsClipboardAccess::tryOpen([&] {
        ++calls;
        SetLastError(ERROR_ACCESS_DENIED);
        return false;
    }, [&](DWORD ms) { delay += ms; });

    EXPECT_FALSE(opened);
    EXPECT_EQ(3, calls);
    EXPECT_EQ(10u, delay);
}

TEST(MSWindowsClipboardAccessTests, unrelatedErrorsAreNotRetried)
{
    const bool opened = MSWindowsClipboardAccess::tryOpen([] {
        SetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return false;
    }, [](DWORD) { ADD_FAILURE() << "unexpected delay"; });
    EXPECT_FALSE(opened);
}

} // namespace inputleap
