#!/usr/bin/env python3
"""Triage of the computed-versus-measured mismatches that `gen_movelists.py` writes to `docs/movelists/mismatches/`.

A real disagreement is a row with status OK, a character other than Abyss (18, 19, 1a), and at least one column where
both sides hold a number and the numbers differ. Each real row falls in one bucket (`bucket_of`) and carries tags
(`tags_of`). The causes found so far are kept in `docs/movelists/mismatch_causes/`, keyed by `row_key`.

The report, the causes and the ledger are folders with one file per character, `char_XX.json` (`char_XX.md` for the
ledger, with an `INDEX.md`). A report or causes folder reads as its files joined in id order.

  python tools/mismatch_triage.py ledger                          writes docs/movelists/mismatch_triage/
  python tools/mismatch_triage.py rows BUCKET [--tag TAG]         prints one line per real row of BUCKET
  python tools/mismatch_triage.py gate --base BASE [--allow KEY,KEY]
                                                                  compares BASE with the current report; exit 1 on a problem
                                                                  (BASE and --new: a report folder or one JSON file)

The gate reports a real row that was not real in BASE, a column that differs by a number now and did not before, a
number that moved further from the measurement, and a column that differed by a number and holds a blank on one side
now. A row that left the report or a number that came closer is no problem.
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path
from typing import Dict, Iterable, List, Optional, Sequence, Set

ROOT = Path(__file__).resolve().parent.parent
REPORT = ROOT / "docs" / "movelists" / "mismatches"
CAUSES = ROOT / "docs" / "movelists" / "mismatch_causes"
LEDGER = ROOT / "docs" / "movelists" / "mismatch_triage"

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


def _by_bucket(rows: Sequence[dict]) -> Dict[str, List[dict]]:
    by_bucket: Dict[str, List[dict]] = {b: [] for b in BUCKETS}
    for e in rows:
        by_bucket[bucket_of(e)].append(e)
    return by_bucket


def _bucket_sections(rows: Sequence[dict], causes: Dict[str, dict]) -> List[str]:
    """The lines of each bucket's section of `rows`: its heading with the count and one table line per row."""
    out: List[str] = []
    for b, group in _by_bucket(rows).items():
        if not group:
            continue
        out += ["", f"## {b} ({len(group)})", "", "| Row | Move | Deltas | Tags | Cause |", "|-----|------|--------|------|-------|"]
        for e in group:
            key = row_key(e)
            move = f"{e.get('name', '')}: {e.get('move', '')}" if e.get("name") or e.get("move") else ""
            c = causes.get(key)
            cause = f"{c.get('cause', '')} ({c['kind'] + ', ' if c.get('kind') else ''}`{c['source']}`)" if c else ""
            out.append(f"| `{key}` | {_cell(move)} | {_fmt_deltas(e)} | {', '.join(t for t in TAGS if t in tags_of(e))} | {_cell(cause)} |")
    return out


