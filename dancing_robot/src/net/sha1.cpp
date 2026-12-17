#include "net/sha1.hpp"

#include <cstring>

namespace dancing {
namespace {

void sha1Block(uint32_t state[5], const uint8_t block[64]) {
    uint32_t words[80];
    for (int i = 0; i < 16; ++i) {
        words[i] = (static_cast<uint32_t>(block[i * 4]) << 24) |
                   (static_cast<uint32_t>(block[i * 4 + 1]) << 16) |
                   (static_cast<uint32_t>(block[i * 4 + 2]) << 8) |
                   static_cast<uint32_t>(block[i * 4 + 3]);
    }
    for (int i = 16; i < 80; ++i) {
        const uint32_t mixed = words[i - 3] ^ words[i - 8] ^ words[i - 14] ^ words[i - 16];
        words[i] = (mixed << 1) | (mixed >> 31);
    }

    uint32_t a = state[0];
    uint32_t b = state[1];
    uint32_t c = state[2];
    uint32_t d = state[3];
    uint32_t e = state[4];
    for (int i = 0; i < 80; ++i) {
        uint32_t f = 0;
        uint32_t k = 0;
        if (i < 20) {
            f = (b & c) | ((~b) & d);
            k = 0x5A827999u;
        } else if (i < 40) {
            f = b ^ c ^ d;
            k = 0x6ED9EBA1u;
        } else if (i < 60) {
            f = (b & c) | (b & d) | (c & d);
            k = 0x8F1BBCDCu;
        } else {
            f = b ^ c ^ d;
            k = 0xCA62C1D6u;
        }
        const uint32_t temp = ((a << 5) | (a >> 27)) + f + e + k + words[i];
        e = d;
        d = c;
        c = (b << 30) | (b >> 2);
        b = a;
        a = temp;
    }
    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
}

}  // namespace

void sha1(const uint8_t* data, size_t length, uint8_t out[20]) {
    uint32_t state[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
    size_t offset = 0;
    while (offset + 64 <= length) {
        sha1Block(state, data + offset);
        offset += 64;
    }

    uint8_t tail[128] = {};
    const size_t remain = length - offset;
    if (remain > 0 && data != nullptr) {
        std::memcpy(tail, data + offset, remain);
    }
    size_t tailLen = remain;
    tail[tailLen++] = 0x80;
    while ((tailLen % 64) != 56) {
        tail[tailLen++] = 0;
    }
    const uint64_t bits = static_cast<uint64_t>(length) * 8ull;
    for (int shift = 56; shift >= 0; shift -= 8) {
        tail[tailLen++] = static_cast<uint8_t>((bits >> shift) & 0xFFu);
    }
    for (size_t i = 0; i < tailLen; i += 64) {
        sha1Block(state, tail + i);
    }
    for (int i = 0; i < 5; ++i) {
        out[i * 4] = static_cast<uint8_t>((state[i] >> 24) & 0xFFu);
        out[i * 4 + 1] = static_cast<uint8_t>((state[i] >> 16) & 0xFFu);
        out[i * 4 + 2] = static_cast<uint8_t>((state[i] >> 8) & 0xFFu);
        out[i * 4 + 3] = static_cast<uint8_t>(state[i] & 0xFFu);
    }
}

void base64Encode(const uint8_t* data, size_t length, char* out, size_t outCapacity) {
    static const char kAlphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t written = 0;
    if (out == nullptr || outCapacity == 0) {
        return;
    }
    for (size_t i = 0; i < length; i += 3) {
        const uint32_t b0 = data[i];
        const uint32_t b1 = (i + 1 < length) ? data[i + 1] : 0;
        const uint32_t b2 = (i + 2 < length) ? data[i + 2] : 0;
        const uint32_t triple = (b0 << 16) | (b1 << 8) | b2;
        char chunk[4] = {
            kAlphabet[(triple >> 18) & 63u],
            kAlphabet[(triple >> 12) & 63u],
            (i + 1 < length) ? kAlphabet[(triple >> 6) & 63u] : '=',
            (i + 2 < length) ? kAlphabet[triple & 63u] : '=',
        };
        for (int c = 0; c < 4; ++c) {
            if (written + 1 >= outCapacity) {
                out[written] = '\0';
                return;
            }
            out[written++] = chunk[c];
        }
    }
    if (written < outCapacity) {
        out[written] = '\0';
    } else {
        out[outCapacity - 1] = '\0';
    }
}

}  // namespace dancing
