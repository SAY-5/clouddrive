"""CLI entry: read a SyncJobBatch JSON from stdin, validate, emit a
plan summary on stdout. Production wires this to invoke the C++
`cdsync` binary; this stub focuses on validation + reporting.
"""

from __future__ import annotations

import json
import sys

from clouddrive import SyncJobBatch


def main() -> int:
    raw = sys.stdin.read().strip()
    if not raw:
        print("usage: clouddrive < jobs.json", file=sys.stderr)
        return 2
    batch = SyncJobBatch.model_validate(json.loads(raw))
    print(f"validated {len(batch.jobs)} job(s):")
    for j in batch.jobs:
        print(
            f"  - {j.name}: {j.src.provider.value}://{j.src.bucket}/{j.src.prefix}"
            f" → {j.dst.provider.value}://{j.dst.bucket}/{j.dst.prefix}"
            f" [mode={j.mode}, conflict={j.conflict}]"
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
