// One-shot XXH32 and XXH64 of lib/xxhash.h, the canonical form and the
// version number: each case gives one input and shows the hashes in hex.
#include "nanolize.h"

#include <cstddef>
#include <cstdio>
#include <string>
#include <vector>

#include "xxhash.h"

namespace {

// Byte i is the top byte of (i + 7) * 2654435761 (mod 2^32).
std::vector<unsigned char> pattern_buffer(std::size_t n) {
    std::vector<unsigned char> out(n + 1);  // never empty, so the pointer is valid
    for (std::size_t i = 0; i < n; ++i) {
        out[i] = static_cast<unsigned char>((static_cast<unsigned int>(i + 7) * 2654435761U) >> 24);
    }
    return out;
}

std::string hex32(XXH32_hash_t value) {
    char text[16];
    std::snprintf(text, sizeof(text), "%08X", static_cast<unsigned int>(value));
    return text;
}

std::string hex64(XXH64_hash_t value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%016llX", static_cast<unsigned long long>(value));
    return text;
}

std::string xxh32_lengths(std::size_t first, std::size_t last, unsigned int seed) {
    const std::vector<unsigned char> buf = pattern_buffer(last);
    std::string shown;
    for (std::size_t len = first; len <= last; ++len) {
        shown += std::to_string(len) + ":" + hex32(XXH32(buf.data(), len, seed)) + "\n";
    }
    return shown;
}

std::string xxh64_lengths(std::size_t first, std::size_t last, unsigned long long seed) {
    const std::vector<unsigned char> buf = pattern_buffer(last);
    std::string shown;
    for (std::size_t len = first; len <= last; ++len) {
        shown += std::to_string(len) + ":" + hex64(XXH64(buf.data(), len, seed)) + "\n";
    }
    return shown;
}

}  // namespace

NANOLIZE_SCENARIO(xxh32_lengths_0_to_70_seed_0) {
    return xxh32_lengths(0, 70, 0);
}

NANOLIZE_SCENARIO(xxh32_lengths_0_to_70_seed_max) {
    return xxh32_lengths(0, 70, 0xFFFFFFFFU);
}

NANOLIZE_SCENARIO(xxh32_lengths_1000_to_1040_seed_12345) {
    return xxh32_lengths(1000, 1040, 12345U);
}

NANOLIZE_SCENARIO(xxh64_lengths_0_to_135_seed_0) {
    return xxh64_lengths(0, 135, 0);
}

NANOLIZE_SCENARIO(xxh64_lengths_0_to_135_seed_max) {
    return xxh64_lengths(0, 135, 0xFFFFFFFFFFFFFFFFULL);
}

NANOLIZE_SCENARIO(xxh64_lengths_1000_to_1070_seed_above_32_bits) {
    return xxh64_lengths(1000, 1070, 0x0000000100000001ULL);
}

NANOLIZE_SCENARIO(seeds_0_to_20_on_one_17_byte_input) {
    const std::vector<unsigned char> buf = pattern_buffer(17);
    std::string shown;
    for (unsigned int seed = 0; seed <= 20; ++seed) {
        shown += std::to_string(seed) + ":" + hex32(XXH32(buf.data(), 17, seed)) + " " +
                 hex64(XXH64(buf.data(), 17, seed)) + "\n";
    }
    return shown;
}

NANOLIZE_SCENARIO(uniform_bytes_00_7f_80_ff_at_lengths_1_16_32_100) {
    const unsigned char fills[] = {0x00, 0x7F, 0x80, 0xFF};
    const std::size_t lengths[] = {1, 16, 32, 100};
    std::string shown;
    for (unsigned char fill : fills) {
        const std::vector<unsigned char> buf(100, fill);
        for (std::size_t len : lengths) {
            shown += hex32(fill).substr(6) + "x" + std::to_string(len) + ":" +
                     hex32(XXH32(buf.data(), len, 0)) + " " + hex64(XXH64(buf.data(), len, 0)) + "\n";
        }
    }
    return shown;
}

NANOLIZE_SCENARIO(one_megabyte_input) {
    const std::vector<unsigned char> buf = pattern_buffer(1048576);
    return hex32(XXH32(buf.data(), 1048576, 0)) + " " + hex32(XXH32(buf.data(), 1048576, 1)) + " " +
           hex64(XXH64(buf.data(), 1048576, 0)) + " " + hex64(XXH64(buf.data(), 1048576, 1));
}

NANOLIZE_SCENARIO(input_starting_at_offsets_0_to_8) {
    const std::vector<unsigned char> buf = pattern_buffer(80);
    std::string shown;
    for (std::size_t offset = 0; offset <= 8; ++offset) {
        shown += std::to_string(offset) + ":" + hex32(XXH32(buf.data() + offset, 67, 0)) + " " +
                 hex64(XXH64(buf.data() + offset, 67, 0)) + "\n";
    }
    return shown;
}

NANOLIZE_SCENARIO(text_inputs) {
    const char* texts[] = {"", "a", "ab", "abc", "abcd", "message digest", "abcdefghijklmnopqrstuvwxyz",
                           "The quick brown fox jumps over the lazy dog",
                           "The quick brown fox jumps over the lazy dog."};
    std::string shown;
    for (const char* text : texts) {
        const std::string value(text);
        shown += "[" + value + "] " + hex32(XXH32(value.c_str(), value.size(), 0)) + " " +
                 hex64(XXH64(value.c_str(), value.size(), 0)) + "\n";
    }
    return shown;
}

NANOLIZE_SCENARIO(canonical_bytes_of_hashes_of_abc) {
    XXH32_canonical_t c32;
    XXH64_canonical_t c64;
    XXH32_canonicalFromHash(&c32, XXH32("abc", 3, 0));
    XXH64_canonicalFromHash(&c64, XXH64("abc", 3, 0));
    std::string shown = "xxh32:";
    for (unsigned char byte : c32.digest) shown += " " + hex32(byte).substr(6);
    shown += "\nxxh64:";
    for (unsigned char byte : c64.digest) shown += " " + hex32(byte).substr(6);
    shown += "\nback: " + hex32(XXH32_hashFromCanonical(&c32)) + " " + hex64(XXH64_hashFromCanonical(&c64));
    return shown;
}

NANOLIZE_SCENARIO(hash_from_canonical_bytes_counting_up) {
    XXH32_canonical_t c32;
    XXH64_canonical_t c64;
    for (std::size_t i = 0; i < 4; ++i) c32.digest[i] = static_cast<unsigned char>(0xA0 + i);
    for (std::size_t i = 0; i < 8; ++i) c64.digest[i] = static_cast<unsigned char>(0xF0 + i);
    return hex32(XXH32_hashFromCanonical(&c32)) + " " + hex64(XXH64_hashFromCanonical(&c64));
}

NANOLIZE_SCENARIO(version_number) {
    return std::to_string(XXH_versionNumber());
}
