"""What the editor keeps between runs and how it meets the display (no Tk, no editor state).

* `load_state` / `save_state`: a small JSON next to the editor (`editor_state.json`, listed in .gitignore). A missing,
  damaged or foreign file reads as "nothing remembered"; a value of the wrong type is dropped, never trusted.
* `enable_dpi_awareness`: asks Windows not to scale the window as a bitmap, so the text is not blurry on a scaled display.
  It must run before the first Tk window exists.
* `sane_scaling`: the Tk scaling (pixels per point) kept inside a range that cannot make the window unusable.
* `fit_geometry`: a remembered window rectangle moved back on screen when the screen is now smaller.
"""
from __future__ import annotations

import json
import os
import sys
from pathlib import Path
from typing import Any, Dict, Optional

STATE_NAME = "editor_state.json"
STATE_VERSION = 1
SCALING_MIN, SCALING_MAX, SCALING_DEFAULT = 1.0, 4.0, 96 / 72  # 96 dpi is Tk's 1.333; 4.0 is 288 dpi (300 %)
MIN_WINDOW = (1200, 740)  # the window's minsize (app.py)

THEMES = ("follow", "light", "dark")

# The Move workspace's inspector has three tabs. Before V14 it had seven, and a state file may still name one of them.
INSPECTOR_TABS = ("Hit, Guard & Stun", "Knockback & Bounce", "Gauge, Cancels & Other")
OLD_INSPECTOR_TABS = {
    "Hit": INSPECTOR_TABS[0], "Guard & Stun": INSPECTOR_TABS[0],
    "Knockback": INSPECTOR_TABS[1], "Bounce": INSPECTOR_TABS[1],
    "Gauge": INSPECTOR_TABS[2], "Cancels": INSPECTOR_TABS[2], "Other": INSPECTOR_TABS[2],
}


def inspector_tab_name(name: Any) -> Any:
    """The current tab a remembered inspector tab name stands for (an old, merged-away name maps to the tab it went into)."""
    return OLD_INSPECTOR_TABS.get(name, name) if isinstance(name, str) else name


def default_path() -> Path:
    """`tools/move_editor/editor_state.json`: next to the editor, ignored by git."""
    return Path(__file__).resolve().with_name(STATE_NAME)


# -- reading and writing -------------------------------------------------------------------------------------------
def _int(v: Any, lo: int, hi: int) -> Optional[int]:
    return v if isinstance(v, int) and not isinstance(v, bool) and lo <= v <= hi else None


def clean_state(raw: Any) -> Dict[str, Any]:
    """Keep only the fields this version knows, each with the right type and range."""
    if not isinstance(raw, dict):
        return {}
    out: Dict[str, Any] = {}
    win = raw.get("window")
    if isinstance(win, dict):
        w, h = _int(win.get("w"), 200, 20000), _int(win.get("h"), 200, 20000)
        if w and h:
            out["window"] = {"w": w, "h": h}
            for k in ("x", "y"):
                v = _int(win.get(k), -20000, 20000)
                if v is not None:
                    out["window"][k] = v
            if win.get("zoomed") is True:
                out["window"]["zoomed"] = True
    if isinstance(raw.get("workspace"), str):
        out["workspace"] = raw["workspace"]
    if isinstance(raw.get("inspector"), str):
        out["inspector"] = inspector_tab_name(raw["inspector"])
    cid = _int(raw.get("char"), 0, 0x3A)
    if cid is not None:
        out["char"] = cid
    if raw.get("theme") in THEMES:
        out["theme"] = raw["theme"]
    if isinstance(raw.get("tree_search"), str):
        out["tree_search"] = raw["tree_search"][:200]
    folded = raw.get("folded")
    if isinstance(folded, list):
        names = sorted({s[:40] for s in folded if isinstance(s, str) and s.strip()})[:40]
        if names:
            out["folded"] = names
    sashes = raw.get("sashes")
    if isinstance(sashes, dict):
        keep = {k: v for k, v in ((k, _int(sashes.get(k), 0, 20000)) for k in ("tree", "inspector", "dock")) if v is not None}
        if keep:
            out["sashes"] = keep
    return out


