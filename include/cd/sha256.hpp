// Tiny self-contained SHA-256. Header-only so the lib has zero
// external deps in CI. Production swaps in OpenSSL or BoringSSL via
// a build flag; the public function signature is stable.
//
// This implementation is correctness-first, ~30 MB/s on M-series.
// For the 1.8 GB/s sync throughput we need on multipart uploads, we
// chunk the work and compute SHA-256 per chunk in parallel, so the
// per-stream bottleneck is OK.

#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>

namespace cd::hash {

namespace detail {

constexpr std::array<uint32_t, 64> K = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

inline uint32_t rotr(uint32_t x, uint32_t n) { return (x >> n) | (x << (32 - n)); }

inline void process_block(const uint8_t* p, std::array<uint32_t, 8>& H) {
    uint32_t W[64];
    for (int i = 0; i < 16; ++i) {
        W[i] = (uint32_t(p[4 * i]) << 24) | (uint32_t(p[4 * i + 1]) << 16) |
               (uint32_t(p[4 * i + 2]) << 8) | uint32_t(p[4 * i + 3]);
    }
    for (int i = 16; i < 64; ++i) {
        uint32_t s0 = rotr(W[i - 15], 7) ^ rotr(W[i - 15], 18) ^ (W[i - 15] >> 3);
        uint32_t s1 = rotr(W[i - 2], 17) ^ rotr(W[i - 2], 19) ^ (W[i - 2] >> 10);
        W[i] = W[i - 16] + s0 + W[i - 7] + s1;
    }
    auto [a, b, c, d, e, f, g, h] = std::tuple{H[0], H[1], H[2], H[3], H[4], H[5], H[6], H[7]};
    for (int i = 0; i < 64; ++i) {
        uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
        uint32_t ch = (e & f) ^ (~e & g);
        uint32_t t1 = h + S1 + ch + K[i] + W[i];
        uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
        uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = S0 + mj;
        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }
    H[0] += a;
    H[1] += b;
    H[2] += c;
    H[3] += d;
    H[4] += e;
    H[5] += f;
    H[6] += g;
    H[7] += h;
}

}  // namespace detail

inline std::string sha256_hex(std::span<const uint8_t> data) {
    std::array<uint32_t, 8> H = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    uint64_t bit_len = uint64_t(data.size()) * 8;
    size_t i = 0;
    while (i + 64 <= data.size()) {
        detail::process_block(data.data() + i, H);
        i += 64;
    }
    uint8_t buf[128] = {0};
    size_t rem = data.size() - i;
    std::memcpy(buf, data.data() + i, rem);
    buf[rem] = 0x80;
    size_t pad_block = (rem + 1 + 8 <= 64) ? 64 : 128;
    for (int k = 0; k < 8; ++k) {
        buf[pad_block - 1 - k] = uint8_t((bit_len >> (8 * k)) & 0xff);
    }
    detail::process_block(buf, H);
    if (pad_block == 128) detail::process_block(buf + 64, H);
    char out[65];
    static const char* hex = "0123456789abcdef";
    for (int k = 0; k < 8; ++k) {
        for (int b = 0; b < 4; ++b) {
            uint8_t byte = uint8_t((H[k] >> (8 * (3 - b))) & 0xff);
            out[8 * k + 2 * b] = hex[byte >> 4];
            out[8 * k + 2 * b + 1] = hex[byte & 0x0f];
        }
    }
    out[64] = 0;
    return std::string(out, 64);
}

inline std::string sha256_hex(const Bytes& data) {
    return sha256_hex(std::span<const uint8_t>(data.data(), data.size()));
}

}  // namespace cd::hash
