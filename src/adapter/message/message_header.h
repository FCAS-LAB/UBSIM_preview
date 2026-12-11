/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */
#ifndef UBSIM_CHANNEL_HEADER_H_
#define UBSIM_CHANNEL_HEADER_H_

#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace ubsim {

/** @brief 协议族标识。 */
enum class ProtocolId : uint16_t {
    kBase = 0x00,
    kMemory = 0x01,
};

/** @brief 消息控制位类型。 */
enum class MessageControl : uint8_t {
    kPayload = 0x00,
    kSync = 0x01,
    kTerminate = 0x02,
};

/** @brief 消息缓冲区当前所有者。 */
enum class MessageOwner : uint8_t {
    kProducer = 0x00,
    kConsumer = 0x01,
};

template <typename EnumT>
constexpr auto ToUnderlying(EnumT value) -> std::underlying_type_t<EnumT>
{
    static_assert(std::is_enum_v<EnumT>, "ToUnderlying requires enum type");
    return static_cast<std::underlying_type_t<EnumT>>(value);
}

/** @brief 将协议枚举转为可读字符串，便于日志排障。 */
const char* ToString(ProtocolId protocolId);
/** @brief 将控制位枚举转为可读字符串，便于日志排障。 */
const char* ToString(MessageControl control);
/** @brief 将所有者枚举转为可读字符串，便于日志排障。 */
const char* ToString(MessageOwner owner);

/**
 * @brief UBSIM 统一消息头（固定大小）。
 *
 * @details
 * 所有协议消息都必须以该头部开头，以保障跨组件解析兼容。
 */
struct MessageHeader {
    uint64_t timestamp;  ///< 消息生效时间戳（ps）
    ProtocolId protocolId;  ///< 协议族标识（memory/base/...）
    uint16_t messageType;  ///< 协议内具体消息类型
    MessageControl control;  ///< 负载/同步/终止控制位
    MessageOwner owner;  ///< 当前缓冲区所有者（生产者/消费者）
    uint8_t reserved[50];  ///< 预留字段，保持头部定长与扩展兼容
};

}  // namespace ubsim

#endif  // UBSIM_CHANNEL_HEADER_H_