def load_state(path: Optional[Path]) -> Dict[str, Any]:
    """The remembered state ({} when there is none or the file cannot be read)."""
    if path is None:
        return {}
    try:
        raw = json.loads(Path(path).read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return {}
    if not isinstance(raw, dict) or raw.get("version") != STATE_VERSION:
        return {}
    return clean_state(raw)


def save_state(path: Optional[Path], state: Dict[str, Any]) -> bool:
    """Write the state next to the editor (a temp file, then a rename, so a crash cannot leave half a file). False when the
    folder is read-only: remembering is a convenience and must never stop the editor closing."""
    if path is None:
        return False
    data = dict(clean_state(state))
    data["version"] = STATE_VERSION
    path = Path(path)
    tmp = path.with_name(path.name + ".tmp")
    try:
        tmp.write_text(json.dumps(data, indent=2, sort_keys=True) + "\n", encoding="utf-8")
        os.replace(tmp, path)
        return True
    except OSError:
        try:
            tmp.unlink()
        except OSError:
            pass
        return False


# -- the display ---------------------------------------------------------------------------------------------------
def enable_dpi_awareness(windll: Any = None, platform: Optional[str] = None) -> str:
    """Make the process DPI aware, before Tk starts. Returns "system" or "none" (not Windows, or refused).
    `windll` and `platform` are for tests; by default they are ctypes.windll and sys.platform."""
    if (platform or sys.platform) != "win32":
        return "none"
    try:
        if windll is None:
            import ctypes
            windll = ctypes.windll  # type: ignore[attr-defined]
    except (ImportError, AttributeError, OSError):
        return "none"
    try:
        # PROCESS_SYSTEM_DPI_AWARE = 1, as IDLE asks: sharp at the main display's scaling. Per-monitor (2) would promise
        # Windows that the app rescales itself on WM_DPICHANGED, which Tk does not, so the window would keep the wrong
        # size on a second monitor with another scaling.
        # S_OK is 0; E_ACCESSDENIED (the manifest or an earlier call already decided) is not an error worth reporting.
        if windll.shcore.SetProcessDpiAwareness(1) == 0:
            return "system"
    except (AttributeError, OSError):
        pass
    try:
        if windll.user32.SetProcessDPIAware():
            return "system"
    except (AttributeError, OSError):
        pass
    return "none"


def sane_scaling(value: Any) -> float:
    """A Tk scaling (pixels per point) inside SCALING_MIN..SCALING_MAX; the 96 dpi default when it is not a usable number."""
    try:
        v = float(value)
    except (TypeError, ValueError):
        return SCALING_DEFAULT
    if v != v or v in (float("inf"), float("-inf")):
        return SCALING_DEFAULT
    return max(SCALING_MIN, min(SCALING_MAX, v))


def dpi_factor(scaling: Any) -> float:
    """How much larger than the 96 dpi layout the display is (1.0 at Tk's 96 dpi scaling of 1.333; never below 1)."""
    return max(1.0, sane_scaling(scaling) / SCALING_DEFAULT)


def fit_geometry(win: Dict[str, Any], screen_w: int, screen_h: int) -> str:
    """A Tk geometry string for the remembered window: no larger than the screen, no smaller than the editor's minsize
    (unless the screen itself is smaller), and with its title bar and a strip of its width in reach."""
    w = max(min(MIN_WINDOW[0], screen_w), min(int(win.get("w", 1580)), screen_w))
    h = max(min(MIN_WINDOW[1], screen_h), min(int(win.get("h", 940)), screen_h))
    geo = f"{w}x{h}"
    if "x" in win and "y" in win:
        # A second monitor to the left or above has negative coordinates, so only keep a strip of the window in reach.
        x = max(-w + 200, min(int(win["x"]), screen_w - 200))
        y = max(0, min(int(win["y"]), screen_h - 100))
        geo += f"+{x}+{y}"
    return geo
