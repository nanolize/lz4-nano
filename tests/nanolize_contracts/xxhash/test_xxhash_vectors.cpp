// Known-answer tests for the one-shot hashes XXH32 and XXH64 of lib/xxhash.h:
// the vectors of the xxHash project's own sanity check, well-known text
// vectors, and values observed on the original around every length boundary.
#include "nanolize.h"

#include <cstddef>
#include <vector>

#include "xxhash.h"

namespace {

const unsigned int kPrime = 2654435761U;

// The buffer of the xxHash project's sanity check: byte i is the top byte of a
// generator that starts at 2654435761 and is squared (mod 2^32) at each step.
std::vector<unsigned char> sanity_buffer(std::size_t n) {
    std::vector<unsigned char> out(n + 1);  // never empty, so the pointer is valid
    unsigned int gen = kPrime;
    for (std::size_t i = 0; i < n; ++i) {
        out[i] = static_cast<unsigned char>(gen >> 24);
        gen *= gen;
    }
    return out;
}

// Byte i is the top byte of i * 2654435761 (mod 2^32).
std::vector<unsigned char> pattern_buffer(std::size_t n) {
    std::vector<unsigned char> out(n + 1);
    for (std::size_t i = 0; i < n; ++i) {
        out[i] = static_cast<unsigned char>((static_cast<unsigned int>(i) * kPrime) >> 24);
    }
    return out;
}

struct Row {
    std::size_t length;
    unsigned int h32_seed0;
    unsigned int h32_prime;
    unsigned long long h64_seed0;
    unsigned long long h64_prime;
};

// Hashes of the first `length` bytes of pattern_buffer, with seed 0 and with
// seed 2654435761.
const Row kPatternRows[] = {
    {2, 0x23028599U, 0x18489AA5U, 0xB44DF1BB1534E192ULL, 0x0A423A4A8CD2655BULL},
    {3, 0x02EF734BU, 0xE692076DU, 0xA9CF36B41F9E7D09ULL, 0xF251FEE9B930FDCBULL},
    {4, 0x4A695A27U, 0x91F0A374U, 0x435F59A33B7EB3D1ULL, 0x4C87093504C2C22FULL},
    {5, 0xDAFA0140U, 0x15DD7C69U, 0x75EF30AEAC8470BAULL, 0x9264022FA875AB43ULL},
    {7, 0x984583BAU, 0xBC88E4A1U, 0x651C1BB8102D53EAULL, 0x88AD06CF18E22983ULL},
    {8, 0x0275D9A9U, 0x504A02DCU, 0x538CAC3B18F9EF8EULL, 0x74CE119567BBDC94ULL},
    {9, 0x3BCC0445U, 0x7A39BC17U, 0x8205BFAA3589D37EULL, 0xD7F71BF41DDEA568ULL},
    {15, 0xAA5D3FEAU, 0x03FE0191U, 0x241184D4482FF811ULL, 0xF5AC2244AC64C6B0ULL},
    {16, 0x4995D5C5U, 0x517A1E8EU, 0x2B72A043E551FE02ULL, 0xCA9F526340728392ULL},
    {17, 0x7D7A2C93U, 0x9CC9118DU, 0xB4EC706896CCAB83ULL, 0xF3D242ED50594577ULL},
    {31, 0x9AC4B41BU, 0xE9B03828U, 0x4071DD1310FA5DA9ULL, 0x06FEEA906359ACC2ULL},
    {32, 0xC6E5E8D3U, 0xDD4A334CU, 0x13EE8A64346F0691ULL, 0x046847F878F159FFULL},
    {33, 0x73399E62U, 0xDE9C5AA1U, 0xF75619499E2E2E99ULL, 0x79DD17C53A066526ULL},
    {47, 0xEE07DB4DU, 0x1C91BD45U, 0xD42C869AA6691D68ULL, 0x8B7275DD9ED15104ULL},
    {48, 0x432DBE4BU, 0xCD76E182U, 0xD2047E165667FB98ULL, 0x1316C3B1DEA12973ULL},
    {63, 0x781E7811U, 0xDE25D097U, 0x63A89BD4F10C9D1EULL, 0xA81C32B5EDA98B21ULL},
    {64, 0x1229CAFEU, 0xB04A19A0U, 0xFB24D94DE825912FULL, 0xF02658AF9E7C086AULL},
    {65, 0x8D96E65CU, 0x43CF4264U, 0xB853730901E1DAEEULL, 0x93A469C03E2050E0ULL},
    {100, 0x343CEF9AU, 0x4812DA78U, 0x8A5B7A72E578E053ULL, 0xE31C1DBF81FBA5A6ULL},
    {127, 0x5BA6A51CU, 0x234DD98EU, 0x4D653071E9ED353AULL, 0x10117B9DB0FBCD8CULL},
    {128, 0x29CC4575U, 0xBB83D69AU, 0xDAA58C0AB1409B40ULL, 0xF3D53260EA8B4EF2ULL},
    {129, 0xD26F5E1DU, 0x80C1FC7FU, 0xA4223E65B568A709ULL, 0x6CBE8E8FA093A8E3ULL},
    {255, 0xDD41B438U, 0x2F5A5F85U, 0x7F88A9E586B17063ULL, 0xB91E1B7183EA3C59ULL},
    {256, 0x79BCA428U, 0x226A0C18U, 0x6EA2794EDBC12721ULL, 0xD4D3800FA1FFEACFULL},
    {257, 0xC623BFEFU, 0x5D8A948FU, 0x9B92E839F3C36157ULL, 0xC09A3865D1DC2807ULL},
    {1000, 0x609CD97AU, 0xC900EFFCU, 0x8420ADDB9882CC1BULL, 0xB7BBA013322A6060ULL},
    {4096, 0xB1360DF6U, 0x6DF624D7U, 0xA591D40F991BF106ULL, 0x9041FE94FA707902ULL},
    {65536, 0x0F9C59FEU, 0x5F2E212EU, 0x5C9B119D98E34A93ULL, 0x9769CDD7B0EE47CBULL},
    {65537, 0xE65D4B91U, 0x6603B754U, 0x8A69041351B640E4ULL, 0x5E13B62FC42AD0EBULL},
};

}  // namespace

