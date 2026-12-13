/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#include <gtest/gtest.h>

#include <ummu_decoder.h>

namespace {

using ubsim::UmmuDecoder;
using ubsim::MemMessage;
using ubsim::MemMessageType;
using ubsim::MessageControl;

constexpr uint32_t TEST_NODE_ID = 0;

class UmmuDecoderTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        decoder_ = std::make_unique<UmmuDecoder>(TEST_NODE_ID);
        // 注意：实际初始化需要端口连接，这里仅测试基本接口
    }

    void TearDown() override
    {
        decoder_.reset();
    }

    std::unique_ptr<UmmuDecoder> decoder_;
};

// ========== 初始化测试 ==========

TEST_F(UmmuDecoderTest, ConstructorWithValidNodeId)
{
    UmmuDecoder decoder(1);
    EXPECT_EQ(decoder.nodeId(), 1U);
}

TEST_F(UmmuDecoderTest, InitialStateIsNotInitialized)
{
    EXPECT_FALSE(decoder_->isInitialized());
}

TEST_F(UmmuDecoderTest, NodeIdReturnsCorrectValue)
{
    EXPECT_EQ(decoder_->nodeId(), TEST_NODE_ID);
}

// ========== 缓存管理测试 ==========

TEST_F(UmmuDecoderTest, CacheEmptyInitially)
{
    EXPECT_EQ(decoder_->cacheSize(), 0ULL);
}

TEST_F(UmmuDecoderTest, UpdateCacheAddsEntry)
{
    decoder_->updateCache(0x1000, 0, 0x2000, 4096);
    EXPECT_EQ(decoder_->cacheSize(), 1ULL);
}

TEST_F(UmmuDecoderTest, QueryCacheFindsExistingEntry)
{
    uint32_t target_node = 0;
    uint64_t paddr = 0;
    uint64_t size = 0;

    decoder_->updateCache(0x1000, 0, 0x2000, 4096);

    EXPECT_TRUE(decoder_->queryCache(0x1000, &target_node, &paddr, &size));
    EXPECT_EQ(target_node, 0U);
    EXPECT_EQ(paddr, 0x2000ULL);
    EXPECT_EQ(size, 4096ULL);
}

TEST_F(UmmuDecoderTest, QueryCacheReturnsFalseForNonExistentEntry)
{
    uint32_t target_node = 0;
    uint64_t paddr = 0;
    uint64_t size = 0;

    EXPECT_FALSE(decoder_->queryCache(0x1000, &target_node, &paddr, &size));
}

TEST_F(UmmuDecoderTest, QueryCacheWithPageAlignedAddress)
{
    uint32_t target_node = 0;
    uint64_t paddr = 0;
    uint64_t size = 0;

    // 更新缓存时使用页对齐地址
    decoder_->updateCache(0x1000, 0, 0x2000, 4096);

    // 查询同一页内不同偏移的地址
    EXPECT_TRUE(decoder_->queryCache(0x1ABC, &target_node, &paddr, &size));
}

TEST_F(UmmuDecoderTest, ClearCacheRemovesAllEntries)
{
    decoder_->updateCache(0x1000, 0, 0x2000, 4096);
    decoder_->updateCache(0x2000, 1, 0x3000, 4096);

    EXPECT_EQ(decoder_->cacheSize(), 2ULL);

    decoder_->clearCache();

    EXPECT_EQ(decoder_->cacheSize(), 0ULL);
}

TEST_F(UmmuDecoderTest, MultipleCacheEntries)
{
    decoder_->updateCache(0x1000, 0, 0x2000, 4096);
    decoder_->updateCache(0x2000, 1, 0x3000, 4096);
    decoder_->updateCache(0x3000, 2, 0x4000, 4096);

    EXPECT_EQ(decoder_->cacheSize(), 3ULL);
}

// ========== 本地/远端访问判断测试 ==========

TEST_F(UmmuDecoderTest, IsLocalAccessReturnsTrueForSameNode)
{
    EXPECT_TRUE(decoder_->isLocalAccess(TEST_NODE_ID));
}

TEST_F(UmmuDecoderTest, IsLocalAccessReturnsFalseForDifferentNode)
{
    EXPECT_FALSE(decoder_->isLocalAccess(TEST_NODE_ID + 1));
}

TEST_F(UmmuDecoderTest, IsLocalAccessWithNodeZero)
{
    UmmuDecoder test_decoder(0);
    EXPECT_TRUE(test_decoder.isLocalAccess(0U));
    EXPECT_FALSE(test_decoder.isLocalAccess(1U));
}

