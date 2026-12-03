// The streaming functions of lib/xxhash.h (createState, reset, update, digest,
// copyState, freeState) for XXH32 and XXH64: a streamed hash equals the
// one-shot hash however the input is cut, and digest leaves the state as it is.
#include "nanolize.h"

#include <cstddef>
#include <vector>

#include "xxhash.h"

namespace {

const unsigned int kPrime = 2654435761U;

// Byte i is the top byte of i * 2654435761 (mod 2^32).
std::vector<unsigned char> pattern_buffer(std::size_t n) {
    std::vector<unsigned char> out(n + 1);
    for (std::size_t i = 0; i < n; ++i) {
        out[i] = static_cast<unsigned char>((static_cast<unsigned int>(i) * kPrime) >> 24);
    }
    return out;
}

// Feeds buf[0..n) to the state in pieces of `chunk` bytes; false when an
// update does not return XXH_OK.
bool feed32(XXH32_state_t* state, const unsigned char* buf, std::size_t n, std::size_t chunk) {
    std::size_t pos = 0;
    while (pos < n) {
        const std::size_t take = (n - pos < chunk) ? (n - pos) : chunk;
        if (XXH32_update(state, buf + pos, take) != XXH_OK) return false;
        pos += take;
    }
    return true;
}

bool feed64(XXH64_state_t* state, const unsigned char* buf, std::size_t n, std::size_t chunk) {
    std::size_t pos = 0;
    while (pos < n) {
        const std::size_t take = (n - pos < chunk) ? (n - pos) : chunk;
        if (XXH64_update(state, buf + pos, take) != XXH_OK) return false;
        pos += take;
    }
    return true;
}

const std::size_t kChunks[] = {1, 2, 3, 4, 5, 7, 8, 9, 15, 16, 17, 31, 32, 33, 63, 64, 65, 100, 999, 1000, 4096};

}  // namespace

NANOLIZE_TEST(xxh32_digest_of_fresh_state_is_hash_of_empty_input) {
    XXH32_state_t* const state = XXH32_createState();
    NANOLIZE_CHECK(state != nullptr);
    NANOLIZE_CHECK(XXH32_reset(state, 0) == XXH_OK);
    NANOLIZE_CHECK(XXH32_digest(state) == 0x02CC5D05U);
    NANOLIZE_CHECK(XXH32_reset(state, kPrime) == XXH_OK);
    NANOLIZE_CHECK(XXH32_digest(state) == 0x36B78AE7U);
    NANOLIZE_CHECK(XXH32_freeState(state) == XXH_OK);
}

NANOLIZE_TEST(xxh64_digest_of_fresh_state_is_hash_of_empty_input) {
    XXH64_state_t* const state = XXH64_createState();
    NANOLIZE_CHECK(state != nullptr);
    NANOLIZE_CHECK(XXH64_reset(state, 0) == XXH_OK);
    NANOLIZE_CHECK(XXH64_digest(state) == 0xEF46DB3751D8E999ULL);
    NANOLIZE_CHECK(XXH64_reset(state, kPrime) == XXH_OK);
    NANOLIZE_CHECK(XXH64_digest(state) == 0xAC75FDA2929B17EFULL);
    NANOLIZE_CHECK(XXH64_freeState(state) == XXH_OK);
}

NANOLIZE_TEST(xxh32_every_cut_into_two_updates) {
    const std::vector<unsigned char> buf = pattern_buffer(100);
    XXH32_state_t* const state = XXH32_createState();
    NANOLIZE_CHECK(state != nullptr);
    for (std::size_t cut = 0; cut <= 100; ++cut) {
        NANOLIZE_CHECK(XXH32_reset(state, 0) == XXH_OK);
        NANOLIZE_CHECK(XXH32_update(state, buf.data(), cut) == XXH_OK);
        NANOLIZE_CHECK(XXH32_update(state, buf.data() + cut, 100 - cut) == XXH_OK);
        NANOLIZE_CHECK(XXH32_digest(state) == 0x343CEF9AU);

        NANOLIZE_CHECK(XXH32_reset(state, kPrime) == XXH_OK);
        NANOLIZE_CHECK(XXH32_update(state, buf.data(), cut) == XXH_OK);
        NANOLIZE_CHECK(XXH32_update(state, buf.data() + cut, 100 - cut) == XXH_OK);
        NANOLIZE_CHECK(XXH32_digest(state) == 0x4812DA78U);
    }
    NANOLIZE_CHECK(XXH32_freeState(state) == XXH_OK);
}

