/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#include <gtest/gtest.h>

#include <adapter/message/memory_message.h>

namespace {

using ubsim::MemMessage;
using ubsim::MemMessageType;
using ubsim::MessageControl;

TEST(MemoryMessageTest, TypeAndControlHelpersWork)
{
    MemMessage msg{};

    msg.setType(MemMessageType::kWriteReq);
    msg.setControl(MessageControl::kPayload);

    EXPECT_EQ(msg.getType(), MemMessageType::kWriteReq);
    EXPECT_EQ(msg.control(), MessageControl::kPayload);
    EXPECT_FALSE(msg.isSync());
    EXPECT_FALSE(msg.isTerminate());

    msg.setControl(MessageControl::kSync);
    EXPECT_TRUE(msg.isSync());

    msg.setControl(MessageControl::kTerminate);
    EXPECT_TRUE(msg.isTerminate());
}

TEST(MemoryMessageTest, PayloadBytesReturnsLengthOnlyForPayloadTypes)
{
    MemMessage msg{};
    msg.lengthBytes = 128;

    msg.setType(MemMessageType::kWriteReq);
    EXPECT_EQ(msg.payloadBytes(), 128u);

    msg.setType(MemMessageType::kWritePosted);
    EXPECT_EQ(msg.payloadBytes(), 128u);

    msg.setType(MemMessageType::kReadResp);
    EXPECT_EQ(msg.payloadBytes(), 128u);

    msg.setType(MemMessageType::kReadReq);
    EXPECT_EQ(msg.payloadBytes(), 0u);

    msg.setType(MemMessageType::kWriteResp);
    EXPECT_EQ(msg.payloadBytes(), 0u);

    msg.setType(MemMessageType::kErrorResp);
    EXPECT_EQ(msg.payloadBytes(), 0u);
}

TEST(MemoryMessageTest, PayloadBytesReturnsZeroForUnknownType)
{
    MemMessage msg{};
    msg.lengthBytes = 256;
    msg.header.messageType = 0xFFFF;

    EXPECT_EQ(msg.payloadBytes(), 0u);
    EXPECT_FALSE(msg.hasPayload());
}

}  // namespace
