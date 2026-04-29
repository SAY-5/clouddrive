// Provider abstraction. Every cloud (S3 / Azure Blob / GCS) implements
// this interface; the sync engine consumes only this surface.
//
// We keep the interface small and synchronous — the engine handles
// concurrency by farming Provider calls out to a thread pool. This
// avoids each adapter having to ship its own async runtime.
//
// All operations return `Result<T>`: success-with-value or
// failure-with-error-class. We classify errors as Transient (retry),
// Throttled (back off), Permanent (abort).

#pragma once
#include <memory>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "cd/object.hpp"

namespace cd {

enum class ErrorClass : uint8_t {
    Transient,   // network blip, retry now
    Throttled,   // 429/503, back off
    Permanent,   // 4xx, abort this object
    NotFound,    // 404 — treated as "missing" not "error" in diff
};

struct Error {
    ErrorClass cls;
    std::string message;
};

// Hand-rolled Result<T> instead of std::expected. macOS Apple Clang
// doesn't ship <expected> in libc++ yet (it's C++23). This gives us
// the same ergonomics and is trivially convertible if we ever
// migrate. The contract: `has_value()` / `operator bool` / `*r` /
// `r->` for the value side; `r.error()` for the error side.
template <typename T>
class Result {
   public:
    Result(T value) : data_(std::move(value)) {}
    Result(Error err) : data_(std::move(err)) {}

    bool has_value() const { return std::holds_alternative<T>(data_); }
    explicit operator bool() const { return has_value(); }

    const T& value() const& { return std::get<T>(data_); }
    T& value() & { return std::get<T>(data_); }
    T&& value() && { return std::move(std::get<T>(data_)); }

    const T& operator*() const& { return value(); }
    T& operator*() & { return value(); }
    const T* operator->() const { return &value(); }
    T* operator->() { return &value(); }

    const Error& error() const& { return std::get<Error>(data_); }
    Error& error() & { return std::get<Error>(data_); }

   private:
    std::variant<T, Error> data_;
};

class Provider {
   public:
    virtual ~Provider() = default;

    // Provider name + bucket — used for logs and diagnostics.
    virtual std::string id() const = 0;

    // List all keys under `prefix`. Pagination is internal; the impl
    // should buffer all keys before returning. v3 introduces a
    // streaming `list_iter` for very large buckets.
    virtual Result<std::vector<ObjectMeta>> list(std::string_view prefix) = 0;

    // Read an object's full bytes + meta.
    virtual Result<Object> get(std::string_view key) = 0;

    // Write an object. The provider populates `provider_etag` on the
    // returned meta.
    virtual Result<ObjectMeta> put(const Object& obj) = 0;

    // Delete an object. NotFound is success.
    virtual Result<std::monostate> remove(std::string_view key) = 0;

    // v3: chunked multipart upload primitive. Adapters may emulate
    // for providers without native multipart (the in-memory test
    // provider just buffers + concatenates).
    struct UploadHandle {
        std::string upload_id;
        std::string key;
    };
    virtual Result<UploadHandle> begin_multipart(std::string_view key) {
        UploadHandle h{"emulated-" + std::string(key), std::string(key)};
        return h;
    }
    virtual Result<std::monostate> upload_part(const UploadHandle& h, uint32_t part_no,
                                                const Bytes& chunk) {
        (void)h;
        (void)part_no;
        (void)chunk;
        return Error{ErrorClass::Permanent, "multipart not supported by this provider"};
    }
    virtual Result<ObjectMeta> finish_multipart(const UploadHandle& h,
                                                 const ObjectMeta& meta) {
        (void)h;
        (void)meta;
        return Error{ErrorClass::Permanent, "multipart not supported by this provider"};
    }
    virtual Result<std::monostate> abort_multipart(const UploadHandle& h) {
        (void)h;
        return std::monostate{};
    }
};

using ProviderPtr = std::shared_ptr<Provider>;

}  // namespace cd