NANOLIZE_TEST(xxh64_every_cut_into_two_updates) {
    const std::vector<unsigned char> buf = pattern_buffer(100);
    XXH64_state_t* const state = XXH64_createState();
    NANOLIZE_CHECK(state != nullptr);
    for (std::size_t cut = 0; cut <= 100; ++cut) {
        NANOLIZE_CHECK(XXH64_reset(state, 0) == XXH_OK);
        NANOLIZE_CHECK(XXH64_update(state, buf.data(), cut) == XXH_OK);
        NANOLIZE_CHECK(XXH64_update(state, buf.data() + cut, 100 - cut) == XXH_OK);
        NANOLIZE_CHECK(XXH64_digest(state) == 0x8A5B7A72E578E053ULL);

        NANOLIZE_CHECK(XXH64_reset(state, kPrime) == XXH_OK);
        NANOLIZE_CHECK(XXH64_update(state, buf.data(), cut) == XXH_OK);
        NANOLIZE_CHECK(XXH64_update(state, buf.data() + cut, 100 - cut) == XXH_OK);
        NANOLIZE_CHECK(XXH64_digest(state) == 0xE31C1DBF81FBA5A6ULL);
    }
    NANOLIZE_CHECK(XXH64_freeState(state) == XXH_OK);
}

NANOLIZE_TEST(xxh32_every_chunk_size) {
    const std::vector<unsigned char> buf = pattern_buffer(4096);
    XXH32_state_t* const state = XXH32_createState();
    NANOLIZE_CHECK(state != nullptr);
    std::size_t tried = 0;
    for (std::size_t chunk : kChunks) {
        NANOLIZE_CHECK(XXH32_reset(state, 0) == XXH_OK);
        NANOLIZE_CHECK(feed32(state, buf.data(), 1000, chunk));
        NANOLIZE_CHECK(XXH32_digest(state) == 0x609CD97AU);

        NANOLIZE_CHECK(XXH32_reset(state, kPrime) == XXH_OK);
        NANOLIZE_CHECK(feed32(state, buf.data(), 4096, chunk));
        NANOLIZE_CHECK(XXH32_digest(state) == 0x6DF624D7U);
        ++tried;
    }
    NANOLIZE_CHECK(tried == 21);
    NANOLIZE_CHECK(XXH32_freeState(state) == XXH_OK);
}

NANOLIZE_TEST(xxh64_every_chunk_size) {
    const std::vector<unsigned char> buf = pattern_buffer(4096);
    XXH64_state_t* const state = XXH64_createState();
    NANOLIZE_CHECK(state != nullptr);
    std::size_t tried = 0;
    for (std::size_t chunk : kChunks) {
        NANOLIZE_CHECK(XXH64_reset(state, 0) == XXH_OK);
        NANOLIZE_CHECK(feed64(state, buf.data(), 1000, chunk));
        NANOLIZE_CHECK(XXH64_digest(state) == 0x8420ADDB9882CC1BULL);

        NANOLIZE_CHECK(XXH64_reset(state, kPrime) == XXH_OK);
        NANOLIZE_CHECK(feed64(state, buf.data(), 4096, chunk));
        NANOLIZE_CHECK(XXH64_digest(state) == 0x9041FE94FA707902ULL);
        ++tried;
    }
    NANOLIZE_CHECK(tried == 21);
    NANOLIZE_CHECK(XXH64_freeState(state) == XXH_OK);
}

