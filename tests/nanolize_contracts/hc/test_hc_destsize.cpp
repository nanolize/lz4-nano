// LZ4_compress_HC_destSize and LZ4_compress_HC_continue_destSize: a destination of a fixed size is filled,
// and the source bytes consumed are reported.
#define LZ4_HC_STATIC_LINKING_ONLY
#include "nanolize.h"
#include "lz4.h"
#include "lz4hc.h"

#include <cstddef>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {

// Deterministic "typical" data: words drawn from a small vocabulary.
std::string make_text(std::size_t n, unsigned seed) {
    static const char* const words[16] = {"alpha", "beta", "gamma", "delta", "epsilon", "zeta", "eta", "theta",
                                          "iota", "kappa", "lambda", "mu", "nu", "xi", "omicron", "pi"};
    std::string s;
    unsigned x = seed;
    while (s.size() < n) {
        x = x * 1103515245u + 12345u;
        s += words[(x >> 16) & 15u];
        s += ' ';
    }
    s.resize(n);
    return s;
}

// Deterministic bytes without repetitions worth a match.
std::string make_noise(std::size_t n, unsigned seed) {
    std::string s(n, '\0');
    unsigned x = seed;
    for (std::size_t i = 0; i < n; i++) {
        x = x * 1103515245u + 12345u;
        s[i] = (char)((x >> 16) & 0xFFu);
    }
    return s;
}

std::string hc(const std::string& src, int level) {
    std::vector<char> dst((std::size_t)LZ4_compressBound((int)src.size()) + 1);
    int const n = LZ4_compress_HC(src.data(), dst.data(), (int)src.size(), (int)dst.size(), level);
    if (n <= 0) throw std::string("LZ4_compress_HC gave no block");
    return std::string(dst.data(), (std::size_t)n);
}

// Decodes a block with `dict` (dictSize bytes) as the history before it; "<ERR>" where the block is not valid.
std::string decode(const std::string& block, std::size_t maxSize, const char* dict, std::size_t dictSize) {
    std::vector<char> out(maxSize + 16, '#');
    int const n = LZ4_decompress_safe_usingDict(block.data(), out.data(), (int)block.size(), (int)maxSize, dict,
                                                (int)dictSize);
    if (n < 0) return std::string("<ERR>");
    return std::string(out.data(), (std::size_t)n);
}

struct Result {
    int written;
    int consumed;
    std::string block;
    bool guard_intact;
};

// One call of LZ4_compress_HC_destSize on a state that holds garbage before the call.
Result dest_size(const std::string& src, int target, int level) {
    std::unique_ptr<LZ4_streamHC_t> state(new LZ4_streamHC_t);
    std::memset(state.get(), 0x5A, sizeof(LZ4_streamHC_t));
    std::vector<char> dst((std::size_t)target + 8, '#');
    Result r;
    r.consumed = (int)src.size();
    r.written = LZ4_compress_HC_destSize(state.get(), src.data(), dst.data(), &r.consumed, target, level);
    r.block = std::string(dst.data(), (std::size_t)(r.written > 0 ? r.written : 0));
    r.guard_intact = true;
    for (std::size_t i = (std::size_t)target; i < dst.size(); i++)
        if (dst[i] != '#') r.guard_intact = false;
    return r;
}

struct Stream {
    LZ4_streamHC_t* s;
    Stream() : s(LZ4_createStreamHC()) {
        if (s == nullptr) throw std::string("LZ4_createStreamHC gave no stream");
    }
    ~Stream() { LZ4_freeStreamHC(s); }
};

}  // namespace

NANOLIZE_TEST(small_targets_are_filled_exactly_and_decode_to_the_consumed_prefix) {
    const std::string text = make_text(20000, 7);
    const int levels[5] = {2, 3, 9, 10, 12};
    const int targets[9] = {1, 2, 5, 12, 13, 20, 64, 100, 1000};
    for (int li = 0; li < 5; li++) {
        for (int ti = 0; ti < 9; ti++) {
            const Result r = dest_size(text, targets[ti], levels[li]);
            NANOLIZE_CHECK(r.written == targets[ti]);
            NANOLIZE_CHECK(r.guard_intact);
            NANOLIZE_CHECK(r.consumed >= 0);
            NANOLIZE_CHECK(r.consumed < 20000);
            NANOLIZE_CHECK(decode(r.block, 20000, nullptr, 0) == text.substr(0, (std::size_t)r.consumed));
        }
    }
}

