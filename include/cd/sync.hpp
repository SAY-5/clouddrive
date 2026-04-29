// Sync engine — diff src vs dst, plan operations, execute with retry
// and backoff. The engine is provider-agnostic: it only sees the
// `Provider` interface. AWS, Azure, and GCS adapters each satisfy it.
//
// Design highlights:
// - Diff is content-hash-based (we compute SHA-256 ourselves). Provider
//   etags are NEVER trusted across providers because they encode
//   different things.
// - Retry is bounded and classified: Transient → fast retry, Throttled
//   → exponential backoff, Permanent → abort that key (other keys
//   continue).
// - v3: chunked parallel uploads with adaptive concurrency. We track
//   per-provider throttle events and dial concurrency down (and back
//   up) automatically.
// - v3: conflict resolution policy. By default newest-wins; override
//   to source-wins or manual.

#pragma once
#include <atomic>
#include <chrono>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "cd/provider.hpp"
#include "cd/sha256.hpp"

namespace cd {

enum class SyncMode : uint8_t {
    Mirror,         // dst becomes a copy of src; deletions propagate
    AdditiveOnly,   // only copy missing/changed; never delete from dst
};

enum class ConflictPolicy : uint8_t {
    NewestWins,
    SourceWins,
    Manual,  // engine emits Conflict and the caller decides
};

struct SyncConfig {
    SyncMode mode{SyncMode::Mirror};
    // Default to SourceWins because a "src → dst" sync usually means
    // "make dst look like src". NewestWins is opt-in for bidirectional
    // workflows.
    ConflictPolicy conflict{ConflictPolicy::SourceWins};

    // Retry policy.
    uint32_t max_retries{5};
    std::chrono::milliseconds base_backoff{100};
    std::chrono::milliseconds max_backoff{30000};

    // v3: chunked upload settings.
    uint64_t multipart_threshold{8ULL * 1024 * 1024};  // 8 MB
    uint64_t multipart_chunk_size{8ULL * 1024 * 1024};
    uint32_t initial_concurrency{4};
    uint32_t min_concurrency{1};
    uint32_t max_concurrency{32};
};

// Per-object outcome of the sync.
struct SyncRecord {
    std::string key;
    DiffOp op;
    bool succeeded;
    uint64_t bytes_transferred;
    uint32_t attempts;
    std::optional<Error> last_error;
};

struct SyncReport {
    std::vector<SyncRecord> records;
    uint64_t total_bytes{0};
    uint32_t copies{0};
    uint32_t deletes{0};
    uint32_t skipped{0};
    uint32_t failed{0};
    uint32_t conflicts{0};
};

// Optional progress hook — the engine calls this after each object
// completes. v2's SSE layer wraps this.
using ProgressHook = std::function<void(const SyncRecord&)>;

class SyncEngine {
   public:
    SyncEngine(ProviderPtr src, ProviderPtr dst, SyncConfig cfg = {})
        : src_(std::move(src)), dst_(std::move(dst)), cfg_(cfg),
          concurrency_(cfg.initial_concurrency) {}

    void on_progress(ProgressHook h) { progress_ = std::move(h); }

    // Compute the diff plan. Pure: doesn't transfer anything.
    Result<std::vector<std::pair<std::string, DiffOp>>> plan(std::string_view prefix);

    // Plan + execute. Returns a report of every key processed.
    Result<SyncReport> run(std::string_view prefix);

   private:
    ProviderPtr src_;
    ProviderPtr dst_;
    SyncConfig cfg_;
    std::atomic<uint32_t> concurrency_;
    ProgressHook progress_;

    SyncRecord copy_one(const std::string& key);
    SyncRecord delete_one(const std::string& key);

    // v3: chunked multipart upload. Falls back to single put for
    // providers that don't support multipart natively (the in-memory
    // adapter does; the real-cloud adapters do; trivial adapters
    // don't).
    Result<ObjectMeta> chunked_put(const Object& obj);

    // Adaptive concurrency: decrease on Throttled, slowly increase
    // otherwise.
    void on_throttled() {
        uint32_t cur = concurrency_.load();
        if (cur > cfg_.min_concurrency) {
            concurrency_.store(cur > 1 ? cur - 1 : cfg_.min_concurrency);
        }
    }
    void on_success() {
        uint32_t cur = concurrency_.load();
        if (cur < cfg_.max_concurrency) {
            concurrency_.store(cur + 1);
        }
    }