NANOLIZE_TEST(xxh32_uneven_pieces_across_stripe_boundaries) {
    const std::vector<unsigned char> buf = pattern_buffer(257);
    // 15 + 1 + 16 + 17 + 0 + 31 + 1 + 48 + 128 = 257
    const std::size_t pieces[] = {15, 1, 16, 17, 0, 31, 1, 48, 128};
    XXH32_state_t* const state = XXH32_createState();
    NANOLIZE_CHECK(state != nullptr);
    NANOLIZE_CHECK(XXH32_reset(state, 0) == XXH_OK);
    std::size_t pos = 0;
    for (std::size_t piece : pieces) {
        NANOLIZE_CHECK(XXH32_update(state, buf.data() + pos, piece) == XXH_OK);
        pos += piece;
    }
    NANOLIZE_CHECK(pos == 257);
    NANOLIZE_CHECK(XXH32_digest(state) == 0xC623BFEFU);
    NANOLIZE_CHECK(XXH32_freeState(state) == XXH_OK);
}

NANOLIZE_TEST(xxh64_uneven_pieces_across_stripe_boundaries) {
    const std::vector<unsigned char> buf = pattern_buffer(257);
    // 31 + 1 + 32 + 33 + 0 + 63 + 1 + 7 + 89 = 257
    const std::size_t pieces[] = {31, 1, 32, 33, 0, 63, 1, 7, 89};
    XXH64_state_t* const state = XXH64_createState();
    NANOLIZE_CHECK(state != nullptr);
    NANOLIZE_CHECK(XXH64_reset(state, 0) == XXH_OK);
    std::size_t pos = 0;
    for (std::size_t piece : pieces) {
        NANOLIZE_CHECK(XXH64_update(state, buf.data() + pos, piece) == XXH_OK);
        pos += piece;
    }
    NANOLIZE_CHECK(pos == 257);
    NANOLIZE_CHECK(XXH64_digest(state) == 0x9B92E839F3C36157ULL);
    NANOLIZE_CHECK(XXH64_freeState(state) == XXH_OK);
}

NANOLIZE_TEST(xxh32_digest_after_each_byte_leaves_state_unchanged) {
    const std::vector<unsigned char> buf = pattern_buffer(100);
    XXH32_state_t* const state = XXH32_createState();
    NANOLIZE_CHECK(state != nullptr);
    NANOLIZE_CHECK(XXH32_reset(state, 0) == XXH_OK);
    for (std::size_t n = 0; n < 100; ++n) {
        // the digest of a prefix is the hash of that prefix, asked twice
        const XXH32_hash_t first = XXH32_digest(state);
        NANOLIZE_CHECK(first == XXH32(buf.data(), n, 0));
        NANOLIZE_CHECK(XXH32_digest(state) == first);
        if (n == 0) { NANOLIZE_CHECK(first == 0x02CC5D05U); }
        if (n == 2) { NANOLIZE_CHECK(first == 0x23028599U); }
        if (n == 15) { NANOLIZE_CHECK(first == 0xAA5D3FEAU); }
        NANOLIZE_CHECK(XXH32_update(state, buf.data() + n, 1) == XXH_OK);
    }
    // 100 digests on the way did not disturb the final value
    NANOLIZE_CHECK(XXH32_digest(state) == 0x343CEF9AU);
    NANOLIZE_CHECK(XXH32_digest(state) == 0x343CEF9AU);
    NANOLIZE_CHECK(XXH32_freeState(state) == XXH_OK);
}