NANOLIZE_TEST(consumed_bytes_of_a_fixed_text_at_level_nine) {
    const std::string text = make_text(20000, 7);
    NANOLIZE_CHECK(dest_size(text, 1, 9).consumed == 0);
    NANOLIZE_CHECK(dest_size(text, 1, 9).block == std::string(1, '\0'));
    NANOLIZE_CHECK(dest_size(text, 2, 9).consumed == 1);
    NANOLIZE_CHECK(dest_size(text, 5, 9).consumed == 4);
    NANOLIZE_CHECK(dest_size(text, 12, 9).consumed == 11);
    NANOLIZE_CHECK(dest_size(text, 13, 9).consumed == 12);
    NANOLIZE_CHECK(dest_size(text, 20, 9).consumed == 18);
    NANOLIZE_CHECK(dest_size(text, 64, 9).consumed == 78);
    NANOLIZE_CHECK(dest_size(text, 100, 9).consumed == 145);
    NANOLIZE_CHECK(dest_size(text, 1000, 9).consumed == 2919);
    const Result r = dest_size(text, 5000, 9);
    NANOLIZE_CHECK(r.written == 5000);
    NANOLIZE_CHECK(r.consumed == 19232);
}

NANOLIZE_TEST(consumed_bytes_of_a_fixed_text_at_the_other_levels) {
    const std::string text = make_text(20000, 7);
    NANOLIZE_CHECK(dest_size(text, 1000, 2).consumed == 2702);
    NANOLIZE_CHECK(dest_size(text, 5000, 2).consumed == 16443);
    NANOLIZE_CHECK(dest_size(text, 6000, 2).consumed == 19901);
    NANOLIZE_CHECK(dest_size(text, 1000, 3).consumed == 2806);
    NANOLIZE_CHECK(dest_size(text, 5000, 3).consumed == 16042);
    NANOLIZE_CHECK(dest_size(text, 1000, 10).consumed == 3007);
    NANOLIZE_CHECK(dest_size(text, 1000, 12).consumed == 3007);
    // levels below 1 are the default, levels above 12 are 12
    NANOLIZE_CHECK(dest_size(text, 1000, 0).consumed == 2919);
    NANOLIZE_CHECK(dest_size(text, 1000, 0).block == dest_size(text, 1000, 9).block);
    NANOLIZE_CHECK(dest_size(text, 1000, 99).block == dest_size(text, 1000, 12).block);
    NANOLIZE_CHECK(dest_size(text, 1000, 1).block == dest_size(text, 1000, 2).block);
}

NANOLIZE_TEST(a_target_with_room_for_everything_consumes_the_whole_source) {
    const std::string text = make_text(20000, 7);
    const int levels[5] = {2, 3, 9, 10, 12};
    const std::size_t sizes[5] = {6032, 6212, 5179, 4908, 4877};
    for (int li = 0; li < 5; li++) {
        const std::string full = hc(text, levels[li]);
        NANOLIZE_CHECK(full.size() == sizes[li]);
        const Result bound = dest_size(text, LZ4_compressBound(20000), levels[li]);
        NANOLIZE_CHECK(bound.consumed == 20000);
        NANOLIZE_CHECK(bound.block == full);
        NANOLIZE_CHECK(bound.guard_intact);
        // half of that room leaves a rest of the source
        const int half = (int)full.size() / 2;
        const Result less = dest_size(text, half, levels[li]);
        NANOLIZE_CHECK(less.written > 0);
        NANOLIZE_CHECK(less.written <= half);
        NANOLIZE_CHECK(less.guard_intact);
        NANOLIZE_CHECK(less.consumed > 0);
        NANOLIZE_CHECK(less.consumed < 20000);
        NANOLIZE_CHECK(decode(less.block, 20000, nullptr, 0) == text.substr(0, (std::size_t)less.consumed));
    }
}

