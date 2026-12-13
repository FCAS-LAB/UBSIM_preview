/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "mem_common.h"

namespace {

TEST(MemoryCommonTests, ParseTraceLineParsesWriteWithPayload)
{
    ubsim::common::MemRequest req;
    bool shouldSkip = false;

    ASSERT_TRUE(ubsim::common::ParseTraceLine("100,write,0x20,4,0x01_02:03-04", 3, 7, &req, &shouldSkip));
    EXPECT_FALSE(shouldSkip);
    EXPECT_EQ(req.reqId, 7U);
    EXPECT_EQ(req.launchTimestamp, 100U);
    EXPECT_EQ(req.addr, 0x20U);
    EXPECT_EQ(req.len, 4U);
    EXPECT_EQ(req.type, ubsim::kMemWriteReq);
    EXPECT_EQ(req.data, (std::vector<uint8_t>{0x01, 0x02, 0x03, 0x04}));
}

TEST(MemoryCommonTests, ParseTraceLineAcceptsHeaderAndComment)
{
    ubsim::common::MemRequest req;
    bool shouldSkip = false;

    ASSERT_TRUE(ubsim::common::ParseTraceLine("timestamp_ps,op,addr,len,data_hex", 1, 1, &req, &shouldSkip));
    EXPECT_TRUE(shouldSkip);

    shouldSkip = false;
    ASSERT_TRUE(ubsim::common::ParseTraceLine("# comment", 2, 1, &req, &shouldSkip));
    EXPECT_TRUE(shouldSkip);
}

TEST(MemoryCommonTests, ParseTraceLineRejectsInvalidPayload)
{
    ubsim::common::MemRequest req;
    bool shouldSkip = false;

    ASSERT_FALSE(ubsim::common::ParseTraceLine("100,write,0x20,4,0x0102", 4, 7, &req, &shouldSkip));
}

TEST(MemoryCommonTests, FillPatternAndHexSnippetWork)
{
    std::vector<uint8_t> payload(4U);
    ubsim::common::FillPattern(&payload, 0x10U);
    EXPECT_EQ(payload, (std::vector<uint8_t>{0x10, 0x11, 0x12, 0x13}));

    const std::string text = ubsim::common::HexSnippet(payload.data(), payload.size(), 3U);
    EXPECT_EQ(text, "10 11 12 ...");
}

}  // namespace
