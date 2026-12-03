// Streaming HC compression: LZ4_createStreamHC, LZ4_freeStreamHC, LZ4_initStreamHC, LZ4_resetStreamHC_fast,
// LZ4_compress_HC_continue, LZ4_setCompressionLevel, LZ4_favorDecompressionSpeed, LZ4_resetStreamHC.
#define LZ4_HC_STATIC_LINKING_ONLY
#define LZ4_DISABLE_DEPRECATE_WARNINGS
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

struct Stream {
    LZ4_streamHC_t* s;
    Stream() : s(LZ4_createStreamHC()) {
        if (s == nullptr) throw std::string("LZ4_createStreamHC gave no stream");
    }
    ~Stream() { LZ4_freeStreamHC(s); }
};

// The next block of a stream, with room for the worst case.
std::string next_block(LZ4_streamHC_t* s, const char* src, std::size_t size) {
    std::vector<char> dst((std::size_t)LZ4_compressBound((int)size) + 1);
    int const n = LZ4_compress_HC_continue(s, src, dst.data(), (int)size, (int)dst.size());
    if (n <= 0) throw std::string("LZ4_compress_HC_continue gave no block");
    return std::string(dst.data(), (std::size_t)n);
}

std::string next_block(LZ4_streamHC_t* s, const std::string& src) { return next_block(s, src.data(), src.size()); }

}  // namespace

NANOLIZE_TEST(created_stream_compresses_at_the_default_level_and_is_freed) {
    const std::string text = make_text(10000, 7);
    LZ4_streamHC_t* const s = LZ4_createStreamHC();
    NANOLIZE_CHECK(s != nullptr);
    NANOLIZE_CHECK(next_block(s, text) == hc(text, LZ4HC_CLEVEL_DEFAULT));
    NANOLIZE_CHECK(LZ4_freeStreamHC(s) == 0);
    NANOLIZE_CHECK(LZ4_freeStreamHC(nullptr) == 0);
}

NANOLIZE_TEST(init_refuses_null_small_and_misaligned_buffers) {
    std::unique_ptr<LZ4_streamHC_t[]> two(new LZ4_streamHC_t[2]);
    void* const buf = two.get();
    NANOLIZE_CHECK(LZ4_initStreamHC(nullptr, sizeof(LZ4_streamHC_t)) == nullptr);
    NANOLIZE_CHECK(LZ4_initStreamHC(buf, 0) == nullptr);
    NANOLIZE_CHECK(LZ4_initStreamHC(buf, 1000) == nullptr);
    NANOLIZE_CHECK(LZ4_initStreamHC(buf, sizeof(LZ4_streamHC_t) - 1) == nullptr);
    if (alignof(LZ4_streamHC_t) > 1) {
        NANOLIZE_CHECK(LZ4_initStreamHC((char*)buf + 1, sizeof(LZ4_streamHC_t)) == nullptr);
    }
    NANOLIZE_CHECK(LZ4_initStreamHC(buf, sizeof(LZ4_streamHC_t)) == two.get());
}

NANOLIZE_TEST(init_makes_a_garbage_buffer_a_stream_of_the_default_level) {
    const std::string text = make_text(10000, 7);
    std::unique_ptr<LZ4_streamHC_t[]> two(new LZ4_streamHC_t[2]);
    std::memset(two.get(), 0xEE, 2 * sizeof(LZ4_streamHC_t));
    LZ4_streamHC_t* const s = LZ4_initStreamHC(two.get(), sizeof(LZ4_streamHC_t));
    NANOLIZE_CHECK(s == two.get());
    NANOLIZE_CHECK(next_block(s, text) == hc(text, 9));
    // init again after use, on the larger size that holds the buffer of the levels from 10
    std::memset(two.get(), 0x11, 2 * sizeof(LZ4_streamHC_t));
    NANOLIZE_CHECK(2 * sizeof(LZ4_streamHC_t) >= LZ4_STREAMHC_EXTSIZE);
    LZ4_streamHC_t* const e = LZ4_initStreamHC(two.get(), LZ4_STREAMHC_EXTSIZE);
    NANOLIZE_CHECK(e == two.get());
    NANOLIZE_CHECK(next_block(e, text) == hc(text, 9));
    LZ4_resetStreamHC_fast(e, 12);
    NANOLIZE_CHECK(next_block(e, text) == hc(text, 12));
    LZ4_resetStreamHC_fast(e, 10);
    NANOLIZE_CHECK(next_block(e, text) == hc(text, 10));
}

