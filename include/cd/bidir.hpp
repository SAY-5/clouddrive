// v4: bidirectional sync mode.
//
// One-way sync (v1) makes dst a copy of src. Bidirectional sync
// merges both sides: keys present on either become present on both,
// content updates propagate in either direction.
//
// The hard problem is conflicts: if a key was modified on both sides
// since the last sync, which version wins? We need a baseline to
// detect "modified since last sync" — a `Manifest` that records
// each key's hash at the last successful sync.
//
// This file ships the Manifest type + the bidir plan() function. The
// engine that executes the plan reuses v1's copy + retry machinery.

#pragma once
#include <map>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "cd/object.hpp"
#include "cd/provider.hpp"
#include "cd/sha256.hpp"

namespace cd::bidir {

/* Per-key state from the last sync: hash on each side. Used to
 * detect which side changed since last sync. */
struct ManifestEntry {
    Sha256 src_hash;
    Sha256 dst_hash;
};

class Manifest {
   public:
    void set(const std::string& key, const ManifestEntry& e) { entries_[key] = e; }
    bool has(const std::string& key) const { return entries_.contains(key); }
    const ManifestEntry* get(const std::string& key) const {
        auto it = entries_.find(key);
        return it == entries_.end() ? nullptr : &it->second;
    }
    size_t size() const { return entries_.size(); }

   private:
    std::unordered_map<std::string, ManifestEntry> entries_;
};

enum class BidirOp : uint8_t {
    Identical,        // both sides match the manifest, no work
    PushToDst,        // src changed since last sync; copy → dst
    PullToSrc,        // dst changed; copy → src
    Conflict,         // both changed since last sync
    NewToDst,         // present on src only, new key → dst
    NewToSrc,         // present on dst only, new key → src
};

struct BidirOperation {
    std::string key;
    BidirOp op;
};

/* Compute the bidirectional plan from current src/dst listings + the
 * baseline manifest. The engine that executes calls
 * provider->get/put for each PushToDst / PullToSrc / NewToDst /
 * NewToSrc; Conflict surfaces back to the caller for policy.
 */
inline std::vector<BidirOperation> plan(const std::vector<ObjectMeta>& src_list,
                                        const std::vector<ObjectMeta>& dst_list,
                                        const Manifest& manifest) {
    std::map<std::string, ObjectMeta> src_idx;
    std::map<std::string, ObjectMeta> dst_idx;
    for (auto& m : src_list) src_idx[m.key] = m;
    for (auto& m : dst_list) dst_idx[m.key] = m;

    std::vector<BidirOperation> out;
    std::unordered_map<std::string, bool> seen;

    for (auto& [k, sm] : src_idx) {
        seen[k] = true;
        auto it = dst_idx.find(k);
        const ManifestEntry* base = manifest.get(k);
        bool src_changed = !base || base->src_hash != sm.sha256;
        if (it == dst_idx.end()) {
            out.push_back({k, BidirOp::NewToDst});
            continue;
        }
        const auto& dm = it->second;
        bool dst_changed = !base || base->dst_hash != dm.sha256;
        if (sm.sha256 == dm.sha256) {
            out.push_back({k, BidirOp::Identical});
        } else if (src_changed && dst_changed) {
            out.push_back({k, BidirOp::Conflict});
        } else if (src_changed) {
            out.push_back({k, BidirOp::PushToDst});
        } else {
            out.push_back({k, BidirOp::PullToSrc});
        }
    }
    for (auto& [k, dm] : dst_idx) {
        if (seen[k]) continue;
        out.push_back({k, BidirOp::NewToSrc});
    }
    return out;
}

}  // namespace cd::bidir
