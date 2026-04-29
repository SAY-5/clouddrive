// Sync engine v1 tests: mirror mode copies missing + deletes orphans;
// additive-only never deletes; identical content is skipped; checksum
// mismatch on dst (impossible with our memory provider but fakable
// via direct manipulation) would surface as failure — covered in
// test_retry.cpp.

#include "check.hpp"
#include "cd/providers/memory.hpp"
#include "cd/sync.hpp"

using namespace cd;

static Object obj(const std::string& key, const std::string& body) {
    Object o;
    o.meta.key = key;
    o.meta.last_modified = std::chrono::system_clock::now();
    o.data.assign(body.begin(), body.end());
    return o;
}

TEST_CASE(mirror_copies_missing_and_deletes_orphans) {
    auto src = std::make_shared<providers::MemoryProvider>("s");
    auto dst = std::make_shared<providers::MemoryProvider>("d");
    (void)src->put(obj("a", "AA"));
    (void)src->put(obj("b", "BB"));
    (void)dst->put(obj("a", "old"));
    (void)dst->put(obj("orphan", "stale"));

    SyncEngine eng(src, dst);
    auto rep = eng.run("");
    REQUIRE(rep.has_value());
    REQUIRE_EQ(rep->copies, (uint32_t)2);
    REQUIRE_EQ(rep->deletes, (uint32_t)1);
    REQUIRE(!dst->has("orphan"));
    REQUIRE(dst->has("a"));
    REQUIRE(dst->has("b"));
}

TEST_CASE(additive_only_does_not_delete_orphans) {
    auto src = std::make_shared<providers::MemoryProvider>("s");
    auto dst = std::make_shared<providers::MemoryProvider>("d");
    (void)src->put(obj("a", "AA"));
    (void)dst->put(obj("orphan", "stay"));

    SyncConfig cfg;
    cfg.mode = SyncMode::AdditiveOnly;
    SyncEngine eng(src, dst, cfg);
    auto rep = eng.run("");
    REQUIRE(rep.has_value());
    REQUIRE_EQ(rep->deletes, (uint32_t)0);
    REQUIRE(dst->has("orphan"));
}

TEST_CASE(identical_content_is_skipped) {
    auto src = std::make_shared<providers::MemoryProvider>("s");
    auto dst = std::make_shared<providers::MemoryProvider>("d");
    (void)src->put(obj("k", "same"));
    (void)dst->put(obj("k", "same"));

    SyncEngine eng(src, dst);
    auto rep = eng.run("");
    REQUIRE(rep.has_value());
    REQUIRE_EQ(rep->skipped, (uint32_t)1);
    REQUIRE_EQ(rep->copies, (uint32_t)0);
}

TEST_CASE(prefix_scopes_the_sync) {
    auto src = std::make_shared<providers::MemoryProvider>("s");
    auto dst = std::make_shared<providers::MemoryProvider>("d");
    (void)src->put(obj("a/1", "x"));
    (void)src->put(obj("b/1", "y"));

    SyncEngine eng(src, dst);
    auto rep = eng.run("a/");
    REQUIRE(rep.has_value());
    REQUIRE(dst->has("a/1"));
    REQUIRE(!dst->has("b/1"));
}

TEST_CASE(progress_hook_fires_per_object) {
    auto src = std::make_shared<providers::MemoryProvider>("s");
    auto dst = std::make_shared<providers::MemoryProvider>("d");
    (void)src->put(obj("k1", "x"));
    (void)src->put(obj("k2", "y"));

    SyncEngine eng(src, dst);
    int count = 0;
    eng.on_progress([&](const SyncRecord&) { ++count; });
    auto rep = eng.run("");
    REQUIRE(rep.has_value());
    REQUIRE_EQ(count, 2);
}

int main() { return check::run(); }
