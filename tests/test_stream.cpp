// v2: SSE streaming feed tests.

#include "check.hpp"
#include "cd/providers/memory.hpp"
#include "cd/stream.hpp"
#include "cd/sync.hpp"

using namespace cd;

static Object obj(const std::string& key, const std::string& body) {
    Object o;
    o.meta.key = key;
    o.meta.last_modified = std::chrono::system_clock::now();
    o.data.assign(body.begin(), body.end());
    return o;
}

TEST_CASE(stream_emits_one_frame_per_object) {
    auto src = std::make_shared<providers::MemoryProvider>("s");
    auto dst = std::make_shared<providers::MemoryProvider>("d");
    (void)src->put(obj("a", "x"));
    (void)src->put(obj("b", "y"));

    SyncEngine eng(src, dst);
    StreamFeed feed;
    feed.mark_start();
    eng.on_progress([&](const SyncRecord& r) { feed.on(r); });
    auto rep = eng.run("");
    REQUIRE(rep.has_value());
    auto frames = feed.drain();
    REQUIRE_EQ(frames.size(), (size_t)2);
    REQUIRE(frames[0].find("event: progress\n") == 0);
    REQUIRE(frames[0].find("\"op\":\"copy\"") != std::string::npos);
}

TEST_CASE(stream_records_bytes_seen) {
    auto src = std::make_shared<providers::MemoryProvider>("s");
    auto dst = std::make_shared<providers::MemoryProvider>("d");
    (void)src->put(obj("k", "abcdef"));

    SyncEngine eng(src, dst);
    StreamFeed feed;
    feed.mark_start();
    eng.on_progress([&](const SyncRecord& r) { feed.on(r); });
    (void)eng.run("");
    REQUIRE_EQ(feed.bytes_seen(), (uint64_t)6);
}

TEST_CASE(drain_clears_buffer) {
    auto src = std::make_shared<providers::MemoryProvider>("s");
    auto dst = std::make_shared<providers::MemoryProvider>("d");
    (void)src->put(obj("k", "x"));

    SyncEngine eng(src, dst);
    StreamFeed feed;
    eng.on_progress([&](const SyncRecord& r) { feed.on(r); });
    (void)eng.run("");
    REQUIRE(!feed.drain().empty());
    REQUIRE(feed.drain().empty());
}

int main() { return check::run(); }
