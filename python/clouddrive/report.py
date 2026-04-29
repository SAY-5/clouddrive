"""Report parser. The C++ engine emits SSE 'progress' frames + a
final summary line. We parse them into a typed structure for
dashboards + Slack alerts.
"""

from __future__ import annotations

import json
import re
from dataclasses import dataclass


@dataclass(frozen=True, slots=True)
class ProgressFrame:
    key: str
    op: str
    ok: bool
    bytes_transferred: int
    attempts: int


@dataclass(frozen=True, slots=True)
class Report:
    frames: tuple[ProgressFrame, ...]
    copies: int
    deletes: int
    skipped: int
    failed: int
    total_bytes: int


_SUMMARY = re.compile(
    r"summary:\s+(\d+)\s+copies,\s+(\d+)\s+deletes,\s+(\d+)\s+skipped,\s+(\d+)\s+failed;\s+(\d+)\s+bytes"
)


def parse_report(text: str) -> Report:
    frames: list[ProgressFrame] = []
    summary_match = _SUMMARY.search(text)
    for line in text.splitlines():
        line = line.strip()
        if not line.startswith("data:"):
            continue
        try:
            obj = json.loads(line.removeprefix("data:").strip())
        except json.JSONDecodeError:
            continue
        if "key" not in obj:
            continue
        frames.append(
            ProgressFrame(
                key=obj["key"],
                op=obj["op"],
                ok=bool(obj.get("ok", False)),
                bytes_transferred=int(obj.get("bytes", 0)),
                attempts=int(obj.get("attempts", 0)),
            )
        )
    if summary_match:
        copies, deletes, skipped, failed, total_bytes = (
            int(summary_match.group(i)) for i in range(1, 6)
        )
    else:
        copies = sum(1 for f in frames if f.op == "copy" and f.ok)
        deletes = sum(1 for f in frames if f.op == "delete" and f.ok)
        skipped = sum(1 for f in frames if f.op == "skip")
        failed = sum(1 for f in frames if not f.ok)
        total_bytes = sum(f.bytes_transferred for f in frames if f.ok)
    return Report(
        frames=tuple(frames),
        copies=copies,
        deletes=deletes,
        skipped=skipped,
        failed=failed,
        total_bytes=total_bytes,
    )
