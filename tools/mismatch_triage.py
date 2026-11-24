#!/usr/bin/env python3
"""Triage of the computed-versus-measured mismatches that `gen_movelists.py` writes to `docs/movelists/mismatches.json`.

A real disagreement is a row with status OK, a character other than Abyss (18, 19, 1a), and at least one column where
both sides hold a number and the numbers differ. Each real row falls in one bucket (`bucket_of`) and carries tags
(`tags_of`). The causes found so far are kept in `docs/movelists/mismatch_causes.json`, keyed by `row_key`.

  python tools/mismatch_triage.py ledger                          writes docs/movelists/mismatch_triage.md
  python tools/mismatch_triage.py rows BUCKET [--tag TAG]         prints one line per real row of BUCKET
  python tools/mismatch_triage.py gate --base BASE.json [--allow KEY,KEY]
                                                                  compares BASE with the current report; exit 1 on a problem

The gate reports a real row that was not real in BASE, a column that differs by a number now and did not before, a
number that moved further from the measurement, and a column that differed by a number and holds a blank on one side
now. A row that left the report or a number that came closer is no problem.
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path
from typing import Dict, Iterable, List, Optional, Sequence, Set

ROOT = Path(__file__).resolve().parent.parent
REPORT = ROOT / "docs" / "movelists" / "mismatches.json"
CAUSES = ROOT / "docs" / "movelists" / "mismatch_causes.json"
LEDGER = ROOT / "docs" / "movelists" / "mismatch_triage.md"

ABYSS = frozenset({"18", "19", "1a"})  # out of scope: never a real row
COLUMNS = ("st", "act", "rec", "hit", "blk")
BUCKETS = (
    "chain", "busy", "adv-proj", "adv-normal", "adv-special", "proj-spawn", "proj-hyper", "proj-special",
    "open-hyper", "open-special", "startup", "recovery", "mixed",
)
TAGS = ("st-1", "air", "timers")
CAUSE_KINDS = ("situational", "residual")


def _is_number(v: object) -> bool:
    return isinstance(v, (int, float)) and not isinstance(v, bool)


def number_columns(entry: dict) -> Set[str]:
    """The columns whose delta is a number other than 0: both sides hold a number and the numbers differ."""
    return {k for k, v in (entry.get("deltas") or {}).items() if _is_number(v) and v != 0}


def row_key(entry: dict) -> str:
    """`"<char>:<move_id>"`, for example `"0c:sp_webball:LP"`; the move id may hold a colon."""
    return f"{entry['char']}:{entry['move_id']}"


def real_rows(entries: Iterable[dict]) -> List[dict]:
    return [e for e in entries if e.get("status") == "OK" and e.get("char") not in ABYSS and number_columns(e)]


def _normal_kind(entry: dict) -> bool:
    return entry.get("kind") in ("NORM", "CMD")


def bucket_of(entry: dict) -> str:
    """The first bucket whose test holds, in the order of `BUCKETS`. A projectile row is one whose computed act is "-"."""
    note = entry.get("note") or ""
    kind = entry.get("kind")
    computed = entry.get("computed") or {}
    deltas = entry.get("deltas") or {}
    cols = number_columns(entry)
    proj = computed.get("act") == "-"
    if "chain" in note and _normal_kind(entry):
        return "chain"
    if "non_attack" in note:
        return "busy"
    if cols <= {"hit", "blk"}:
        return "adv-proj" if proj else "adv-normal" if _normal_kind(entry) else "adv-special"
    if proj:
        st, rec = deltas.get("st"), deltas.get("rec")
        if _is_number(st) and _is_number(rec) and st == -rec:
            return "proj-spawn"
        return "proj-hyper" if kind == "HYPER" else "proj-special"
    if computed.get("rec") == "-":
        return "open-hyper" if kind == "HYPER" else "open-special"
    if "st" in cols and cols <= {"st", "hit", "blk"}:
        return "startup"
    if "rec" in cols and not cols & {"st", "act"}:
        return "recovery"
    return "mixed"


def tags_of(entry: dict) -> Set[str]:
    """`st-1` when the startup delta is -1, `air` for a move that starts in the air, `timers` when the move has code timers."""
    tags = set()
    st = (entry.get("deltas") or {}).get("st")
    if _is_number(st) and st == -1:
        tags.add("st-1")
    if entry.get("air"):
        tags.add("air")
    if entry.get("code_timers"):
        tags.add("timers")
    return tags


def gate(base: Sequence[dict], new: Sequence[dict], allow: Iterable[str] = frozenset()) -> List[str]:
    """One line per problem of `new` against `base`, empty when clean. Only real rows count on either side."""
    allow = set(allow)
    before = {row_key(e): e for e in real_rows(base)}
    out: List[str] = []
    for e in real_rows(new):
        key = row_key(e)
        if key in allow:
            continue
        old = before.get(key)
        if old is None:
            out.append(f"{key}: entered the report ({_fmt_deltas(e)})")
            continue
        old_cols = number_columns(old)
        for col in _ordered(number_columns(e)):
            d = e["deltas"][col]
            if col not in old_cols:
                out.append(f"{key}: {col} differs now ({d:+g})")
            elif abs(d) > abs(old["deltas"][col]):
                out.append(f"{key}: {col} moved further from the measurement ({old['deltas'][col]:+g} to {d:+g})")
    # a column that differed by a number and now has a blank on one side: no column is blanked to make a row agree
    after = {row_key(e): e for e in new}
    for key, old in before.items():
        deltas = (after.get(key) or {}).get("deltas") or {}
        if key in allow:
            continue
        for col in _ordered(number_columns(old)):
            if col in deltas and deltas[col] is None:
                out.append(f"{key}: {col} lost its number ({old['deltas'][col]:+g} to a blank)")
    return out


def _ordered(cols: Set[str]) -> List[str]:
    """`cols` in page order, any column the page does not know last."""
    return [c for c in COLUMNS if c in cols] + sorted(cols - set(COLUMNS))


def _fmt_deltas(entry: dict) -> str:
    d = entry.get("deltas") or {}
    return ", ".join(f"{k} {d[k]:+g}" for k in _ordered(number_columns(entry)))


def _fmt_values(values: Optional[Dict[str, str]]) -> str:
    return "/".join((values or {}).get(k, "-") for k in COLUMNS)


def _cell(text: str) -> str:
    return text.replace("|", "\\|")


def check_causes(causes: Dict[str, dict]) -> None:
    """Refuses a cause without a `source` (`file:line`) or with a `kind` other than `situational` or `residual`."""
    for key, c in causes.items():
        if not isinstance(c, dict) or not c.get("source"):
            raise ValueError(f"mismatch cause {key!r} has no source")
        if "kind" in c and c["kind"] not in CAUSE_KINDS:
            raise ValueError(f"mismatch cause {key!r} has kind {c['kind']!r}, not one of {', '.join(CAUSE_KINDS)}")


def ledger(entries: Sequence[dict], causes: Dict[str, dict]) -> str:
    """The Markdown ledger: a count per bucket (rows, explained by a cause, open), the tag counts, then each bucket's rows."""
    check_causes(causes)
    rows = real_rows(entries)
    by_bucket: Dict[str, List[dict]] = {b: [] for b in BUCKETS}
    for e in rows:
        by_bucket[bucket_of(e)].append(e)
    explained = sum(1 for e in rows if row_key(e) in causes)
    out = [
        "# Mismatch triage",
        "",
        f"{len(rows)} real disagreement(s) in `mismatches.json`: status OK, Abyss left out, and a column where both sides hold "
        "a different number. Written by `python tools/mismatch_triage.py ledger`; the causes come from `mismatch_causes.json`.",
        "",
        "| Bucket | Rows | Explained | Open |",
        "|--------|-----:|----------:|-----:|",
    ]
    for b in BUCKETS:
        if by_bucket[b]:
            n = len(by_bucket[b])
            x = sum(1 for e in by_bucket[b] if row_key(e) in causes)
            out.append(f"| {b} | {n} | {x} | {n - x} |")
    out.append(f"| total | {len(rows)} | {explained} | {len(rows) - explained} |")
    out += ["", "| Tag | Rows |", "|-----|-----:|"]
    for t in TAGS:
        out.append(f"| {t} | {sum(1 for e in rows if t in tags_of(e))} |")
    for b in BUCKETS:
        if not by_bucket[b]:
            continue
        out += ["", f"## {b} ({len(by_bucket[b])})", "", "| Row | Move | Deltas | Tags | Cause |", "|-----|------|--------|------|-------|"]
        for e in by_bucket[b]:
            key = row_key(e)
            move = f"{e.get('name', '')}: {e.get('move', '')}" if e.get("name") or e.get("move") else ""
            c = causes.get(key)
            cause = f"{c.get('cause', '')} ({c['kind'] + ', ' if c.get('kind') else ''}`{c['source']}`)" if c else ""
            out.append(f"| `{key}` | {_cell(move)} | {_fmt_deltas(e)} | {', '.join(t for t in TAGS if t in tags_of(e))} | {_cell(cause)} |")
    stale = sorted(k for k in causes if k not in {row_key(e) for e in rows})
    if stale:
        out += ["", "## Causes without a real row", ""] + [f"- `{k}`" for k in stale]
    return "\n".join(out) + "\n"


