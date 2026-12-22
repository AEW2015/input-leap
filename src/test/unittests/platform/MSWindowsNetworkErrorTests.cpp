// Distributed under the terms in LICENSE, including the OpenSSL exception.

#include "arch/win32/XArchWindows.h"
#include <winsock2.h>
#include <gtest/gtest.h>

namespace inputleap {

TEST(MSWindowsNetworkErrorTests, accessDeniedDoesNotAssumeBroadcast)
{
    const auto message = error_code_to_string_winsock(WSAEACCES);
    EXPECT_NE(std::string::npos, message.find("access denied"));
    EXPECT_NE(std::string::npos, message.find("WSAEACCES"));
    EXPECT_NE(std::string::npos, message.find("10013"));
    EXPECT_EQ(std::string::npos, message.find("broadcast"));
}

} // namespace inputleap
