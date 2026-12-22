// Distributed under the terms in LICENSE, including the OpenSSL exception.

#pragma once

#include "base/EventQueueTimer.h"
#include "base/IEventQueue.h"
#include <functional>

namespace inputleap {

// Connection failures and suspend/resume notifications can overlap. Keep
// the earliest retry and release it before starting the next attempt.
class ClientRestartTimer {
public:
    explicit ClientRestartTimer(IEventQueue& events) : events_(events) {}
    ~ClientRestartTimer() { cancel(); }

    ClientRestartTimer(const ClientRestartTimer&) = delete;
    ClientRestartTimer& operator=(const ClientRestartTimer&) = delete;

    void schedule(double delay, const std::function<void()>& restart)
    {
        if (timer_) {
            return;
        }
        timer_ = events_.newOneShotTimer(delay, nullptr);
        events_.add_handler(EventType::TIMER, timer_, [this, restart](const Event&) {
            cancel();
            restart();
        });
    }

    void cancel()
    {
        if (timer_) {
            events_.remove_handler(EventType::TIMER, timer_);
            events_.deleteTimer(timer_);
            timer_ = nullptr;
        }
    }

private:
    IEventQueue& events_;
    EventQueueTimer* timer_ = nullptr;
};

} // namespace inputleap