NANOLIZE_TEST(xxh64_digest_after_each_byte_leaves_state_unchanged) {
    const std::vector<unsigned char> buf = pattern_buffer(100);
    XXH64_state_t* const state = XXH64_createState();
    NANOLIZE_CHECK(state != nullptr);
    NANOLIZE_CHECK(XXH64_reset(state, 0) == XXH_OK);
    for (std::size_t n = 0; n < 100; ++n) {
        const XXH64_hash_t first = XXH64_digest(state);
        NANOLIZE_CHECK(first == XXH64(buf.data(), n, 0));
        NANOLIZE_CHECK(XXH64_digest(state) == first);
        if (n == 0) { NANOLIZE_CHECK(first == 0xEF46DB3751D8E999ULL); }
        if (n == 2) { NANOLIZE_CHECK(first == 0xB44DF1BB1534E192ULL); }
        if (n == 15) { NANOLIZE_CHECK(first == 0x241184D4482FF811ULL); }
        NANOLIZE_CHECK(XXH64_update(state, buf.data() + n, 1) == XXH_OK);
    }
    NANOLIZE_CHECK(XXH64_digest(state) == 0x8A5B7A72E578E053ULL);
    NANOLIZE_CHECK(XXH64_digest(state) == 0x8A5B7A72E578E053ULL);
    NANOLIZE_CHECK(XXH64_freeState(state) == XXH_OK);
}

NANOLIZE_TEST(xxh32_empty_update_changes_nothing) {
    const std::vector<unsigned char> buf = pattern_buffer(100);
    XXH32_state_t* const state = XXH32_createState();
    NANOLIZE_CHECK(state != nullptr);
    NANOLIZE_CHECK(XXH32_reset(state, 0) == XXH_OK);
    NANOLIZE_CHECK(XXH32_update(state, buf.data(), 0) == XXH_OK);
    NANOLIZE_CHECK(XXH32_digest(state) == 0x02CC5D05U);
    NANOLIZE_CHECK(XXH32_update(state, buf.data(), 15) == XXH_OK);
    NANOLIZE_CHECK(XXH32_update(state, buf.data() + 15, 0) == XXH_OK);
    NANOLIZE_CHECK(XXH32_digest(state) == 0xAA5D3FEAU);
    NANOLIZE_CHECK(XXH32_update(state, buf.data() + 15, 85) == XXH_OK);
    NANOLIZE_CHECK(XXH32_update(state, buf.data() + 100, 0) == XXH_OK);
    NANOLIZE_CHECK(XXH32_digest(state) == 0x343CEF9AU);
    NANOLIZE_CHECK(XXH32_freeState(state) == XXH_OK);
}

NANOLIZE_TEST(xxh64_empty_update_changes_nothing) {
    const std::vector<unsigned char> buf = pattern_buffer(100);
    XXH64_state_t* const state = XXH64_createState();
    NANOLIZE_CHECK(state != nullptr);
    NANOLIZE_CHECK(XXH64_reset(state, 0) == XXH_OK);
    NANOLIZE_CHECK(XXH64_update(state, buf.data(), 0) == XXH_OK);
    NANOLIZE_CHECK(XXH64_digest(state) == 0xEF46DB3751D8E999ULL);
    NANOLIZE_CHECK(XXH64_update(state, buf.data(), 15) == XXH_OK);
    NANOLIZE_CHECK(XXH64_update(state, buf.data() + 15, 0) == XXH_OK);
    NANOLIZE_CHECK(XXH64_digest(state) == 0x241184D4482FF811ULL);
    NANOLIZE_CHECK(XXH64_update(state, buf.data() + 15, 85) == XXH_OK);
    NANOLIZE_CHECK(XXH64_update(state, buf.data() + 100, 0) == XXH_OK);
    NANOLIZE_CHECK(XXH64_digest(state) == 0x8A5B7A72E578E053ULL);
    NANOLIZE_CHECK(XXH64_freeState(state) == XXH_OK);
}

