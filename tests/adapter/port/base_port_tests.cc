/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#include <cstdint>
#include <deque>
#include <memory>
#include <vector>

#include <gtest/gtest.h>

#include <adapter/channel/channel_iface.h>
#include <adapter/port/base_port.h>

namespace {

using ubsim::BasePort;
using ubsim::Channel;
using ubsim::ChannelParams;
using ubsim::MessageControl;
using ubsim::MessageHeader;
using ubsim::MessageOwner;
using ubsim::PortParams;
using ubsim::ProtocolId;
using ubsim::ReceiveStatus;
using ubsim::SyncMode;

class FakeChannel : public Channel {
public:
    bool init(const ChannelParams& params) override
    {
        initCalled = true;
        receivedInitParams = params;
        return initResult;
    }

    MessageHeader* receive(uint64_t timestamp) override
    {
        lastReceiveTimestamp = timestamp;
        if (rxQueue.empty()) {
            currentReceiveBytes = 0;
            return nullptr;
        }
        currentReceived = rxQueue.front();
        rxQueue.pop_front();
        currentReceiveBytes = (receiveBytesOverride == 0) ? sizeof(MessageHeader) : receiveBytesOverride;
        return &currentReceived;
    }

    size_t receiveBytes() const override
    {
        return currentReceiveBytes;
    }

    MessageHeader* allocate_send_buffer(uint64_t timestamp) override
    {
        allocateCalled = true;
        allocateTimestamp = timestamp;
        allocated.timestamp = timestamp;
        return &allocated;
    }

    bool send(MessageHeader* msg) override
    {
        if (msg == nullptr) {
            return false;
        }
        sendCalled = true;
        sentMessages.push_back(*msg);
        return true;
    }

    size_t messageBytes() const override
    {
        return messageBytesOverride;
    }

