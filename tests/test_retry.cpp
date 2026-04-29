// Retry + backoff + adaptive concurrency tests.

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

TEST_CASE(transient_errors_retry_to_success) {
    auto src = std::make_shared<providers::MemoryProvider>("s");
    auto dst = std::make_shared<providers::MemoryProvider>("d");
    (void)src->put(obj("k", "value"));
    src->set_flake(2);  // first 2 calls per key fail transient

    SyncConfig cfg;
    cfg.base_backoff = std::chrono::milliseconds{1};
    cfg.max_retries = 5;
    SyncEngine eng(src, dst, cfg);
    auto rep = eng.run("");
    REQUIRE(rep.has_value());
    REQUIRE_EQ(rep->copies, (uint32_t)1);
    REQUIRE_EQ(rep->failed, (uint32_t)0);
    REQUIRE(dst->has("k"));
}

TEST_CASE(throttled_errors_back_off_and_retry) {
    auto src = std::make_shared<providers::MemoryProvider>("s");
    auto dst = std::make_shared<providers::MemoryProvider>("d");
    (void)src->put(obj("k", "v"));
    // After 3 successful src calls, throttle. The retry path will
    // sleep `base_backoff` (1ms) + double up to max_backoff. We
    // don't measure the sleep — just that the operation eventually
    // succeeds OR fails after max_retries.
    src->set_throttle_after(2);
    SyncConfig cfg;
    cfg.base_backoff = std::chrono::milliseconds{1};
    cfg.max_backoff = std::chrono::milliseconds{4};
    cfg.max_retries = 3;
    SyncEngine eng(src, dst, cfg);
    // We expect this to fail (throttle is permanent in our test
    // provider), and the retries to be bounded — i.e., the test
    // should return in well under a second despite the engine
    // backing off.
    auto t0 = std::chrono::steady_clock::now();
    auto rep = eng.run("");
    auto elapsed = std::chrono::steady_clock::now() - t0;
    REQUIRE(rep.has_value());  // engine returns a report; per-key failure inside
    REQUIRE(elapsed < std::chrono::seconds(2));
}

TEST_CASE(exceeded_retries_records_failure) {
    auto src = std::make_shared<providers::MemoryProvider>("s");
    auto dst = std::make_shared<providers::MemoryProvider>("d");
    (void)src->put(obj("k", "v"));
    src->set_flake(20);  // way more than max_retries

    SyncConfig cfg;
    cfg.base_backoff = std::chrono::milliseconds{1};
    cfg.max_retries = 3;
    SyncEngine eng(src, dst, cfg);
    auto rep = eng.run("");
    REQUIRE(rep.has_value());
    REQUIRE_EQ(rep->failed, (uint32_t)1);
    REQUIRE_EQ(rep->copies, (uint32_t)0);
}

int main() { return check::run(); }