NANOLIZE_TEST(xxh32_reset_starts_over_with_the_new_seed) {
    const std::vector<unsigned char> buf = pattern_buffer(100);
    XXH32_state_t* const state = XXH32_createState();
    NANOLIZE_CHECK(state != nullptr);
    NANOLIZE_CHECK(XXH32_reset(state, 0) == XXH_OK);
    NANOLIZE_CHECK(XXH32_update(state, buf.data(), 100) == XXH_OK);
    NANOLIZE_CHECK(XXH32_digest(state) == 0x343CEF9AU);
    // a reset in the middle of a stream forgets what was fed, long or short
    NANOLIZE_CHECK(XXH32_reset(state, kPrime) == XXH_OK);
    NANOLIZE_CHECK(XXH32_update(state, buf.data(), 15) == XXH_OK);
    NANOLIZE_CHECK(XXH32_digest(state) == 0x03FE0191U);
    NANOLIZE_CHECK(XXH32_reset(state, kPrime) == XXH_OK);
    NANOLIZE_CHECK(XXH32_reset(state, 0) == XXH_OK);
    NANOLIZE_CHECK(XXH32_update(state, buf.data(), 2) == XXH_OK);
    NANOLIZE_CHECK(XXH32_digest(state) == 0x23028599U);
    NANOLIZE_CHECK(XXH32_reset(state, kPrime) == XXH_OK);
    NANOLIZE_CHECK(XXH32_update(state, buf.data(), 100) == XXH_OK);
    NANOLIZE_CHECK(XXH32_digest(state) == 0x4812DA78U);
    NANOLIZE_CHECK(XXH32_freeState(state) == XXH_OK);
}

NANOLIZE_TEST(xxh64_reset_starts_over_with_the_new_seed) {
    const std::vector<unsigned char> buf = pattern_buffer(100);
    XXH64_state_t* const state = XXH64_createState();
    NANOLIZE_CHECK(state != nullptr);
    NANOLIZE_CHECK(XXH64_reset(state, 0) == XXH_OK);
    NANOLIZE_CHECK(XXH64_update(state, buf.data(), 100) == XXH_OK);
    NANOLIZE_CHECK(XXH64_digest(state) == 0x8A5B7A72E578E053ULL);
    NANOLIZE_CHECK(XXH64_reset(state, kPrime) == XXH_OK);
    NANOLIZE_CHECK(XXH64_update(state, buf.data(), 15) == XXH_OK);
    NANOLIZE_CHECK(XXH64_digest(state) == 0xF5AC2244AC64C6B0ULL);
    NANOLIZE_CHECK(XXH64_reset(state, kPrime) == XXH_OK);
    NANOLIZE_CHECK(XXH64_reset(state, 0) == XXH_OK);
    NANOLIZE_CHECK(XXH64_update(state, buf.data(), 2) == XXH_OK);
    NANOLIZE_CHECK(XXH64_digest(state) == 0xB44DF1BB1534E192ULL);
    NANOLIZE_CHECK(XXH64_reset(state, kPrime) == XXH_OK);
    NANOLIZE_CHECK(XXH64_update(state, buf.data(), 100) == XXH_OK);
    NANOLIZE_CHECK(XXH64_digest(state) == 0xE31C1DBF81FBA5A6ULL);
    NANOLIZE_CHECK(XXH64_freeState(state) == XXH_OK);
}

