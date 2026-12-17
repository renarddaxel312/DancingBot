#pragma once

#include "core/logger.hpp"

#include <cstdint>

namespace dancing {

void webBegin(Logger& logger);
void webPoll(bool portal, uint32_t apIp);
void webPushStatus();
// Vrai si un navigateur a une requête ou un websocket ouvert.
bool webHasClients();

}  // namespace dancing
