/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#include "adapter/message/memory_message_names.h"

namespace ubsim {

const char* ToString(MemMessageType messageType)
{
    switch (messageType) {
        case MemMessageType::kReadReq:
            return "mem_read_req";
        case MemMessageType::kWriteReq:
            return "mem_write_req";
        case MemMessageType::kWritePosted:
            return "mem_write_posted";
        case MemMessageType::kReadResp:
            return "mem_read_resp";
        case MemMessageType::kWriteResp:
            return "mem_write_resp";
        case MemMessageType::kErrorResp:
            return "mem_error_resp";
        case MemMessageType::kMallocReq:
            return "mem_malloc_req";
        case MemMessageType::kFreeReq:
            return "mem_free_req";
        case MemMessageType::kMallocResp:
            return "mem_malloc_resp";
        case MemMessageType::kFreeResp:
            return "mem_free_resp";
        default:
            return "unknown";
    }
}

const char* MessageTypeName(ProtocolId protocolId, uint16_t messageType)
{
    if (protocolId != ProtocolId::kMemory) {
        return "unknown";
    }
    return ToString(static_cast<MemMessageType>(messageType));
}

}  // namespace ubsim
