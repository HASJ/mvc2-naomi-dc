"""Two-instance loopback checks of netplay's one replay per match (no server needed).

Each scenario starts two `mvc2dc.exe --p2p ... --net-bot` instances (minimized, hidden, no focus) over loopback and
reads their logs and replay files:

  match   both peers play the bot's three matches (REMATCH, CHARACTER SELECT, QUIT) under MVC2_NETSIM delay, jitter
          and loss. The two peers' files of each match are equal but for played_at_utc, they carry the names typed
          with --net-name, and each re-simulates alone (--replay-verify).
  ahead   each side is held at the prediction limit when a match's end is reached (MVC2_NET_TEST_AHEAD): the wait for
          an input that never comes has to end at the barrier, with no time-out.
  spoof   a third socket floods both peers with forged checksum and control packets (wrong hashes, a bogus READY, a
          HELLO with another name) while the three matches are played: none may count, so no desync, the right names
          and the files equal.
  openfail  match 1's session fails to open on side 1 (MVC2_NET_TEST_FAIL_OPEN): that run logs NETPLAY_P2P FAIL and
          exits non-zero, the other side's run ends too, and match 0's files are kept.
  kill    side 2 is killed in match 1's fight: the survivor keeps match 0's file complete and match 1's flagged early.
  desync  side 2 flips a byte of its RAM in match 1: the match is flagged desynced on both peers.

Usage, from mvc2-naomi-dc/tools:  python test_netplay_match.py [match|ahead|spoof|openfail|kill|desync ...]   (default: all)
"""

from __future__ import annotations

import os
import re
import shutil
import socket
import struct
import sys
import threading
import tempfile
import time
from pathlib import Path

from test_netplay_e2e import free_udp_port, run_mvc2dc, spawn_mvc2dc, without_played_at

END_FLAGS_OFFSET = 182          # header rules[0]
P1_NAME_OFFSET, P2_NAME_OFFSET = 90, 122
EARLY, DESYNC = 1, 2


def text_at(data: bytes, off: int, n: int) -> str:
    return data[off:off + n].split(b"\0", 1)[0].decode("utf-8", errors="replace")


class Pair:
    """Two instances of the series, side 1 and side 2."""

    def __init__(self, tmp: Path, name: str, extra: list[list[str]] | None = None, env: list[dict[str, str]] | None = None):
        repo = Path(__file__).resolve().parent.parent
        self.dist = repo / "ports" / "build-dist"
        self.exe = self.dist / "mvc2dc.exe"
        self.tmp = tmp / name
        self.tmp.mkdir(parents=True, exist_ok=True)
        self.rec = [self.tmp / "p1.mvc2r", self.tmp / "p2.mvc2r"]
        self.cfg = [self.tmp / "cfg1", self.tmp / "cfg2"]
        self.port = [free_udp_port(), free_udp_port()]
        self.names = ["Alice", "Bob"]
        self.extra = extra or [[], []]
        self.env = env or [{}, {}]
        self.proc: list = [None, None]

    def start(self, side: int):
        i = side - 1
        env = {"MVC2_HEADLESS": "1", "MVC2_NET_TEST_ROUND30": "1"}
        env.update(self.env[i])
        args = ["--p2p", str(side), str(self.port[i]), f"127.0.0.1:{self.port[1 - i]}", "--net-bot", "--delay", "1",
                "--match-seed", "0x2468ACE1", "--net-name", self.names[i], "--record", self.rec[i].as_posix()]
        self.proc[i] = spawn_mvc2dc(self.exe, self.dist, self.cfg[i], args + self.extra[i], env_extra=env)

    def start_both(self):
        self.start(1)
        self.start(2)

    def wait(self, timeout: int = 480):
        for p in self.proc:
            if p is not None:
                try:
                    p.wait(timeout=timeout)
                except Exception:
                    p.kill()
                    p.wait()
                    raise

    def kill_all(self):
        for p in self.proc:
            if p is not None and p.poll() is None:
                p.kill()
                p.wait()

    def log(self, side: int) -> str:
        f = self.cfg[side - 1] / "mvc2.log"
        return f.read_text(encoding="utf-8", errors="replace") if f.exists() else ""

    def file(self, side: int, n: int) -> Path:
        p = self.rec[side - 1]
        return p if n == 0 else p.with_name(f"{p.stem}_m{n}{p.suffix}")


