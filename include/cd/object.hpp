// Cloud-agnostic object metadata. Every provider (S3, Azure Blob, GCS)
// is normalized to this shape so the sync engine doesn't have to know
// which backend it's talking to.
//
// Etag handling deserves a note: each provider computes etags
// differently. S3 uses MD5 of contents (or composite hash for
// multipart uploads). Azure uses an opaque server tag. GCS uses MD5
// + crc32c. To compare across providers we never trust their etags
// — we compute our own SHA-256 of contents at sync time. The provider
// etag is preserved for diagnostic logs only.

#pragma once
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace cd {

using Bytes = std::vector<unsigned char>;
using Sha256 = std::string;  // 64-hex-char string
using TimePoint = std::chrono::system_clock::time_point;

struct ObjectMeta {
    std::string key;
    uint64_t size{0};
    Sha256 sha256;       // canonical content hash (we compute this)
    std::string provider_etag;  // diagnostic only
    TimePoint last_modified;
    std::string content_type;
};

struct Object {
    ObjectMeta meta;
    Bytes data;
};

// Result of comparing src + dst on a given key.
enum class DiffOp : uint8_t {
    Identical,    // hashes match — skip
    CopyToDst,    // present in src, missing or changed at dst → copy
    CopyToSrc,    // (bidirectional sync only)
    DeleteDst,    // present in dst, missing in src → delete (mirror mode)
    Conflict,     // both sides changed since last sync (only with bookmark)
};

}  // namespace cd