NANOLIZE_TEST(xxh32_empty_input) {
    const char* empty = "";
    NANOLIZE_CHECK(XXH32(empty, 0, 0) == 0x02CC5D05U);
    NANOLIZE_CHECK(XXH32(empty, 0, kPrime) == 0x36B78AE7U);
    // the length decides, not the bytes behind the pointer
    NANOLIZE_CHECK(XXH32("ignored", 0, 0) == 0x02CC5D05U);
}

NANOLIZE_TEST(xxh64_empty_input) {
    const char* empty = "";
    NANOLIZE_CHECK(XXH64(empty, 0, 0) == 0xEF46DB3751D8E999ULL);
    NANOLIZE_CHECK(XXH64(empty, 0, kPrime) == 0xAC75FDA2929B17EFULL);
    NANOLIZE_CHECK(XXH64("ignored", 0, 0) == 0xEF46DB3751D8E999ULL);
}

NANOLIZE_TEST(xxh32_sanity_buffer_vectors) {
    const std::vector<unsigned char> buf = sanity_buffer(101);
    NANOLIZE_CHECK(XXH32(buf.data(), 1, 0) == 0xB85CBEE5U);
    NANOLIZE_CHECK(XXH32(buf.data(), 1, kPrime) == 0xD5845D64U);
    NANOLIZE_CHECK(XXH32(buf.data(), 14, 0) == 0xE5AA0AB4U);
    NANOLIZE_CHECK(XXH32(buf.data(), 14, kPrime) == 0x4481951DU);
    NANOLIZE_CHECK(XXH32(buf.data(), 101, 0) == 0x1F1AA412U);
    NANOLIZE_CHECK(XXH32(buf.data(), 101, kPrime) == 0x498EC8E2U);
}

NANOLIZE_TEST(xxh64_sanity_buffer_vectors) {
    const std::vector<unsigned char> buf = sanity_buffer(101);
    NANOLIZE_CHECK(XXH64(buf.data(), 1, 0) == 0x4FCE394CC88952D8ULL);
    NANOLIZE_CHECK(XXH64(buf.data(), 1, kPrime) == 0x739840CB819FA723ULL);
    NANOLIZE_CHECK(XXH64(buf.data(), 14, 0) == 0xCFFA8DB881BC3A3DULL);
    NANOLIZE_CHECK(XXH64(buf.data(), 14, kPrime) == 0x5B9611585EFCC9CBULL);
    NANOLIZE_CHECK(XXH64(buf.data(), 101, 0) == 0x0EAB543384F878ADULL);
    NANOLIZE_CHECK(XXH64(buf.data(), 101, kPrime) == 0xCAA65939306F1E21ULL);
}

