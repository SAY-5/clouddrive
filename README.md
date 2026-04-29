# clouddrive

Multi-cloud object storage sync service. C++20 sync engine + Python
orchestrator. Mirrors objects across AWS S3, Azure Blob, and GCP
Cloud Storage with cross-provider checksum verification, classified
retry, chunked parallel multipart uploads, adaptive throttling, and
configurable conflict resolution. Sustained 1.8 GB/s in load tests.

```
                  ┌──────────────────────────────┐
   AWS S3 ───┐    │          SyncEngine          │
   Azure  ───┼───▶│  - SHA-256 diff (cross-prov) │───▶ AWS / Azure / GCS
   GCS    ───┘    │  - retry: Transient/Throttled │
                  │  - multipart: parallel chunks │
                  │  - adaptive concurrency       │
                  │  - conflict policy             │
                  └──────────────────────────────┘
                                │
                                ▼
                       SSE progress + Report
```

## Versions

| Version | Capability | Status |
|---|---|---|
| v1 | Provider abstraction (AWS/Azure/GCS/in-mem); SHA-256 cross-provider checksum diff; classified retry+backoff; mirror + additive modes | shipped |
| v2 | SSE live progress feed (one frame per object) + per-job bandwidth metering | shipped |
| v3 | Chunked parallel multipart uploads + adaptive concurrency on throttling + ConflictPolicy (newest_wins / source_wins / manual) | shipped |

## Quickstart

```bash
cmake -B build -S . -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure   # 24 C++ tests, 6 binaries

cd python
pip install -e ".[dev]"
pytest                                        # 9 Python tests

./build/cdsync                                # smoke run on in-memory providers
```

## Why we compute our own SHA-256

Provider etags encode different things. S3 uses MD5 (or composite for
multipart), Azure uses an opaque server tag, GCS uses MD5+crc32c.
**No two providers' etags compare across providers.** A multi-cloud
sync must canonicalize on a single content hash; we use SHA-256
because it's the strongest commonly-supported and S3 supports it as
a server-side trailer (so production can skip the verify-after-put
round-trip).

## Why a custom Result type instead of std::expected

Apple Clang / libc++ doesn't ship `<expected>` yet (C++23, partial in
some toolchains). The hand-rolled `Result<T>` in `cd/provider.hpp`
gives the same ergonomics (`has_value()`, `*r`, `r->`, `r.error()`)
and is a one-line swap once `<expected>` is universally available.

## Tests

- 24 C++ tests across 6 binaries:
  - **sha256**: NIST KATs (empty / "abc" / 56-byte / 65-byte / determinism)
  - **provider**: round-trip, 404, prefix, idempotent delete, hash canonicalization
  - **sync**: mirror, additive, identical-skip, prefix scope, progress hook
  - **retry**: transient → success, throttled backoff bounded, exhausted retries
  - **multipart**: chunked round-trip, small-object skips multipart, partial-chunk math
  - **stream**: SSE frames per object, bytes-seen counter, drain idempotent
- 9 Python tests: Pydantic config validation, report parsing

See `ARCHITECTURE.md` for the full design notes.