NANOLIZE_TEST(reset_fast_starts_a_new_stream_at_the_given_level) {
    const std::string text = make_text(10000, 7);
    Stream st;
    const int levels[9] = {1, 2, 3, 9, 10, 12, 0, -3, 50};
    const int same_as[9] = {2, 2, 3, 9, 10, 12, 9, 9, 12};
    for (int i = 0; i < 9; i++) {
        LZ4_resetStreamHC_fast(st.s, levels[i]);
        NANOLIZE_CHECK(next_block(st.s, text) == hc(text, same_as[i]));
    }
}

NANOLIZE_TEST(second_block_uses_the_first_as_history_until_a_reset) {
    const std::string a = make_text(10000, 7);
    const std::string copy = a;
    const int levels[5] = {2, 5, 9, 10, 12};
    Stream st;
    for (int li = 0; li < 5; li++) {
        LZ4_resetStreamHC_fast(st.s, levels[li]);
        const std::string first = next_block(st.s, a);
        NANOLIZE_CHECK(first == hc(a, levels[li]));
        // the same bytes again, from another buffer: one long match into the history
        const std::string second = next_block(st.s, copy);
        NANOLIZE_CHECK(second.size() * 4u < first.size());
        NANOLIZE_CHECK(decode(second, 10000, a.data(), 10000) == a);
        NANOLIZE_CHECK(decode(second, 10000, nullptr, 0) != a);
        // after a reset the history is gone
        LZ4_resetStreamHC_fast(st.s, levels[li]);
        NANOLIZE_CHECK(next_block(st.s, copy) == first);
    }
}

NANOLIZE_TEST(contiguous_blocks_decode_with_the_earlier_blocks_as_prefix) {
    const std::string text = make_text(24000, 31);
    const int levels[6] = {2, 3, 6, 9, 10, 12};
    for (int li = 0; li < 6; li++) {
        Stream st;
        LZ4_resetStreamHC_fast(st.s, levels[li]);
        std::size_t stream_total = 0;
        std::size_t alone_total = 0;
        const std::size_t cuts[6] = {0, 1, 14, 6000, 6005, 24000};
        for (int b = 0; b < 5; b++) {
            const std::size_t pos = cuts[b];
            const std::size_t len = cuts[b + 1] - cuts[b];
            const std::string block = next_block(st.s, text.data() + pos, len);
            NANOLIZE_CHECK(decode(block, len, text.data(), pos) == text.substr(pos, len));
            stream_total += block.size();
            alone_total += hc(text.substr(pos, len), levels[li]).size();
        }
        NANOLIZE_CHECK(stream_total < alone_total);
    }
}

NANOLIZE_TEST(history_reaches_back_64_kb_and_no_further) {
    const std::string a = make_noise(70000, 5);
    // one buffer: the noise, its first 2000 bytes again, its last 2000 bytes again
    const std::string all = a + a.substr(0, 2000) + a.substr(68000, 2000);
    const int levels[3] = {2, 9, 12};
    for (int li = 0; li < 3; li++) {
        Stream st;
        LZ4_resetStreamHC_fast(st.s, levels[li]);
        const std::string first = next_block(st.s, all.data(), 70000);
        NANOLIZE_CHECK(first.size() > 70000u);
        NANOLIZE_CHECK(decode(first, 70000, nullptr, 0) == a);
        // 70000 bytes back: out of reach, so literals
        const std::string far = next_block(st.s, all.data() + 70000, 2000);
        NANOLIZE_CHECK(far.size() > 2000u);
        NANOLIZE_CHECK(decode(far, 2000, all.data(), 70000) == a.substr(0, 2000));
        // 4000 bytes back: one match
        const std::string near = next_block(st.s, all.data() + 72000, 2000);
        NANOLIZE_CHECK(near.size() < 40u);
        NANOLIZE_CHECK(decode(near, 2000, all.data(), 72000) == a.substr(68000, 2000));
    }
}