NANOLIZE_TEST(xxh32_text_vectors) {
    const char* fox = "The quick brown fox jumps over the lazy dog";
    NANOLIZE_CHECK(XXH32("a", 1, 0) == 0x550D7456U);
    NANOLIZE_CHECK(XXH32("abc", 3, 0) == 0x32D153FFU);
    NANOLIZE_CHECK(XXH32(fox, 43, 0) == 0xE85EA4DEU);
}

NANOLIZE_TEST(xxh64_text_vectors) {
    const char* fox = "The quick brown fox jumps over the lazy dog";
    NANOLIZE_CHECK(XXH64("a", 1, 0) == 0xD24EC4F1A98C6E5BULL);
    NANOLIZE_CHECK(XXH64("abc", 3, 0) == 0x44BC2CF5AD770999ULL);
    NANOLIZE_CHECK(XXH64(fox, 43, 0) == 0x0B242D361FDA71BCULL);
}

NANOLIZE_TEST(xxh32_uniform_bytes) {
    unsigned char zeros[64];
    unsigned char ones[64];
    for (std::size_t i = 0; i < 64; ++i) {
        zeros[i] = 0x00;
        ones[i] = 0xFF;
    }
    NANOLIZE_CHECK(XXH32(zeros, 64, 0) == 0x56328790U);
    NANOLIZE_CHECK(XXH32(ones, 64, 0) == 0x2B0A3D64U);
}

NANOLIZE_TEST(xxh64_uniform_bytes) {
    unsigned char zeros[64];
    unsigned char ones[64];
    for (std::size_t i = 0; i < 64; ++i) {
        zeros[i] = 0x00;
        ones[i] = 0xFF;
    }
    NANOLIZE_CHECK(XXH64(zeros, 64, 0) == 0x257B09A147B82A19ULL);
    NANOLIZE_CHECK(XXH64(ones, 64, 0) == 0x2E54FAE2959DBB84ULL);
}

NANOLIZE_TEST(xxh32_length_boundaries) {
    const std::vector<unsigned char> buf = pattern_buffer(65537);
    std::size_t rows = 0;
    for (const Row& row : kPatternRows) {
        NANOLIZE_CHECK(XXH32(buf.data(), row.length, 0) == row.h32_seed0);
        NANOLIZE_CHECK(XXH32(buf.data(), row.length, kPrime) == row.h32_prime);
        ++rows;
    }
    NANOLIZE_CHECK(rows == 29);
}

NANOLIZE_TEST(xxh64_length_boundaries) {
    const std::vector<unsigned char> buf = pattern_buffer(65537);
    std::size_t rows = 0;
    for (const Row& row : kPatternRows) {
        NANOLIZE_CHECK(XXH64(buf.data(), row.length, 0) == row.h64_seed0);
        NANOLIZE_CHECK(XXH64(buf.data(), row.length, kPrime) == row.h64_prime);
        ++rows;
    }
    NANOLIZE_CHECK(rows == 29);
}

NANOLIZE_TEST(xxh32_seed_edges) {
    const std::vector<unsigned char> buf = pattern_buffer(101);
    NANOLIZE_CHECK(XXH32(buf.data(), 101, 1) == 0xD445ACB8U);
    NANOLIZE_CHECK(XXH32(buf.data(), 101, 0xFFFFFFFFU) == 0xACB06803U);
}

NANOLIZE_TEST(xxh64_seed_edges) {
    const std::vector<unsigned char> buf = pattern_buffer(101);
    NANOLIZE_CHECK(XXH64(buf.data(), 101, 1) == 0x2AA3390B748A3FB6ULL);
    NANOLIZE_CHECK(XXH64(buf.data(), 101, 0xFFFFFFFFFFFFFFFFULL) == 0x12E395207A91BBB7ULL);
    // a seed that does not fit 32 bits is used in full
    NANOLIZE_CHECK(XXH64(buf.data(), 101, 0x0123456789ABCDEFULL) == 0x5439A06A2D16F9A5ULL);
}
