#!/usr/bin/env python3
"""Run the in-game frame-data measurement and merge the results into the movelists.

    python tools/measure_movelists.py --chars 00,05    # measure some characters
    python tools/measure_movelists.py --all            # measure all 59 (several batches)
    python tools/measure_movelists.py --all --no-gen   # measure only, do not regenerate the movelists
    python tools/measure_movelists.py --moves 14:sp_seiten:HP,00:norm_5lp   # measure single moves

The jobs come from tools/movelist_measure_jobs/char_XX.txt, one file per character (written by gen_movelists.py).
Characters are measured in batches by `mvc2dc.exe --measure-movelist=<jobs> --measure-out=<out>` run from ports/build-dist/
with no window and no focus. Results are merged by (character, move id) into tools/movelist_measured/char_XX.txt, one
file per character (only the files whose text changed are written), so characters that were not measured keep their
earlier results; gen_movelists.py then picks that folder up automatically.

With --moves a key is a key of docs/movelists/mismatches.json, `<char>:<move id>` (the move id may hold a colon). The
game gets each named character's CHAR line and only the JOB lines whose move id is asked; only those rows replace their
earlier results (the character's other rows stay), and only the named characters are regenerated afterwards. A key
that matches no JOB line stops the program before the game starts.
"""

from __future__ import annotations

import argparse
import os
import re
import subprocess
import sys
from pathlib import Path
from typing import Dict, Iterable, List, Optional, Sequence, Set, Tuple

TOOLS_DIR = Path(__file__).resolve().parent
REPO_ROOT = TOOLS_DIR.parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import gen_movelists as gm  # noqa: E402

DEFAULT_BATCH = 6
DEFAULT_TIMEOUT = 180
EXE_NAME = "mvc2dc.exe"

Key = Tuple[int, str]


# ---------------------------------------------------------------------------
# Job manifest
# ---------------------------------------------------------------------------


def parse_jobs(text: str) -> Dict[int, List[str]]:
    """{char_id: [CHAR line, JOB line, ...]} in file order. Raises ValueError on a bad header."""
    lines = text.splitlines()
    if not lines or lines[0].strip() != gm.JOB_MAGIC:
        raise ValueError(f"first line must be {gm.JOB_MAGIC!r}")
    blocks: Dict[int, List[str]] = {}
    cur: Optional[int] = None
    for line in lines[1:]:
        if not line.strip():
            continue
        f = line.split("\t")
        if f[0] == "CHAR":
            cur = int(f[1], 16)
            blocks[cur] = [line]
        elif f[0] == "JOB" and cur is not None:
            blocks[cur].append(line)
    return blocks


def batch_text(blocks: Dict[int, List[str]], chars: Sequence[int]) -> str:
    out = [gm.JOB_MAGIC]
    for cid in chars:
        out.extend(blocks[cid])
    return "\n".join(out) + "\n"


def parse_moves(spec: str) -> Dict[int, List[str]]:
    """{char_id: [move id, ...]} from `--moves` keys `<char>:<move id>`, in the order given. Raises ValueError on a bad key."""
    out: Dict[int, List[str]] = {}
    for tok in spec.split(","):
        tok = tok.strip()
        if not tok:
            continue
        char, sep, move_id = tok.partition(":")
        if not sep or not move_id or not re.fullmatch(r"[0-9a-fA-F]{1,2}", char):
            raise ValueError(f"bad move key {tok!r}: expected <char>:<move id>, e.g. 14:sp_seiten:HP")
        ids = out.setdefault(int(char, 16), [])
        if move_id not in ids:
            ids.append(move_id)
    return out


def select_moves(blocks: Dict[int, List[str]], moves: Dict[int, List[str]]) -> Tuple[Dict[int, List[str]], List[str]]:
    """(blocks of the characters of `moves` with their CHAR line and only the JOB lines of the move ids asked, the keys
    that match no JOB line). A JOB line's move id is its second field, the same text as a mismatch entry's move_id."""
    picked: Dict[int, List[str]] = {}
    unknown: List[str] = []
    for cid, ids in moves.items():
        lines = blocks.get(cid, [])
        jobs = {line.split("\t")[1]: line for line in lines[1:] if len(line.split("\t")) > 1}
        for mid in ids:
            if mid not in jobs:
                unknown.append(f"{cid:02x}:{mid}")
        if lines:
            want: Set[str] = set(ids)
            picked[cid] = [lines[0]] + [line for line in lines[1:] if line.split("\t")[1] in want]
    return picked, unknown


