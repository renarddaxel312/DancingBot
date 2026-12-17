#pragma once

#include <cstddef>
#include <cstdint>

namespace dancing {

void sha1(const uint8_t* data, size_t length, uint8_t out[20]);

// 20 octets deviennent 28 caractères plus le NUL.
void base64Encode(const uint8_t* data, size_t length, char* out, size_t outCapacity);

}  // namespace dancing
