// Sequences of calls on the streaming states of lib/xxhash.h: each case shows
// the return codes and the digests, in hex, in the order of the calls.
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

std::string code(XXH_errorcode value) {
    return std::to_string(static_cast<int>(value));
}

}  // namespace

NANOLIZE_SCENARIO(xxh32_digest_without_update_seeds_0_1_max) {
    XXH32_state_t* const state = XXH32_createState();
    if (state == nullptr) return "no state";
    std::string shown;
    const unsigned int seeds[] = {0U, 1U, 0xFFFFFFFFU};
    for (unsigned int seed : seeds) {
        shown += "reset=" + code(XXH32_reset(state, seed));
        shown += " digest=" + hex32(XXH32_digest(state)) + "\n";
    }
    shown += "free=" + code(XXH32_freeState(state));
    return shown;
}

NANOLIZE_SCENARIO(xxh64_digest_without_update_seeds_0_1_max) {
    XXH64_state_t* const state = XXH64_createState();
    if (state == nullptr) return "no state";
    std::string shown;
    const unsigned long long seeds[] = {0ULL, 1ULL, 0xFFFFFFFFFFFFFFFFULL};
    for (unsigned long long seed : seeds) {
        shown += "reset=" + code(XXH64_reset(state, seed));
        shown += " digest=" + hex64(XXH64_digest(state)) + "\n";
    }
    shown += "free=" + code(XXH64_freeState(state));
    return shown;
}

NANOLIZE_SCENARIO(xxh32_digest_after_each_of_40_single_bytes) {
    const std::vector<unsigned char> buf = pattern_buffer(40);
    XXH32_state_t* const state = XXH32_createState();
    if (state == nullptr) return "no state";
    std::string shown = "reset=" + code(XXH32_reset(state, 7)) + "\n";
    for (std::size_t i = 0; i < 40; ++i) {
        shown += code(XXH32_update(state, buf.data() + i, 1));
        shown += ":" + hex32(XXH32_digest(state)) + "\n";
    }
    shown += "free=" + code(XXH32_freeState(state));
    return shown;
}

NANOLIZE_SCENARIO(xxh64_digest_after_each_of_70_single_bytes) {
    const std::vector<unsigned char> buf = pattern_buffer(70);
    XXH64_state_t* const state = XXH64_createState();
    if (state == nullptr) return "no state";
    std::string shown = "reset=" + code(XXH64_reset(state, 7)) + "\n";
    for (std::size_t i = 0; i < 70; ++i) {
        shown += code(XXH64_update(state, buf.data() + i, 1));
        shown += ":" + hex64(XXH64_digest(state)) + "\n";
    }
    shown += "free=" + code(XXH64_freeState(state));
    return shown;
}

NANOLIZE_SCENARIO(xxh32_updates_of_growing_sizes_0_to_40) {
    const std::vector<unsigned char> buf = pattern_buffer(820);
    XXH32_state_t* const state = XXH32_createState();
    if (state == nullptr) return "no state";
    std::string shown = "reset=" + code(XXH32_reset(state, 0)) + "\n";
    std::size_t pos = 0;
    for (std::size_t size = 0; size <= 40; ++size) {
        shown += std::to_string(size) + ":" + code(XXH32_update(state, buf.data() + pos, size));
        shown += ":" + hex32(XXH32_digest(state)) + "\n";
        pos += size;
    }
    shown += "one_shot=" + hex32(XXH32(buf.data(), pos, 0));
    XXH32_freeState(state);
    return shown;
}

NANOLIZE_SCENARIO(xxh64_updates_of_growing_sizes_0_to_40) {
    const std::vector<unsigned char> buf = pattern_buffer(820);
    XXH64_state_t* const state = XXH64_createState();
    if (state == nullptr) return "no state";
    std::string shown = "reset=" + code(XXH64_reset(state, 0)) + "\n";
    std::size_t pos = 0;
    for (std::size_t size = 0; size <= 40; ++size) {
        shown += std::to_string(size) + ":" + code(XXH64_update(state, buf.data() + pos, size));
        shown += ":" + hex64(XXH64_digest(state)) + "\n";
        pos += size;
    }
    shown += "one_shot=" + hex64(XXH64(buf.data(), pos, 0));
    XXH64_freeState(state);
    return shown;
}

NANOLIZE_SCENARIO(xxh32_update_with_null_input_between_two_updates) {
    const std::vector<unsigned char> buf = pattern_buffer(50);
    XXH32_state_t* const state = XXH32_createState();
    if (state == nullptr) return "no state";
    std::string shown = "reset=" + code(XXH32_reset(state, 0));
    shown += " update=" + code(XXH32_update(state, buf.data(), 20));
    shown += " digest=" + hex32(XXH32_digest(state));
    shown += " null=" + code(XXH32_update(state, nullptr, 0));
    shown += " digest=" + hex32(XXH32_digest(state));
    shown += " update=" + code(XXH32_update(state, buf.data() + 20, 30));
    shown += " digest=" + hex32(XXH32_digest(state));
    shown += " free=" + code(XXH32_freeState(state));
    return shown;
}

NANOLIZE_SCENARIO(xxh64_update_with_null_input_between_two_updates) {
    const std::vector<unsigned char> buf = pattern_buffer(50);
    XXH64_state_t* const state = XXH64_createState();
    if (state == nullptr) return "no state";
    std::string shown = "reset=" + code(XXH64_reset(state, 0));
    shown += " update=" + code(XXH64_update(state, buf.data(), 20));
    shown += " digest=" + hex64(XXH64_digest(state));
    shown += " null=" + code(XXH64_update(state, nullptr, 0));
    shown += " digest=" + hex64(XXH64_digest(state));
    shown += " update=" + code(XXH64_update(state, buf.data() + 20, 30));
    shown += " digest=" + hex64(XXH64_digest(state));
    shown += " free=" + code(XXH64_freeState(state));
    return shown;
}

