/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#include <gtest/gtest.h>

#include <adapter/message/memory_message_names.h>

namespace {

using ubsim::MemMessageType;
using ubsim::MessageTypeName;
using ubsim::ProtocolId;
using ubsim::ToString;

TEST(MemoryMessageNamesTest, ToStringReturnsKnownNames)
{
    EXPECT_STREQ(ToString(MemMessageType::kReadReq), "mem_read_req");
    EXPECT_STREQ(ToString(MemMessageType::kWriteReq), "mem_write_req");
    EXPECT_STREQ(ToString(MemMessageType::kWritePosted), "mem_write_posted");
    EXPECT_STREQ(ToString(MemMessageType::kReadResp), "mem_read_resp");
    EXPECT_STREQ(ToString(MemMessageType::kWriteResp), "mem_write_resp");
    EXPECT_STREQ(ToString(MemMessageType::kErrorResp), "mem_error_resp");
}

TEST(MemoryMessageNamesTest, ToStringReturnsUnknownForUnexpectedType)
{
    EXPECT_STREQ(ToString(static_cast<MemMessageType>(0xFFFF)), "unknown");
}

TEST(MemoryMessageNamesTest, MessageTypeNameRespectsProtocol)
{
    EXPECT_STREQ(MessageTypeName(ProtocolId::kMemory, static_cast<uint16_t>(MemMessageType::kReadReq)), "mem_read_req");
    EXPECT_STREQ(MessageTypeName(ProtocolId::kBase, static_cast<uint16_t>(MemMessageType::kReadReq)), "unknown");
}

}  // namespace