def make_batches(chars: Sequence[int], size: int) -> List[List[int]]:
    size = max(1, size)
    return [list(chars[i : i + size]) for i in range(0, len(chars), size)]


# ---------------------------------------------------------------------------
# Results
# ---------------------------------------------------------------------------


def parse_results(text: str) -> Dict[Key, str]:
    """{(char_id, move_id): RES line} from an MVC2MRES file (empty when the header is missing or wrong)."""
    lines = text.splitlines()
    if not lines or lines[0].strip() != gm.RES_MAGIC:
        return {}
    out: Dict[Key, str] = {}
    for line in lines[1:]:
        f = line.split("\t")
        if f[0] == "RES" and len(f) >= 3:
            out[(int(f[1], 16), f[2])] = line
    return out


def merge_results(old: Dict[Key, str], new: Dict[Key, str]) -> Dict[Key, str]:
    """A character measured again loses its old rows (a move id that is gone must not linger); the rest is kept."""
    fresh = {k[0] for k in new}
    merged = {k: v for k, v in old.items() if k[0] not in fresh}
    merged.update(new)
    return merged


def merge_moves(old: Dict[Key, str], new: Dict[Key, str]) -> Dict[Key, str]:
    """For --moves: only the rows measured replace their earlier results; every other row is kept where it was."""
    merged = dict(old)
    merged.update(new)
    return merged


def render_results(rows: Dict[Key, str]) -> str:
    order = sorted(rows, key=lambda k: k[0])  # stable: keeps the move order inside a character
    return "\n".join([gm.RES_MAGIC] + [rows[k] for k in order]) + "\n"


def read_results(folder: Path) -> Dict[Key, str]:
    """The rows of every per-character result file of `folder` (empty when it is missing)."""
    rows: Dict[Key, str] = {}
    for _, path in gm.char_files(folder):
        rows.update(parse_results(path.read_text(encoding="utf-8")))
    return rows


def write_results(folder: Path, rows: Dict[Key, str]) -> List[Path]:
    """One result file per character of `rows`; only a file whose text changed is written. Returns the files written."""
    written = []
    for cid in sorted({k[0] for k in rows}):
        path = gm.char_file(folder, cid)
        text = render_results({k: v for k, v in rows.items() if k[0] == cid})
        if not path.exists() or path.read_text(encoding="utf-8") != text:
            gm.write_text(path, text)
            written.append(path)
    return written


def summarize(rows: Iterable[str]) -> Dict[str, int]:
    counts: Dict[str, int] = {}
    for line in rows:
        f = line.split("\t")
        status = f[3] if len(f) > 3 else "?"
        counts[status] = counts.get(status, 0) + 1
    return counts


# ---------------------------------------------------------------------------
# Running the game
# ---------------------------------------------------------------------------


def popen_kwargs() -> dict:
    """No console window and no focus on Windows."""
    if os.name != "nt":
        return {}
    si = subprocess.STARTUPINFO()
    si.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    si.wShowWindow = 7  # SW_SHOWMINNOACTIVE: minimized, never activated
    return {"creationflags": subprocess.CREATE_NO_WINDOW, "startupinfo": si}


def game_env() -> Dict[str, str]:
    env = dict(os.environ)
    env["SDL_WINDOW_ACTIVATE_WHEN_SHOWN"] = "0"
    env["MVC2_DEV_PATCHES"] = "1"
    return env


def run_batch(dist: Path, jobs_name: str, out_name: str, timeout: int) -> Tuple[int, str]:
    """Runs one batch from `dist`. Returns (exit code, note); the exit code is -1 on a timeout."""
    cmd = [str(dist / EXE_NAME), f"--measure-movelist={jobs_name}", f"--measure-out={out_name}"]
    try:
        proc = subprocess.run(
            cmd,
            cwd=str(dist),
            env=game_env(),
            stdin=subprocess.DEVNULL,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.PIPE,
            timeout=timeout,
            **popen_kwargs(),
        )
    except subprocess.TimeoutExpired:
        return -1, f"timed out after {timeout}s"
    err = proc.stderr.decode("utf-8", "replace").strip().splitlines()
    return proc.returncode, err[-1] if err else ""


