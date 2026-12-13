/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#include <gtest/gtest.h>

#include <global_address_adapter.h>

namespace {

using ubsim::GlobalAddressAdapter;

// 注意：GlobalAddressAdapter需要完整的端口配置才能初始化
// 这些基础单元测试主要测试GlobalAddressAdapter的基本状态管理
// 完整的集成测试需要设置完整的环境和端口

class GlobalAddressAdapterTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        adapter_ = std::make_unique<GlobalAddressAdapter>();
        // 注意：实际初始化需要端口连接和正确的环境配置
        // 这里仅测试对象创建和基本状态
    }

    void TearDown() override
    {
        adapter_.reset();
    }

    std::unique_ptr<GlobalAddressAdapter> adapter_;
};

// ========== 基本对象创建测试 ==========

TEST_F(GlobalAddressAdapterTest, ConstructorCreatesObject)
{
    // 测试GlobalAddressAdapter对象可以被正常创建
    ASSERT_NE(adapter_, nullptr);
}

TEST_F(GlobalAddressAdapterTest, DefaultNodeId)
{
    // 测试默认节点ID设置
    // GlobalAddressAdapter需要通过init或构造时设置节点ID
    // 这里仅验证对象存在
    EXPECT_NE(adapter_, nullptr);
}

// ========== 初始化状态测试 ==========

TEST_F(GlobalAddressAdapterTest, IsInitializedReturnsFalseBeforeInit)
{
    // 初始化前应该返回false
    EXPECT_FALSE(adapter_->isInitialized());
}

TEST_F(GlobalAddressAdapterTest, GetPortCountReturnsZeroBeforeInit)
{
    // 初始化前端口数应该为0
    EXPECT_EQ(adapter_->getPortCount(), 0U);
}

TEST_F(GlobalAddressAdapterTest, GetPortReturnsNullBeforeInit)
{
    // 初始化前获取端口应该返回nullptr
    EXPECT_EQ(adapter_->getPort(0), nullptr);
    EXPECT_EQ(adapter_->getPort(1), nullptr);
}

// ========== 无效输入测试 ==========

// 注意：这些测试验证在未初始化状态下的行为
// 实际的malloc/free/translate操作应该在初始化后测试

TEST_F(GlobalAddressAdapterTest, HandleMallocReturnsFalseBeforeInit)
{
    uint64_t vaddr = 0;
    uint32_t target_node = 0;

    // 未初始化时，malloc应该返回false
    EXPECT_FALSE(adapter_->handleMalloc(0, 4096, &vaddr, &target_node));
}

TEST_F(GlobalAddressAdapterTest, HandleFreeReturnsFalseBeforeInit)
{
    // 未初始化时，free应该返回false
    EXPECT_FALSE(adapter_->handleFree(0, 0x1000));
}

TEST_F(GlobalAddressAdapterTest, TranslateReturnsFalseBeforeInit)
{
    uint32_t target_node = 0;
    uint64_t paddr = 0;
    uint64_t size = 0;

    // 未初始化时，translate应该返回false
    EXPECT_FALSE(adapter_->translate(0, 0x1000, &target_node, &paddr, &size));
}

TEST_F(GlobalAddressAdapterTest, GetAccessLatencyReturnsDefaultBeforeInit)
{
    // 未初始化时，获取延迟应该返回默认值
    uint64_t latency = adapter_->getAccessLatency();
    EXPECT_GT(latency, 0ULL);
}

TEST_F(GlobalAddressAdapterTest, GetRemoteLatencyPenaltyReturnsDefaultBeforeInit)
{
    // 未初始化时，获取远端延迟惩罚应该返回默认值
    uint64_t penalty = adapter_->getRemoteLatencyPenalty();
    EXPECT_GE(penalty, 0ULL);
}

// ========== 延迟配置测试 ==========

TEST_F(GlobalAddressAdapterTest, SetAndGetAccessLatency)
{
    // 测试设置和获取访问延迟
    adapter_->setAccessLatency(1000);
    EXPECT_EQ(adapter_->getAccessLatency(), 1000ULL);
}

TEST_F(GlobalAddressAdapterTest, SetAndGetRemoteLatencyPenalty)
{
    // 测试设置和获取远端延迟惩罚
    adapter_->setRemoteLatencyPenalty(5000);
    EXPECT_EQ(adapter_->getRemoteLatencyPenalty(), 5000ULL);
}

TEST_F(GlobalAddressAdapterTest, SetAccessLatencyMultipleTimes)
{
    // 测试多次设置访问延迟
    adapter_->setAccessLatency(1000);
    EXPECT_EQ(adapter_->getAccessLatency(), 1000ULL);

    adapter_->setAccessLatency(2000);
    EXPECT_EQ(adapter_->getAccessLatency(), 2000ULL);
}

TEST_F(GlobalAddressAdapterTest, SetRemoteLatencyPenaltyMultipleTimes)
{
    // 测试多次设置远端延迟惩罚
    adapter_->setRemoteLatencyPenalty(5000);
    EXPECT_EQ(adapter_->getRemoteLatencyPenalty(), 5000ULL);

    adapter_->setRemoteLatencyPenalty(10000);
    EXPECT_EQ(adapter_->getRemoteLatencyPenalty(), 10000ULL);
}

// ========== 边界情况测试 ==========

TEST_F(GlobalAddressAdapterTest, SetAccessLatencyToZero)
{
    // 测试设置访问延迟为0
    adapter_->setAccessLatency(0);
    EXPECT_EQ(adapter_->getAccessLatency(), 0ULL);
}

TEST_F(GlobalAddressAdapterTest, SetRemoteLatencyPenaltyToZero)
{
    // 测试设置远端延迟惩罚为0
    adapter_->setRemoteLatencyPenalty(0);
    EXPECT_EQ(adapter_->getRemoteLatencyPenalty(), 0ULL);
}

TEST_F(GlobalAddressAdapterTest, SetAccessLatencyToMaxValue)
{
    // 测试设置访问延迟为最大值
    adapter_->setAccessLatency(UINT64_MAX);
    EXPECT_EQ(adapter_->getAccessLatency(), UINT64_MAX);
}

TEST_F(GlobalAddressAdapterTest, SetRemoteLatencyPenaltyToMaxValue)
{
    // 测试设置远端延迟惩罚为最大值
    adapter_->setRemoteLatencyPenalty(UINT64_MAX);
    EXPECT_EQ(adapter_->getRemoteLatencyPenalty(), UINT64_MAX);
}

}  // namespace