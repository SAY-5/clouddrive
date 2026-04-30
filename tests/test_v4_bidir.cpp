// v4 tests: bidirectional plan classifies five cases (identical,
// push, pull, conflict, new-to-each-side).

#include <vector>

#include "check.hpp"
#include "cd/bidir.hpp"

using namespace cd;
using namespace cd::bidir;

static ObjectMeta meta(const std::string& key, const std::string& sha) {
    ObjectMeta m;
    m.key = key;
    m.sha256 = sha;
    m.size = 100;
    return m;
}

TEST_CASE(identical_when_both_match_manifest) {
    Manifest m;
    m.set("a", {"H1", "H1"});
    auto ops = plan({meta("a", "H1")}, {meta("a", "H1")}, m);
    REQUIRE_EQ(ops.size(), (size_t)1);
    REQUIRE(ops[0].op == BidirOp::Identical);
}

TEST_CASE(push_to_dst_when_only_src_changed) {
    Manifest m;
    m.set("a", {"OLD", "OLD"});
    auto ops = plan({meta("a", "NEW_SRC")}, {meta("a", "OLD")}, m);
    REQUIRE_EQ(ops.size(), (size_t)1);
    REQUIRE(ops[0].op == BidirOp::PushToDst);
}

TEST_CASE(pull_to_src_when_only_dst_changed) {
    Manifest m;
    m.set("a", {"OLD", "OLD"});
    auto ops = plan({meta("a", "OLD")}, {meta("a", "NEW_DST")}, m);
    REQUIRE(ops[0].op == BidirOp::PullToSrc);
}

TEST_CASE(conflict_when_both_changed_since_last_sync) {
    Manifest m;
    m.set("a", {"OLD", "OLD"});
    auto ops = plan({meta("a", "NEW_SRC")}, {meta("a", "NEW_DST")}, m);
    REQUIRE(ops[0].op == BidirOp::Conflict);
}

TEST_CASE(new_to_dst_when_key_only_on_src) {
    Manifest m;
    auto ops = plan({meta("a", "X")}, {}, m);
    REQUIRE(ops[0].op == BidirOp::NewToDst);
}

TEST_CASE(new_to_src_when_key_only_on_dst) {
    Manifest m;
    auto ops = plan({}, {meta("a", "X")}, m);
    REQUIRE_EQ(ops.size(), (size_t)1);
    REQUIRE(ops[0].op == BidirOp::NewToSrc);
}

TEST_CASE(empty_manifest_treats_first_sync_as_pushes) {
    Manifest m;  // empty
    auto ops = plan({meta("a", "X"), meta("b", "Y")}, {}, m);
    REQUIRE_EQ(ops.size(), (size_t)2);
    REQUIRE(ops[0].op == BidirOp::NewToDst);
    REQUIRE(ops[1].op == BidirOp::NewToDst);
}

int main() { return check::run(); }
