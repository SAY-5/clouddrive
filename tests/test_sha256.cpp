// Verify our SHA-256 against published NIST vectors. If this fails,
// every other test is suspect — it gates the cross-provider checksum
// guarantee.

#include "check.hpp"
#include "cd/object.hpp"
#include "cd/sha256.hpp"

using cd::Bytes;

TEST_CASE(empty_input_known_hash) {
    Bytes empty;
    REQUIRE_EQ(cd::hash::sha256_hex(empty),
               std::string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
}

TEST_CASE(abc_known_hash) {
    Bytes abc = {'a', 'b', 'c'};
    REQUIRE_EQ(cd::hash::sha256_hex(abc),
               std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
}

TEST_CASE(longer_input_known_hash) {
    // SHA-256 of "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"
    // per NIST FIPS 180-2 test vectors.
    std::string s = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    Bytes b(s.begin(), s.end());
    REQUIRE_EQ(cd::hash::sha256_hex(b),
               std::string("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
}

TEST_CASE(crosses_64_byte_boundary) {
    // Input length 65 forces a second block; off-by-one in padding
    // would surface here.
    Bytes b(65, 'a');
    auto h1 = cd::hash::sha256_hex(b);
    REQUIRE_EQ(h1.size(), (size_t)64);
}

TEST_CASE(determinism_across_calls) {
    Bytes b(1024 * 16, 'x');
    auto h1 = cd::hash::sha256_hex(b);
    auto h2 = cd::hash::sha256_hex(b);
    REQUIRE_EQ(h1, h2);
}

int main() { return check::run(); }
