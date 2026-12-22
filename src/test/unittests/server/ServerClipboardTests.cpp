// Distributed under the terms in LICENSE, including the OpenSSL exception.

#include "test/global/TestEventQueue.h"
#include "test/mock/inputleap/MockScreen.h"
#include "test/mock/server/MockConfig.h"
#include "test/mock/server/MockPrimaryClient.h"
#include "server/Server.h"

namespace inputleap {
namespace {

using ::testing::_;
using ::testing::NiceMock;
using ::testing::Return;

class ClipboardScreen : public MockPrimaryClient {
public:
    bool leave() override { return true; }
    void enter(std::int32_t, std::int32_t, std::uint32_t, KeyModifierMask, bool) override {}
    void getShape(std::int32_t& x, std::int32_t& y, std::int32_t& w, std::int32_t& h) const override
    {
        x = y = 0;
        w = h = 1;
    }
    MOCK_CONST_METHOD2(getClipboard, bool(ClipboardID, IClipboard*));
    MOCK_METHOD2(setClipboard, void(ClipboardID, const IClipboard*));
};

TEST(ServerClipboardTests, switchSkipsUnavailableDataButDeliversIntentionalClear)
{
    TestEventQueue events;
    NiceMock<MockScreen> screen;
    NiceMock<MockConfig> config;
    NiceMock<ClipboardScreen> source, destination;
    ON_CALL(config, isScreen(_)).WillByDefault(Return(true));
    ON_CALL(source, getCursorPos(_, _)).WillByDefault([](std::int32_t& x, std::int32_t& y) {
        x = y = 0;
    });
    ServerArgs args;
    Server server(config, &source, &screen, &events, args);

    // A single-clipboard platform never supplies a separate selection.
    EXPECT_CALL(source, getClipboard(kClipboardSelection, _)).Times(3).WillRepeatedly(Return(false));
    EXPECT_CALL(source, getClipboard(kClipboardClipboard, _))
        .WillOnce(Return(false))
        .WillOnce([](ClipboardID, IClipboard* clipboard) {
            clipboard->open(0);
            clipboard->clear();
            clipboard->close();
            return true;
        })
        .WillOnce(Return(false));

    // Failed reads must neither fabricate an empty update nor replay a stale one.
    EXPECT_CALL(destination, setClipboard(_, _)).Times(0);
    server.switchScreenForTest(&destination);
    server.setActive(&source);
    EXPECT_CALL(destination, setClipboard(kClipboardClipboard, _))
        .WillOnce([](ClipboardID, const IClipboard* clipboard) {
            EXPECT_EQ(std::string(4, '\0'), IClipboard::marshall(clipboard));
        });
    server.switchScreenForTest(&destination);
    server.setActive(&source);
    server.switchScreenForTest(&destination);
    server.setActive(&source);
}

} // namespace
} // namespace inputleap