NANOLIZE_TEST(xxh32_copy_state_continues_independently) {
    const std::vector<unsigned char> buf = pattern_buffer(100);
    XXH32_state_t* const src = XXH32_createState();
    XXH32_state_t* const dst = XXH32_createState();
    NANOLIZE_CHECK(src != nullptr);
    NANOLIZE_CHECK(dst != nullptr);
    NANOLIZE_CHECK(XXH32_reset(src, 0) == XXH_OK);
    NANOLIZE_CHECK(XXH32_update(src, buf.data(), 15) == XXH_OK);
    // the copy replaces whatever the destination held
    NANOLIZE_CHECK(XXH32_reset(dst, kPrime) == XXH_OK);
    NANOLIZE_CHECK(XXH32_update(dst, buf.data(), 50) == XXH_OK);
    XXH32_copyState(dst, src);
    NANOLIZE_CHECK(XXH32_digest(dst) == 0xAA5D3FEAU);
    // the copy goes on to the full input, the source stays at 15 bytes
    NANOLIZE_CHECK(XXH32_update(dst, buf.data() + 15, 85) == XXH_OK);
    NANOLIZE_CHECK(XXH32_digest(dst) == 0x343CEF9AU);
    NANOLIZE_CHECK(XXH32_digest(src) == 0xAA5D3FEAU);
    NANOLIZE_CHECK(XXH32_update(src, buf.data() + 15, 85) == XXH_OK);
    NANOLIZE_CHECK(XXH32_digest(src) == 0x343CEF9AU);
    NANOLIZE_CHECK(XXH32_freeState(src) == XXH_OK);
    NANOLIZE_CHECK(XXH32_freeState(dst) == XXH_OK);
}

NANOLIZE_TEST(xxh64_copy_state_continues_independently) {
    const std::vector<unsigned char> buf = pattern_buffer(100);
    XXH64_state_t* const src = XXH64_createState();
    XXH64_state_t* const dst = XXH64_createState();
    NANOLIZE_CHECK(src != nullptr);
    NANOLIZE_CHECK(dst != nullptr);
    NANOLIZE_CHECK(XXH64_reset(src, 0) == XXH_OK);
    NANOLIZE_CHECK(XXH64_update(src, buf.data(), 15) == XXH_OK);
    NANOLIZE_CHECK(XXH64_reset(dst, kPrime) == XXH_OK);
    NANOLIZE_CHECK(XXH64_update(dst, buf.data(), 50) == XXH_OK);
    XXH64_copyState(dst, src);
    NANOLIZE_CHECK(XXH64_digest(dst) == 0x241184D4482FF811ULL);
    NANOLIZE_CHECK(XXH64_update(dst, buf.data() + 15, 85) == XXH_OK);
    NANOLIZE_CHECK(XXH64_digest(dst) == 0x8A5B7A72E578E053ULL);
    NANOLIZE_CHECK(XXH64_digest(src) == 0x241184D4482FF811ULL);
    NANOLIZE_CHECK(XXH64_update(src, buf.data() + 15, 85) == XXH_OK);
    NANOLIZE_CHECK(XXH64_digest(src) == 0x8A5B7A72E578E053ULL);
    NANOLIZE_CHECK(XXH64_freeState(src) == XXH_OK);
    NANOLIZE_CHECK(XXH64_freeState(dst) == XXH_OK);
}

NANOLIZE_TEST(xxh32_two_states_do_not_share_anything) {
    const std::vector<unsigned char> buf = pattern_buffer(100);
    XXH32_state_t* const a = XXH32_createState();
    XXH32_state_t* const b = XXH32_createState();
    NANOLIZE_CHECK(a != nullptr);
    NANOLIZE_CHECK(b != nullptr);
    NANOLIZE_CHECK(XXH32_reset(a, 0) == XXH_OK);
    NANOLIZE_CHECK(XXH32_reset(b, kPrime) == XXH_OK);
    // interleaved updates of the same input, one state per seed
    for (std::size_t pos = 0; pos < 100; ++pos) {
        NANOLIZE_CHECK(XXH32_update(a, buf.data() + pos, 1) == XXH_OK);
        NANOLIZE_CHECK(XXH32_update(b, buf.data() + pos, 1) == XXH_OK);
    }
    NANOLIZE_CHECK(XXH32_digest(a) == 0x343CEF9AU);
    NANOLIZE_CHECK(XXH32_digest(b) == 0x4812DA78U);
    NANOLIZE_CHECK(XXH32_freeState(a) == XXH_OK);
    NANOLIZE_CHECK(XXH32_freeState(b) == XXH_OK);
}

