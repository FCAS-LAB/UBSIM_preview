/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#include <cstdint>

#include <gtest/gtest.h>

#include <adapter/message/message_header.h>

namespace {

using ubsim::MessageControl;
using ubsim::MessageOwner;
using ubsim::ProtocolId;
using ubsim::ToString;
using ubsim::ToUnderlying;

TEST(ChannelHeaderTest, ToUnderlyingReturnsEnumUnderlyingValue)
{
    EXPECT_EQ(ToUnderlying(ProtocolId::kBase), static_cast<uint16_t>(0x00));
    EXPECT_EQ(ToUnderlying(ProtocolId::kMemory), static_cast<uint16_t>(0x01));
    EXPECT_EQ(ToUnderlying(MessageControl::kSync), static_cast<uint8_t>(0x01));
    EXPECT_EQ(ToUnderlying(MessageOwner::kConsumer), static_cast<uint8_t>(0x01));
}

TEST(ChannelHeaderTest, ToStringReturnsKnownProtocolNames)
{
    EXPECT_STREQ(ToString(ProtocolId::kBase), "base");
    EXPECT_STREQ(ToString(ProtocolId::kMemory), "memory");
}

TEST(ChannelHeaderTest, ToStringReturnsKnownControlNames)
{
    EXPECT_STREQ(ToString(MessageControl::kPayload), "payload");
    EXPECT_STREQ(ToString(MessageControl::kSync), "sync");
    EXPECT_STREQ(ToString(MessageControl::kTerminate), "terminate");
}

TEST(ChannelHeaderTest, ToStringReturnsKnownOwnerNames)
{
    EXPECT_STREQ(ToString(MessageOwner::kProducer), "producer");
    EXPECT_STREQ(ToString(MessageOwner::kConsumer), "consumer");
}

TEST(ChannelHeaderTest, ToStringReturnsUnknownForUnexpectedEnumValues)
{
    EXPECT_STREQ(ToString(static_cast<ProtocolId>(99)), "unknown");
    EXPECT_STREQ(ToString(static_cast<MessageControl>(99)), "unknown");
    EXPECT_STREQ(ToString(static_cast<MessageOwner>(99)), "unknown");
}

}  // namespace
