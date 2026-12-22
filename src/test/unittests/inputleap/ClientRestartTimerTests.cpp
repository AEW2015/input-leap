// Distributed under the terms in LICENSE, including the OpenSSL exception.

#include "inputleap/ClientRestartTimer.h"
#include "test/mock/inputleap/MockEventQueue.h"
#include <gmock/gmock.h>
#include <gtest/gtest.h>

namespace inputleap {

using testing::_;
using testing::Return;
using testing::SaveArg;
using testing::StrictMock;

TEST(ClientRestartTimerTests, duplicateFailuresScheduleOneAttempt)
{
    StrictMock<MockEventQueue> events;
    EventQueueTimer timer;
    IEventQueue::EventHandler fire;
    EXPECT_CALL(events, newOneShotTimer(1.0, nullptr)).WillOnce(Return(&timer));
    EXPECT_CALL(events, add_handler(EventType::TIMER, &timer, _)).WillOnce(SaveArg<2>(&fire));
    EXPECT_CALL(events, remove_handler(EventType::TIMER, &timer));
    EXPECT_CALL(events, deleteTimer(&timer));

    int attempts = 0;
    ClientRestartTimer retry(events);
    retry.schedule(1.0, [&] { ++attempts; });
    retry.schedule(1.0, [] { FAIL() << "duplicate retry"; });
    ASSERT_TRUE(fire);
    fire(Event(EventType::TIMER, &timer));
    EXPECT_EQ(1, attempts);
}

TEST(ClientRestartTimerTests, cancelAndShutdownReleasePendingTimers)
{
    StrictMock<MockEventQueue> events;
    EventQueueTimer timer;
    EXPECT_CALL(events, newOneShotTimer(1.0, nullptr)).Times(2).WillRepeatedly(Return(&timer));
    EXPECT_CALL(events, add_handler(EventType::TIMER, &timer, _)).Times(2);
    EXPECT_CALL(events, remove_handler(EventType::TIMER, &timer)).Times(2);
    EXPECT_CALL(events, deleteTimer(&timer)).Times(2);

    ClientRestartTimer retry(events);
    retry.schedule(1.0, [] {});
    retry.cancel();
    retry.cancel();
    retry.schedule(1.0, [] {});
}

TEST(ClientRestartTimerTests, failedAttemptCanRescheduleImmediately)
{
    StrictMock<MockEventQueue> events;
    EventQueueTimer first, second;
    IEventQueue::EventHandler fire;
    testing::InSequence sequence;
    EXPECT_CALL(events, newOneShotTimer(1.0, nullptr)).WillOnce(Return(&first));
    EXPECT_CALL(events, add_handler(EventType::TIMER, &first, _)).WillOnce(SaveArg<2>(&fire));
    EXPECT_CALL(events, remove_handler(EventType::TIMER, &first));
    EXPECT_CALL(events, deleteTimer(&first));
    EXPECT_CALL(events, newOneShotTimer(1.0, nullptr)).WillOnce(Return(&second));
    EXPECT_CALL(events, add_handler(EventType::TIMER, &second, _));
    EXPECT_CALL(events, remove_handler(EventType::TIMER, &second));
    EXPECT_CALL(events, deleteTimer(&second));

    ClientRestartTimer retry(events);
    retry.schedule(1.0, [&] { retry.schedule(1.0, [] {}); });
    ASSERT_TRUE(fire);
    fire(Event(EventType::TIMER, &first));
}

} // namespace inputleap
