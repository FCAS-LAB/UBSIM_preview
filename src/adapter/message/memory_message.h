/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#ifndef UBSIM_MEMORY_MESSAGE_H_
#define UBSIM_MEMORY_MESSAGE_H_

#include <cstdint>

#include <adapter/message/message_header.h>

namespace ubsim {

enum class MemMessageType : uint16_t {
    kReadReq = 0x01,
    kWriteReq = 0x02,
    kWritePosted = 0x03,
    kMallocReq = 0x04,
    kFreeReq = 0x05,
    kReadResp = 0x11,
    kWriteResp = 0x12,
    kErrorResp = 0x13,
    kMallocResp = 0x14,
    kFreeResp = 0x15,
};

struct MemMessage {
    // Channel header is always first so the channel can manage ownership/timestamp.
    MessageHeader header;
    // Memory protocol fields.
    uint64_t requestId;
    uint64_t address;
    uint32_t lengthBytes;
    uint16_t sourceId;
    uint16_t targetId;
    uint8_t payload[];

    MemMessageType getType() const
    {
        return static_cast<MemMessageType>(header.messageType);
    }

    void setType(MemMessageType type)
    {
        header.messageType = static_cast<uint16_t>(type);
    }

    MessageControl control() const
    {
        return header.control;
    }

    void setControl(MessageControl control)
    {
        header.control = control;
    }

    bool isSync() const
    {
        return control() == MessageControl::kSync;
    }

    bool isTerminate() const
    {
        return control() == MessageControl::kTerminate;
    }

    uint32_t payloadBytes() const
    {
        switch (getType()) {
            case MemMessageType::kWriteReq:
            case MemMessageType::kWritePosted:
            case MemMessageType::kReadResp:
                return lengthBytes;
            case MemMessageType::kReadReq:
            case MemMessageType::kWriteResp:
            case MemMessageType::kErrorResp:
            default:
                return 0;
        }
    }

    bool hasPayload() const
    {
        return payloadBytes() > 0;
    }
};

}  // namespace ubsim

#endif  // UBSIM_MEMORY_MESSAGE_H_