NANOLIZE_SCENARIO(xxh32_reset_after_long_and_short_streams) {
    const std::vector<unsigned char> buf = pattern_buffer(200);
    XXH32_state_t* const state = XXH32_createState();
    if (state == nullptr) return "no state";
    std::string shown;
    const std::size_t lengths[] = {200, 3, 16, 0, 15, 200};
    unsigned int seed = 100;
    for (std::size_t len : lengths) {
        shown += "reset=" + code(XXH32_reset(state, seed));
        shown += " update=" + code(XXH32_update(state, buf.data(), len));
        shown += " digest=" + hex32(XXH32_digest(state)) + "\n";
        ++seed;
    }
    shown += "reset_twice=" + code(XXH32_reset(state, 5));
    shown += code(XXH32_reset(state, 5));
    shown += " digest=" + hex32(XXH32_digest(state));
    XXH32_freeState(state);
    return shown;
}

NANOLIZE_SCENARIO(xxh64_reset_after_long_and_short_streams) {
    const std::vector<unsigned char> buf = pattern_buffer(200);
    XXH64_state_t* const state = XXH64_createState();
    if (state == nullptr) return "no state";
    std::string shown;
    const std::size_t lengths[] = {200, 3, 32, 0, 31, 200};
    unsigned long long seed = 100;
    for (std::size_t len : lengths) {
        shown += "reset=" + code(XXH64_reset(state, seed));
        shown += " update=" + code(XXH64_update(state, buf.data(), len));
        shown += " digest=" + hex64(XXH64_digest(state)) + "\n";
        ++seed;
    }
    shown += "reset_twice=" + code(XXH64_reset(state, 5));
    shown += code(XXH64_reset(state, 5));
    shown += " digest=" + hex64(XXH64_digest(state));
    XXH64_freeState(state);
    return shown;
}

NANOLIZE_SCENARIO(xxh32_copy_state_after_23_bytes_then_different_tails) {
    const std::vector<unsigned char> buf = pattern_buffer(90);
    XXH32_state_t* const first = XXH32_createState();
    XXH32_state_t* const second = XXH32_createState();
    if (first == nullptr || second == nullptr) return "no state";
    XXH32_reset(first, 9);
    XXH32_reset(second, 1234);
    XXH32_update(first, buf.data(), 23);
    XXH32_copyState(second, first);
    std::string shown = "copied=" + hex32(XXH32_digest(first)) + " " + hex32(XXH32_digest(second));
    XXH32_update(first, buf.data() + 23, 40);
    XXH32_update(second, buf.data() + 50, 40);
    shown += " tails=" + hex32(XXH32_digest(first)) + " " + hex32(XXH32_digest(second));
    XXH32_copyState(first, second);
    shown += " copied_back=" + hex32(XXH32_digest(first));
    XXH32_freeState(first);
    XXH32_freeState(second);
    return shown;
}

NANOLIZE_SCENARIO(xxh64_copy_state_after_45_bytes_then_different_tails) {
    const std::vector<unsigned char> buf = pattern_buffer(90);
    XXH64_state_t* const first = XXH64_createState();
    XXH64_state_t* const second = XXH64_createState();
    if (first == nullptr || second == nullptr) return "no state";
    XXH64_reset(first, 9);
    XXH64_reset(second, 1234);
    XXH64_update(first, buf.data(), 45);
    XXH64_copyState(second, first);
    std::string shown = "copied=" + hex64(XXH64_digest(first)) + " " + hex64(XXH64_digest(second));
    XXH64_update(first, buf.data() + 45, 40);
    XXH64_update(second, buf.data() + 50, 40);
    shown += " tails=" + hex64(XXH64_digest(first)) + " " + hex64(XXH64_digest(second));
    XXH64_copyState(first, second);
    shown += " copied_back=" + hex64(XXH64_digest(first));
    XXH64_freeState(first);
    XXH64_freeState(second);
    return shown;
}

NANOLIZE_SCENARIO(one_megabyte_in_updates_of_4099_bytes) {
    const std::size_t total = 1048576;
    const std::vector<unsigned char> buf = pattern_buffer(total);
    XXH32_state_t* const s32 = XXH32_createState();
    XXH64_state_t* const s64 = XXH64_createState();
    if (s32 == nullptr || s64 == nullptr) return "no state";
    XXH32_reset(s32, 0);
    XXH64_reset(s64, 0);
    std::size_t pos = 0;
    while (pos < total) {
        const std::size_t take = (total - pos < 4099) ? (total - pos) : 4099;
        XXH32_update(s32, buf.data() + pos, take);
        XXH64_update(s64, buf.data() + pos, take);
        pos += take;
    }
    const std::string shown = hex32(XXH32_digest(s32)) + " " + hex64(XXH64_digest(s64));
    XXH32_freeState(s32);
    XXH64_freeState(s64);
    return shown;
}

NANOLIZE_SCENARIO(free_state_given_a_null_pointer) {
    XXH32_state_t* const none32 = nullptr;
    XXH64_state_t* const none64 = nullptr;
    const XXH32_hash_t still_works = XXH32("abc", 3, 0);
    return "xxh32=" + code(XXH32_freeState(none32)) + " xxh64=" + code(XXH64_freeState(none64)) +
           " after=" + hex32(still_works);
}
