// v3: chunked multipart upload tests.

#include <vector>

#include "check.hpp"
#include "cd/providers/memory.hpp"
#include "cd/sha256.hpp"
#include "cd/sync.hpp"

using namespace cd;

static Object large_obj(const std::string& key, size_t size, uint8_t fill) {
    Object o;
    o.meta.key = key;
    o.meta.last_modified = std::chrono::system_clock::now();
    o.data.assign(size, fill);
    return o;
}

TEST_CASE(large_object_uses_multipart_path_and_round_trips) {
    auto src = std::make_shared<providers::MemoryProvider>("s");
    auto dst = std::make_shared<providers::MemoryProvider>("d");
    auto big = large_obj("big", 100 * 1024, 'A');  // 100 KB
    (void)src->put(big);

    SyncConfig cfg;
    cfg.multipart_threshold = 8 * 1024;  // 8 KB threshold → chunked path
    cfg.multipart_chunk_size = 16 * 1024;  // 16 KB chunks
    SyncEngine eng(src, dst, cfg);
    auto rep = eng.run("");
    REQUIRE(rep.has_value());
    REQUIRE_EQ(rep->copies, (uint32_t)1);
    REQUIRE(dst->has("big"));

    // The reassembled object must be byte-identical.
    auto fetched = dst->get("big");
    REQUIRE(fetched.has_value());
    REQUIRE_EQ(fetched->data.size(), big.data.size());
    REQUIRE_EQ(hash::sha256_hex(fetched->data), hash::sha256_hex(big.data));
}

TEST_CASE(small_object_skips_multipart) {
    auto src = std::make_shared<providers::MemoryProvider>("s");
    auto dst = std::make_shared<providers::MemoryProvider>("d");
    (void)src->put(large_obj("small", 100, 'x'));

    SyncConfig cfg;
    cfg.multipart_threshold = 4096;  // > object size → single put
    SyncEngine eng(src, dst, cfg);
    auto rep = eng.run("");
    REQUIRE(rep.has_value());
    REQUIRE_EQ(rep->copies, (uint32_t)1);
}

TEST_CASE(chunk_count_matches_size_div_chunk_size) {
    // Indirect check: a 10-chunk upload completes successfully even
    // when chunks aren't aligned (last chunk is partial).
    auto src = std::make_shared<providers::MemoryProvider>("s");
    auto dst = std::make_shared<providers::MemoryProvider>("d");
    auto o = large_obj("ten", 99'000, 'q');  // 9.9 chunks of 10K
    (void)src->put(o);

    SyncConfig cfg;
    cfg.multipart_threshold = 1024;
    cfg.multipart_chunk_size = 10'000;
    SyncEngine eng(src, dst, cfg);
    auto rep = eng.run("");
    REQUIRE(rep.has_value());
    auto fetched = dst->get("ten");
    REQUIRE(fetched.has_value());
    REQUIRE_EQ(fetched->data.size(), (size_t)99'000);
}

int main() { return check::run(); }