def check_match_files(pair: Pair, matches: int, verify: bool) -> None:
    for n in range(matches):
        a, b = pair.file(1, n), pair.file(2, n)
        assert a.exists() and b.exists(), f"match {n}: missing file ({a.exists()}, {b.exists()})"
        da, db = a.read_bytes(), b.read_bytes()
        assert without_played_at(da) == without_played_at(db), f"match {n}: the two peers' files differ"
        assert text_at(da, P1_NAME_OFFSET, 32) == "Alice" and text_at(da, P2_NAME_OFFSET, 32) == "Bob", (
            f"match {n}: names {text_at(da, P1_NAME_OFFSET, 32)}/{text_at(da, P2_NAME_OFFSET, 32)}")
        assert da[END_FLAGS_OFFSET] == 0, f"match {n}: flags {da[END_FLAGS_OFFSET]} (a clean match has none)"
        if verify and n in (0, matches - 1):
            for side in (1, 2) if n == 0 else (1,):
                log = run_mvc2dc(pair.exe, pair.dist, pair.tmp / f"cfg_v{n}{side}",
                                 ["--replay-verify", pair.file(side, n).as_posix()])
                assert "REPLAY_VERIFY PASS" in log, f"match {n} (side {side}) does not verify:\n{log[-600:]}"


def scenario_match(tmp: Path) -> str:
    sim = {"MVC2_NETSIM": "delay_ms=40,jitter_ms=15,loss_pct=5"}
    pair = Pair(tmp, "match", env=[sim, sim])
    try:
        pair.start_both()
        pair.wait()
    finally:
        pair.kill_all()
    for side in (1, 2):
        log = pair.log(side)
        assert re.search(r"NETPLAY_P2P PASS .*matches=3", log), f"side {side}:\n{log[-1500:]}"
        assert pair.proc[side - 1].returncode == 0, f"side {side} exit {pair.proc[side - 1].returncode}"
    check_match_files(pair, 3, verify=True)
    # no stray fourth file
    assert not pair.file(1, 3).exists() and not pair.file(2, 3).exists()
    rb = re.search(r"rollbacks=(\d+)", pair.log(1))
    return f"3 files per peer, equal but for played_at; rollbacks={rb.group(1) if rb else '?'}"


def scenario_ahead(tmp: Path) -> str:
    # MVC2_NET_TEST_AHEAD: when a match's end is reached each side's wait for an input is answered "the prediction
    # window is full", as it is for a peer that is ahead by the whole window while the other, at the barrier, sends
    # nothing more. (GGPO's own pacing keeps a real run from getting there.) Without the fix each side waits 15 s
    # and the connection is declared lost.
    hold = {"MVC2_NET_TEST_AHEAD": "1"}
    pair = Pair(tmp, "ahead", env=[hold, hold])
    try:
        pair.start_both()
        pair.wait()
    finally:
        pair.kill_all()
    for side in (1, 2):
        log = pair.log(side)
        assert "prediction barrier timeout" not in log, f"side {side} hit the prediction time-out:\n{log[-1200:]}"
        assert "did not answer in 10 s" not in log, f"side {side} timed out at the barrier:\n{log[-1200:]}"
        assert re.search(r"NETPLAY_P2P PASS .*matches=3", log), f"side {side}:\n{log[-1500:]}"
        # the fix's path: the wait for an input that never comes ends at the barrier, in each of the three matches
        n = log.count("the end was reached in the prediction wait")
        assert n == 3, f"side {side}: the wait ended at the barrier in {n} of 3 matches\n{log[-800:]}"
    check_match_files(pair, 3, verify=False)
    return "both sides held at the prediction limit at each match end: all three matches end, no time-out, files equal"


def forged_packets() -> list[bytes]:
    """What an outsider can send: checksums with wrong hashes for every epoch and many frames, READYs and HELLOs."""
    out: list[bytes] = []
    for epoch in range(3):
        for frame in range(60, 3600, 60):
            for side in (1, 2):
                out.append(b"CSUM64" + bytes([side, epoch]) + struct.pack("<IQ", frame, 0xDEADBEEF00000000 | frame))
    for side in (1, 2):
        for match in range(3):
            ready = struct.pack("<IIQBBB", match, 7, 0x1122334455667788, 1, 1, 0) + b"\0"      # 20 bytes, no carry
            ready += b"L-MALLORY".ljust(16, b"\0") + b"Mallory".ljust(32, b"\0")
            out.append(b"MVCTL1" + bytes([side, 2]) + ready)
        out.append(b"MVCTL1" + bytes([side, 1]) + b"L-MALLORY".ljust(16, b"\0") + b"Mallory".ljust(32, b"\0"))
    return out


