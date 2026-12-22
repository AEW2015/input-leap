/*
 * InputLeap -- mouse and keyboard sharing utility
 * Copyright (C) 2013-2016 Symless Ltd.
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

// TODO: fix, tests failing intermittently on mac.
#ifndef WINAPI_CARBON

#define INPUTLEAP_TEST_ENV

#include "test/mock/server/MockConfig.h"
#include "test/mock/server/MockPrimaryClient.h"
#include "test/mock/inputleap/MockScreen.h"
#include "test/mock/server/MockInputFilter.h"
#include "test/global/TestEventQueue.h"
#include "server/Server.h"
#include "server/ClientListener.h"
#include "server/ClientProxy.h"
#include "client/Client.h"
#include "inputleap/FileChunk.h"
#include "inputleap/StreamChunker.h"
#include "net/SocketMultiplexer.h"
#include "net/NetworkAddress.h"
#include "net/TCPSocketFactory.h"
#include "net/SecureSocket.h"
#include "net/FingerprintDatabase.h"
#include "net/SecureUtils.h"
#include "common/DataDirectories.h"
#include "base/EventQueueTimer.h"
#include "base/finally.h"
#include "mt/Thread.h"
#include "base/Log.h"
#include <stdexcept>

#include <gtest/gtest.h>
#include <sstream>
#include <fstream>
#include <iostream>
#include <random>
#include <stdio.h>

namespace inputleap {

using ::testing::_;
using ::testing::NiceMock;
using ::testing::Return;
using ::testing::Invoke;

#define TEST_PORT 24803
#define TEST_HOST "localhost"

const size_t kMockDataSize = 1024 * 1024 * 10; // 10MB
const std::uint16_t kMockDataChunkIncrement = 1024; // 1KB
const char* kMockFilename = "NetworkTests.mock";
const size_t kMockFileSize = 1024 * 1024 * 10; // 10MB

void getScreenShape(std::int32_t& x, std::int32_t& y, std::int32_t& w, std::int32_t& h);
void getCursorPos(std::int32_t& x, std::int32_t& y);
std::uint8_t* newMockData(size_t size);
void createFile(std::fstream& file, const char* filename, size_t size);

class NetworkTests : public ::testing::Test
{
public:
    NetworkTests() :
        m_mockData(nullptr),
        m_mockDataSize(0),
        m_mockFileSize(0)
    {
        m_mockData = newMockData(kMockDataSize);
        createFile(m_mockFile, kMockFilename, kMockFileSize);
    }

    ~NetworkTests()
    {
        remove(kMockFilename);
        delete[] m_mockData;
    }

    void sendMockData(const EventTarget* eventTarget);
    void authenticatedTransfer(bool legacyReader);
    void transferToClient(ConnectionSecurityLevel security, bool legacyReader = false);

    void sendToClient_mockData_handle_client_connected(ClientListener* listener, const std::string& bitmap);

    void sendToClient_mockFile_handle_client_connected(const Event&, ClientListener* listener);
    void sendToClient_mockFile_file_receive_completed(const Event& event);

    void sendToServer_mockData_handle_client_connected(const Event&, Client* client);
    void sendToServer_mockData_file_receive_completed(const Event& event);

    void sendToServer_mockFile_handle_client_connected(const Event&, Client* client);
    void sendToServer_mockFile_file_recieve_completed(const Event& event);

public:
    TestEventQueue        m_events;
    std::uint8_t* m_mockData;
    size_t                m_mockDataSize;
    std::fstream m_mockFile;
    size_t                m_mockFileSize;
};

TEST_F(NetworkTests, sendToClient_mockData)
{
    transferToClient(ConnectionSecurityLevel::PLAINTEXT);
}

TEST_F(NetworkTests, authenticatedLoopbackTransfer)
{
    authenticatedTransfer(false);
}

TEST_F(NetworkTests, authenticatedTransferToLegacyReader)
{
    authenticatedTransfer(true);
}

void NetworkTests::authenticatedTransfer(bool legacyReader)
{
    // Use a new profile just for this process and trust only the ephemeral
    // certificate shared by the two loopback endpoints.
    const auto profile = fs::current_path() / ("test-tls-" + std::to_string(std::random_device{}()));
    ASSERT_TRUE(fs::create_directory(profile));
    DataDirectories::profile(profile);
    auto cleanup = finally([&] {
        DataDirectories::profile({});
        std::error_code error;
        fs::remove_all(profile, error);
    });
    fs::create_directories(DataDirectories::ssl_fingerprints_path());
    auto pem = DataDirectories::ssl_certificate_path().u8string();
    generate_pem_self_signed_cert(pem);
    FingerprintDatabase trust;
    trust.add_trusted(get_pem_file_cert_fingerprint(pem, FingerprintType::SHA256));
    trust.write(DataDirectories::trusted_servers_ssl_fingerprints_path());
    trust.write(DataDirectories::trusted_clients_ssl_fingerprints_path());
    transferToClient(ConnectionSecurityLevel::ENCRYPTED_AUTHENTICATED, legacyReader);
}

// Model the 3.0.2 receiver with its small TLS read buffer and normal socket
// polling. Both endpoints still use the same certificate checks.
class LegacyReadSocket : public SecureSocket {
public:
    using SecureSocket::SecureSocket;
    EJobResult doRead() override
    {
        std::uint8_t buffer[4096];
        return readSecureData(buffer, sizeof(buffer));
    }
};

class LegacyReadSocketFactory : public TCPSocketFactory {
public:
    LegacyReadSocketFactory(IEventQueue* events, SocketMultiplexer* mux) :
        TCPSocketFactory(events, mux), events_(events), mux_(mux) {}

    std::unique_ptr<IDataSocket> create(IArchNetwork::EAddressFamily family,
                                        ConnectionSecurityLevel security) const override
    {
        auto socket = std::make_unique<LegacyReadSocket>(events_, mux_, family, security);
        socket->initSsl(false);
        return socket;
    }

private:
    IEventQueue* events_;
    SocketMultiplexer* mux_;
};

// Capture clipboard bytes at the client boundary without using the OS clipboard.
class ClipboardTestClient : public Client {
public:
    using Client::Client;
    void setClipboard(ClipboardID id, const IClipboard* clipboard) override
    {
        EXPECT_EQ(kClipboardClipboard, id);
        ASSERT_TRUE(clipboard->open(0));
        bitmap = clipboard->get(IClipboard::kBitmap);
        clipboard->close();
    }
    std::string bitmap;
};

class ClipboardTestScreen : public MockScreen {
public:
    bool getClipboard(ClipboardID id, IClipboard* clipboard) const override
    {
        EXPECT_EQ(kClipboardClipboard, id);
        ++reads;
        if (!clipboard->open(reads)) {
            return false;
        }
        clipboard->clear();
        // Simulate a failed read with partial data. Only the next successful
        // clipboard notification should make it to the primary screen.
        if (reads == 1) {
            clipboard->add(IClipboard::kBitmap, "partial");
        } else if (reads == 2) {
            clipboard->add(IClipboard::kBitmap, bitmap);
        } else {
            clipboard->add(IClipboard::kText, "after heartbeat");
        }
        clipboard->close();
        return reads > 1;
    }

    mutable unsigned reads = 0;
    std::string bitmap;
};

class ClipboardTestPrimary : public MockPrimaryClient {
public:
    explicit ClipboardTestPrimary(TestEventQueue& events) : events_(events) {}

    void grabClipboard(ClipboardID id) override
    {
        EXPECT_EQ(kClipboardClipboard, id);
    }

    void setClipboard(ClipboardID id, const IClipboard* clipboard) override
    {
        EXPECT_EQ(kClipboardClipboard, id);
        ASSERT_TRUE(clipboard->open(0));
        ++updates;
        if (updates == 1) {
            bitmap = clipboard->get(IClipboard::kBitmap);
        } else {
            text = clipboard->get(IClipboard::kText);
        }
        clipboard->close();
        events_.raiseQuitEvent();
    }

    unsigned updates = 0;
    std::string bitmap;
    std::string text;

private:
    TestEventQueue& events_;
};

void NetworkTests::transferToClient(ConnectionSecurityLevel security, bool legacyReader)
{
    // server and client
    NetworkAddress serverAddress(TEST_HOST, TEST_PORT);

    serverAddress.resolve();

    // server
    SocketMultiplexer serverSocketMultiplexer;
    ClientListener listener(serverAddress,
                            std::make_unique<TCPSocketFactory>(&m_events, &serverSocketMultiplexer),
                            &m_events, security);
    NiceMock<MockScreen> serverScreen;
    NiceMock<ClipboardTestPrimary> primaryClient(m_events);
    NiceMock<MockConfig> serverConfig;
    NiceMock<MockInputFilter> serverInputFilter;

    std::string bitmap;
    if (security == ConnectionSecurityLevel::ENCRYPTED_AUTHENTICATED) {
        // A 4096 x 3072 32-bit DIB with a 40-byte BITMAPINFOHEADER. The
        // serialized clipboard adds 12 bytes for format count, ID and size.
        const char header[40] = {40, 0, 0, 0, 0, 16, 0, 0, 0, 12, 0, 0, 1, 0, 32, 0};
        bitmap.assign(header, sizeof(header));
        bitmap.resize(sizeof(header) + 4096 * 3072 * 4);
        for (std::size_t i = sizeof(header); i < bitmap.size(); ++i) {
            bitmap[i] = static_cast<char>(i % 251);
        }
    }
    m_events.add_handler(EventType::CLIENT_LISTENER_CONNECTED, &listener,
                         [this, &listener, &bitmap](const auto&)
    {
        sendToClient_mockData_handle_client_connected(&listener, bitmap);
    });

    ON_CALL(serverConfig, isScreen(_)).WillByDefault(Return(true));
    ON_CALL(serverConfig, getInputFilter()).WillByDefault(Return(&serverInputFilter));

    ServerArgs serverArgs;
    serverArgs.m_enableDragDrop = true;
    Server server(serverConfig, &primaryClient, &serverScreen, &m_events, serverArgs);
    listener.setServer(&server);

    // client
    NiceMock<ClipboardTestScreen> clientScreen;
    SocketMultiplexer clientSocketMultiplexer;
    TCPSocketFactory* clientSocketFactory = legacyReader
        ? new LegacyReadSocketFactory(&m_events, &clientSocketMultiplexer)
        : new TCPSocketFactory(&m_events, &clientSocketMultiplexer);

    ON_CALL(clientScreen, getShape(_, _, _, _)).WillByDefault(Invoke(getScreenShape));
    ON_CALL(clientScreen, getCursorPos(_, _)).WillByDefault(Invoke(getCursorPos));


    ClientArgs clientArgs;
    clientArgs.m_enableDragDrop = true;
    clientArgs.m_enableCrypto = security != ConnectionSecurityLevel::PLAINTEXT;
    ClipboardTestClient client(&m_events, "stub", serverAddress, clientSocketFactory, &clientScreen, clientArgs);

    auto grabClipboard = [&] {
        m_events.add_event(EventType::CLIPBOARD_GRABBED, client.get_event_target(),
                           create_event_data<IScreen::ClipboardInfo>(
                               IScreen::ClipboardInfo{kClipboardClipboard, 0}));
    };
    bool receivedFile = false;
    auto connectionLost = [&](const auto&) {
        ADD_FAILURE() << "connection closed during transfer or idle heartbeat check";
        m_events.raiseQuitEvent();
    };
    m_events.add_handler(EventType::CLIENT_DISCONNECTED, client.get_event_target(), connectionLost);
    m_events.add_handler(EventType::CLIENT_CONNECTION_FAILED, client.get_event_target(), connectionLost);
    m_events.add_handler(EventType::FILE_RECEIVE_COMPLETED, &client, [&](const auto&)
    {
        receivedFile = true;
        EXPECT_TRUE(client.isReceivedFileSizeValid());
        EXPECT_EQ(kMockDataSize, client.getReceivedFileData().size());
        EXPECT_TRUE(client.bitmap == bitmap);
        if (bitmap.empty()) {
            m_events.raiseQuitEvent();
            return;
        }

        // Send a distinct bitmap back on the same authenticated connection.
        clientScreen.bitmap.swap(bitmap);
        clientScreen.bitmap.back() ^= 1;
        grabClipboard();
        grabClipboard();
    });

    client.connect();

    m_events.initQuitTimeout(clientArgs.m_enableCrypto ? 30 : 10);
    m_events.loop();
    EXPECT_TRUE(receivedFile);
    EXPECT_TRUE(client.isConnected());
    if (clientArgs.m_enableCrypto && client.isConnected()) {
        EXPECT_EQ(2u, clientScreen.reads);
        EXPECT_EQ(1u, primaryClient.updates);
        EXPECT_TRUE(primaryClient.bitmap == clientScreen.bitmap);

        // Exercise idle keepalives past the normal disconnect deadline, then
        // prove the same connection can still carry a fresh clipboard update.
        const double idle = kKeepAliveRate * kKeepAlivesUntilDeath + 1.0;
        auto* timer = m_events.newOneShotTimer(idle, nullptr);
        m_events.add_handler(EventType::TIMER, timer, [&](const auto&) {
            if (client.isConnected() && server.getNumClients() == 2) {
                grabClipboard();
            } else {
                ADD_FAILURE() << "lost connection after bitmap transfer";
                m_events.raiseQuitEvent();
            }
        });
        m_events.loop();
        m_events.remove_handler(EventType::TIMER, timer);
        m_events.deleteTimer(timer);
        EXPECT_EQ(2u, primaryClient.updates);
        EXPECT_EQ("after heartbeat", primaryClient.text);
    }
    m_events.remove_handler(EventType::CLIENT_LISTENER_CONNECTED, &listener);
    m_events.remove_handler(EventType::CLIENT_DISCONNECTED, client.get_event_target());
    m_events.remove_handler(EventType::CLIENT_CONNECTION_FAILED, client.get_event_target());
    m_events.remove_handler(EventType::FILE_RECEIVE_COMPLETED, &client);
    m_events.cleanupQuitTimeout();
}

TEST_F(NetworkTests, sendToClient_mockFile)
{
    // server and client
    NetworkAddress serverAddress(TEST_HOST, TEST_PORT);

    serverAddress.resolve();

    // server
    SocketMultiplexer serverSocketMultiplexer;
    ClientListener listener(serverAddress,
                            std::make_unique<TCPSocketFactory>(&m_events, &serverSocketMultiplexer),
                            &m_events, ConnectionSecurityLevel::PLAINTEXT);
    NiceMock<MockScreen> serverScreen;
    NiceMock<MockPrimaryClient> primaryClient;
    NiceMock<MockConfig> serverConfig;
    NiceMock<MockInputFilter> serverInputFilter;

    m_events.add_handler(EventType::CLIENT_LISTENER_CONNECTED, &listener,
                         [this, &listener](const auto& e)
    {
        sendToClient_mockFile_handle_client_connected(e, &listener);
    });

    ON_CALL(serverConfig, isScreen(_)).WillByDefault(Return(true));
    ON_CALL(serverConfig, getInputFilter()).WillByDefault(Return(&serverInputFilter));

    ServerArgs serverArgs;
    serverArgs.m_enableDragDrop = true;
    Server server(serverConfig, &primaryClient, &serverScreen, &m_events, serverArgs);
    server.m_mock = true;
    listener.setServer(&server);

    // client
    NiceMock<MockScreen> clientScreen;
    SocketMultiplexer clientSocketMultiplexer;
    TCPSocketFactory* clientSocketFactory = new TCPSocketFactory(&m_events, &clientSocketMultiplexer);

    ON_CALL(clientScreen, getShape(_, _, _, _)).WillByDefault(Invoke(getScreenShape));
    ON_CALL(clientScreen, getCursorPos(_, _)).WillByDefault(Invoke(getCursorPos));


    ClientArgs clientArgs;
    clientArgs.m_enableDragDrop = true;
    clientArgs.m_enableCrypto = false;
    Client client(&m_events, "stub", serverAddress, clientSocketFactory, &clientScreen, clientArgs);

    m_events.add_handler(EventType::FILE_RECEIVE_COMPLETED, &client,
                         [this](const auto& e)
    {
        sendToClient_mockFile_file_receive_completed(e);
    });

    client.connect();

    m_events.initQuitTimeout(10);
    m_events.loop();
    m_events.remove_handler(EventType::CLIENT_LISTENER_CONNECTED, &listener);
    m_events.remove_handler(EventType::FILE_RECEIVE_COMPLETED, &client);
    m_events.cleanupQuitTimeout();
}

TEST_F(NetworkTests, sendToServer_mockData)
{
    // server and client
    NetworkAddress serverAddress(TEST_HOST, TEST_PORT);
    serverAddress.resolve();

    // server
    SocketMultiplexer serverSocketMultiplexer;
    ClientListener listener(serverAddress,
                            std::make_unique<TCPSocketFactory>(&m_events, &serverSocketMultiplexer),
                            &m_events, ConnectionSecurityLevel::PLAINTEXT);
    NiceMock<MockScreen> serverScreen;
    NiceMock<MockPrimaryClient> primaryClient;
    NiceMock<MockConfig> serverConfig;
    NiceMock<MockInputFilter> serverInputFilter;

    ON_CALL(serverConfig, isScreen(_)).WillByDefault(Return(true));
    ON_CALL(serverConfig, getInputFilter()).WillByDefault(Return(&serverInputFilter));

    ServerArgs serverArgs;
    serverArgs.m_enableDragDrop = true;
    Server server(serverConfig, &primaryClient, &serverScreen, &m_events, serverArgs);
    server.m_mock = true;
    listener.setServer(&server);

    // client
    NiceMock<MockScreen> clientScreen;
    SocketMultiplexer clientSocketMultiplexer;
    TCPSocketFactory* clientSocketFactory = new TCPSocketFactory(&m_events, &clientSocketMultiplexer);

    ON_CALL(clientScreen, getShape(_, _, _, _)).WillByDefault(Invoke(getScreenShape));
    ON_CALL(clientScreen, getCursorPos(_, _)).WillByDefault(Invoke(getCursorPos));

    ClientArgs clientArgs;
    clientArgs.m_enableDragDrop = true;
    clientArgs.m_enableCrypto = false;
    Client client(&m_events, "stub", serverAddress, clientSocketFactory, &clientScreen, clientArgs);

    m_events.add_handler(EventType::CLIENT_LISTENER_CONNECTED, &listener,
                         [this, &client](const auto& e)
    {
        sendToServer_mockData_handle_client_connected(e, &client);
    });

    m_events.add_handler(EventType::FILE_RECEIVE_COMPLETED, &server,
                         [this](const auto& e)
    {
        sendToServer_mockData_file_receive_completed(e);
    });

    client.connect();

    m_events.initQuitTimeout(10);
    m_events.loop();
    m_events.remove_handler(EventType::CLIENT_LISTENER_CONNECTED, &listener);
    m_events.remove_handler(EventType::FILE_RECEIVE_COMPLETED, &server);
    m_events.cleanupQuitTimeout();
}

TEST_F(NetworkTests, sendToServer_mockFile)
{
    // server and client
    NetworkAddress serverAddress(TEST_HOST, TEST_PORT);

    serverAddress.resolve();

    // server
    SocketMultiplexer serverSocketMultiplexer;
    ClientListener listener(serverAddress,
                            std::make_unique<TCPSocketFactory>(&m_events, &serverSocketMultiplexer),
                            &m_events, ConnectionSecurityLevel::PLAINTEXT);
    NiceMock<MockScreen> serverScreen;
    NiceMock<MockPrimaryClient> primaryClient;
    NiceMock<MockConfig> serverConfig;
    NiceMock<MockInputFilter> serverInputFilter;

    ON_CALL(serverConfig, isScreen(_)).WillByDefault(Return(true));
    ON_CALL(serverConfig, getInputFilter()).WillByDefault(Return(&serverInputFilter));

    ServerArgs serverArgs;
    serverArgs.m_enableDragDrop = true;
    Server server(serverConfig, &primaryClient, &serverScreen, &m_events, serverArgs);
    server.m_mock = true;
    listener.setServer(&server);

    // client
    NiceMock<MockScreen> clientScreen;
    SocketMultiplexer clientSocketMultiplexer;
    TCPSocketFactory* clientSocketFactory = new TCPSocketFactory(&m_events, &clientSocketMultiplexer);

    ON_CALL(clientScreen, getShape(_, _, _, _)).WillByDefault(Invoke(getScreenShape));
    ON_CALL(clientScreen, getCursorPos(_, _)).WillByDefault(Invoke(getCursorPos));

    ClientArgs clientArgs;
    clientArgs.m_enableDragDrop = true;
    clientArgs.m_enableCrypto = false;
    Client client(&m_events, "stub", serverAddress, clientSocketFactory, &clientScreen, clientArgs);

    m_events.add_handler(EventType::CLIENT_LISTENER_CONNECTED, &listener,
                         [this, &client](const auto& e)
    {
        sendToServer_mockFile_handle_client_connected(e, &client);
    });

    m_events.add_handler(EventType::FILE_RECEIVE_COMPLETED, &server,
                         [this](const auto& e)
    {
        sendToServer_mockFile_file_recieve_completed(e);
    });

    client.connect();

    m_events.initQuitTimeout(10);
    m_events.loop();
    m_events.remove_handler(EventType::CLIENT_LISTENER_CONNECTED, &listener);
    m_events.remove_handler(EventType::FILE_RECEIVE_COMPLETED, &server);
    m_events.cleanupQuitTimeout();
}

void NetworkTests::sendToClient_mockData_handle_client_connected(ClientListener* listener,
                                                                const std::string& bitmap)
{
    Server* server = listener->getServer();

    ClientProxy* client = listener->getNextClient();
    if (client == nullptr) {
        throw std::runtime_error("client is null");
    }

    server->adoptClient(client);
    // Send the synthetic file directly to the proxy. Keeping the mock
    // primary active avoids a desktop cursor warp on a failed transfer.
    m_events.add_handler(EventType::FILE_CHUNK_SENDING, client, [client](const Event& event) {
        client->file_chunk_sending(event.get_data_as<FileChunk>());
    });
    if (!bitmap.empty()) {
        Clipboard clipboard;
        clipboard.open(0);
        clipboard.clear();
        clipboard.add(IClipboard::kBitmap, bitmap);
        clipboard.close();
        EXPECT_EQ(50331700u, clipboard.marshall().size());
        client->setClipboardDirty(kClipboardClipboard, true);
        client->setClipboard(kClipboardClipboard, &clipboard);
    }
    sendMockData(client);
}

void NetworkTests::sendToClient_mockFile_handle_client_connected(const Event&,
                                                                 ClientListener* listener)
{
    Server* server = listener->getServer();

    ClientProxy* client = listener->getNextClient();
    if (client == nullptr) {
        throw std::runtime_error("client is null");
    }

    BaseClientProxy* bcp = client;
    server->adoptClient(bcp);
    server->setActive(bcp);

    server->sendFileToClient(kMockFilename);
}

void NetworkTests::sendToClient_mockFile_file_receive_completed(const Event& event)
{
    Client* client = const_cast<Client*>(static_cast<const Client*>(event.getTarget()));
    EXPECT_TRUE(client->isReceivedFileSizeValid());

    m_events.raiseQuitEvent();
}

void NetworkTests::sendToServer_mockData_handle_client_connected(const Event&, Client* client)
{
    sendMockData(client);
}

void NetworkTests::sendToServer_mockData_file_receive_completed(const Event& event)
{
    Server* server = const_cast<Server*>(static_cast<const Server*>(event.getTarget()));
    EXPECT_TRUE(server->isReceivedFileSizeValid());

    m_events.raiseQuitEvent();
}

void NetworkTests::sendToServer_mockFile_handle_client_connected(const Event&, Client* client)
{
    client->sendFileToServer(kMockFilename);
}

void NetworkTests::sendToServer_mockFile_file_recieve_completed(const Event& event)
{
    Server* server = const_cast<Server*>(static_cast<const Server*>(event.getTarget()));
    EXPECT_TRUE(server->isReceivedFileSizeValid());

    m_events.raiseQuitEvent();
}

void NetworkTests::sendMockData(const EventTarget* event_target)
{
    // send first message (file size)
    FileChunk size_message = FileChunk::start(kMockDataSize);

    m_events.add_event(EventType::FILE_CHUNK_SENDING, event_target,
                       create_event_data<FileChunk>(size_message));

    // send chunk messages with incrementing chunk size
    size_t lastSize = 0;
    size_t sentLength = 0;
    while (true) {
        size_t dataSize = lastSize + kMockDataChunkIncrement;

        // make sure we don't read too much from the mock data.
        if (sentLength + dataSize > kMockDataSize) {
            dataSize = kMockDataSize - sentLength;
        }

        // first byte is the chunk mark, last is \0
        FileChunk chunk = FileChunk::data(m_mockData, dataSize);
        m_events.add_event(EventType::FILE_CHUNK_SENDING, event_target,
                           create_event_data<FileChunk>(chunk));

        sentLength += dataSize;
        lastSize = dataSize;

        if (sentLength == kMockDataSize) {
            break;
        }

    }

    // send last message
    FileChunk transferFinished = FileChunk::end();
    m_events.add_event(EventType::FILE_CHUNK_SENDING, event_target,
                       create_event_data<FileChunk>(transferFinished));
}

std::uint8_t* newMockData(size_t size)
{
    std::uint8_t* buffer = new std::uint8_t[size];

    std::uint8_t* data = buffer;
    const std::uint8_t head[] = "mock head... ";
    size_t headSize = sizeof(head) - 1;
    const std::uint8_t tail[] = "... mock tail";
    size_t tailSize = sizeof(tail) - 1;
    const std::uint8_t test_data[] = "test\0 data! ";
    size_t test_data_size = sizeof(test_data) - 1;

    memcpy(data, head, headSize);
    data += headSize;

    size_t times = (size - headSize - tailSize) / test_data_size;
    for (size_t i = 0; i < times; ++i) {
        memcpy(data, test_data, test_data_size);
        data += test_data_size;
    }

    size_t remainder = (size - headSize - tailSize) % test_data_size;
    if (remainder != 0) {
        memset(data, '.', remainder);
        data += remainder;
    }

    memcpy(data, tail, tailSize);
    return buffer;
}

void createFile(std::fstream& file, const char* filename, size_t size)
{
    std::uint8_t* buffer = newMockData(size);

    file.open(filename, std::ios::out | std::ios::binary);
    if (!file.is_open()) {
        throw std::runtime_error("file not open");
    }

    file.write(reinterpret_cast<char*>(buffer), size);
    file.close();

    delete[] buffer;
}

void getScreenShape(std::int32_t& x, std::int32_t& y, std::int32_t& w, std::int32_t& h)
{
    x = 0;
    y = 0;
    w = 1;
    h = 1;
}

void getCursorPos(std::int32_t& x, std::int32_t& y)
{
    x = 0;
    y = 0;
}

} // namespace inputleap

#endif // WINAPI_CARBON
