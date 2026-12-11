/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#ifndef UBSIM_MEMORY_MESSAGE_TYPES_HPP_
#define UBSIM_MEMORY_MESSAGE_TYPES_HPP_

#include <cstdint>

#include <adapter/message/memory_message.h>

namespace ubsim {

using MemMsg = MemMessage;

constexpr MemMessageType kMemReadReq = MemMessageType::kReadReq;
constexpr MemMessageType kMemWriteReq = MemMessageType::kWriteReq;
constexpr MemMessageType kMemWritePosted = MemMessageType::kWritePosted;
constexpr MemMessageType kMemReadResp = MemMessageType::kReadResp;
constexpr MemMessageType kMemWriteResp = MemMessageType::kWriteResp;
// GA模块使用的请求类型
constexpr MemMessageType kMallocReq = MemMessageType::kMallocReq;
constexpr MemMessageType kFreeReq = MemMessageType::kFreeReq;
// GA模块使用的响应类型
constexpr MemMessageType kMallocResp = MemMessageType::kMallocResp;
constexpr MemMessageType kFreeResp = MemMessageType::kFreeResp;

constexpr MessageControl kMsgSync = MessageControl::kSync;

}  // namespace ubsim

#endif  // UBSIM_MEMORY_MESSAGE_TYPES_HPP_
