/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#include "adapter/message/message_header.h"

namespace ubsim {

const char* ToString(ProtocolId protocolId)
{
    switch (protocolId) {
        case ProtocolId::kBase:
            return "base";
        case ProtocolId::kMemory:
            return "memory";
        default:
            return "unknown";
    }
}

const char* ToString(MessageControl control)
{
    switch (control) {
        case MessageControl::kPayload:
            return "payload";
        case MessageControl::kSync:
            return "sync";
        case MessageControl::kTerminate:
            return "terminate";
        default:
            return "unknown";
    }
}

const char* ToString(MessageOwner owner)
{
    switch (owner) {
        case MessageOwner::kProducer:
            return "producer";
        case MessageOwner::kConsumer:
            return "consumer";
        default:
            return "unknown";
    }
}

}  // namespace ubsim
