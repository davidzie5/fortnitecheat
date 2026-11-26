#pragma once

// warpfn encrypted-global decoders (transcribed from the supplied dump).
// Only the routines whose full constants were supplied are implemented here:
// UWorldDecrypt and FNameDecrypt. GObjects / GObjectsSize keys were not in
// this dump — their RVAs live in offsets.h, no decoder is invented.

#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>

#include "../core/memory.hpp"
#include "offsets.h"

namespace fncrypto {

inline uint64_t rol64(uint64_t v, int n) {
    n &= 63;
    return n ? ((v << n) | (v >> (64 - n))) : v;
}
inline uint32_t rotl32(uint32_t v, int n) {
    n &= 31;
    return n ? ((v << n) | (v >> (32 - n))) : v;
}
inline uint8_t rol8(uint8_t v, int n) {
    n &= 7;
    return (uint8_t)(n ? ((v << n) | (v >> (8 - n))) : v);
}

// world = 0x4F207DBE8FB1498D * (ROL64(encoded ^ 0xC2A8FF, 16) ^ 0xF5136F13)
inline mem::uptr decrypt_world() {
    const uint64_t encoded = mem::read<uint64_t>(mem::g_base + off::OffsetWorld);
    if (!encoded) return 0;
    const uint64_t decoded = off::GWORLD_MUL *
        (rol64(encoded ^ off::GWORLD_XOR, off::GWORLD_ROL) ^ off::GWORLD_ROT_XOR);
    return (mem::uptr)decoded;
}

// GEngineFallback = read(read(GEngine + 0xB70) + 0x78)
inline mem::uptr gengine_fallback() {
    const mem::uptr engine = mem::read_ptr(mem::g_base + off::OffsetGEngine);
    if (!mem::good(engine)) return 0;
    const mem::uptr mid = mem::read_ptr(engine + off::GENGINE_FALLBACK_OUTER);
    if (!mem::good(mid)) return 0;
    return mem::read_ptr(mid + off::GENGINE_FALLBACK_INNER);
}

inline uint32_t decode_index(uint32_t enc) {
    if (enc == 0) return 0;                       // enc == 0 -> 0
    const uint32_t rot = rotl32((enc - 1u) ^ off::FNAME_XOR, 2);
    uint32_t dec = off::FNAME_MUL * (rot ^ off::FNAME_INDEX_XOR) + 1u;
    if (dec == 0) dec = off::FNAME_NULL_INDEX;    // decIndex == 0 -> 0x667B692E
    return dec;
}

namespace detail {
inline uint32_t next_key(uint32_t state) {
    const uint32_t t = off::NAME_KEY_MUL * state + off::NAME_STATE_ADD;
    return ~((t >> off::NAME_KEY_SHIFT) ^ t);
}
} // namespace detail

// FNameDecrypt. Returns an empty string on any failed read. `depth` bounds
// redirect chains; the dump describes redirects but not their exact slot, so
// the redirect index is taken from the header word at entry+0.
inline std::string decode_name(uint32_t index, int depth = 0) {
    if (depth > 8) return {};

    const uint32_t dec_index = decode_index(index);
    if (!dec_index) return {};

    const mem::uptr chunk_table = mem::g_base + off::OffsetNames + off::FNAMES_CHUNK_TABLE;
    const mem::uptr chunk = mem::read_ptr(chunk_table + (mem::uptr)(dec_index >> 16) * 8u);
    if (!mem::good(chunk)) return {};
    const mem::uptr entry = chunk + (mem::uptr)(dec_index & 0xFFFFu) * 2u;

    const uint32_t header = mem::read_u32(entry);
    const uint32_t length = (header >> 6) ^ off::FNAME_LEN_XOR;
    if (!length || length > 1024) return {};
    const bool wide = (header & 1u) != 0;
    const bool redirect = (header & off::FNAME_REDIRECT_MASK) == off::FNAME_REDIRECT_VALUE;
    if (redirect) return decode_name(header, depth + 1);

    // Character payload: even source offsets first, then odd ones.
    std::vector<uint8_t> src(length), dst(length);
    const mem::uptr payload = entry + 8;
    const uint32_t half = (length + 1u) / 2u;
    for (uint32_t i = 0; i < length; ++i) {
        const uint32_t slot = (i & 1u) ? (half + i / 2u) : (i / 2u);
        src[i] = mem::read_u8(payload + slot);
    }

    const uint32_t key_product = off::NAME_KEY_MUL * length;
    uint32_t key = (key_product + off::NAME_KEY_ADD) >> off::NAME_KEY_SHIFT;
    key ^= (uint32_t)(0u - off::NAME_KEY_SUB - key_product);
    for (uint32_t i = 0; i < length; ++i) {
        const uint8_t b = rol8((uint8_t)(src[i] ^ off::NAME_CHAR_XOR), off::NAME_CHAR_ROL);
        dst[i] = (uint8_t)(off::NAME_BYTE_MUL * (uint8_t)(key ^ b));
        key = detail::next_key(key);
    }

    std::string out;
    if (wide) {
        for (uint32_t i = 0; i + 1 < length; i += 2) out.push_back((char)dst[i]);
    } else {
        out.assign(dst.begin(), dst.end());
    }

    const uint32_t suffix_enc = mem::read_u32(entry + 6);
    const uint32_t suffix_rot = rotl32((suffix_enc - 1u) ^ off::FNAME_XOR, 2);
    uint32_t suffix = off::FNAME_MUL * (suffix_rot ^ off::FNAME_SUFFIX_XOR);
    if (suffix == 0xFFFFFFFFu) suffix = off::FNAME_NULL_SUFFIX;
    if (suffix && suffix != 0xFFFFFFFFu) out += "_" + std::to_string(suffix);
    return out;
}

} // namespace fncrypto
