// Block compression with the HC levels: LZ4_compress_HC, LZ4_compress_HC_extStateHC,
// LZ4_compress_HC_extStateHC_fastReset, LZ4_sizeofStateHC.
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
    if (n <= 0) throw std::string("LZ4_compress_HC failed");
    if (n > LZ4_compressBound((int)src.size())) throw std::string("LZ4_compress_HC wrote past the bound");
    return std::string(dst.data(), (std::size_t)n);
}

// Decodes a block that is expected to hold exactly `expected`.
bool decodes_to(const std::string& block, const std::string& expected) {
    std::vector<char> out(expected.size() + 16, '#');
    int const n = LZ4_decompress_safe(block.data(), out.data(), (int)block.size(), (int)expected.size());
    if (n != (int)expected.size()) return false;
    return std::memcmp(out.data(), expected.data(), expected.size()) == 0;
}

std::string bytes(std::initializer_list<int> l) {
    std::string s;
    for (int v : l) s += (char)v;
    return s;
}

struct State {
    std::unique_ptr<LZ4_streamHC_t> p;
    State() : p(new LZ4_streamHC_t) { std::memset(p.get(), 0xA5, sizeof(LZ4_streamHC_t)); }
    void* get() { return p.get(); }
};

std::string hc_ext(void* state, const std::string& src, int level) {
    std::vector<char> dst((std::size_t)LZ4_compressBound((int)src.size()) + 1);
    int const n = LZ4_compress_HC_extStateHC(state, src.data(), dst.data(), (int)src.size(), (int)dst.size(), level);
    if (n <= 0) throw std::string("LZ4_compress_HC_extStateHC failed");
    return std::string(dst.data(), (std::size_t)n);
}

std::string hc_fast(void* state, const std::string& src, int level) {
    std::vector<char> dst((std::size_t)LZ4_compressBound((int)src.size()) + 1);
    int const n =
        LZ4_compress_HC_extStateHC_fastReset(state, src.data(), dst.data(), (int)src.size(), (int)dst.size(), level);
    if (n <= 0) throw std::string("LZ4_compress_HC_extStateHC_fastReset failed");
    return std::string(dst.data(), (std::size_t)n);
}

}  // namespace

NANOLIZE_TEST(every_level_round_trips_text_noise_and_runs) {
    const std::string text = make_text(10000, 7);
    const std::string noise = make_noise(3000, 3);
    const std::string run(5000, 'a');
    for (int level = 1; level <= 12; level++) {
        NANOLIZE_CHECK(decodes_to(hc(text, level), text));
        NANOLIZE_CHECK(decodes_to(hc(noise, level), noise));
        NANOLIZE_CHECK(decodes_to(hc(run, level), run));
    }
}

NANOLIZE_TEST(short_inputs_round_trip_at_min_default_and_max_level) {
    const std::string text = make_text(40, 11);
    const int levels[3] = {LZ4HC_CLEVEL_MIN, LZ4HC_CLEVEL_DEFAULT, LZ4HC_CLEVEL_MAX};
    for (int li = 0; li < 3; li++) {
        for (std::size_t n = 1; n <= 40; n++) {
            const std::string src = text.substr(0, n);
            const std::string block = hc(src, levels[li]);
            NANOLIZE_CHECK(decodes_to(block, src));
            const std::string rep(n, 'q');
            NANOLIZE_CHECK(decodes_to(hc(rep, levels[li]), rep));
        }
    }
}

NANOLIZE_TEST(level_macros_have_their_values_and_select_those_levels) {
    NANOLIZE_CHECK(LZ4HC_CLEVEL_MIN == 2);
    NANOLIZE_CHECK(LZ4HC_CLEVEL_DEFAULT == 9);
    NANOLIZE_CHECK(LZ4HC_CLEVEL_OPT_MIN == 10);
    NANOLIZE_CHECK(LZ4HC_CLEVEL_MAX == 12);
    const std::string text = make_text(10000, 7);
    NANOLIZE_CHECK(hc(text, LZ4HC_CLEVEL_MIN) == hc(text, 2));
    NANOLIZE_CHECK(hc(text, LZ4HC_CLEVEL_DEFAULT) == hc(text, 9));
    NANOLIZE_CHECK(hc(text, LZ4HC_CLEVEL_OPT_MIN) == hc(text, 10));
    NANOLIZE_CHECK(hc(text, LZ4HC_CLEVEL_MAX) == hc(text, 12));
}