    bool initResult = true;
    bool initCalled = false;
    bool allocateCalled = false;
    bool sendCalled = false;
    uint64_t allocateTimestamp = 0;
    uint64_t lastReceiveTimestamp = 0;
    size_t currentReceiveBytes = 0;
    size_t receiveBytesOverride = 0;
    size_t messageBytesOverride = sizeof(MessageHeader);
    ChannelParams receivedInitParams{};
    std::vector<MessageHeader> sentMessages{};
    std::deque<MessageHeader> rxQueue{};

private:
    MessageHeader allocated{};
    MessageHeader currentReceived{};
};

std::unique_ptr<FakeChannel> MakeChannel(FakeChannel** raw)
{
    auto channel = std::make_unique<FakeChannel>();
    *raw = channel.get();
    return channel;
}

MessageHeader MakePayload(uint64_t timestamp)
{
    MessageHeader header{};
    header.timestamp = timestamp;
    header.protocolId = ProtocolId::kBase;
    header.messageType = 0;
    header.control = MessageControl::kPayload;
    header.owner = MessageOwner::kProducer;
    return header;
}

PortParams DefaultParams()
{
    PortParams params;
    params.name = "p0";
    params.channel.zmqEndpoint = "inproc://p0";
    params.channel.zmqMode = "bind";
    params.channel.linkLatency = 100;
    params.channel.syncInterval = 100;
    params.channel.syncMode = SyncMode::kRequired;
    return params;
}

class BasePortTest : public ::testing::Test {
protected:
    BasePort port;
    FakeChannel* channelRaw = nullptr;
};

TEST_F(BasePortTest, InitRejectsInvalidTiming)
{
    PortParams params = DefaultParams();
    params.channel.linkLatency = 10;
    params.channel.syncInterval = 20;

    EXPECT_FALSE(port.init(params, MakeChannel(&channelRaw)));
}

TEST_F(BasePortTest, InitRejectsNullChannel)
{
    EXPECT_FALSE(port.init(DefaultParams(), nullptr));
}

TEST_F(BasePortTest, InitPropagatesChannelInitFailure)
{
    auto channel = MakeChannel(&channelRaw);
    channel->initResult = false;

    EXPECT_FALSE(port.init(DefaultParams(), std::move(channel)));
}

TEST_F(BasePortTest, InitForwardsParamsToChannel)
{
    PortParams params = DefaultParams();
    params.name = "port-under-test";

    ASSERT_TRUE(port.init(params, MakeChannel(&channelRaw)));
    ASSERT_NE(channelRaw, nullptr);

    EXPECT_TRUE(channelRaw->initCalled);
    EXPECT_EQ(channelRaw->receivedInitParams.zmqEndpoint, params.channel.zmqEndpoint);
}

TEST_F(BasePortTest, ReceiveFutureMessageQueuesUntilSafeTimestamp)
{
    ASSERT_TRUE(port.init(DefaultParams(), MakeChannel(&channelRaw)));
    ASSERT_NE(channelRaw, nullptr);

    channelRaw->rxQueue.push_back(MakePayload(120));

    ReceiveStatus firstStatus = ReceiveStatus::kMessage;
    MessageHeader* first = port.receive(100, &firstStatus);
    EXPECT_EQ(first, nullptr);
    EXPECT_EQ(firstStatus, ReceiveStatus::kPendingFuture);

    ReceiveStatus secondStatus = ReceiveStatus::kEmpty;
    MessageHeader* second = port.receive(120, &secondStatus);
    ASSERT_NE(second, nullptr);
    EXPECT_EQ(secondStatus, ReceiveStatus::kMessage);
    EXPECT_EQ(second->timestamp, 120u);
}

TEST_F(BasePortTest, ReceiveFutureMessageReturnsDirectlyWhenSyncDisabled)
{
    PortParams params = DefaultParams();
    params.channel.syncMode = SyncMode::kDisabled;
    ASSERT_TRUE(port.init(params, MakeChannel(&channelRaw)));
    ASSERT_NE(channelRaw, nullptr);

    channelRaw->rxQueue.push_back(MakePayload(120));

    ReceiveStatus status = ReceiveStatus::kEmpty;
    MessageHeader* msg = port.receive(100, &status);
    ASSERT_NE(msg, nullptr);
    EXPECT_EQ(status, ReceiveStatus::kMessage);
    EXPECT_EQ(msg->timestamp, 120u);
}

TEST_F(BasePortTest, ReceiveReturnsPendingFutureWithoutStatusPointer)
{
    ASSERT_TRUE(port.init(DefaultParams(), MakeChannel(&channelRaw)));
    channelRaw->rxQueue.push_back(MakePayload(300));

    EXPECT_EQ(port.receive(100, nullptr), nullptr);
}

TEST_F(BasePortTest, ReceiveReturnsEmptyWhenNoMessage)
{
    ASSERT_TRUE(port.init(DefaultParams(), MakeChannel(&channelRaw)));

    ReceiveStatus status = ReceiveStatus::kMessage;
    MessageHeader* msg = port.receive(100, &status);

    EXPECT_EQ(msg, nullptr);
    EXPECT_EQ(status, ReceiveStatus::kEmpty);
}

TEST_F(BasePortTest, ReceiveRejectsInvalidReceivedSize)
{
    ASSERT_TRUE(port.init(DefaultParams(), MakeChannel(&channelRaw)));
    ASSERT_NE(channelRaw, nullptr);

    channelRaw->rxQueue.push_back(MakePayload(80));
    channelRaw->receiveBytesOverride = sizeof(MessageHeader) - 1;

    ReceiveStatus status = ReceiveStatus::kMessage;
    MessageHeader* msg = port.receive(100, &status);

    EXPECT_EQ(msg, nullptr);
    EXPECT_EQ(status, ReceiveStatus::kEmpty);
}

TEST_F(BasePortTest, ReceiveRejectsMessageLargerThanConfiguredMax)
{
    ASSERT_TRUE(port.init(DefaultParams(), MakeChannel(&channelRaw)));
    ASSERT_NE(channelRaw, nullptr);

    channelRaw->rxQueue.push_back(MakePayload(80));
    channelRaw->messageBytesOverride = sizeof(MessageHeader);
    channelRaw->receiveBytesOverride = sizeof(MessageHeader) + 1;

    ReceiveStatus status = ReceiveStatus::kMessage;
    MessageHeader* msg = port.receive(100, &status);

    EXPECT_EQ(msg, nullptr);
    EXPECT_EQ(status, ReceiveStatus::kEmpty);
}

TEST_F(BasePortTest, SendForwardsMessageToChannel)
{
    ASSERT_TRUE(port.init(DefaultParams(), MakeChannel(&channelRaw)));
    ASSERT_NE(channelRaw, nullptr);

    MessageHeader msg = MakePayload(77);
    EXPECT_TRUE(port.send(&msg));

    ASSERT_TRUE(channelRaw->sendCalled);
    ASSERT_EQ(channelRaw->sentMessages.size(), 1u);
    EXPECT_EQ(channelRaw->sentMessages.front().timestamp, 77u);
}

TEST_F(BasePortTest, SendRejectsNullMessage)
{
    ASSERT_TRUE(port.init(DefaultParams(), MakeChannel(&channelRaw)));

    EXPECT_FALSE(port.send(nullptr));
}

TEST_F(BasePortTest, ReceivePendingMessageDoesNotPullAgainBeforeDelivery)
{
    ASSERT_TRUE(port.init(DefaultParams(), MakeChannel(&channelRaw)));
    ASSERT_NE(channelRaw, nullptr);

    channelRaw->rxQueue.push_back(MakePayload(120));

    ReceiveStatus firstStatus = ReceiveStatus::kEmpty;
    EXPECT_EQ(port.receive(100, &firstStatus), nullptr);
    EXPECT_EQ(firstStatus, ReceiveStatus::kPendingFuture);

    channelRaw->rxQueue.push_back(MakePayload(999));

    ReceiveStatus secondStatus = ReceiveStatus::kEmpty;
    MessageHeader* msg = port.receive(120, &secondStatus);
    ASSERT_NE(msg, nullptr);
    EXPECT_EQ(secondStatus, ReceiveStatus::kMessage);
    EXPECT_EQ(msg->timestamp, 120u);
}

}  // namespace