NANOLIZE_TEST(incompressible_source_is_cut_to_the_literals_that_fit) {
    const std::string noise = make_noise(3000, 3);
    const int levels[4] = {2, 9, 10, 12};
    for (int li = 0; li < 4; li++) {
        const int level = levels[li];
        Result r = dest_size(noise, 2, level);
        NANOLIZE_CHECK(r.written == 2 && r.consumed == 1);
        NANOLIZE_CHECK(r.block == std::string(1, (char)0x10) + noise.substr(0, 1));
        // 98 literals: a token, one length byte, the literals
        r = dest_size(noise, 100, level);
        NANOLIZE_CHECK(r.written == 100 && r.consumed == 98);
        NANOLIZE_CHECK(r.block.substr(2) == noise.substr(0, 98));
        r = dest_size(noise, 3012, level);
        NANOLIZE_CHECK(r.written == 3012 && r.consumed == 2999);
        r = dest_size(noise, 3013, level);
        NANOLIZE_CHECK(r.written == 3013 && r.consumed == 3000);
        NANOLIZE_CHECK(r.block == hc(noise, level));
        r = dest_size(noise, 4000, level);
        NANOLIZE_CHECK(r.written == 3013 && r.consumed == 3000);
        NANOLIZE_CHECK(r.guard_intact);
    }
}

NANOLIZE_TEST(no_room_empty_source_and_negative_size) {
    const std::string text = make_text(200, 7);
    std::unique_ptr<LZ4_streamHC_t> state(new LZ4_streamHC_t);
    char dst[8] = {'x', 'x', 'x', 'x', 'x', 'x', 'x', 'x'};
    const int levels[3] = {2, 9, 12};
    for (int li = 0; li < 3; li++) {
        int n = 200;
        NANOLIZE_CHECK(LZ4_compress_HC_destSize(state.get(), text.data(), dst, &n, 0, levels[li]) == 0);
        NANOLIZE_CHECK(dst[0] == 'x');
        n = 0;
        NANOLIZE_CHECK(LZ4_compress_HC_destSize(state.get(), text.data(), dst, &n, 4, levels[li]) == 1);
        NANOLIZE_CHECK(n == 0);
        NANOLIZE_CHECK(dst[0] == 0 && dst[1] == 'x');
        dst[0] = 'x';
        n = -1;
        NANOLIZE_CHECK(LZ4_compress_HC_destSize(state.get(), text.data(), dst, &n, 8, levels[li]) == 0);
        NANOLIZE_CHECK(dst[0] == 'x');
    }
}

NANOLIZE_TEST(null_or_misaligned_state_returns_zero) {
    const std::string text = make_text(200, 7);
    char dst[64];
    int n = 200;
    NANOLIZE_CHECK(LZ4_compress_HC_destSize(nullptr, text.data(), dst, &n, 64, 9) == 0);
    if (alignof(LZ4_streamHC_t) > 1) {
        std::unique_ptr<LZ4_streamHC_t[]> two(new LZ4_streamHC_t[2]);
        n = 200;
        NANOLIZE_CHECK(LZ4_compress_HC_destSize((char*)two.get() + 1, text.data(), dst, &n, 64, 9) == 0);
    }
    std::unique_ptr<LZ4_streamHC_t> state(new LZ4_streamHC_t);
    n = 200;
    NANOLIZE_CHECK(LZ4_compress_HC_destSize(state.get(), text.data(), dst, &n, 64, 9) == 64);
}

NANOLIZE_TEST(the_same_state_reused_gives_the_same_results) {
    const std::string text = make_text(20000, 7);
    const std::string other = make_text(9000, 555);
    std::unique_ptr<LZ4_streamHC_t> state(new LZ4_streamHC_t);
    const int levels[4] = {2, 9, 12, 5};
    for (int li = 0; li < 4; li++) {
        std::vector<char> dst(700);
        int n = 20000;
        NANOLIZE_CHECK(LZ4_compress_HC_destSize(state.get(), text.data(), dst.data(), &n, 700, levels[li]) == 700);
        const Result fresh = dest_size(text, 700, levels[li]);
        NANOLIZE_CHECK(n == fresh.consumed);
        NANOLIZE_CHECK(std::string(dst.data(), 700) == fresh.block);
        n = 9000;
        NANOLIZE_CHECK(LZ4_compress_HC_destSize(state.get(), other.data(), dst.data(), &n, 700, levels[li]) == 700);
        const Result fresh2 = dest_size(other, 700, levels[li]);
        NANOLIZE_CHECK(n == fresh2.consumed);
        NANOLIZE_CHECK(std::string(dst.data(), 700) == fresh2.block);
    }
}

