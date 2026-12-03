// XXH32 and XXH64 of lib/xxhash.h compared, for every length from 0 to 300 and
// for several seeds, with the algorithm of the xxHash specification written
// out here on bytes (little-endian reads, no alignment assumed).
#include "nanolize.h"

#include <cstddef>
#include <cstring>
#include <vector>

#include "xxhash.h"

namespace {

typedef unsigned int u32;
typedef unsigned long long u64;

const u32 kP32_1 = 2654435761U;
const u32 kP32_2 = 2246822519U;
const u32 kP32_3 = 3266489917U;
const u32 kP32_4 = 668265263U;
const u32 kP32_5 = 374761393U;

const u64 kP64_1 = 11400714785074694791ULL;
const u64 kP64_2 = 14029467366897019727ULL;
const u64 kP64_3 = 1609587929392839161ULL;
const u64 kP64_4 = 9650029242287828579ULL;
const u64 kP64_5 = 2870177450012600261ULL;

u32 mask32(u32 x) { return x & 0xFFFFFFFFU; }

u32 rotl32(u32 x, int r) { return mask32((x << r) | (mask32(x) >> (32 - r))); }
u64 rotl64(u64 x, int r) { return (x << r) | (x >> (64 - r)); }

u32 le32(const unsigned char* p) {
    return static_cast<u32>(p[0]) | (static_cast<u32>(p[1]) << 8) |
           (static_cast<u32>(p[2]) << 16) | (static_cast<u32>(p[3]) << 24);
}

u64 le64(const unsigned char* p) {
    return static_cast<u64>(le32(p)) | (static_cast<u64>(le32(p + 4)) << 32);
}

u32 round32(u32 acc, u32 input) {
    acc = mask32(acc + mask32(input * kP32_2));
    acc = rotl32(acc, 13);
    return mask32(acc * kP32_1);
}

u32 spec_xxh32(const unsigned char* p, std::size_t len, u32 seed) {
    const unsigned char* const end = p + len;
    u32 h;
    if (len >= 16) {
        u32 v1 = mask32(seed + kP32_1 + kP32_2);
        u32 v2 = mask32(seed + kP32_2);
        u32 v3 = seed;
        u32 v4 = mask32(seed - kP32_1);
        while (end - p >= 16) {
            v1 = round32(v1, le32(p));
            v2 = round32(v2, le32(p + 4));
            v3 = round32(v3, le32(p + 8));
            v4 = round32(v4, le32(p + 12));
            p += 16;
        }
        h = mask32(rotl32(v1, 1) + rotl32(v2, 7) + rotl32(v3, 12) + rotl32(v4, 18));
    } else {
        h = mask32(seed + kP32_5);
    }
    h = mask32(h + static_cast<u32>(len & 0xFFFFFFFFU));
    while (end - p >= 4) {
        h = mask32(h + mask32(le32(p) * kP32_3));
        h = mask32(rotl32(h, 17) * kP32_4);
        p += 4;
    }
    while (p < end) {
        h = mask32(h + mask32(static_cast<u32>(*p) * kP32_5));
        h = mask32(rotl32(h, 11) * kP32_1);
        ++p;
    }
    h ^= h >> 15;
    h = mask32(h * kP32_2);
    h ^= h >> 13;
    h = mask32(h * kP32_3);
    h ^= h >> 16;
    return h;
}

u64 round64(u64 acc, u64 input) {
    acc += input * kP64_2;
    acc = rotl64(acc, 31);
    return acc * kP64_1;
}

u64 merge64(u64 acc, u64 val) {
    acc ^= round64(0, val);
    return acc * kP64_1 + kP64_4;
}

u64 spec_xxh64(const unsigned char* p, std::size_t len, u64 seed) {
    const unsigned char* const end = p + len;
    u64 h;
    if (len >= 32) {
        u64 v1 = seed + kP64_1 + kP64_2;
        u64 v2 = seed + kP64_2;
        u64 v3 = seed;
        u64 v4 = seed - kP64_1;
        while (end - p >= 32) {
            v1 = round64(v1, le64(p));
            v2 = round64(v2, le64(p + 8));
            v3 = round64(v3, le64(p + 16));
            v4 = round64(v4, le64(p + 24));
            p += 32;
        }
        h = rotl64(v1, 1) + rotl64(v2, 7) + rotl64(v3, 12) + rotl64(v4, 18);
        h = merge64(h, v1);
        h = merge64(h, v2);
        h = merge64(h, v3);
        h = merge64(h, v4);
    } else {
        h = seed + kP64_5;
    }
    h += static_cast<u64>(len);
    while (end - p >= 8) {
        h ^= round64(0, le64(p));
        h = rotl64(h, 27) * kP64_1 + kP64_4;
        p += 8;
    }
    if (end - p >= 4) {
        h ^= static_cast<u64>(le32(p)) * kP64_1;
        h = rotl64(h, 23) * kP64_2 + kP64_3;
        p += 4;
    }
    while (p < end) {
        h ^= static_cast<u64>(*p) * kP64_5;
        h = rotl64(h, 11) * kP64_1;
        ++p;
    }
    h ^= h >> 33;
    h *= kP64_2;
    h ^= h >> 29;
    h *= kP64_3;
    h ^= h >> 32;
    return h;
}

const std::size_t kMaxLength = 300;

// Byte i is the top byte of (i + 1) * 2654435761 (mod 2^32).
std::vector<unsigned char> pattern_buffer(std::size_t n) {
    std::vector<unsigned char> out(n + 1);  // never empty, so the pointer is valid
    for (std::size_t i = 0; i < n; ++i) {
        out[i] = static_cast<unsigned char>(mask32(static_cast<u32>(i + 1) * kP32_1) >> 24);
    }
    return out;
}

}  // namespace

