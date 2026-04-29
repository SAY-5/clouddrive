"""Pydantic config validation tests."""

from __future__ import annotations

import pytest

from clouddrive import Endpoint, Provider, SyncJob, SyncJobBatch


def _job(**kw) -> SyncJob:
    base = {
        "name": "j",
        "src": Endpoint(provider=Provider.AWS_S3, bucket="src-bucket"),
        "dst": Endpoint(provider=Provider.AZURE_BLOB, bucket="dst-bucket"),
    }
    base.update(kw)
    return SyncJob(**base)


def test_minimal_job_validates() -> None:
    j = _job()
    assert j.mode == "mirror"
    assert j.conflict == "source_wins"


def test_unknown_field_rejected() -> None:
    with pytest.raises(ValueError):
        SyncJob(
            name="j",
            src=Endpoint(provider=Provider.LOCAL, bucket="a"),
            dst=Endpoint(provider=Provider.LOCAL, bucket="b"),
            extra_field="oops",  # type: ignore[call-arg]
        )


def test_chunk_below_5mb_rejected_for_s3_compat() -> None:
    with pytest.raises(ValueError):
        _job(multipart_chunk_bytes=1_000_000)


def test_invalid_mode_rejected() -> None:
    with pytest.raises(ValueError):
        _job(mode="rogue")


def test_bucket_with_space_rejected() -> None:
    with pytest.raises(ValueError):
        Endpoint(provider=Provider.AWS_S3, bucket="bad name")


def test_batch_holds_multiple_jobs() -> None:
    batch = SyncJobBatch(jobs=[_job(name="a"), _job(name="b")])
    assert len(batch.jobs) == 2
    assert batch.parallelism == 1
