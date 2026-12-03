// The canonical form of lib/xxhash.h: canonicalFromHash writes a hash as
// big-endian bytes, hashFromCanonical reads such bytes back.
#include "nanolize.h"

#include <cstddef>

#include "xxhash.h"

NANOLIZE_TEST(xxh32_canonical_is_big_endian) {
    XXH32_canonical_t canonical;
    XXH32_canonicalFromHash(&canonical, 0x01020304U);
    NANOLIZE_CHECK(sizeof(canonical.digest) == 4);
    NANOLIZE_CHECK(canonical.digest[0] == 0x01);
    NANOLIZE_CHECK(canonical.digest[1] == 0x02);
    NANOLIZE_CHECK(canonical.digest[2] == 0x03);
    NANOLIZE_CHECK(canonical.digest[3] == 0x04);
}

NANOLIZE_TEST(xxh64_canonical_is_big_endian) {
    XXH64_canonical_t canonical;
    XXH64_canonicalFromHash(&canonical, 0x0102030405060708ULL);
    NANOLIZE_CHECK(sizeof(canonical.digest) == 8);
    for (std::size_t i = 0; i < 8; ++i) {
        NANOLIZE_CHECK(canonical.digest[i] == i + 1);
    }
}

NANOLIZE_TEST(xxh32_hash_from_canonical_reads_big_endian) {
    XXH32_canonical_t canonical;
    canonical.digest[0] = 0xDE;
    canonical.digest[1] = 0xAD;
    canonical.digest[2] = 0xBE;
    canonical.digest[3] = 0xEF;
    NANOLIZE_CHECK(XXH32_hashFromCanonical(&canonical) == 0xDEADBEEFU);
    canonical.digest[0] = 0x00;
    canonical.digest[1] = 0x00;
    canonical.digest[2] = 0x00;
    canonical.digest[3] = 0x80;
    NANOLIZE_CHECK(XXH32_hashFromCanonical(&canonical) == 0x00000080U);
}

NANOLIZE_TEST(xxh64_hash_from_canonical_reads_big_endian) {
    XXH64_canonical_t canonical;
    const unsigned char bytes[8] = {0xFE, 0xDC, 0xBA, 0x98, 0x76, 0x54, 0x32, 0x10};
    for (std::size_t i = 0; i < 8; ++i) {
        canonical.digest[i] = bytes[i];
    }
    NANOLIZE_CHECK(XXH64_hashFromCanonical(&canonical) == 0xFEDCBA9876543210ULL);
    for (std::size_t i = 0; i < 8; ++i) {
        canonical.digest[i] = 0x00;
    }
    canonical.digest[7] = 0x80;
    NANOLIZE_CHECK(XXH64_hashFromCanonical(&canonical) == 0x0000000000000080ULL);
}

NANOLIZE_TEST(xxh32_canonical_round_trip_at_the_edges) {
    const XXH32_hash_t values[] = {0x00000000U, 0x00000001U, 0x000000FFU, 0x00000100U,
                                   0x7FFFFFFFU, 0x80000000U, 0xFF000000U, 0xFFFFFFFFU};
    std::size_t tried = 0;
    for (XXH32_hash_t value : values) {
        XXH32_canonical_t canonical;
        XXH32_canonicalFromHash(&canonical, value);
        NANOLIZE_CHECK(canonical.digest[0] == ((value >> 24) & 0xFF));
        NANOLIZE_CHECK(canonical.digest[1] == ((value >> 16) & 0xFF));
        NANOLIZE_CHECK(canonical.digest[2] == ((value >> 8) & 0xFF));
        NANOLIZE_CHECK(canonical.digest[3] == (value & 0xFF));
        NANOLIZE_CHECK(XXH32_hashFromCanonical(&canonical) == value);
        ++tried;
    }
    NANOLIZE_CHECK(tried == 8);
}

NANOLIZE_TEST(xxh64_canonical_round_trip_at_the_edges) {
    const XXH64_hash_t values[] = {0x0000000000000000ULL, 0x0000000000000001ULL,
                                   0x00000000FFFFFFFFULL, 0x0000000100000000ULL,
                                   0x7FFFFFFFFFFFFFFFULL, 0x8000000000000000ULL,
                                   0xFF00000000000000ULL, 0xFFFFFFFFFFFFFFFFULL};
    std::size_t tried = 0;
    for (XXH64_hash_t value : values) {
        XXH64_canonical_t canonical;
        XXH64_canonicalFromHash(&canonical, value);
        for (std::size_t i = 0; i < 8; ++i) {
            NANOLIZE_CHECK(canonical.digest[i] == ((value >> (56 - 8 * i)) & 0xFF));
        }
        NANOLIZE_CHECK(XXH64_hashFromCanonical(&canonical) == value);
        ++tried;
    }
    NANOLIZE_CHECK(tried == 8);
}

NANOLIZE_TEST(xxh32_canonical_of_a_computed_hash) {
    // XXH32 of "abc" with seed 0 is 0x32D153FF
    XXH32_canonical_t canonical;
    XXH32_canonicalFromHash(&canonical, XXH32("abc", 3, 0));
    NANOLIZE_CHECK(canonical.digest[0] == 0x32);
    NANOLIZE_CHECK(canonical.digest[1] == 0xD1);
    NANOLIZE_CHECK(canonical.digest[2] == 0x53);
    NANOLIZE_CHECK(canonical.digest[3] == 0xFF);
    NANOLIZE_CHECK(XXH32_hashFromCanonical(&canonical) == 0x32D153FFU);
}

NANOLIZE_TEST(xxh64_canonical_of_a_computed_hash) {
    // XXH64 of "abc" with seed 0 is 0x44BC2CF5AD770999
    const unsigned char expected[8] = {0x44, 0xBC, 0x2C, 0xF5, 0xAD, 0x77, 0x09, 0x99};
    XXH64_canonical_t canonical;
    XXH64_canonicalFromHash(&canonical, XXH64("abc", 3, 0));
    for (std::size_t i = 0; i < 8; ++i) {
        NANOLIZE_CHECK(canonical.digest[i] == expected[i]);
    }
    NANOLIZE_CHECK(XXH64_hashFromCanonical(&canonical) == 0x44BC2CF5AD770999ULL);
}

NANOLIZE_TEST(canonical_from_hash_overwrites_previous_bytes) {
    XXH32_canonical_t c32;
    XXH32_canonicalFromHash(&c32, 0xFFFFFFFFU);
    XXH32_canonicalFromHash(&c32, 0x00000000U);
    NANOLIZE_CHECK(c32.digest[0] == 0 && c32.digest[1] == 0 && c32.digest[2] == 0 && c32.digest[3] == 0);
    NANOLIZE_CHECK(XXH32_hashFromCanonical(&c32) == 0U);

    XXH64_canonical_t c64;
    XXH64_canonicalFromHash(&c64, 0xFFFFFFFFFFFFFFFFULL);
    XXH64_canonicalFromHash(&c64, 0x00000000000000A5ULL);
    for (std::size_t i = 0; i < 7; ++i) {
        NANOLIZE_CHECK(c64.digest[i] == 0);
    }
    NANOLIZE_CHECK(c64.digest[7] == 0xA5);
    NANOLIZE_CHECK(XXH64_hashFromCanonical(&c64) == 0xA5ULL);
}
