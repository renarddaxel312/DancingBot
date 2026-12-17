#pragma once

#include <cstdint>

namespace dancing {

// Lecture UDP non bloquante. N'attend jamais le PC.
void audioLinkPoll(uint16_t port);

}  // namespace dancing