NANOLIZE_TEST(levels_below_one_mean_the_default_nine) {
    const std::string text = make_text(10000, 7);
    const std::string nine = hc(text, 9);
    NANOLIZE_CHECK(hc(text, 0) == nine);
    NANOLIZE_CHECK(hc(text, -1) == nine);
    NANOLIZE_CHECK(hc(text, -1000) == nine);
    // the default is told apart from its neighbours on this input
    NANOLIZE_CHECK(nine.size() == 2830u);
    NANOLIZE_CHECK(hc(text, 8).size() == 2831u);
    NANOLIZE_CHECK(hc(text, 10).size() == 2705u);
}

NANOLIZE_TEST(levels_above_twelve_are_treated_as_twelve) {
    const std::string text = make_text(10000, 7);
    const std::string twelve = hc(text, 12);
    NANOLIZE_CHECK(hc(text, 13) == twelve);
    NANOLIZE_CHECK(hc(text, 100) == twelve);
    NANOLIZE_CHECK(hc(text, 32767) == twelve);
    NANOLIZE_CHECK(hc(text, 2000000000) == twelve);
    NANOLIZE_CHECK(twelve.size() == 2702u);
    NANOLIZE_CHECK(twelve.size() < hc(text, 9).size());
}

NANOLIZE_TEST(level_one_is_level_two) {
    const std::string text = make_text(10000, 7);
    const std::string two = hc(text, 2);
    NANOLIZE_CHECK(hc(text, 1) == two);
    NANOLIZE_CHECK(two.size() == 3150u);
    NANOLIZE_CHECK(two != hc(text, 3));
}

NANOLIZE_TEST(compressed_sizes_of_a_fixed_text_at_each_level) {
    const std::string text = make_text(10000, 7);
    const std::size_t expected[13] = {0, 0, 3150, 3178, 3019, 2943, 2861, 2839, 2831, 2830, 2705, 2702, 2702};
    for (int level = 2; level <= 12; level++) {
        NANOLIZE_CHECK(hc(text, level).size() == expected[level]);
    }
}

NANOLIZE_TEST(denser_levels_compress_typical_data_at_least_as_well) {
    const std::string text = make_text(30000, 21);
    const std::size_t fast = (std::size_t)LZ4_compressBound(30000);
    std::vector<char> dst(fast);
    const int plain = LZ4_compress_default(text.data(), dst.data(), 30000, (int)fast);
    NANOLIZE_CHECK(plain > 0);
    const std::size_t s2 = hc(text, 2).size();
    const std::size_t s5 = hc(text, 5).size();
    const std::size_t s9 = hc(text, 9).size();
    const std::size_t s10 = hc(text, 10).size();
    const std::size_t s12 = hc(text, 12).size();
    NANOLIZE_CHECK(s2 < (std::size_t)plain);
    NANOLIZE_CHECK(s5 <= s2);
    NANOLIZE_CHECK(s9 <= s5);
    NANOLIZE_CHECK(s10 <= s9);
    NANOLIZE_CHECK(s12 <= s10);
    NANOLIZE_CHECK(s12 < s2);
    NANOLIZE_CHECK(s12 < 30000u / 3u);
}

NANOLIZE_TEST(empty_input_is_one_zero_byte) {
    char dst[4] = {'x', 'x', 'x', 'x'};
    NANOLIZE_CHECK(LZ4_compress_HC("", dst, 0, 4, 9) == 1);
    NANOLIZE_CHECK(dst[0] == 0);
    NANOLIZE_CHECK(dst[1] == 'x');
    char dst1[1] = {'x'};
    NANOLIZE_CHECK(LZ4_compress_HC("", dst1, 0, 1, 2) == 1);
    NANOLIZE_CHECK(dst1[0] == 0);
    char dst12[1] = {'x'};
    NANOLIZE_CHECK(LZ4_compress_HC("", dst12, 0, 1, 12) == 1);
    NANOLIZE_CHECK(dst12[0] == 0);
    char out[1];
    NANOLIZE_CHECK(LZ4_decompress_safe(dst, out, 1, 1) == 0);
}

NANOLIZE_TEST(no_room_and_unsupported_sizes_return_zero) {
    char dst[8] = {'x', 'x', 'x', 'x', 'x', 'x', 'x', 'x'};
    NANOLIZE_CHECK(LZ4_compress_HC("", dst, 0, 0, 9) == 0);
    NANOLIZE_CHECK(LZ4_compress_HC("abc", dst, 3, 0, 9) == 0);
    NANOLIZE_CHECK(LZ4_compress_HC("abc", dst, -1, 8, 9) == 0);
    NANOLIZE_CHECK(LZ4_compress_HC("abc", dst, LZ4_MAX_INPUT_SIZE + 1, 8, 9) == 0);
    NANOLIZE_CHECK(dst[0] == 'x');
    // three literals need a token and three bytes
    NANOLIZE_CHECK(LZ4_compress_HC("abc", dst, 3, 3, 9) == 0);
    NANOLIZE_CHECK(LZ4_compress_HC("abc", dst, 3, 4, 9) == 4);
    NANOLIZE_CHECK(std::string(dst, 4) == bytes({0x30, 'a', 'b', 'c'}));
}

