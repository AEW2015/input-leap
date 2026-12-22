// Distributed under the terms in LICENSE, including the OpenSSL exception.

#include "test/mock/inputleap/MockScreen.h"
#include "test/global/TestEventQueue.h"
#include "client/Client.h"
#include "net/IDataSocket.h"
#include "net/IListenSocket.h"
#include "net/TCPSocketFactory.h"
#include "server/ClientListener.h"

namespace inputleap {
namespace {

// Hold the connection open before TLS completes. Dispatch the same events
// as a socket without opening a port or touching the desktop.
class PendingSocket : public IDataSocket, public EventTarget {
public:
    explicit PendingSocket(bool* destroyed = nullptr) : IDataSocket(nullptr), destroyed_(destroyed) {}
    ~PendingSocket() override { if (destroyed_) { *destroyed_ = true; } }
    const EventTarget* get_event_target() const override { return this; }
    void connect(const NetworkAddress&) override {}
    void bind(const NetworkAddress&) override {}
    void close() override {}
    void flush() override {}
    void shutdownInput() override {}
    void shutdownOutput() override {}
    bool isReady() const override { return false; }
    bool isFatal() const override { return false; }
    std::uint32_t getSize() const override { return 0; }
    std::uint32_t read(void*, std::uint32_t) override { return 0; }
    void write(const void*, std::uint32_t) override {}
private:
    bool* destroyed_;
};

class PendingListener : public IListenSocket, public EventTarget {
public:
    const EventTarget* get_event_target() const override { return this; }
    void bind(const NetworkAddress&) override {}
    void close() override {}
    std::unique_ptr<IDataSocket> accept() override { return std::move(next); }
    std::unique_ptr<IDataSocket> next;
};

class PendingFactory : public TCPSocketFactory {
public:
    PendingFactory() : TCPSocketFactory(nullptr, nullptr) {}

    std::unique_ptr<IListenSocket> create_listen(IArchNetwork::EAddressFamily,
                                                 ConnectionSecurityLevel) const override
    {
        return std::move(listener);
    }

    std::unique_ptr<IDataSocket> create(IArchNetwork::EAddressFamily,
                                        ConnectionSecurityLevel security) const override
    {
        EXPECT_EQ(ConnectionSecurityLevel::ENCRYPTED_AUTHENTICATED, security);
        auto socket = std::make_unique<PendingSocket>();
        target = socket.get();
        ++attempts;
        return socket;
    }

    mutable int attempts = 0;
    mutable const EventTarget* target = nullptr;
    mutable std::unique_ptr<PendingListener> listener;
};

TEST(ClientReconnectTests, serverReleasesDisconnectedHandshakeBeforeNextAttempt)
{
    TestEventQueue events;
    bool destroyed = false;
    auto factory = std::make_unique<PendingFactory>();
    factory->listener = std::make_unique<PendingListener>();
    auto* listener = factory->listener.get();
    ClientListener server(NetworkAddress(24800), std::move(factory), &events,
                          ConnectionSecurityLevel::ENCRYPTED_AUTHENTICATED);
    for (int i = 0; i < 2; ++i) {
        destroyed = false;
        listener->next = std::make_unique<PendingSocket>(&destroyed);
        auto* target = listener->next->get_event_target();
        events.dispatchEvent(Event(EventType::LISTEN_SOCKET_CONNECTING, listener));
        ASSERT_FALSE(destroyed);
        events.dispatchEvent(Event(EventType::SOCKET_DISCONNECTED, target));
        ASSERT_TRUE(destroyed);
    }
}

TEST(ClientReconnectTests, disconnectDuringHandshakeReleasesPendingAttempt)
{
    TestEventQueue events;
    testing::NiceMock<MockScreen> screen;
    auto* factory = new PendingFactory;
    Client client(&events, "test", NetworkAddress("127.0.0.1", 24800), factory, &screen, ClientArgs{});
    client.connect();
    ASSERT_TRUE(client.isConnecting());
    events.dispatchEvent(Event(EventType::SOCKET_DISCONNECTED, factory->target));
    EXPECT_FALSE(client.isConnecting());
    client.connect();
    EXPECT_EQ(2, factory->attempts);
}

TEST(ClientReconnectTests, suspendDuringHandshakeSchedulesOneConnectionOnWake)
{
    TestEventQueue events;
    testing::NiceMock<MockScreen> screen;
    auto* factory = new PendingFactory;
    Client client(&events, "test", NetworkAddress("127.0.0.1", 24800), factory, &screen, ClientArgs{});
    client.connect();
    ASSERT_TRUE(client.isConnecting());
    events.dispatchEvent(Event(EventType::SCREEN_SUSPEND, &screen));
    events.dispatchEvent(Event(EventType::SCREEN_SUSPEND, &screen));
    EXPECT_FALSE(client.isConnecting());
    EXPECT_EQ(1, factory->attempts);
    events.dispatchEvent(Event(EventType::SCREEN_RESUME, &screen));
    events.dispatchEvent(Event(EventType::SCREEN_RESUME, &screen));
    EXPECT_TRUE(client.isConnecting());
    EXPECT_EQ(2, factory->attempts);
}

} // namespace
} // namespace inputleap