NANOLIZE_TEST(continue_limits_output_and_handles_empty_blocks) {
    const std::string text = make_text(10000, 7);
    Stream st;
    const std::string full = hc(text, 9);
    std::vector<char> dst(full.size() + 4, '#');
    NANOLIZE_CHECK(LZ4_compress_HC_continue(st.s, text.data(), dst.data(), 10000, (int)full.size() - 1) == 0);
    NANOLIZE_CHECK(dst[full.size()] == '#');
    // a failure leaves a state that has to be reset
    LZ4_resetStreamHC_fast(st.s, 9);
    NANOLIZE_CHECK(LZ4_compress_HC_continue(st.s, text.data(), dst.data(), 10000, (int)full.size()) == (int)full.size());
    NANOLIZE_CHECK(std::string(dst.data(), full.size()) == full);
    NANOLIZE_CHECK(dst[full.size()] == '#');
    LZ4_resetStreamHC_fast(st.s, 9);
    char one[2] = {'x', 'x'};
    NANOLIZE_CHECK(LZ4_compress_HC_continue(st.s, text.data(), one, 0, 0) == 0);
    NANOLIZE_CHECK(LZ4_compress_HC_continue(st.s, text.data(), one, 0, 2) == 1);
    NANOLIZE_CHECK(one[0] == 0 && one[1] == 'x');
    NANOLIZE_CHECK(LZ4_compress_HC_continue(st.s, text.data(), one, -1, 2) == 0);
}

NANOLIZE_TEST(set_compression_level_before_the_first_block_selects_the_level) {
    const std::string text = make_text(10000, 7);
    Stream st;
    const int levels[8] = {2, 3, 9, 10, 12, 0, -7, 99};
    const int same_as[8] = {2, 3, 9, 10, 12, 9, 9, 12};
    for (int i = 0; i < 8; i++) {
        LZ4_resetStreamHC_fast(st.s, 5);
        LZ4_setCompressionLevel(st.s, levels[i]);
        NANOLIZE_CHECK(next_block(st.s, text) == hc(text, same_as[i]));
    }
    // the last level set is the one that counts
    LZ4_resetStreamHC_fast(st.s, 12);
    LZ4_setCompressionLevel(st.s, 2);
    LZ4_setCompressionLevel(st.s, 4);
    NANOLIZE_CHECK(next_block(st.s, text) == hc(text, 4));
}

NANOLIZE_TEST(level_changed_between_blocks_keeps_the_stream_decodable) {
    const std::string a = make_text(10000, 7);
    const std::string b = make_text(10000, 8);
    const std::string c = make_text(10000, 9);
    const std::string all = a + b + c;
    const int plans[4][3] = {{2, 12, 2}, {12, 2, 9}, {9, 3, 10}, {3, 10, 2}};
    for (int p = 0; p < 4; p++) {
        Stream st;
        LZ4_resetStreamHC_fast(st.s, plans[p][0]);
        const std::string ba = next_block(st.s, all.data(), 10000);
        NANOLIZE_CHECK(ba == hc(a, plans[p][0]));
        LZ4_setCompressionLevel(st.s, plans[p][1]);
        const std::string bb = next_block(st.s, all.data() + 10000, 10000);
        NANOLIZE_CHECK(decode(bb, 10000, all.data(), 10000) == b);
        LZ4_setCompressionLevel(st.s, plans[p][2]);
        const std::string bc = next_block(st.s, all.data() + 20000, 10000);
        NANOLIZE_CHECK(decode(bc, 10000, all.data(), 20000) == c);
        NANOLIZE_CHECK(bb.size() <= hc(b, plans[p][1]).size());
        NANOLIZE_CHECK(bc.size() <= hc(c, plans[p][2]).size());
    }
}

