// Smoke binary. Constructs two in-memory providers, populates the
// source, runs a full sync, and prints the SSE feed + summary report.

#include <cstdio>
#include <string>

#include "cd/providers/memory.hpp"
#include "cd/stream.hpp"
#include "cd/sync.hpp"

int main() {
    using namespace cd;
    auto src = std::make_shared<providers::MemoryProvider>("src");
    auto dst = std::make_shared<providers::MemoryProvider>("dst");

    // Seed the source with a few objects of varying sizes.
    for (int i = 0; i < 5; ++i) {
        Object o;
        o.meta.key = "objects/file-" + std::to_string(i);
        o.meta.last_modified = std::chrono::system_clock::now();
        o.meta.content_type = "application/octet-stream";
        o.data.assign(size_t(1024) * (size_t(1) + size_t(i)), uint8_t('a' + i));
        (void)src->put(o);
    }

    SyncConfig cfg;
    cfg.multipart_threshold = 2048;  // force chunked path for larger objects
    cfg.multipart_chunk_size = 1024;

    SyncEngine engine(src, dst, cfg);
    StreamFeed feed;
    feed.mark_start();
    engine.on_progress([&](const SyncRecord& r) { feed.on(r); });

    auto report = engine.run("");
    if (!report) {
        std::fprintf(stderr, "sync failed: %s\n", report.error().message.c_str());
        return 1;
    }

    for (const auto& f : feed.drain()) std::fputs(f.c_str(), stdout);
    std::printf("\nsummary: %u copies, %u deletes, %u skipped, %u failed; %llu bytes\n",
                report->copies, report->deletes, report->skipped, report->failed,
                (unsigned long long)report->total_bytes);
    return 0;
}