def scenario_spoof(tmp: Path) -> str:
    pair = Pair(tmp, "spoof")
    stop = threading.Event()
    sent = [0]

    def flood() -> None:
        sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        sock.bind(("127.0.0.1", 0))        # a port that is neither peer's
        pkts = forged_packets()
        while not stop.is_set():
            for pkt in pkts:
                for port in pair.port:
                    sock.sendto(pkt, ("127.0.0.1", port))
                    sent[0] += 1
            time.sleep(0.05)
        sock.close()

    th = threading.Thread(target=flood, daemon=True)
    try:
        pair.start_both()
        th.start()
        pair.wait()
    finally:
        stop.set()
        th.join(timeout=5)
        pair.kill_all()
    for side in (1, 2):
        log = pair.log(side)
        assert "NETPLAY_DESYNC" not in log and "desyncs=0" in log, f"side {side} took forged packets:\n{log[-1500:]}"
        assert re.search(r"NETPLAY_P2P PASS .*matches=3", log), f"side {side}:\n{log[-1500:]}"
    check_match_files(pair, 3, verify=False)
    return f"{sent[0]} forged packets from a stranger's port were all dropped: no desync, names and files intact"


def scenario_openfail(tmp: Path) -> str:
    pair = Pair(tmp, "openfail", env=[{"MVC2_NET_TEST_FAIL_OPEN": "1"}, {}])
    try:
        pair.start_both()
        pair.wait(timeout=180)
    finally:
        pair.kill_all()
    log1 = pair.log(1)
    assert "the series fails: COULD NOT START THE NEXT MATCH" in log1, log1[-1200:]
    assert "NETPLAY_P2P FAIL" in log1, f"side 1 logged no NETPLAY_P2P FAIL:\n{log1[-1200:]}"
    assert pair.proc[0].returncode not in (0, None), "side 1 exits 0 after a failed session open"
    assert pair.proc[1].returncode != 0, "side 2 exits 0 although the other side left"
    for side in (1, 2):
        assert pair.file(side, 0).exists(), f"side {side}: match 0's file is gone"
        assert pair.file(side, 0).read_bytes()[END_FLAGS_OFFSET] == 0, f"side {side}: match 0 flagged"
    return "side 1 logs NETPLAY_P2P FAIL and exits non-zero, side 2 ends too, match 0 kept on both"


def scenario_kill(tmp: Path) -> str:
    pair = Pair(tmp, "kill")
    try:
        pair.start_both()
        deadline = time.time() + 180
        while time.time() < deadline and "match 1 starts" not in pair.log(1):
            time.sleep(0.2)
        assert "match 1 starts" in pair.log(1), pair.log(1)[-800:]
        time.sleep(6)                           # into match 1's fight (a rematch: no select)
        pair.proc[1].kill()
        pair.proc[1].wait()
        pair.proc[0].wait(timeout=60)
    finally:
        pair.kill_all()
    assert pair.proc[0].returncode != 0, "the survivor of a lost connection exits 0"
    d0 = pair.file(1, 0).read_bytes()
    assert d0[END_FLAGS_OFFSET] == 0, "match 0 is complete and must not be flagged"
    m1 = pair.file(1, 1)
    assert m1.exists(), "the survivor kept no file for the match that was cut off"
    assert m1.read_bytes()[END_FLAGS_OFFSET] & EARLY, "the cut-off match is not flagged early"
    log = run_mvc2dc(pair.exe, pair.dist, pair.tmp / "cfg_vk", ["--replay-verify", m1.as_posix()])
    assert "REPLAY_VERIFY PASS" in log, log[-600:]
    return "survivor: match 0 complete, match 1 kept flagged early and verifies"


def scenario_desync(tmp: Path) -> str:
    pair = Pair(tmp, "desync", extra=[[], ["--net-test-desync", "400"]])
    try:
        pair.start_both()
        pair.wait()
    finally:
        pair.kill_all()
    flagged = 0
    for side in (1, 2):
        f = pair.file(side, 1)
        if f.exists() and f.read_bytes()[END_FLAGS_OFFSET] & DESYNC:
            flagged += 1
    assert flagged == 2, f"match 1 flagged desynced on {flagged} of 2 peers\n{pair.log(1)[-800:]}"
    assert pair.file(1, 0).read_bytes()[END_FLAGS_OFFSET] == 0
    return "match 1 flagged desynced on both peers; match 0 clean"


SCENARIOS = {"match": scenario_match, "ahead": scenario_ahead, "spoof": scenario_spoof, "openfail": scenario_openfail, "kill": scenario_kill, "desync": scenario_desync}


def main() -> int:
    names = sys.argv[1:] or list(SCENARIOS)
    failed = 0
    tmp = Path(tempfile.mkdtemp(prefix="umvsc2_netmatch_"))
    try:
        for n in names:
            t0 = time.time()
            try:
                msg = SCENARIOS[n](tmp)
                print(f"[NETMATCH {n}] PASS ({time.time() - t0:.0f} s): {msg}")
            except Exception as exc:        # noqa: BLE001 - report and go on
                failed += 1
                print(f"[NETMATCH {n}] FAIL: {exc}")
    finally:
        if os.environ.get("NETMATCH_KEEP"):
            print(f"[NETMATCH] logs and files kept in {tmp}")
        else:
            shutil.rmtree(tmp, ignore_errors=True)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
