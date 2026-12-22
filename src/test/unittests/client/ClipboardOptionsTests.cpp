// Distributed under the terms in LICENSE, including the OpenSSL exception.

#include "client/ClipboardOptions.h"
#include <gtest/gtest.h>

namespace inputleap {

TEST(ClipboardOptionsTests, appliesLimitAfterSharingFlag)
{
    ClipboardOptions options;
    options.apply({kOptionClipboardSharing, 1, kOptionClipboardSharingSize, 4000000});
    EXPECT_TRUE(options.enabled());
    EXPECT_EQ(4000000u, options.max_bytes);
}

TEST(ClipboardOptionsTests, appliesLimitBeforeSharingFlag)
{
    ClipboardOptions options;
    options.apply({kOptionClipboardSharingSize, 1024, kOptionClipboardSharing, 0});
    EXPECT_FALSE(options.enabled());
    options.apply({kOptionClipboardSharing, 1});
    EXPECT_TRUE(options.enabled());
    EXPECT_EQ(1024u, options.max_bytes);
}

TEST(ClipboardOptionsTests, ignoresOptionValuesThatResembleKeys)
{
    ClipboardOptions options;
    options.apply({kOptionHeartbeat, kOptionClipboardSharing, kOptionClipboardSharingSize, 512});
    EXPECT_EQ(512u, options.max_bytes);
}

TEST(ClipboardOptionsTests, nonPositiveLimitsDisableSharing)
{
    ClipboardOptions options;
    options.apply({kOptionClipboardSharing, 1, kOptionClipboardSharingSize, 0});
    EXPECT_FALSE(options.enabled());
    options.apply({kOptionClipboardSharingSize, 10});
    EXPECT_TRUE(options.enabled());
    options.apply({kOptionClipboardSharingSize, static_cast<std::uint32_t>(-1)});
    EXPECT_FALSE(options.enabled());
}

} // namespace inputleap
