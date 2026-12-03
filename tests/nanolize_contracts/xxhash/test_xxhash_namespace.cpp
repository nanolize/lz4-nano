// The project builds lib/xxhash.c with XXH_NAMESPACE=LZ4_: lib/xxhash.h then
// declares every public function under its prefixed name (LZ4_XXH32 and so
// on), and the plain names stand for the same functions. The header can be
// included more than once.
#include "nanolize.h"

#include <cstddef>

#include "xxhash.h"
#include "xxhash.h"

NANOLIZE_TEST(version_number_is_the_one_of_the_header) {
    NANOLIZE_CHECK(XXH_versionNumber() == XXH_VERSION_NUMBER);
    NANOLIZE_CHECK(XXH_versionNumber() ==
                   XXH_VERSION_MAJOR * 100 * 100 + XXH_VERSION_MINOR * 100 + XXH_VERSION_RELEASE);
    NANOLIZE_CHECK(XXH_versionNumber() == 605U);
}

NANOLIZE_TEST(prefixed_version_number) {
    NANOLIZE_CHECK(LZ4_XXH_versionNumber() == 605U);
}

NANOLIZE_TEST(prefixed_one_shot_hashes) {
    NANOLIZE_CHECK(LZ4_XXH32("", 0, 0) == 0x02CC5D05U);
    NANOLIZE_CHECK(LZ4_XXH32("abc", 3, 0) == 0x32D153FFU);
    NANOLIZE_CHECK(LZ4_XXH64("", 0, 0) == 0xEF46DB3751D8E999ULL);
    NANOLIZE_CHECK(LZ4_XXH64("abc", 3, 0) == 0x44BC2CF5AD770999ULL);
}

NANOLIZE_TEST(prefixed_xxh32_streaming) {
    const char* fox = "The quick brown fox jumps over the lazy dog";
    XXH32_state_t* const state = LZ4_XXH32_createState();
    XXH32_state_t* const copy = LZ4_XXH32_createState();
    NANOLIZE_CHECK(state != nullptr);
    NANOLIZE_CHECK(copy != nullptr);
    NANOLIZE_CHECK(LZ4_XXH32_reset(state, 0) == XXH_OK);
    NANOLIZE_CHECK(LZ4_XXH32_update(state, fox, 20) == XXH_OK);
    LZ4_XXH32_copyState(copy, state);
    NANOLIZE_CHECK(LZ4_XXH32_update(copy, fox + 20, 23) == XXH_OK);
    NANOLIZE_CHECK(LZ4_XXH32_digest(copy) == 0xE85EA4DEU);
    // a state made under the prefixed name is the state of the plain name
    NANOLIZE_CHECK(XXH32_update(state, fox + 20, 23) == XXH_OK);
    NANOLIZE_CHECK(XXH32_digest(state) == 0xE85EA4DEU);
    NANOLIZE_CHECK(LZ4_XXH32_freeState(copy) == XXH_OK);
    NANOLIZE_CHECK(LZ4_XXH32_freeState(state) == XXH_OK);
}

NANOLIZE_TEST(prefixed_xxh64_streaming) {
    const char* fox = "The quick brown fox jumps over the lazy dog";
    XXH64_state_t* const state = LZ4_XXH64_createState();
    XXH64_state_t* const copy = LZ4_XXH64_createState();
    NANOLIZE_CHECK(state != nullptr);
    NANOLIZE_CHECK(copy != nullptr);
    NANOLIZE_CHECK(LZ4_XXH64_reset(state, 0) == XXH_OK);
    NANOLIZE_CHECK(LZ4_XXH64_update(state, fox, 20) == XXH_OK);
    LZ4_XXH64_copyState(copy, state);
    NANOLIZE_CHECK(LZ4_XXH64_update(copy, fox + 20, 23) == XXH_OK);
    NANOLIZE_CHECK(LZ4_XXH64_digest(copy) == 0x0B242D361FDA71BCULL);
    NANOLIZE_CHECK(XXH64_update(state, fox + 20, 23) == XXH_OK);
    NANOLIZE_CHECK(XXH64_digest(state) == 0x0B242D361FDA71BCULL);
    NANOLIZE_CHECK(LZ4_XXH64_freeState(copy) == XXH_OK);
    NANOLIZE_CHECK(LZ4_XXH64_freeState(state) == XXH_OK);
}

NANOLIZE_TEST(prefixed_canonical_forms) {
    XXH32_canonical_t c32;
    LZ4_XXH32_canonicalFromHash(&c32, 0x01020304U);
    NANOLIZE_CHECK(c32.digest[0] == 0x01 && c32.digest[1] == 0x02);
    NANOLIZE_CHECK(c32.digest[2] == 0x03 && c32.digest[3] == 0x04);
    NANOLIZE_CHECK(LZ4_XXH32_hashFromCanonical(&c32) == 0x01020304U);

    XXH64_canonical_t c64;
    LZ4_XXH64_canonicalFromHash(&c64, 0x0102030405060708ULL);
    for (std::size_t i = 0; i < 8; ++i) {
        NANOLIZE_CHECK(c64.digest[i] == i + 1);
    }
    NANOLIZE_CHECK(LZ4_XXH64_hashFromCanonical(&c64) == 0x0102030405060708ULL);
}