NANOLIZE_TEST(xxh64_two_states_do_not_share_anything) {
    const std::vector<unsigned char> buf = pattern_buffer(100);
    XXH64_state_t* const a = XXH64_createState();
    XXH64_state_t* const b = XXH64_createState();
    NANOLIZE_CHECK(a != nullptr);
    NANOLIZE_CHECK(b != nullptr);
    NANOLIZE_CHECK(XXH64_reset(a, 0) == XXH_OK);
    NANOLIZE_CHECK(XXH64_reset(b, kPrime) == XXH_OK);
    for (std::size_t pos = 0; pos < 100; ++pos) {
        NANOLIZE_CHECK(XXH64_update(a, buf.data() + pos, 1) == XXH_OK);
        NANOLIZE_CHECK(XXH64_update(b, buf.data() + pos, 1) == XXH_OK);
    }
    NANOLIZE_CHECK(XXH64_digest(a) == 0x8A5B7A72E578E053ULL);
    NANOLIZE_CHECK(XXH64_digest(b) == 0xE31C1DBF81FBA5A6ULL);
    NANOLIZE_CHECK(XXH64_freeState(a) == XXH_OK);
    NANOLIZE_CHECK(XXH64_freeState(b) == XXH_OK);
}

NANOLIZE_TEST(xxh32_update_rejects_null_input) {
    const std::vector<unsigned char> buf = pattern_buffer(100);
    XXH32_state_t* const state = XXH32_createState();
    NANOLIZE_CHECK(state != nullptr);
    NANOLIZE_CHECK(XXH32_reset(state, 0) == XXH_OK);
    NANOLIZE_CHECK(XXH32_update(state, buf.data(), 15) == XXH_OK);
    // the project builds without XXH_ACCEPT_NULL_INPUT_POINTER: a null input
    // is an error, and the stream goes on as if the call had not been made
    NANOLIZE_CHECK(XXH32_update(state, nullptr, 0) == XXH_ERROR);
    NANOLIZE_CHECK(XXH32_digest(state) == 0xAA5D3FEAU);
    NANOLIZE_CHECK(XXH32_update(state, buf.data() + 15, 85) == XXH_OK);
    NANOLIZE_CHECK(XXH32_digest(state) == 0x343CEF9AU);
    NANOLIZE_CHECK(XXH32_freeState(state) == XXH_OK);
}

NANOLIZE_TEST(xxh64_update_rejects_null_input) {
    const std::vector<unsigned char> buf = pattern_buffer(100);
    XXH64_state_t* const state = XXH64_createState();
    NANOLIZE_CHECK(state != nullptr);
    NANOLIZE_CHECK(XXH64_reset(state, 0) == XXH_OK);
    NANOLIZE_CHECK(XXH64_update(state, buf.data(), 15) == XXH_OK);
    NANOLIZE_CHECK(XXH64_update(state, nullptr, 0) == XXH_ERROR);
    NANOLIZE_CHECK(XXH64_digest(state) == 0x241184D4482FF811ULL);
    NANOLIZE_CHECK(XXH64_update(state, buf.data() + 15, 85) == XXH_OK);
    NANOLIZE_CHECK(XXH64_digest(state) == 0x8A5B7A72E578E053ULL);
    NANOLIZE_CHECK(XXH64_freeState(state) == XXH_OK);
}

NANOLIZE_TEST(error_codes_are_zero_for_ok_and_one_for_error) {
    XXH32_state_t* const state = XXH32_createState();
    NANOLIZE_CHECK(state != nullptr);
    const XXH_errorcode reset = XXH32_reset(state, 0);
    const XXH_errorcode rejected = XXH32_update(state, nullptr, 0);
    const XXH_errorcode freed = XXH32_freeState(state);
    NANOLIZE_CHECK(static_cast<int>(reset) == 0);
    NANOLIZE_CHECK(static_cast<int>(rejected) == 1);
    NANOLIZE_CHECK(static_cast<int>(freed) == 0);
}
