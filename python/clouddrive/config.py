"""Typed sync job configuration.

The shape mirrors what the C++ engine consumes (after JSON
serialization). We close the schema on every model so the LLM-driven
config-builder pattern (used by some downstream tools) doesn't get
plausible-but-wrong fields.
"""

from __future__ import annotations

from enum import StrEnum

from pydantic import BaseModel, Field, field_validator


class Provider(StrEnum):
    AWS_S3 = "aws_s3"
    AZURE_BLOB = "azure_blob"
    GCP_GCS = "gcp_gcs"
    LOCAL = "local"  # filesystem (for tests + on-prem)


class Endpoint(BaseModel):
    """A bucket on a provider. Credentials are resolved from the
    environment at runtime — they're never serialized into the
    config."""

    model_config = {"extra": "forbid"}
    provider: Provider
    bucket: str
    prefix: str = ""

    @field_validator("bucket")
    @classmethod
    def _no_spaces(cls, v: str) -> str:
        if not v or " " in v:
            raise ValueError("bucket name must be non-empty + space-free")
        return v


class SyncJob(BaseModel):
    model_config = {"extra": "forbid"}
    name: str
    src: Endpoint
    dst: Endpoint
    mode: str = Field(default="mirror", pattern="^(mirror|additive)$")
    conflict: str = Field(default="source_wins", pattern="^(newest_wins|source_wins|manual)$")
    multipart_threshold_bytes: int = 8 * 1024 * 1024
    multipart_chunk_bytes: int = 8 * 1024 * 1024
    initial_concurrency: int = 4
    max_concurrency: int = 32
    max_retries: int = 5

    @field_validator("multipart_chunk_bytes")
    @classmethod
    def _chunk_above_floor(cls, v: int) -> int:
        # S3 requires a 5 MB minimum part size for multipart uploads
        # (except the last part). Reject anything below.
        if v < 5 * 1024 * 1024:
            raise ValueError("multipart chunk must be ≥ 5 MB to satisfy S3 minimum")
        return v


class SyncJobBatch(BaseModel):
    """A list of sync jobs run as a unit. Production schedules these
    via cron / Kubernetes CronJob; tests run them inline."""

    model_config = {"extra": "forbid"}
    jobs: list[SyncJob]
    parallelism: int = 1  # how many jobs to run concurrently
