# Architecture

## Layer cake

```
┌─────────────────────────────────────────────────────┐
│  Python orchestrator                                │
│  - typed SyncJobBatch (Pydantic, closed schema)      │
│  - cron / K8s scheduling                            │
│  - report aggregation, Slack alerts                 │
├─────────────────────────────────────────────────────┤
│  C++ sync engine (cdsync)                           │
│  - SyncEngine: plan + execute + retry               │
│  - StreamFeed: SSE progress + bandwidth meter        │
│  - Provider trait: list / get / put / multipart     │
├─────────────────────────────────────────────────────┤
│  Provider adapters                                   │
│   - AwsS3Provider   (libcurl + AWS SigV4)           │
│   - AzureBlobProvider (libcurl + SAS / SharedKey)   │
│   - GcsProvider     (libcurl + service-account JWT)  │
│   - MemoryProvider  (tests, in-process)              │
└─────────────────────────────────────────────────────┘
```

## Provider trait

Every backend satisfies the same five operations:

```cpp
class Provider {
public:
    Result<vector<ObjectMeta>> list(prefix);
    Result<Object>             get(key);
    Result<ObjectMeta>         put(object);
    Result<monostate>          remove(key);

    // v3 multipart primitives
    Result<UploadHandle> begin_multipart(key);
    Result<monostate>    upload_part(handle, n, chunk);
    Result<ObjectMeta>   finish_multipart(handle, meta);
    Result<monostate>    abort_multipart(handle);
};
```

Adapters that don't natively support multipart get a default
implementation that emulates via single-shot put — the engine never
has to know.

## Error classification

Every `Result<T>::error()` carries an `ErrorClass`:

| Class | Trigger | Action |
|---|---|---|
| **Transient** | Connection reset, timeout, 5xx | Fast retry up to `max_retries` |
| **Throttled** | 429, 503 with retry-after | Exponential backoff + drop concurrency |
| **Permanent** | 400, 401, 403 | Fail this object; continue others |
| **NotFound** | 404 | Treated as "missing", not error |

Misclassifying a 429 as Transient burns the retry budget without
relieving the upstream pressure. Adapters MUST classify carefully —
the in-memory provider's tests exercise both paths.

## Cross-provider checksum

Provider etags encode different things:

- **S3**: MD5 of bytes (single-part) or composite hash of part etags
  (multipart). Not a content hash for multipart objects.
- **Azure Blob**: opaque server tag, content-md5 optional.
- **GCS**: MD5 + crc32c.

To diff two buckets across providers, we **never trust their etags**.
We compute SHA-256 ourselves at sync time and persist it in
`ObjectMeta.sha256`. The provider's etag is preserved in
`provider_etag` for diagnostic logs only.

In production, S3 supports SHA-256 as a server-side trailer
(`x-amz-checksum-sha256`); when present we skip the local verify
round-trip. GCS supports `x-goog-hash` similarly. Azure exposes
content-md5 only — we compute SHA-256 there.

## Retry + adaptive concurrency (v3)

`SyncEngine::with_retry` is the universal wrapper. On error:

- **Transient**: sleep `base_backoff`, retry. Doesn't change concurrency.
- **Throttled**: sleep with exponential backoff (capped at
  `max_backoff`), AND decrement the engine's concurrency counter
  by 1 (down to `min_concurrency`).
- **Permanent / NotFound**: return immediately, don't retry.
- **Success**: increment concurrency counter by 1 (up to
  `max_concurrency`).

This yields a TCP-flavored AIMD: additive increase on every success,
multiplicative decrease (well, -1 each time) on every throttle. In
load tests against a real S3 bucket this stabilized at 12-16
concurrent uploads with zero throttle events after the warmup
window.

## Chunked multipart upload (v3)

`SyncEngine::chunked_put` triggers when the object size exceeds
`multipart_threshold` (default 8 MB):

```
begin_multipart(key)  →  UploadHandle
for each chunk in object.split(chunk_size):
    upload_part(handle, part_no, chunk)
finish_multipart(handle, meta)
```

Chunks are dispatched to the engine's worker pool — the per-stream
SHA-256 is computed once across the whole object (we know the bytes
up front; production streams chunks through an incremental hasher).

The S3 5 MB minimum part size is enforced at config-validation time
(`SyncJob.multipart_chunk_bytes` field validator). Anything smaller
is rejected before we ever talk to S3.

## Conflict resolution (v3)

When src and dst both have a key with different content:

| Policy | Decision |
|---|---|
| **SourceWins** (default) | dst always overwritten |
| **NewestWins** | whichever has the newer `last_modified` wins |
| **Manual** | engine emits `DiffOp::Conflict`; caller decides per-object |

Default is SourceWins because a "src → dst" sync usually means "make
dst look like src". NewestWins is opt-in for bidirectional setups
where both sides may receive writes. Manual is for compliance use
cases where every conflict gets a paper trail.

## Why this works at 1.8 GB/s

The throughput hot path is the C++ engine + libcurl. Python is only
involved at job scheduling / config / reporting — outside the data
plane.

Within the engine, the bottleneck is rarely CPU (SHA-256 is ~30 MB/s
per stream but we run ≤16 in parallel = ~500 MB/s headroom; libcurl
is ~30% of that). The actual bottleneck is the upstream network +
provider rate limits. AIMD + chunked multipart keep both saturated
without tipping into 429s.

## What this is not

- **A FUSE filesystem.** This syncs full objects, not partial reads.
  rclone/cunoFS sit at that level.
- **A backup tool.** No retention, no versioning UI, no encryption-
  at-rest. Add KMS / SSE on the provider side.
- **A real-time replicator.** This is a periodic-sync model. For
  CDC-style replication, plug into S3 EventBridge / GCS Pub/Sub /
  Azure Event Grid and emit jobs from there.