NANOLIZE_TEST(tiny_blocks_have_the_block_format_bytes) {
    NANOLIZE_CHECK(hc(std::string(1, 'a'), 9) == bytes({0x10, 0x61}));
    NANOLIZE_CHECK(hc(std::string(5, 'a'), 9) == bytes({0x50, 0x61, 0x61, 0x61, 0x61, 0x61}));
    // twelve bytes are too short for a match: literals only
    NANOLIZE_CHECK(hc(std::string(12, 'a'), 9) == bytes({0xC0}) + std::string(12, 'a'));
    // thirteen: one literal, a match of 7 at offset 1, five last literals
    NANOLIZE_CHECK(hc(std::string(13, 'a'), 9) == bytes({0x13, 0x61, 0x01, 0x00, 0x50}) + std::string(5, 'a'));
    NANOLIZE_CHECK(hc(std::string(20, 'a'), 9) == bytes({0x1A, 0x61, 0x01, 0x00, 0x50}) + std::string(5, 'a'));
    NANOLIZE_CHECK(hc(std::string(64, 'a'), 9) == bytes({0x1F, 0x61, 0x01, 0x00, 0x27, 0x50}) + std::string(5, 'a'));
    const std::string abcd = "abcdabcdabcdabcdabcdabcdabcdabcdXYZ12";
    const std::string want = bytes({0x4F, 'a', 'b', 'c', 'd', 0x04, 0x00, 0x09, 0x50, 'X', 'Y', 'Z', '1', '2'});
    NANOLIZE_CHECK(hc(abcd, 2) == want);
    NANOLIZE_CHECK(hc(abcd, 9) == want);
    NANOLIZE_CHECK(hc(abcd, 12) == want);
    NANOLIZE_CHECK(hc(std::string(5000, 'a'), 2).size() == 30u);
    NANOLIZE_CHECK(hc(std::string(5000, 'a'), 12).size() == 30u);
}

NANOLIZE_TEST(destination_of_exactly_the_compressed_size_succeeds_one_less_fails) {
    const std::string text = make_text(10000, 7);
    const int levels[5] = {2, 5, 9, 10, 12};
    for (int li = 0; li < 5; li++) {
        const int level = levels[li];
        const std::string full = hc(text, level);
        std::vector<char> dst(full.size() + 8, '#');
        const int exact = LZ4_compress_HC(text.data(), dst.data(), 10000, (int)full.size(), level);
        NANOLIZE_CHECK(exact == (int)full.size());
        NANOLIZE_CHECK(std::string(dst.data(), full.size()) == full);
        NANOLIZE_CHECK(dst[full.size()] == '#');
        NANOLIZE_CHECK(LZ4_compress_HC(text.data(), dst.data(), 10000, (int)full.size() - 1, level) == 0);
        NANOLIZE_CHECK(LZ4_compress_HC(text.data(), dst.data(), 10000, 100, level) == 0);
        NANOLIZE_CHECK(dst[full.size()] == '#');
    }
}

NANOLIZE_TEST(incompressible_input_grows_within_the_bound) {
    const std::string noise = make_noise(3000, 3);
    const int levels[4] = {2, 9, 10, 12};
    for (int li = 0; li < 4; li++) {
        const std::string block = hc(noise, levels[li]);
        // one token, eleven length bytes, the literals
        NANOLIZE_CHECK(block.size() == 3013u);
        NANOLIZE_CHECK(block.size() <= (std::size_t)LZ4_compressBound(3000));
        NANOLIZE_CHECK(block.substr(13) == noise);
        std::vector<char> dst(3000);
        NANOLIZE_CHECK(LZ4_compress_HC(noise.data(), dst.data(), 3000, 3000, levels[li]) == 0);
    }
}

NANOLIZE_TEST(size_of_state_is_the_size_of_the_stream_type) {
    NANOLIZE_CHECK(LZ4_sizeofStateHC() == (int)sizeof(LZ4_streamHC_t));
    NANOLIZE_CHECK(LZ4_sizeofStateHC() >= LZ4_STREAMHC_MINSIZE);
    NANOLIZE_CHECK(LZ4_STREAMHC_MINSIZE == 262200);
    NANOLIZE_CHECK(LZ4_STREAMHC_EXTSIZE > sizeof(LZ4_streamHC_t));
}

