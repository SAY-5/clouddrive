"""Report parser tests against canned cdsync output."""

from __future__ import annotations

from clouddrive import parse_report

SAMPLE = """\
event: progress
data: {"key":"a","op":"copy","ok":true,"bytes":1000,"attempts":1}

event: progress
data: {"key":"b","op":"copy","ok":true,"bytes":2000,"attempts":2}

event: progress
data: {"key":"c","op":"skip","ok":true,"bytes":0,"attempts":0}

summary: 2 copies, 0 deletes, 1 skipped, 0 failed; 3000 bytes
"""


def test_parser_extracts_frames_and_summary() -> None:
    r = parse_report(SAMPLE)
    assert len(r.frames) == 3
    assert r.copies == 2
    assert r.skipped == 1
    assert r.total_bytes == 3000


def test_frame_attributes_round_trip() -> None:
    r = parse_report(SAMPLE)
    assert r.frames[0].key == "a"
    assert r.frames[1].attempts == 2
    assert r.frames[2].op == "skip"


def test_no_summary_falls_back_to_frame_aggregation() -> None:
    text = SAMPLE.split("summary:")[0]
    r = parse_report(text)
    assert r.copies == 2  # derived from frames
    assert r.skipped == 1
