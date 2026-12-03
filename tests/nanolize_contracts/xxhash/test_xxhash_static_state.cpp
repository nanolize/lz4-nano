// With XXH_STATIC_LINKING_ONLY set before lib/xxhash.h is included, the state
// structures XXH32_state_t and XXH64_state_t are complete types: a state can
// live on the stack or inside another object and is used through the same
// streaming functions, without createState and freeState.
#include "nanolize.h"

#include <cstddef>
#include <vector>

#define XXH_STATIC_LINKING_ONLY
#include "xxhash.h"

namespace {

const unsigned int kPrime = 2654435761U;

// Byte i is the top byte of i * 2654435761 (mod 2^32).
std::vector<unsigned char> pattern_buffer(std::size_t n) {
    std::vector<unsigned char> out(n + 1);  // never empty, so the pointer is valid
    for (std::size_t i = 0; i < n; ++i) {
        out[i] = static_cast<unsigned char>((static_cast<unsigned int>(i) * kPrime) >> 24);
    }
    return out;
}

struct Hashers {
    XXH32_state_t h32;
    XXH64_state_t h64;
};

}  // namespace

NANOLIZE_TEST(xxh32_state_on_the_stack) {
    const std::vector<unsigned char> buf = pattern_buffer(100);
    XXH32_state_t state = XXH32_state_t();
    NANOLIZE_CHECK(XXH32_reset(&state, 0) == XXH_OK);
    NANOLIZE_CHECK(XXH32_digest(&state) == 0x02CC5D05U);
    NANOLIZE_CHECK(XXH32_update(&state, buf.data(), 15) == XXH_OK);
    NANOLIZE_CHECK(XXH32_digest(&state) == 0xAA5D3FEAU);
    NANOLIZE_CHECK(XXH32_update(&state, buf.data() + 15, 85) == XXH_OK);
    NANOLIZE_CHECK(XXH32_digest(&state) == 0x343CEF9AU);
    // the same object again, with another seed
    NANOLIZE_CHECK(XXH32_reset(&state, kPrime) == XXH_OK);
    NANOLIZE_CHECK(XXH32_update(&state, buf.data(), 100) == XXH_OK);
    NANOLIZE_CHECK(XXH32_digest(&state) == 0x4812DA78U);
}

NANOLIZE_TEST(xxh64_state_on_the_stack) {
    const std::vector<unsigned char> buf = pattern_buffer(100);
    XXH64_state_t state = XXH64_state_t();
    NANOLIZE_CHECK(XXH64_reset(&state, 0) == XXH_OK);
    NANOLIZE_CHECK(XXH64_digest(&state) == 0xEF46DB3751D8E999ULL);
    NANOLIZE_CHECK(XXH64_update(&state, buf.data(), 15) == XXH_OK);
    NANOLIZE_CHECK(XXH64_digest(&state) == 0x241184D4482FF811ULL);
    NANOLIZE_CHECK(XXH64_update(&state, buf.data() + 15, 85) == XXH_OK);
    NANOLIZE_CHECK(XXH64_digest(&state) == 0x8A5B7A72E578E053ULL);
    NANOLIZE_CHECK(XXH64_reset(&state, kPrime) == XXH_OK);
    NANOLIZE_CHECK(XXH64_update(&state, buf.data(), 100) == XXH_OK);
    NANOLIZE_CHECK(XXH64_digest(&state) == 0xE31C1DBF81FBA5A6ULL);
}

NANOLIZE_TEST(states_as_members_of_one_object) {
    const std::vector<unsigned char> buf = pattern_buffer(100);
    Hashers hashers = Hashers();
    NANOLIZE_CHECK(XXH32_reset(&hashers.h32, 0) == XXH_OK);
    NANOLIZE_CHECK(XXH64_reset(&hashers.h64, 0) == XXH_OK);
    for (std::size_t pos = 0; pos < 100; pos += 5) {
        NANOLIZE_CHECK(XXH32_update(&hashers.h32, buf.data() + pos, 5) == XXH_OK);
        NANOLIZE_CHECK(XXH64_update(&hashers.h64, buf.data() + pos, 5) == XXH_OK);
    }
    NANOLIZE_CHECK(XXH32_digest(&hashers.h32) == 0x343CEF9AU);
    NANOLIZE_CHECK(XXH64_digest(&hashers.h64) == 0x8A5B7A72E578E053ULL);
}

NANOLIZE_TEST(xxh32_copy_between_stack_and_allocated_state) {
    const std::vector<unsigned char> buf = pattern_buffer(100);
    XXH32_state_t local = XXH32_state_t();
    XXH32_state_t* const heap = XXH32_createState();
    NANOLIZE_CHECK(heap != nullptr);
    NANOLIZE_CHECK(XXH32_reset(&local, 0) == XXH_OK);
    NANOLIZE_CHECK(XXH32_update(&local, buf.data(), 15) == XXH_OK);
    XXH32_copyState(heap, &local);
    NANOLIZE_CHECK(XXH32_update(heap, buf.data() + 15, 85) == XXH_OK);
    NANOLIZE_CHECK(XXH32_digest(heap) == 0x343CEF9AU);
    NANOLIZE_CHECK(XXH32_digest(&local) == 0xAA5D3FEAU);
    // and back: the stack state takes over the finished stream
    XXH32_copyState(&local, heap);
    NANOLIZE_CHECK(XXH32_digest(&local) == 0x343CEF9AU);
    NANOLIZE_CHECK(XXH32_freeState(heap) == XXH_OK);
    // a copy outlives the state it was taken from
    NANOLIZE_CHECK(XXH32_digest(&local) == 0x343CEF9AU);
}

NANOLIZE_TEST(xxh64_copy_between_stack_and_allocated_state) {
    const std::vector<unsigned char> buf = pattern_buffer(100);
    XXH64_state_t local = XXH64_state_t();
    XXH64_state_t* const heap = XXH64_createState();
    NANOLIZE_CHECK(heap != nullptr);
    NANOLIZE_CHECK(XXH64_reset(&local, 0) == XXH_OK);
    NANOLIZE_CHECK(XXH64_update(&local, buf.data(), 15) == XXH_OK);
    XXH64_copyState(heap, &local);
    NANOLIZE_CHECK(XXH64_update(heap, buf.data() + 15, 85) == XXH_OK);
    NANOLIZE_CHECK(XXH64_digest(heap) == 0x8A5B7A72E578E053ULL);
    NANOLIZE_CHECK(XXH64_digest(&local) == 0x241184D4482FF811ULL);
    XXH64_copyState(&local, heap);
    NANOLIZE_CHECK(XXH64_digest(&local) == 0x8A5B7A72E578E053ULL);
    NANOLIZE_CHECK(XXH64_freeState(heap) == XXH_OK);
    NANOLIZE_CHECK(XXH64_digest(&local) == 0x8A5B7A72E578E053ULL);
}
