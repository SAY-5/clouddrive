# clouddrive (Python orchestrator)

Wraps the C++ `cdsync` engine with a typed config layer and provider
adapters for AWS S3, Azure Blob, and GCP Cloud Storage. The C++
engine is the throughput hot path; Python handles config, scheduling,
and the cross-cloud credential plumbing.