NANOLIZE_TEST(xxh32_every_length_and_seed_matches_specification) {
    const std::vector<unsigned char> buf = pattern_buffer(kMaxLength);
    const u32 seeds[] = {0U, 1U, 0x9E3779B1U, 0x7FFFFFFFU, 0x80000000U, 0xFFFFFFFFU};
    // the reference above reproduces the specification's published values
    NANOLIZE_CHECK(spec_xxh32(buf.data(), 0, 0) == 0x02CC5D05U);
    NANOLIZE_CHECK(spec_xxh32(reinterpret_cast<const unsigned char*>("abc"), 3, 0) == 0x32D153FFU);
    std::size_t compared = 0;
    for (u32 seed : seeds) {
        for (std::size_t len = 0; len <= kMaxLength; ++len) {
            NANOLIZE_CHECK(XXH32(buf.data(), len, seed) == spec_xxh32(buf.data(), len, seed));
            ++compared;
        }
    }
    NANOLIZE_CHECK(compared == 6 * 301);
}

NANOLIZE_TEST(xxh64_every_length_and_seed_matches_specification) {
    const std::vector<unsigned char> buf = pattern_buffer(kMaxLength);
    const u64 seeds[] = {0ULL, 1ULL, 0x9E3779B1ULL, 0xFFFFFFFFULL, 0x100000000ULL,
                         0x8000000000000000ULL, 0x0123456789ABCDEFULL, 0xFFFFFFFFFFFFFFFFULL};
    NANOLIZE_CHECK(spec_xxh64(buf.data(), 0, 0) == 0xEF46DB3751D8E999ULL);
    NANOLIZE_CHECK(spec_xxh64(reinterpret_cast<const unsigned char*>("abc"), 3, 0) ==
                   0x44BC2CF5AD770999ULL);
    std::size_t compared = 0;
    for (u64 seed : seeds) {
        for (std::size_t len = 0; len <= kMaxLength; ++len) {
            NANOLIZE_CHECK(XXH64(buf.data(), len, seed) == spec_xxh64(buf.data(), len, seed));
            ++compared;
        }
    }
    NANOLIZE_CHECK(compared == 8 * 301);
}