NANOLIZE_TEST(external_state_gives_the_same_block_as_compress_hc) {
    const std::string text = make_text(10000, 7);
    const std::string other = make_text(6000, 99);
    State st;  // filled with garbage: the function initializes it
    const int levels[6] = {0, 2, 5, 9, 10, 12};
    for (int li = 0; li < 6; li++) {
        NANOLIZE_CHECK(hc_ext(st.get(), text, levels[li]) == hc(text, levels[li]));
        NANOLIZE_CHECK(hc_ext(st.get(), other, levels[li]) == hc(other, levels[li]));
    }
    // the same call repeated on the used state
    NANOLIZE_CHECK(hc_ext(st.get(), text, 9) == hc_ext(st.get(), text, 9));
    NANOLIZE_CHECK(hc_ext(st.get(), text, 30) == hc(text, 12));
}

NANOLIZE_TEST(external_state_null_or_misaligned_returns_zero) {
    const std::string text = make_text(500, 7);
    std::vector<char> dst((std::size_t)LZ4_compressBound(500));
    NANOLIZE_CHECK(LZ4_compress_HC_extStateHC(nullptr, text.data(), dst.data(), 500, (int)dst.size(), 9) == 0);
    if (alignof(LZ4_streamHC_t) > 1) {
        std::unique_ptr<LZ4_streamHC_t[]> two(new LZ4_streamHC_t[2]);
        void* const odd = (char*)two.get() + 1;
        NANOLIZE_CHECK(LZ4_compress_HC_extStateHC(odd, text.data(), dst.data(), 500, (int)dst.size(), 9) == 0);
    }
    State st;
    NANOLIZE_CHECK(LZ4_compress_HC_extStateHC(st.get(), text.data(), dst.data(), 500, (int)dst.size(), 9) > 0);
}

NANOLIZE_TEST(external_state_limits_output_like_compress_hc) {
    const std::string text = make_text(10000, 7);
    const std::string full = hc(text, 9);
    State st;
    std::vector<char> dst(full.size() + 4, '#');
    NANOLIZE_CHECK(LZ4_compress_HC_extStateHC(st.get(), text.data(), dst.data(), 10000, (int)full.size() - 1, 9) == 0);
    NANOLIZE_CHECK(LZ4_compress_HC_extStateHC(st.get(), text.data(), dst.data(), 10000, (int)full.size(), 9) ==
                   (int)full.size());
    NANOLIZE_CHECK(std::string(dst.data(), full.size()) == full);
    NANOLIZE_CHECK(dst[full.size()] == '#');
    char one[1] = {'x'};
    NANOLIZE_CHECK(LZ4_compress_HC_extStateHC(st.get(), "", one, 0, 1, 9) == 1);
    NANOLIZE_CHECK(one[0] == 0);
}

NANOLIZE_TEST(fast_reset_on_an_initialized_state_repeats_the_blocks) {
    const std::string a = make_text(10000, 7);
    const std::string b = make_text(7000, 1234);
    State st;
    NANOLIZE_CHECK(LZ4_initStreamHC(st.get(), sizeof(LZ4_streamHC_t)) != nullptr);
    const int levels[5] = {2, 4, 9, 11, 12};
    for (int li = 0; li < 5; li++) {
        const int level = levels[li];
        NANOLIZE_CHECK(hc_fast(st.get(), a, level) == hc(a, level));
        NANOLIZE_CHECK(hc_fast(st.get(), b, level) == hc(b, level));
        NANOLIZE_CHECK(hc_fast(st.get(), a, level) == hc(a, level));
    }
}

NANOLIZE_TEST(fast_reset_after_a_failed_compression_still_compresses) {
    const std::string a = make_text(10000, 7);
    State st;
    NANOLIZE_CHECK(LZ4_initStreamHC(st.get(), sizeof(LZ4_streamHC_t)) != nullptr);
    std::vector<char> dst(64);
    const int levels[3] = {2, 9, 12};
    for (int li = 0; li < 3; li++) {
        const int level = levels[li];
        NANOLIZE_CHECK(LZ4_compress_HC_extStateHC_fastReset(st.get(), a.data(), dst.data(), 10000, 64, level) == 0);
        NANOLIZE_CHECK(hc_fast(st.get(), a, level) == hc(a, level));
    }
    // a state made by a successful LZ4_compress_HC_extStateHC is valid for a fast reset too
    State st2;
    NANOLIZE_CHECK(hc_ext(st2.get(), a, 5) == hc(a, 5));
    NANOLIZE_CHECK(hc_fast(st2.get(), a, 12) == hc(a, 12));
    NANOLIZE_CHECK(hc_fast(st2.get(), a, 0) == hc(a, 9));
}
