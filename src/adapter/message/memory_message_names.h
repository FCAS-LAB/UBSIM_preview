/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#ifndef UBSIM_PORT_MESSAGE_NAMES_H_
#define UBSIM_PORT_MESSAGE_NAMES_H_

#include <cstdint>

#include <adapter/message/message_header.h>
#include <adapter/message/memory_message.h>

namespace ubsim {

const char* ToString(MemMessageType messageType);
const char* MessageTypeName(ProtocolId protocolId, uint16_t messageType);

}  // namespace ubsim

#endif  // UBSIM_PORT_MESSAGE_NAMES_H_