def measure(
    chars: Sequence[int],
    dist: Path,
    jobs_dir: Path,
    batch: int,
    timeout: int,
    runner=run_batch,
    moves: Optional[Dict[int, List[str]]] = None,
) -> Tuple[Dict[Key, str], List[str]]:
    """Measures `chars` with their job files in `jobs_dir` (with `moves`, only those move ids); returns (new result
    rows, problems)."""
    blocks = parse_jobs(gm.read_jobs(jobs_dir, chars))
    if moves is not None:
        blocks = select_moves(blocks, moves)[0]
    missing = [c for c in chars if c not in blocks]
    problems = [f"no jobs for character {c:02x}" for c in missing]
    todo = [c for c in chars if c in blocks]
    rows: Dict[Key, str] = {}
    for n, group in enumerate(make_batches(todo, batch)):
        jobs_name, out_name = f"measure_jobs_{n}.tmp", f"measure_out_{n}.tmp"
        jobs_file, out_file = dist / jobs_name, dist / out_name
        names = ",".join(f"{c:02x}" for c in group)
        try:
            jobs_file.write_text(batch_text(blocks, group), encoding="utf-8", newline="\n")
            out_file.unlink(missing_ok=True)
            print(f"batch {n}: {names} ...", flush=True)
            rc, note = runner(dist, jobs_name, out_name, timeout)
            got = parse_results(out_file.read_text(encoding="utf-8")) if out_file.exists() else {}
            rows.update(got)
            counts = summarize(got.values())
            print(f"batch {n}: rc={rc} rows={len(got)} {counts} {note}", flush=True)
            if rc != 0:
                problems.append(f"batch {n} ({names}): exit code {rc} {note}".strip())
            for c in group:
                if not any(k[0] == c for k in got):
                    problems.append(f"character {c:02x}: no results")
        finally:
            jobs_file.unlink(missing_ok=True)
            out_file.unlink(missing_ok=True)
    return rows, problems


def main(argv: Optional[Sequence[str]] = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    which = ap.add_mutually_exclusive_group(required=True)
    which.add_argument("--chars", help="comma-separated hex ids, e.g. 00,05")
    which.add_argument("--all", action="store_true", help="measure every character that has a job file")
    which.add_argument("--moves", help="comma-separated mismatch keys <char>:<move id>, e.g. 14:sp_seiten:HP")
    ap.add_argument("--batch", type=int, default=DEFAULT_BATCH, help="characters per game run (default %(default)s)")
    ap.add_argument("--timeout", type=int, default=DEFAULT_TIMEOUT, help="seconds per game run (default %(default)s)")
    ap.add_argument("--no-gen", action="store_true", help="do not regenerate the movelists afterwards")
    ap.add_argument("--repo-root", type=Path, default=REPO_ROOT, help=argparse.SUPPRESS)
    args = ap.parse_args(argv)

    root = args.repo_root
    outs = gm.Outputs.under(root)
    dist = root / "ports" / "build-dist"
    if not (dist / EXE_NAME).exists():
        print(f"FAIL {dist / EXE_NAME} is missing: build and install the port first", file=sys.stderr)
        return 2
    if not outs.jobs.exists():
        print(f"FAIL {outs.jobs} is missing: run tools/gen_movelists.py first", file=sys.stderr)
        return 2
    moves: Optional[Dict[int, List[str]]] = None
    if args.moves is not None:
        try:
            moves = parse_moves(args.moves)
            unknown = select_moves(parse_jobs(gm.read_jobs(outs.jobs, list(moves))), moves)[1]
        except ValueError as e:
            print(f"FAIL {e}", file=sys.stderr)
            return 2
        if not moves:
            print("FAIL --moves names no key", file=sys.stderr)
            return 2
        if unknown:
            print(f"FAIL no JOB line in {outs.jobs.name} for {', '.join(unknown)}", file=sys.stderr)
            return 2
        chars = list(moves)
    else:
        chars = [cid for cid, _ in gm.char_files(outs.jobs)] if args.all else gm.parse_chars(args.chars)

    new_rows, problems = measure(chars, dist, outs.jobs, args.batch, args.timeout, moves=moves)
    merged = (merge_moves if moves is not None else merge_results)(read_results(outs.measured), new_rows)
    if new_rows:
        write_results(outs.measured, merged)
    print(f"measured {len(new_rows)} rows for {len(chars)} characters; {outs.measured.name} now holds {len(merged)}")
    for p in problems:
        print("PROBLEM", p)

    if not args.no_gen and new_rows:
        subset = ["--chars", ",".join(f"{c:02x}" for c in chars)] if moves is not None else []
        rc = gm.main(["--repo-root", str(root), "--out-root", str(root)] + subset)
        if rc != 0:
            return rc
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