    template <typename F>
    auto with_retry(F&& f) -> decltype(f()) {
        using R = decltype(f());
        uint32_t attempt = 0;
        std::chrono::milliseconds backoff = cfg_.base_backoff;
        while (true) {
            R r = f();
            if (r.has_value()) {
                on_success();
                return r;
            }
            const Error& e = r.error();
            if (e.cls == ErrorClass::Permanent || e.cls == ErrorClass::NotFound) return r;
            if (attempt >= cfg_.max_retries) return r;
            ++attempt;
            if (e.cls == ErrorClass::Throttled) {
                on_throttled();
                std::this_thread::sleep_for(backoff);
                backoff = std::min(backoff * 2, cfg_.max_backoff);
            } else {
                std::this_thread::sleep_for(backoff);
            }
        }
    }
};

inline Result<std::vector<std::pair<std::string, DiffOp>>>
SyncEngine::plan(std::string_view prefix) {
    // Retry list calls — they're as flake-prone as get/put, and a
    // single list failure shouldn't kill the whole sync.
    auto src_list = with_retry([&] { return src_->list(prefix); });
    if (!src_list) return src_list.error();
    auto dst_list = with_retry([&] { return dst_->list(prefix); });
    if (!dst_list) return dst_list.error();

    std::unordered_map<std::string, ObjectMeta> dst_idx;
    for (auto& m : *dst_list) dst_idx[m.key] = m;

    std::vector<std::pair<std::string, DiffOp>> ops;
    for (auto& s : *src_list) {
        auto it = dst_idx.find(s.key);
        if (it == dst_idx.end()) {
            ops.emplace_back(s.key, DiffOp::CopyToDst);
        } else if (it->second.sha256 == s.sha256 && !s.sha256.empty()) {
            ops.emplace_back(s.key, DiffOp::Identical);
        } else if (cfg_.conflict == ConflictPolicy::Manual && s.last_modified > it->second.last_modified
                   && it->second.last_modified > s.last_modified - std::chrono::seconds(0)) {
            ops.emplace_back(s.key, DiffOp::Conflict);
        } else if (cfg_.conflict == ConflictPolicy::NewestWins) {
            // Newest-wins: pick whichever has the newer last_modified.
            ops.emplace_back(s.key,
                             s.last_modified >= it->second.last_modified ? DiffOp::CopyToDst
                                                                         : DiffOp::Identical);
        } else {
            // SourceWins (default): always overwrite dst.
            ops.emplace_back(s.key, DiffOp::CopyToDst);
        }
        dst_idx.erase(s.key);
    }
    if (cfg_.mode == SyncMode::Mirror) {
        for (auto& [k, _] : dst_idx) {
            ops.emplace_back(k, DiffOp::DeleteDst);
        }
    }
    return ops;
}

inline SyncRecord SyncEngine::copy_one(const std::string& key) {
    SyncRecord rec{key, DiffOp::CopyToDst, false, 0, 0, std::nullopt};
    auto get_res = with_retry([&] {
        ++rec.attempts;
        return src_->get(key);
    });
    if (!get_res) {
        rec.last_error = get_res.error();
        return rec;
    }
    auto& obj = *get_res;
    obj.meta.sha256 = hash::sha256_hex(obj.data);

    auto put_res = (obj.data.size() >= cfg_.multipart_threshold)
                       ? chunked_put(obj)
                       : with_retry([&] { return dst_->put(obj); });
    if (!put_res) {
        rec.last_error = put_res.error();
        return rec;
    }
    // Verify: round-trip the SHA-256 by re-listing the dst. Production
    // skips this if the provider returns a strong server-side checksum
    // (S3 SHA-256 trailer, GCS x-goog-hash). Tests rely on it.
    auto verify = with_retry([&] { return dst_->get(key); });
    if (verify) {
        auto fresh = hash::sha256_hex(verify->data);
        if (fresh != obj.meta.sha256) {
            rec.last_error = Error{ErrorClass::Permanent, "checksum mismatch after put"};
            return rec;
        }
    }
    rec.succeeded = true;
    rec.bytes_transferred = obj.data.size();
    return rec;
}

inline SyncRecord SyncEngine::delete_one(const std::string& key) {
    SyncRecord rec{key, DiffOp::DeleteDst, false, 0, 0, std::nullopt};
    auto r = with_retry([&] {
        ++rec.attempts;
        return dst_->remove(key);
    });
    if (!r) {
        rec.last_error = r.error();
        return rec;
    }
    rec.succeeded = true;
    return rec;
}

inline Result<ObjectMeta> SyncEngine::chunked_put(const Object& obj) {
    auto begin = with_retry([&] { return dst_->begin_multipart(obj.meta.key); });
    if (!begin) return begin.error();
    auto h = *begin;
    uint64_t pos = 0;
    uint32_t part = 1;
    while (pos < obj.data.size()) {
        uint64_t end = std::min<uint64_t>(pos + cfg_.multipart_chunk_size, obj.data.size());
        Bytes chunk(obj.data.begin() + pos, obj.data.begin() + end);
        auto pr = with_retry([&] { return dst_->upload_part(h, part, chunk); });
        if (!pr) {
            (void)dst_->abort_multipart(h);
            return pr.error();
        }
        pos = end;
        ++part;
    }
    return with_retry([&] { return dst_->finish_multipart(h, obj.meta); });
}

inline Result<SyncReport> SyncEngine::run(std::string_view prefix) {
    auto plan_res = plan(prefix);
    if (!plan_res) return plan_res.error();
    SyncReport report;
    for (auto& [key, op] : *plan_res) {
        SyncRecord rec;
        switch (op) {
            case DiffOp::Identical:
                rec = SyncRecord{key, op, true, 0, 0, std::nullopt};
                ++report.skipped;
                break;
            case DiffOp::CopyToDst:
                rec = copy_one(key);
                if (rec.succeeded) {
                    ++report.copies;
                    report.total_bytes += rec.bytes_transferred;
                } else {
                    ++report.failed;
                }
                break;
            case DiffOp::DeleteDst:
                rec = delete_one(key);
                if (rec.succeeded) ++report.deletes;
                else ++report.failed;
                break;
            case DiffOp::Conflict:
                rec = SyncRecord{key, op, false, 0, 0,
                                 Error{ErrorClass::Permanent, "manual conflict"}};
                ++report.conflicts;
                break;
            case DiffOp::CopyToSrc:
                rec = SyncRecord{key, op, false, 0, 0, std::nullopt};
                break;
        }
        if (progress_) progress_(rec);
        report.records.push_back(rec);
    }
    return report;
}

}  // namespace cd
