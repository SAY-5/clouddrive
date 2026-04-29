// In-memory provider for tests and the smoke binary. Simulates:
//
// - throttling (returns ErrorClass::Throttled if `throttle_after` is
//   set and we've hit it)
// - flaky transients (fails first N calls per key with Transient if
//   `flake_count` > 0)
// - real multipart semantics (chunks are buffered in memory and
//   reassembled on finish_multipart, with the same SHA-256 as if
//   we'd put them as a single object)
//
// This is the workhorse for the test suite; every retry/backoff
// scenario is exercised here without a real cloud account.

#pragma once
#include <map>
#include <mutex>
#include <unordered_map>

#include "cd/provider.hpp"
#include "cd/sha256.hpp"

namespace cd::providers {

class MemoryProvider : public Provider {
   public:
    explicit MemoryProvider(std::string bucket_id) : id_(std::move(bucket_id)) {}

    std::string id() const override { return id_; }

    Result<std::vector<ObjectMeta>> list(std::string_view prefix) override {
        if (auto err = maybe_inject(); err) return *err;
        std::lock_guard g(mu_);
        std::vector<ObjectMeta> out;
        for (const auto& [k, v] : objects_) {
            if (k.starts_with(prefix)) out.push_back(v.meta);
        }
        return out;
    }

    Result<Object> get(std::string_view key) override {
        if (auto err = maybe_inject(key); err) return *err;
        std::lock_guard g(mu_);
        auto it = objects_.find(std::string(key));
        if (it == objects_.end()) return Error{ErrorClass::NotFound, "no such key"};
        return it->second;
    }

    Result<ObjectMeta> put(const Object& obj) override {
        if (auto err = maybe_inject(obj.meta.key); err) return *err;
        std::lock_guard g(mu_);
        Object stored = obj;
        stored.meta.sha256 = hash::sha256_hex(stored.data);
        stored.meta.size = stored.data.size();
        stored.meta.provider_etag = "mem-" + stored.meta.sha256.substr(0, 12);
        objects_[stored.meta.key] = stored;
        return stored.meta;
    }

    Result<std::monostate> remove(std::string_view key) override {
        std::lock_guard g(mu_);
        objects_.erase(std::string(key));
        return std::monostate{};
    }

    // Multipart support that tests can verify byte-for-byte against
    // a single put().
    Result<UploadHandle> begin_multipart(std::string_view key) override {
        std::lock_guard g(mu_);
        UploadHandle h{"mp-" + std::to_string(next_upload_id_++), std::string(key)};
        in_flight_[h.upload_id] = {};
        return h;
    }

    Result<std::monostate> upload_part(const UploadHandle& h, uint32_t part_no,
                                       const Bytes& chunk) override {
        if (auto err = maybe_inject(); err) return *err;
        std::lock_guard g(mu_);
        auto& parts = in_flight_[h.upload_id];
        parts[part_no] = chunk;
        return std::monostate{};
    }

    Result<ObjectMeta> finish_multipart(const UploadHandle& h, const ObjectMeta& meta) override {
        Bytes assembled;
        {
            // Reassemble under the lock, but release before put() —
            // put() takes the same mutex and std::mutex is not
            // re-entrant. This was a deadlock waiting to happen.
            std::lock_guard g(mu_);
            auto it = in_flight_.find(h.upload_id);
            if (it == in_flight_.end())
                return Error{ErrorClass::Permanent, "unknown upload"};
            for (auto& [_, c] : it->second) {
                assembled.insert(assembled.end(), c.begin(), c.end());
            }
            in_flight_.erase(it);
        }
        Object obj{meta, std::move(assembled)};
        return put(obj);
    }

    Result<std::monostate> abort_multipart(const UploadHandle& h) override {
        std::lock_guard g(mu_);
        in_flight_.erase(h.upload_id);
        return std::monostate{};
    }

    // Test seams.
    void set_flake(uint32_t count) { flake_count_ = count; }
    void set_throttle_after(uint32_t calls) { throttle_after_ = calls; }
    size_t object_count() const {
        std::lock_guard g(mu_);
        return objects_.size();
    }
    bool has(std::string_view key) const {
        std::lock_guard g(mu_);
        return objects_.contains(std::string(key));
    }

   private:
    std::optional<Error> maybe_inject(std::string_view key = "") {
        std::lock_guard g(mu_);
        ++calls_;
        if (throttle_after_ > 0 && calls_ > throttle_after_) {
            return Error{ErrorClass::Throttled, "rate limited"};
        }
        // Flake is keyed: list() (which passes empty key) is never
        // flaked here. Tests that want list-flakes can drive them
        // through throttle_after instead.
        if (flake_count_ > 0 && !key.empty()) {
            auto& seen = flake_seen_[std::string(key)];
            if (seen < flake_count_) {
                ++seen;
                return Error{ErrorClass::Transient, "transient flake"};
            }
        }
        return std::nullopt;
    }

    std::string id_;
    mutable std::mutex mu_;
    std::map<std::string, Object> objects_;
    std::unordered_map<std::string, std::map<uint32_t, Bytes>> in_flight_;
    uint64_t next_upload_id_{1};
    uint32_t flake_count_{0};
    uint32_t throttle_after_{0};
    uint32_t calls_{0};
    std::unordered_map<std::string, uint32_t> flake_seen_;
};

}  // namespace cd::providers