// ========== 时间戳管理测试 ==========

TEST_F(UmmuDecoderTest, CurrentTimestampInitiallyZero)
{
    EXPECT_EQ(decoder_->currentTimestamp(), 0ULL);
}

// ========== 端口相关测试 ==========

TEST_F(UmmuDecoderTest, GetPortWithUnregisteredType)
{
    // 普通PortType应该在getPort之前注册
    auto port = decoder_->getPort(static_cast<ubsim::PortType>(999));
    EXPECT_EQ(port, nullptr);
}

// ========== 地址翻译测试（基础功能）==========

TEST_F(UmmuDecoderTest, TranslateWithEmptyCache)
{
    uint32_t target_node = 0;
    uint64_t paddr = 0;
    uint64_t size = 0;

    // 空缓存时，translate应该返回false（需要查询GA）
    // 由于没有实际初始化端口，这里测试基本返回值
    bool result = decoder_->translate(nullptr, 0x1000, &target_node, &paddr, &size);
    // 预期：由于缓存为空，会尝试查询GA，但端口未初始化，返回false
    EXPECT_FALSE(result);
}

TEST_F(UmmuDecoderTest, TranslateWithCacheHit)
{
    uint32_t target_node = 0;
    uint64_t paddr = 0;
    uint64_t size = 0;

    // 先更新缓存
    decoder_->updateCache(0x1000, TEST_NODE_ID, 0x2000, 4096);

    // 由于没有实际内存消息，这里测试缓存查询
    bool cache_hit = decoder_->queryCache(0x1000, &target_node, &paddr, &size);
    EXPECT_TRUE(cache_hit);
}

// ========== 边界情况测试 ==========

TEST_F(UmmuDecoderTest, CacheWithZeroVaddr)
{
    decoder_->updateCache(0x0, 0, 0x1000, 4096);
    EXPECT_EQ(decoder_->cacheSize(), 1ULL);
}

TEST_F(UmmuDecoderTest, CacheWithLargeSize)
{
    uint64_t large_size = 1024ULL * 1024ULL * 1024ULL;  // 1GB
    decoder_->updateCache(0x1000, 0, 0x2000, large_size);

    uint32_t target_node = 0;
    uint64_t paddr = 0;
    uint64_t size = 0;

    EXPECT_TRUE(decoder_->queryCache(0x1000, &target_node, &paddr, &size));
    EXPECT_EQ(size, large_size);
}

TEST_F(UmmuDecoderTest, IsLocalAccessWithMaxNodeId)
{
    UmmuDecoder test_decoder(UINT32_MAX);
    EXPECT_TRUE(test_decoder.isLocalAccess(UINT32_MAX));
    EXPECT_FALSE(test_decoder.isLocalAccess(0));
}

TEST_F(UmmuDecoderTest, MultipleUpdateSameCacheKey)
{
    decoder_->updateCache(0x1000, 0, 0x2000, 4096);
    EXPECT_EQ(decoder_->cacheSize(), 1ULL);

    // 更新同一地址，应该覆盖
    decoder_->updateCache(0x1000, 1, 0x3000, 8192);
    EXPECT_EQ(decoder_->cacheSize(), 1ULL);

    uint32_t target_node = 0;
    uint64_t paddr = 0;
    uint64_t size = 0;

    EXPECT_TRUE(decoder_->queryCache(0x1000, &target_node, &paddr, &size));
    EXPECT_EQ(target_node, 1U);
    EXPECT_EQ(paddr, 0x3000ULL);
    EXPECT_EQ(size, 8192ULL);
}

// ========== 不同节点ID测试 ==========

TEST_F(UmmuDecoderTest, MultipleDecodersWithDifferentNodeIds)
{
    UmmuDecoder decoder1(0);
    UmmuDecoder decoder2(1);
    UmmuDecoder decoder3(2);

    EXPECT_EQ(decoder1.nodeId(), 0U);
    EXPECT_EQ(decoder2.nodeId(), 1U);
    EXPECT_EQ(decoder3.nodeId(), 2U);
}

TEST_F(UmmuDecoderTest, DifferentDecodersHaveIndependentCaches)
{
    UmmuDecoder decoder1(0);
    UmmuDecoder decoder2(1);

    decoder1.updateCache(0x1000, 0, 0x2000, 4096);

    EXPECT_EQ(decoder1.cacheSize(), 1ULL);
    EXPECT_EQ(decoder2.cacheSize(), 0ULL);
}

}  // namespace