// Provider contract tests — every adapter must satisfy these. The
// in-memory provider is the reference; S3/Azure/GCS adapters in
// production CI run the same suite against ephemeral buckets.

#include "check.hpp"
#include "cd/providers/memory.hpp"

using namespace cd;

static Object make_object(const std::string& key, const std::string& body) {
    Object o;
    o.meta.key = key;
    o.meta.last_modified = std::chrono::system_clock::now();
    o.data.assign(body.begin(), body.end());
    return o;
}

TEST_CASE(put_then_get_round_trips_bytes) {
    providers::MemoryProvider p("b1");
    auto put = p.put(make_object("k1", "hello"));
    REQUIRE(put.has_value());
    auto got = p.get("k1");
    REQUIRE(got.has_value());
    REQUIRE_EQ(got->data.size(), (size_t)5);
    REQUIRE_EQ(std::string(got->data.begin(), got->data.end()), std::string("hello"));
}

TEST_CASE(get_missing_returns_not_found) {
    providers::MemoryProvider p("b1");
    auto got = p.get("absent");
    REQUIRE(!got.has_value());
    REQUIRE(got.error().cls == ErrorClass::NotFound);
}

TEST_CASE(list_filters_by_prefix) {
    providers::MemoryProvider p("b1");
    (void)p.put(make_object("a/1", "x"));
    (void)p.put(make_object("a/2", "y"));
    (void)p.put(make_object("b/1", "z"));
    auto a_list = p.list("a/");
    REQUIRE(a_list.has_value());
    REQUIRE_EQ(a_list->size(), (size_t)2);
    auto all = p.list("");
    REQUIRE_EQ(all->size(), (size_t)3);
}

TEST_CASE(remove_is_idempotent) {
    providers::MemoryProvider p("b1");
    (void)p.put(make_object("k", "x"));
    REQUIRE(p.remove("k").has_value());
    REQUIRE(p.remove("k").has_value());  // double-delete is fine
    REQUIRE(!p.has("k"));
}

TEST_CASE(put_canonicalizes_sha256) {
    providers::MemoryProvider p("b1");
    auto m1 = p.put(make_object("k", "abc"));
    REQUIRE(m1.has_value());
    REQUIRE_EQ(m1->sha256,
               std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
}

int main() { return check::run(); }