NANOLIZE_TEST(first_block_of_a_stream_is_the_block_of_the_one_shot_function) {
    const std::string text = make_text(20000, 7);
    const int levels[5] = {2, 3, 9, 10, 12};
    const int targets[4] = {1, 100, 1000, 20094};
    Stream st;
    for (int li = 0; li < 5; li++) {
        for (int ti = 0; ti < 4; ti++) {
            LZ4_resetStreamHC_fast(st.s, levels[li]);
            std::vector<char> dst((std::size_t)targets[ti] + 4, '#');
            int n = 20000;
            const int w = LZ4_compress_HC_continue_destSize(st.s, text.data(), dst.data(), &n, targets[ti]);
            const Result one = dest_size(text, targets[ti], levels[li]);
            NANOLIZE_CHECK(w == one.written);
            NANOLIZE_CHECK(n == one.consumed);
            NANOLIZE_CHECK(std::string(dst.data(), (std::size_t)w) == one.block);
            NANOLIZE_CHECK(dst[(std::size_t)targets[ti]] == '#');
        }
    }
}

NANOLIZE_TEST(a_stream_of_fixed_size_blocks_decodes_to_the_whole_source) {
    const std::string text = make_text(20000, 7);
    const int levels[5] = {2, 4, 9, 10, 12};
    for (int li = 0; li < 5; li++) {
        Stream st;
        LZ4_resetStreamHC_fast(st.s, levels[li]);
        std::size_t pos = 0;
        std::size_t total = 0;
        int blocks = 0;
        std::string rebuilt;
        while (pos < text.size()) {
            NANOLIZE_CHECK(blocks < 400);
            char dst[700 + 4];
            std::memset(dst, '#', sizeof(dst));
            int n = (int)(text.size() - pos);
            const int w = LZ4_compress_HC_continue_destSize(st.s, text.data() + pos, dst, &n, 700);
            NANOLIZE_CHECK(w > 0 && w <= 700);
            NANOLIZE_CHECK(dst[700] == '#');
            NANOLIZE_CHECK(n > 0 && (std::size_t)n <= text.size() - pos);
            // every block but the last one fills its destination
            if (pos + (std::size_t)n < text.size()) NANOLIZE_CHECK(w == 700);
            // earlier blocks are the history of this one
            const std::string part = decode(std::string(dst, (std::size_t)w), (std::size_t)n, text.data(), pos);
            NANOLIZE_CHECK(part == text.substr(pos, (std::size_t)n));
            rebuilt += part;
            pos += (std::size_t)n;
            total += (std::size_t)w;
            blocks++;
        }
        NANOLIZE_CHECK(rebuilt == text);
        NANOLIZE_CHECK(blocks >= 2);
        // blocks that see their history stay well below the source
        NANOLIZE_CHECK(total < 20000u / 2u);
    }
}

NANOLIZE_TEST(stream_dest_size_with_no_room_or_empty_source) {
    const std::string text = make_text(200, 7);
    Stream st;
    char dst[8] = {'x', 'x', 'x', 'x', 'x', 'x', 'x', 'x'};
    int n = 200;
    NANOLIZE_CHECK(LZ4_compress_HC_continue_destSize(st.s, text.data(), dst, &n, 0) == 0);
    NANOLIZE_CHECK(dst[0] == 'x');
    LZ4_resetStreamHC_fast(st.s, 9);
    n = 0;
    NANOLIZE_CHECK(LZ4_compress_HC_continue_destSize(st.s, text.data(), dst, &n, 8) == 1);
    NANOLIZE_CHECK(n == 0);
    NANOLIZE_CHECK(dst[0] == 0 && dst[1] == 'x');
}