def ledger(entries: Sequence[dict], causes: Dict[str, dict]) -> Dict[str, str]:
    """The Markdown ledger as {file name: text}: `INDEX.md` holds a count per bucket (rows, explained by a cause, open), the
    tag counts and one line per character; `char_XX.md` holds that character's rows, by bucket."""
    check_causes(causes)
    rows = real_rows(entries)
    by_bucket = _by_bucket(rows)
    explained = sum(1 for e in rows if row_key(e) in causes)
    out = [
        "# Mismatch triage",
        "",
        f"{len(rows)} real disagreement(s) in `mismatches/`: status OK, Abyss left out, and a column where both sides hold "
        "a different number. Written by `python tools/mismatch_triage.py ledger`; the causes come from `mismatch_causes/`.",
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
    by_char: Dict[str, List[dict]] = {}
    for e in rows:
        by_char.setdefault(f"{e['char']}", []).append(e)
    out += ["", "## Characters", "", "| Character | Rows | Explained | Open |", "|-----------|-----:|----------:|-----:|"]
    files: Dict[str, str] = {}
    for char in sorted(by_char):
        group = by_char[char]
        name = f"{group[0].get('name', '')}"
        x = sum(1 for e in group if row_key(e) in causes)
        out.append(f"| [{_cell(name)} ({char})](char_{char}.md) | {len(group)} | {x} | {len(group) - x} |")
        files[f"char_{char}.md"] = "\n".join([f"# Mismatch triage: {name} ({char})"] + _bucket_sections(group, causes)) + "\n"
    stale = sorted(k for k in causes if k not in {row_key(e) for e in rows})
    if stale:
        out += ["", "## Causes without a real row", ""] + [f"- `{k}`" for k in stale]
    return {"INDEX.md": "\n".join(out) + "\n", **files}


def _load(path: Path):
    return json.loads(path.read_text(encoding="utf-8"))


def char_files(folder: Path, ext: str) -> List[Path]:
    """The per-character files `char_XX<ext>` of `folder`, in id order; none when the folder is missing."""
    if not folder.is_dir():
        return []
    return sorted(p for p in folder.iterdir() if re.fullmatch(r"char_[0-9a-f]{2}" + re.escape(ext), p.name))


def load_report(path: Path) -> List[dict]:
    """A report: a folder of per-character files, their lists joined in id order, or one JSON file."""
    if path.is_dir():
        entries: List[dict] = []
        for p in char_files(path, ".json"):
            entries += _load(p)
        return entries
    return _load(path)


def load_causes(path: Path) -> Dict[str, dict]:
    """The causes: a folder of per-character files, their entries joined in id order, or one JSON file; none when missing."""
    if path.is_dir():
        causes: Dict[str, dict] = {}
        for p in char_files(path, ".json"):
            causes.update(_load(p))
        return causes
    return _load(path) if path.exists() else {}


def write_ledger(folder: Path, files: Dict[str, str]) -> None:
    """Writes the ledger's files into `folder` and removes a character file the ledger no longer has."""
    folder.mkdir(parents=True, exist_ok=True)
    for p in char_files(folder, ".md"):
        if p.name not in files:
            p.unlink()
    for name, text in files.items():
        with open(folder / name, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)


def main(argv: Optional[Sequence[str]] = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("ledger", help=f"write {LEDGER.relative_to(ROOT).as_posix()}")
    p = sub.add_parser("rows", help="print the real rows of one bucket: key, computed, measured, note")
    p.add_argument("bucket", choices=BUCKETS)
    p.add_argument("--tag", choices=TAGS)
    g = sub.add_parser("gate", help="compare a base report with the current one")
    g.add_argument("--base", required=True, type=Path)
    g.add_argument("--new", type=Path, default=REPORT, help="the report to check (default: the current mismatches/)")
    g.add_argument("--allow", default="", help="comma-separated row keys whose changes are expected")
    a = ap.parse_args(argv)

    if a.cmd == "ledger":
        entries = load_report(REPORT)
        causes = load_causes(CAUSES)
        write_ledger(LEDGER, ledger(entries, causes))
        rows = real_rows(entries)
        print(f"{len(rows)} real row(s), {sum(1 for e in rows if row_key(e) in causes)} explained: {LEDGER.relative_to(ROOT).as_posix()}")
        return 0
    if a.cmd == "rows":
        for e in real_rows(load_report(REPORT)):
            if bucket_of(e) == a.bucket and (a.tag is None or a.tag in tags_of(e)):
                print("\t".join([row_key(e), _fmt_values(e.get("computed")), _fmt_values(e.get("measured")), e.get("note") or ""]))
        return 0
    allow = {k.strip() for k in a.allow.split(",") if k.strip()}
    problems = gate(load_report(a.base), load_report(a.new), allow)
    for line in problems:
        print(line)
    print(f"gate: {len(problems)} problem(s)", file=sys.stderr)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