def _load(path: Path):
    return json.loads(path.read_text(encoding="utf-8"))


def main(argv: Optional[Sequence[str]] = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("ledger", help=f"write {LEDGER.relative_to(ROOT).as_posix()}")
    p = sub.add_parser("rows", help="print the real rows of one bucket: key, computed, measured, note")
    p.add_argument("bucket", choices=BUCKETS)
    p.add_argument("--tag", choices=TAGS)
    g = sub.add_parser("gate", help="compare a base report with the current one")
    g.add_argument("--base", required=True, type=Path)
    g.add_argument("--new", type=Path, default=REPORT, help="the report to check (default: the current mismatches.json)")
    g.add_argument("--allow", default="", help="comma-separated row keys whose changes are expected")
    a = ap.parse_args(argv)

    if a.cmd == "ledger":
        entries = _load(REPORT)
        causes = _load(CAUSES) if CAUSES.exists() else {}
        text = ledger(entries, causes)
        with open(LEDGER, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
        rows = real_rows(entries)
        print(f"{len(rows)} real row(s), {sum(1 for e in rows if row_key(e) in causes)} explained: {LEDGER.relative_to(ROOT).as_posix()}")
        return 0
    if a.cmd == "rows":
        for e in real_rows(_load(REPORT)):
            if bucket_of(e) == a.bucket and (a.tag is None or a.tag in tags_of(e)):
                print("\t".join([row_key(e), _fmt_values(e.get("computed")), _fmt_values(e.get("measured")), e.get("note") or ""]))
        return 0
    allow = {k.strip() for k in a.allow.split(",") if k.strip()}
    problems = gate(_load(a.base), _load(a.new), allow)
    for line in problems:
        print(line)
    print(f"gate: {len(problems)} problem(s)", file=sys.stderr)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
