// v2: SSE streaming layer for live sync progress.
//
// Wraps SyncEngine's progress hook and renders each SyncRecord as
// an SSE frame. The HTTP handler iterates and forwards.

#pragma once
#include <atomic>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <string>
#include <vector>

#include "cd/sync.hpp"

namespace cd {

class StreamFeed {
   public:
    void on(const SyncRecord& rec) {
        char buf[1024];
        const char* op = "?";
        switch (rec.op) {
            case DiffOp::Identical: op = "skip"; break;
            case DiffOp::CopyToDst: op = "copy"; break;
            case DiffOp::CopyToSrc: op = "copy_back"; break;
            case DiffOp::DeleteDst: op = "delete"; break;
            case DiffOp::Conflict: op = "conflict"; break;
        }
        std::snprintf(
            buf, sizeof(buf),
            "event: progress\ndata: {\"key\":\"%s\",\"op\":\"%s\",\"ok\":%s,"
            "\"bytes\":%llu,\"attempts\":%u}\n\n",
            rec.key.c_str(), op, rec.succeeded ? "true" : "false",
            (unsigned long long)rec.bytes_transferred, rec.attempts);
        std::lock_guard g(mu_);
        frames_.emplace_back(buf);
        bytes_seen_ += rec.bytes_transferred;
    }

    std::vector<std::string> drain() {
        std::lock_guard g(mu_);
        auto out = std::move(frames_);
        frames_.clear();
        return out;
    }

    uint64_t bytes_seen() const {
        std::lock_guard g(mu_);
        return bytes_seen_;
    }

    // Bandwidth estimator over a rolling window — useful for the v2
    // dashboard. Production uses a proper exponential-decay window;
    // we keep it simple.
    double bandwidth_bps() const {
        std::lock_guard g(mu_);
        if (start_ == TimePoint{}) return 0;
        auto now = std::chrono::system_clock::now();
        auto ms_count =
            std::chrono::duration_cast<std::chrono::milliseconds>(now - start_).count();
        double secs = static_cast<double>(ms_count) / 1000.0;
        return secs > 0 ? double(bytes_seen_) / secs : 0;
    }

    void mark_start() {
        std::lock_guard g(mu_);
        start_ = std::chrono::system_clock::now();
    }

   private:
    mutable std::mutex mu_;
    std::vector<std::string> frames_;
    uint64_t bytes_seen_{0};
    TimePoint start_;
};

}  // namespace cd
