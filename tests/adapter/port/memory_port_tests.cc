/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#include <cstdint>
#include <deque>
#include <memory>
#include <vector>

#include <gtest/gtest.h>

#include <adapter/channel/channel_iface.h>
#include <adapter/message/memory_message.h>
#include <adapter/port/memory_port.h>

namespace {

using ubsim::Channel;
using ubsim::ChannelParams;
using ubsim::MemMessage;
using ubsim::MemMessageType;
using ubsim::MemPort;
using ubsim::MessageControl;
using ubsim::MessageHeader;
using ubsim::PortParams;
using ubsim::ProtocolId;
using ubsim::ReceiveStatus;
using ubsim::SyncMode;

struct TestMemMessage {
    MessageHeader header{};
    uint64_t requestId = 0;
    uint64_t address = 0;
    uint32_t lengthBytes = 0;
    uint16_t sourceId = 0;
    uint16_t targetId = 0;
    uint8_t payload[32]{};
};

class FakeChannel : public Channel {
public:
    bool init(const ChannelParams& params) override
    {
        initCalled = true;
        initParams = params;
        return initResult;
    }

    MessageHeader* receive(uint64_t) override
    {
        if (rxQueue.empty()) {
            receivedBytes = 0;
            return nullptr;
        }
        currentRx = rxQueue.front();
        rxQueue.pop_front();
        receivedBytes = sizeof(TestMemMessage);
        return &currentRx.header;
    }

    size_t receiveBytes() const override
    {
        return receivedBytes;
    }

    MessageHeader* allocate_send_buffer(uint64_t timestamp) override
    {
        if (!allocateSuccess) {
            return nullptr;
        }
        allocated.header.timestamp = timestamp;
        return &allocated.header;
    }

    bool send(MessageHeader* msg) override
    {
        if (msg == nullptr || !sendSuccess) {
            return false;
        }
        sendCalled = true;
        const auto* typed = reinterpret_cast<const TestMemMessage*>(msg);
        sentMessages.push_back(*typed);
        return true;
    }

    size_t messageBytes() const override
    {
        return sizeof(TestMemMessage);
    }

    bool initCalled = false;
    bool initResult = true;
    bool allocateSuccess = true;
    bool sendSuccess = true;
    bool sendCalled = false;
    size_t receivedBytes = 0;
    ChannelParams initParams{};
    std::deque<TestMemMessage> rxQueue{};
    std::vector<TestMemMessage> sentMessages{};

private:
    TestMemMessage allocated{};
    TestMemMessage currentRx{};
};

std::unique_ptr<FakeChannel> MakeChannel(FakeChannel** raw)
{
    auto channel = std::make_unique<FakeChannel>();
    *raw = channel.get();
    return channel;
}

PortParams MakeParams(SyncMode mode)
{
    PortParams params;
    params.name = "mem";
    params.channel.zmqEndpoint = "inproc://mem";
    params.channel.zmqMode = "bind";
    params.channel.linkLatency = 100;
    params.channel.syncInterval = 50;
    params.channel.syncMode = mode;
    return params;
}

TEST(MemoryPortTest, SendSetsMemoryProtocolAndPayloadControl)
{
    MemPort port;
    FakeChannel* channel = nullptr;
    ASSERT_TRUE(port.init(MakeParams(SyncMode::kRequired), MakeChannel(&channel)));

    MemMessage* msg = port.allocate_send_buffer(77);
    ASSERT_NE(msg, nullptr);
    msg->setType(MemMessageType::kReadReq);
    msg->setControl(MessageControl::kTerminate);

    ASSERT_TRUE(port.send(msg));

    ASSERT_TRUE(channel->sendCalled);
    ASSERT_EQ(channel->sentMessages.size(), 1u);
    EXPECT_EQ(channel->sentMessages[0].header.protocolId, ProtocolId::kMemory);
    EXPECT_EQ(channel->sentMessages[0].header.control, MessageControl::kPayload);
}

TEST(MemoryPortTest, ReceiveReturnsTypedMessage)
{
    MemPort port;
    FakeChannel* channel = nullptr;
    ASSERT_TRUE(port.init(MakeParams(SyncMode::kRequired), MakeChannel(&channel)));

    TestMemMessage incoming{};
    incoming.header.timestamp = 10;
    incoming.header.protocolId = ProtocolId::kMemory;
    incoming.header.messageType = static_cast<uint16_t>(MemMessageType::kReadResp);
    channel->rxQueue.push_back(incoming);

    ReceiveStatus status = ReceiveStatus::kEmpty;
    MemMessage* msg = port.receive(10, &status);

    ASSERT_NE(msg, nullptr);
    EXPECT_EQ(status, ReceiveStatus::kMessage);
    EXPECT_EQ(msg->getType(), MemMessageType::kReadResp);
}

TEST(MemoryPortTest, EmitSyncDisabledDoesNotSend)
{
    MemPort port;
    FakeChannel* channel = nullptr;
    ASSERT_TRUE(port.init(MakeParams(SyncMode::kDisabled), MakeChannel(&channel)));

    EXPECT_TRUE(port.emitSync(100));
    EXPECT_FALSE(channel->sendCalled);
}

TEST(MemoryPortTest, EmitSyncRequiredHonorsInterval)
{
    MemPort port;
    FakeChannel* channel = nullptr;
    ASSERT_TRUE(port.init(MakeParams(SyncMode::kRequired), MakeChannel(&channel)));

    EXPECT_TRUE(port.emitSync(100));
    EXPECT_TRUE(port.emitSync(120));
    EXPECT_TRUE(port.emitSync(160));

    ASSERT_EQ(channel->sentMessages.size(), 2u);
    EXPECT_EQ(channel->sentMessages[0].header.timestamp, 100u);
    EXPECT_EQ(channel->sentMessages[1].header.timestamp, 160u);
    EXPECT_EQ(channel->sentMessages[0].header.control, MessageControl::kSync);
}

TEST(MemoryPortTest, EmitSyncFailsWhenAllocationFails)
{
    MemPort port;
    FakeChannel* channel = nullptr;
    ASSERT_TRUE(port.init(MakeParams(SyncMode::kRequired), MakeChannel(&channel)));
    channel->allocateSuccess = false;

    EXPECT_FALSE(port.emitSync(100));
}

TEST(MemoryPortTest, SendReturnsFalseWhenChannelSendFails)
{
    MemPort port;
    FakeChannel* channel = nullptr;
    ASSERT_TRUE(port.init(MakeParams(SyncMode::kRequired), MakeChannel(&channel)));

    MemMessage* msg = port.allocate_send_buffer(77);
    ASSERT_NE(msg, nullptr);
    channel->sendSuccess = false;

    EXPECT_FALSE(port.send(msg));
}

TEST(MemoryPortTest, SendRejectsNullMessage)
{
    MemPort port;
    FakeChannel* channel = nullptr;
    ASSERT_TRUE(port.init(MakeParams(SyncMode::kRequired), MakeChannel(&channel)));

    EXPECT_FALSE(port.send(nullptr));
}

}  // namespace