NANOLIZE_TEST(second_block_at_level_twelve_is_no_larger_than_at_level_three) {
    const std::string a = make_text(10000, 7);
    const std::string b = make_text(10000, 8);
    const std::string all = a + b;
    Stream low;
    LZ4_resetStreamHC_fast(low.s, 3);
    next_block(low.s, all.data(), 10000);
    const std::string b3 = next_block(low.s, all.data() + 10000, 10000);
    Stream high;
    LZ4_resetStreamHC_fast(high.s, 3);
    next_block(high.s, all.data(), 10000);
    LZ4_setCompressionLevel(high.s, 12);
    const std::string b12 = next_block(high.s, all.data() + 10000, 10000);
    NANOLIZE_CHECK(b12.size() < b3.size());
    NANOLIZE_CHECK(decode(b12, 10000, all.data(), 10000) == b);
    NANOLIZE_CHECK(decode(b3, 10000, all.data(), 10000) == b);
}

NANOLIZE_TEST(favor_decompression_speed_changes_the_levels_from_ten_only) {
    const std::string text = make_text(10000, 7);
    Stream st;
    LZ4_resetStreamHC_fast(st.s, 9);
    LZ4_favorDecompressionSpeed(st.s, 1);
    NANOLIZE_CHECK(next_block(st.s, text) == hc(text, 9));
    LZ4_resetStreamHC_fast(st.s, 2);
    NANOLIZE_CHECK(next_block(st.s, text) == hc(text, 2));
    const int levels[3] = {10, 11, 12};
    const std::size_t sizes[3] = {2722, 2720, 2720};
    for (int li = 0; li < 3; li++) {
        // the setting is kept by a fast reset
        LZ4_resetStreamHC_fast(st.s, levels[li]);
        const std::string fav = next_block(st.s, text);
        const std::string plain = hc(text, levels[li]);
        NANOLIZE_CHECK(decode(fav, 10000, nullptr, 0) == text);
        NANOLIZE_CHECK(fav != plain);
        NANOLIZE_CHECK(fav.size() >= plain.size());
        NANOLIZE_CHECK(fav.size() == sizes[li]);
    }
    // any value but 0 sets it, 0 takes it back
    LZ4_favorDecompressionSpeed(st.s, 0);
    LZ4_resetStreamHC_fast(st.s, 12);
    NANOLIZE_CHECK(next_block(st.s, text) == hc(text, 12));
    LZ4_favorDecompressionSpeed(st.s, -5);
    LZ4_resetStreamHC_fast(st.s, 12);
    NANOLIZE_CHECK(next_block(st.s, text).size() == 2720u);
}

NANOLIZE_TEST(favor_decompression_speed_is_taken_back_by_init) {
    const std::string text = make_text(10000, 7);
    std::unique_ptr<LZ4_streamHC_t> buf(new LZ4_streamHC_t);
    LZ4_streamHC_t* const s = LZ4_initStreamHC(buf.get(), sizeof(LZ4_streamHC_t));
    NANOLIZE_CHECK(s != nullptr);
    LZ4_favorDecompressionSpeed(s, 1);
    LZ4_resetStreamHC_fast(s, 12);
    const std::string fav = next_block(s, text);
    NANOLIZE_CHECK(fav != hc(text, 12));
    NANOLIZE_CHECK(decode(fav, 10000, nullptr, 0) == text);
    NANOLIZE_CHECK(LZ4_initStreamHC(buf.get(), sizeof(LZ4_streamHC_t)) == s);
    LZ4_resetStreamHC_fast(s, 12);
    NANOLIZE_CHECK(next_block(s, text) == hc(text, 12));
}

NANOLIZE_TEST(deprecated_reset_initializes_a_garbage_state_at_the_level) {
    const std::string text = make_text(10000, 7);
    std::unique_ptr<LZ4_streamHC_t> buf(new LZ4_streamHC_t);
    const int levels[5] = {2, 5, 9, 12, 0};
    const int same_as[5] = {2, 5, 9, 12, 9};
    for (int i = 0; i < 5; i++) {
        std::memset(buf.get(), 0xC3, sizeof(LZ4_streamHC_t));
        LZ4_resetStreamHC(buf.get(), levels[i]);
        NANOLIZE_CHECK(next_block(buf.get(), text) == hc(text, same_as[i]));
    }
    // it also takes back the favor setting, as an init does
    LZ4_favorDecompressionSpeed(buf.get(), 1);
    LZ4_resetStreamHC(buf.get(), 12);
    NANOLIZE_CHECK(next_block(buf.get(), text) == hc(text, 12));
}