NANOLIZE_TEST(xxh32_result_fits_32_bits_and_depends_on_seed) {
    const std::vector<unsigned char> buf = pattern_buffer(64);
    const XXH32_hash_t a = XXH32(buf.data(), 64, 0);
    const XXH32_hash_t b = XXH32(buf.data(), 64, 1);
    NANOLIZE_CHECK(a == spec_xxh32(buf.data(), 64, 0));
    NANOLIZE_CHECK(b == spec_xxh32(buf.data(), 64, 1));
    NANOLIZE_CHECK(a != b);
    NANOLIZE_CHECK(static_cast<unsigned long long>(a) <= 0xFFFFFFFFULL);
}

NANOLIZE_TEST(xxh32_independent_of_alignment) {
    const std::vector<unsigned char> src = pattern_buffer(kMaxLength);
    const std::size_t lengths[] = {0, 1, 3, 4, 15, 16, 17, 33, 100, 300};
    std::vector<unsigned char> shifted(kMaxLength + 32);
    std::size_t compared = 0;
    for (std::size_t offset = 0; offset < 16; ++offset) {
        std::memcpy(shifted.data() + offset, src.data(), kMaxLength);
        for (std::size_t len : lengths) {
            const u32 expected = spec_xxh32(src.data(), len, 0x9E3779B1U);
            NANOLIZE_CHECK(XXH32(shifted.data() + offset, len, 0x9E3779B1U) == expected);
            ++compared;
        }
    }
    NANOLIZE_CHECK(compared == 160);
}

NANOLIZE_TEST(xxh64_independent_of_alignment) {
    const std::vector<unsigned char> src = pattern_buffer(kMaxLength);
    const std::size_t lengths[] = {0, 1, 4, 7, 8, 31, 32, 33, 65, 100, 300};
    std::vector<unsigned char> shifted(kMaxLength + 32);
    std::size_t compared = 0;
    for (std::size_t offset = 0; offset < 16; ++offset) {
        std::memcpy(shifted.data() + offset, src.data(), kMaxLength);
        for (std::size_t len : lengths) {
            const u64 expected = spec_xxh64(src.data(), len, 0x0123456789ABCDEFULL);
            NANOLIZE_CHECK(XXH64(shifted.data() + offset, len, 0x0123456789ABCDEFULL) == expected);
            ++compared;
        }
    }
    NANOLIZE_CHECK(compared == 176);
}

NANOLIZE_TEST(one_changed_byte_changes_both_hashes_as_specified) {
    std::vector<unsigned char> buf = pattern_buffer(48);
    const XXH32_hash_t h32 = XXH32(buf.data(), 48, 0);
    const XXH64_hash_t h64 = XXH64(buf.data(), 48, 0);
    NANOLIZE_CHECK(h32 == spec_xxh32(buf.data(), 48, 0));
    NANOLIZE_CHECK(h64 == spec_xxh64(buf.data(), 48, 0));
    for (std::size_t i = 0; i < 48; ++i) {
        buf[i] ^= 0x01;
        NANOLIZE_CHECK(XXH32(buf.data(), 48, 0) == spec_xxh32(buf.data(), 48, 0));
        NANOLIZE_CHECK(XXH64(buf.data(), 48, 0) == spec_xxh64(buf.data(), 48, 0));
        NANOLIZE_CHECK(XXH32(buf.data(), 48, 0) != h32);
        NANOLIZE_CHECK(XXH64(buf.data(), 48, 0) != h64);
        buf[i] ^= 0x01;
    }
    NANOLIZE_CHECK(XXH32(buf.data(), 48, 0) == h32);
    NANOLIZE_CHECK(XXH64(buf.data(), 48, 0) == h64);
}
