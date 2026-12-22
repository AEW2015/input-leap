// Distributed under the terms in LICENSE, including the OpenSSL exception.

#include "inputleap/ClipboardChunk.h"
#include "inputleap/protocol_types.h"
#include <gtest/gtest.h>

namespace inputleap {

TEST(ClipboardTransferTests, simultaneousConnections)
{
    ClipboardTransfer a, b;
    EXPECT_EQ(kStart, a.accept({0, 1, kDataStart, "4"}));
    EXPECT_EQ(kNotFinish, a.accept({0, 1, kDataChunk, "ab"}));
    EXPECT_EQ(kStart, b.accept({0, 1, kDataStart, "5"}));
    EXPECT_EQ(kNotFinish, b.accept({0, 1, kDataChunk, "12345"}));
    EXPECT_EQ(kNotFinish, a.accept({0, 1, kDataChunk, "cd"}));
    EXPECT_EQ(kFinish, a.accept({0, 1, kDataEnd, ""}));
    EXPECT_EQ(kFinish, b.accept({0, 1, kDataEnd, ""}));
    EXPECT_EQ("abcd", a.data());
    EXPECT_EQ("12345", b.data());
}

TEST(ClipboardTransferTests, reconnectRequiresNewStart)
{
    ClipboardTransfer old_connection, fresh;
    EXPECT_EQ(kStart, old_connection.accept({0, 1, kDataStart, "4"}));
    EXPECT_EQ(kNotFinish, old_connection.accept({0, 1, kDataChunk, "abcd"}));
    EXPECT_EQ(kError, fresh.accept({0, 1, kDataEnd, ""}));
    EXPECT_EQ(kStart, fresh.accept({1, 2, kDataStart, "4"}));
    EXPECT_EQ(kNotFinish, fresh.accept({1, 2, kDataChunk, std::string(4, '\0')}));
    EXPECT_EQ(kFinish, fresh.accept({1, 2, kDataEnd, ""}));
    EXPECT_EQ(kError, fresh.accept({1, 2, kDataEnd, ""}));
}

TEST(ClipboardTransferTests, discardIncompleteOrMismatchedChunks)
{
    ClipboardTransfer transfer;
    EXPECT_EQ(kError, transfer.accept({0, 0, kDataStart, "bad"}));
    EXPECT_EQ(kStart, transfer.accept({0, 0, kDataStart, "4"}));
    EXPECT_EQ(kError, transfer.accept({0, 1, kDataChunk, "abcd"}));
    EXPECT_EQ(kStart, transfer.accept({0, 0, kDataStart, "4"}));
    EXPECT_EQ(kError, transfer.accept({1, 0, kDataChunk, "abcd"}));
    EXPECT_EQ(kStart, transfer.accept({0, 0, kDataStart, "4"}));
    EXPECT_EQ(kError, transfer.accept({0, 0, kDataChunk, "abcde"}));
    EXPECT_EQ(kStart, transfer.accept({0, 0, kDataStart, "4"}));
    EXPECT_EQ(kError, transfer.accept({0, 0, kDataEnd, ""}));
}

TEST(ClipboardTransferTests, largeBinaryTransfer)
{
    ClipboardTransfer transfer;
    const std::string block(32768, '\0');
    const std::size_t size = 16000000;
    ASSERT_EQ(kStart, transfer.accept({0, 0, kDataStart, std::to_string(size)}));
    for (std::size_t offset = 0; offset < size; offset += block.size()) {
        ASSERT_EQ(kNotFinish, transfer.accept({0, 0, kDataChunk, block.substr(0, size - offset)}));
    }
    ASSERT_EQ(kFinish, transfer.accept({0, 0, kDataEnd, ""}));
    EXPECT_EQ(size, transfer.data().size());
    EXPECT_EQ(std::string::npos, transfer.data().find_first_not_of('\0'));
}

} // namespace inputleap
