"""The Character workspace: a character's movement and body properties (char_props.py) as editable fields.

An edit is staged as `SrcOp("prop", id, value=...)` through the same path as the timers (`_stage_op`: undo, the unsaved
count, Save writes it to src/ with a backup). The panel is built once for each loaded character; a refresh (after an
edit, an undo, a Save) only puts the values back into the same widgets, so a field keeps the focus while it applies.
"""

from __future__ import annotations

import tkinter as tk
from tkinter import ttk
from typing import Any, Dict, List, Optional, Tuple

from . import char_props as cpr
from .src_stage import SrcOp
from .tooltip import FIELD_TOOLTIPS, attach_tooltip

_DIRS = (("neutral", "Neutral"), ("fwd", "Forward"), ("back", "Back"))
_JUMP_COLS = (("rise", "Rise speed"), ("grav", "Gravity"), ("dx", "Sideways speed"), ("ddx", "Sideways accel."))
_JUMP_KINDS = (("jump", "Jump"), ("sjump", "Super jump"), ("airjump", "Air jump"))
_LIMITS = (
    ("Jump", "jlim_min", "jlim_max"),
    ("Jump, sped up", "jlim_up_min", "jlim_up_max"),
    ("Super jump", "sjlim_min", "sjlim_max"),
    ("Super jump, sped up", "sjlim_up_min", "sjlim_up_max"),
)
_WALK = (
    ("Walk", "walk_fwd", "walk_back"),
    ("Walk, sped up", "walk_up_fwd", "walk_up_back"),
    ("Walk, heavy armour", "walk_armor_fwd", "walk_armor_back"),
)
_BODY = ("weight", "size_top", "size_bottom", "size_front", "size_back", "gauge", "def_rate", "armor_time", "armor_max")
_JUMP_LIVE = {f"{k}_{d}_{c}" for k, _n in _JUMP_KINDS for d, _dn in _DIRS for c in ("rise", "grav")} | {"sjfall"}

# The groups sit in columns that use the width: below COLS_2_FROM pixels one column, below COLS_3_FROM two, else three.
COLS_2_FROM = 1100
COLS_3_FROM = 2000


def char_columns(width: int) -> int:
    """How many columns the Character workspace's groups use at `width` pixels (1, 2 or 3)."""
    return 3 if width >= COLS_3_FROM else 2 if width >= COLS_2_FROM else 1


def _int(text: str) -> Optional[int]:
    from .app import _parse_int  # app.py imports this module, so the import waits until it is used

    return _parse_int(text)


def _real(text: str) -> Optional[float]:
    from .app import _parse_float

    return _parse_float(text)


def prop_tip(p: cpr.Prop) -> str:
    """What a property field's tooltip says: the meaning, the unit and range, the table and where the game reads it."""
    lines = [p.description, ""]
    unit = p.unit + (f" (= value x {p.scale:g} {p.dots_unit})" if p.scale is not None and p.dots_unit else "")
    lines.append(f"Unit: {unit}. Range {p.lo} to {p.hi} ({p.ctype}).")
    lines.append(f"Table: {p.table}{p.subscripts} in {p.file}.")
    if not p.used and p.note:
        lines.append(f"Not read: {p.note}")
    lines.append("Read by: " + (", ".join(p.read_at) if p.read_at else p.file))
    lines.append("Enter applies, Esc puts the old value back, Shift+Up / Shift+Down change it by 10. Save writes src/ (backup first), then Rebuild EXE.")
    return "\n".join(lines)


def const_tip(c: cpr.Constant) -> str:
    lines = [c.description, "", f"Unit: {c.unit}. The sign (the direction the character faces) stays as it is.",
             f"Written in {c.function}: {c.expr}", f"Read by: {c.file}:{c.line} ({c.function})"]
    if c.shared:
        lines.append("Shared: this number changes more than this character.")
    lines.append("Enter applies, Esc puts the old value back, Shift+Up / Shift+Down change it by 1. Save writes src/ (backup first), then Rebuild EXE.")
    return "\n".join(lines)


class CharacterPanelMixin:
    """The methods of the Character workspace (mixed into MoveEditorApp)."""

    # -- the three entry points the editor calls ------------------------
    def _refresh_src_panels(self, rebuild: bool = False) -> None:
        """Show the staged source again in every panel that reads it (assists and timers, the Character workspace)."""
        self._refresh_assist_panel()
        self._refresh_character_panel(rebuild)
        self._refresh_statusbar()

    def _clear_character_panel(self) -> None:
        for w in self.char_box.winfo_children():
            w.destroy()
        self.char_fields = {}
        self.char_jump_text = {}
        self.char_sig = ()
        self._char_groups = []
        self._char_wide = None
        self._char_cols = 0

    def _refresh_character_panel(self, rebuild: bool = False) -> None:
        if not hasattr(self, "char_box"):
            return
        stage = self.src_stage
        if stage is None or not getattr(self, "char_data", None):
            self._clear_character_panel()
            self._char_cp = None
            return
        cp = stage.properties()
        self._char_cp = cp
        sig = tuple(p.id for p in cp.props) + tuple(c.id for c in cp.constants) + tuple(f"{r.file}:{r.line}:{r.name}" for r in cp.readonly)
        if rebuild or sig != self.char_sig:
            self._clear_character_panel()
            self._build_character_panel(cp)
            self.char_sig = sig
        self._char_refreshing = True
        try:
            for p in cp.props:
                f = self.char_fields.get(p.id)
                if f is not None:
                    f["prop"] = p
                    f["var"].set(str(p.value))
                    self._char_equiv(f)
                    self._char_mark(f, False)
            for c in cp.constants:
                f = self.char_fields.get(c.id)
                if f is not None:
                    f["const"] = c
                    f["var"].set(f"{c.value:g}")
        finally:
            self._char_refreshing = False
        self._char_update_jumps()

    # -- building -------------------------------------------------------
    def _char_label(self, parent: tk.Misc, text: str, tip: str, row: int, col: int, style: str = "", **grid: Any) -> ttk.Label:
        opts = {k: grid.pop(k) for k in ("wraplength", "justify") if k in grid}
        lbl = ttk.Label(parent, text=text, style=style, **opts) if style else ttk.Label(parent, text=text, **opts)
        grid.setdefault("sticky", "w")
        grid.setdefault("padx", 3)
        lbl.grid(row=row, column=col, **grid)
        attach_tooltip(lbl, tip)
        return lbl

    def _char_spin(self, parent: tk.Misc, p: cpr.Prop, row: int, col: int, equiv: bool = False, span: int = 1) -> ttk.Spinbox:
        var = tk.StringVar(value=str(p.value))
        sp = ttk.Spinbox(parent, from_=p.lo, to=p.hi, width=7, textvariable=var)
        sp.grid(row=row, column=col, padx=2, pady=1, sticky="w")
        self._wire_field(sp, var, lambda i=p.id: self._char_commit(i), p.lo, p.hi, p.name)
        attach_tooltip(sp, prop_tip(p))
        f: Dict[str, Any] = {"var": var, "widget": sp, "prop": p, "equiv": None}
        if equiv:
            f["equiv"] = self._char_label(parent, "", prop_tip(p), row, col + 1, "Muted.TLabel", columnspan=span)
        self.char_fields[p.id] = f
        var.trace_add("write", lambda *_a, i=p.id: self._char_typed(i))
        self._char_equiv(f)
        return sp

    def _char_const_field(self, parent: tk.Misc, c: cpr.Constant, row: int, col: int) -> ttk.Spinbox:
        var = tk.StringVar(value=f"{c.value:g}")
        whole = c.kind == "frames"
        sp = ttk.Spinbox(parent, from_=1 if whole else 0, to=32767 if whole else 999, increment=1 if whole else 0.1, width=9, textvariable=var)
        sp.grid(row=row, column=col, padx=2, pady=1, sticky="w")
        if whole:
            self._wire_field(sp, var, lambda i=c.id: self._char_commit_const(i), 1, 32767, c.name)
        else:
            self._wire_field(sp, var, lambda i=c.id: self._char_commit_const(i), 0.0, 999.0, c.name, real=True)
        attach_tooltip(sp, const_tip(c))
        self.char_fields[c.id] = {"var": var, "widget": sp, "const": c, "equiv": None, "prop": None}
        return sp

    def _build_character_panel(self, cp: cpr.CharProps) -> None:
        box = self.char_box
        hint = ttk.Label(
            box,
            text="Edits are staged like the timers: Save writes them to src/ (with a backup), then Rebuild EXE. Undo / Redo cover them.",
            style="Muted.TLabel", wraplength=900, justify="left",
        )
        hint.pack(anchor="w", padx=6, pady=(2, 4))
        attach_tooltip(hint, FIELD_TOOLTIPS["char_hint"])
        self._char_hint = hint
        self._char_grid = ttk.Frame(box)
        self._char_grid.pack(fill="x")
        self._char_groups = []
        self._char_wide = None
        self._char_cols = 0
        by = {p.id: p for p in cp.props}

        # Walk
        f = self._char_group(self._char_grid, "Walk")
        self._char_label(f, "Forward", by["walk_fwd"].description, 0, 1, "Muted.TLabel")
        self._char_label(f, "Back", by["walk_back"].description, 0, 2, "Muted.TLabel")
        for r, (name, a, b) in enumerate(_WALK, start=1):
            self._char_label(f, name, prop_tip(by[a]), r, 0)
            self._char_spin(f, by[a], r, 1)
            self._char_spin(f, by[b], r, 2)
        self._char_label(f, "Ground brake", prop_tip(by["brake"]), 4, 0)
        self._char_spin(f, by["brake"], 4, 1, equiv=True)
        self._char_label(f, "Walk speeds in 1/256 dot per frame (negative is backward). Hover a field for the dots.", FIELD_TOOLTIPS["char_hint"], 5, 0, "Muted.TLabel", columnspan=4)

        # Jump, super jump, air jump
        for prefix, title in _JUMP_KINDS:
            f = self._char_group(self._char_grid, title)
            row0 = 0
            if prefix == "airjump":
                self._char_label(f, "Air jumps allowed", prop_tip(by["airjump_n"]), 0, 0)
                self._char_spin(f, by["airjump_n"], 0, 1, equiv=True, span=4)
                row0 = 1
            self._jump_matrix(f, by, prefix, row0)
            if prefix == "sjump":
                r = row0 + 9
                self._char_label(f, "Gravity after the top", prop_tip(by["sjfall"]), r, 0)
                self._char_spin(f, by["sjfall"], r, 1, equiv=True, span=4)
                for k, (d, dn) in enumerate(_DIRS):
                    self._char_label(f, f"{dn} jump", FIELD_TOOLTIPS["char_hint"], r + 1, 1 + k, "Muted.TLabel")
                self._char_label(f, "Hold forward", prop_tip(by["sjctrl_neutral_fwd"]), r + 2, 0)
                self._char_label(f, "Hold back", prop_tip(by["sjctrl_neutral_back"]), r + 3, 0)
                for k, (d, dn) in enumerate(_DIRS):
                    self._char_spin(f, by[f"sjctrl_{d}_fwd"], r + 2, 1 + k)
                    self._char_spin(f, by[f"sjctrl_{d}_back"], r + 3, 1 + k)

        # Super Hop: a super jump with down held for 5 frames.
        f = self._char_group(self._char_grid, "Super Hop")
        self._char_label(f, "Lowest stop height", prop_tip(by["hop_min"]), 0, 0)
        self._char_spin(f, by["hop_min"], 0, 1, equiv=True, span=3)
        self._char_label(f, "Frames to stop the rise", prop_tip(by["hop_stop"]), 1, 0)
        self._char_spin(f, by["hop_stop"], 1, 1, equiv=True, span=3)
        for k, (d, dn) in enumerate(_DIRS):
            self._char_label(f, f"{dn} jump", FIELD_TOOLTIPS["char_hint"], 2, 1 + k, "Muted.TLabel")
        for r, (stick, label) in enumerate((("fwd", "Hold forward"), ("back", "Hold back")), start=3):
            self._char_label(f, label, prop_tip(by[f"hopctrl_neutral_{stick}"]), r, 0)
            for k, (d, _dn) in enumerate(_DIRS):
                self._char_spin(f, by[f"hopctrl_{d}_{stick}"], r, 1 + k)
        self._char_label(f, "Sideways speed limits", FIELD_TOOLTIPS["char_hint"], 5, 0, "Muted.TLabel")
        self._char_label(f, "Toward", prop_tip(by["hoplim_min"]), 5, 1, "Muted.TLabel")
        self._char_label(f, "Away", prop_tip(by["hoplim_max"]), 5, 2, "Muted.TLabel")
        for r, (label, prefix) in enumerate((("Normal", "hoplim"), ("Sped up", "hoplim_up")), start=6):
            self._char_label(f, label, prop_tip(by[f"{prefix}_min"]), r, 0)
            self._char_spin(f, by[f"{prefix}_min"], r, 1)
            self._char_spin(f, by[f"{prefix}_max"], r, 2)
        self._char_label(f, "Steering is added each frame; limits are speeds. Hover a field for units and details.",
                         FIELD_TOOLTIPS["char_hint"], 8, 0, "Muted.TLabel", columnspan=4, wraplength=400)

        # Air limits
        f = self._char_group(self._char_grid, "Air limits")
        self._char_label(f, "Toward", by["jlim_min"].description, 0, 1, "Muted.TLabel")
        self._char_label(f, "Away", by["jlim_max"].description, 0, 2, "Muted.TLabel")
        for r, (name, a, b) in enumerate(_LIMITS, start=1):
            self._char_label(f, name, prop_tip(by[a]), r, 0)
            self._char_spin(f, by[a], r, 1)
            self._char_spin(f, by[b], r, 2)
        self._char_label(f, "Sideways speed held between the two numbers, 1/256 dot per frame.", FIELD_TOOLTIPS["char_hint"], 5, 0, "Muted.TLabel", columnspan=4)

        # Air dash
        f = self._char_group(self._char_grid, "Air dash")
        r = 0
        self._char_label(f, "Lowest start height", prop_tip(by["dash_y"]), r, 0)
        self._char_spin(f, by["dash_y"], r, 1, equiv=True)
        r += 1
        self._char_label(f, f"Family: {cp.air_dash_family}. " + cpr._FAMILY_TEXT.get(cp.air_dash_family, ""), FIELD_TOOLTIPS["char_family"], r, 0, "Muted.TLabel", columnspan=4)
        r += 1
        for k in range(5):
            p = by[f"airdash_{k}"]
            if cp.air_dash_family == "own":
                continue
            self._char_label(f, p.name, prop_tip(p), r, 0)
            if p.used:
                self._char_spin(f, p, r, 1, equiv=True)
            else:
                self._char_label(f, f"{p.value}  (not read: {p.note})", prop_tip(p), r, 1, "Muted.TLabel", columnspan=3)
            r += 1
        if cp.air_dash_family == "own":
            self._char_label(f, "This character runs its own air dash routine, so the shared table is not read.", cpr._FAMILY_TEXT["own"], r, 0, "Muted.TLabel", columnspan=4)
            r += 1
        r = self._const_rows(f, cp, "Air dash", r)

        # Dash and flight
        f = self._char_group(self._char_grid, "Dash & flight")
        r = self._const_rows(f, cp, "Dash", 0)
        r = self._const_rows(f, cp, "Flight", r)
        if not any(c.group in ("Dash", "Flight") for c in cp.constants) and not any(x.group in ("Dash", "Flight") for x in cp.readonly):
            self._char_label(f, "Nothing found in this character's dash code.", FIELD_TOOLTIPS["char_hint"], r, 0, "Muted.TLabel")

        # Body
        f = self._char_group(self._char_grid, "Body")
        for r, ident in enumerate(_BODY):
            p = by[ident]
            self._char_label(f, p.name, prop_tip(p), r, 0)
            self._char_spin(f, p, r, 1, equiv=True)

        # Shared values
        f = self._char_group(self._char_grid, "Shared by every character (read-only)", wide=True)
        note = ("Speed-up multipliers: a sped-up character's jump rises x1.25, falls x1.5 and moves sideways x1.1 "
                "(jump_spd_from, src/pl_sub.c:787-790), and walks x1.25 (pl_walk_spd_set, src/pl_sub.c:825). "
                "They are the same for every character, so they are not editable here.")
        self._char_note = self._char_label(f, note, FIELD_TOOLTIPS["char_shared_note"], 0, 0, "Muted.TLabel", wraplength=900, justify="left")
        self._char_layout(force=True)

    def _char_group(self, parent: tk.Misc, title: str, wide: bool = False) -> ttk.LabelFrame:
        """A titled group, created in reading order (Tab follows creation order) and placed later by `_char_layout`.
        The `wide` group (the shared note) always spans the whole width, below the others."""
        f = ttk.LabelFrame(parent, text=title, padding=5)
        if wide:
            self._char_wide = f
        else:
            self._char_groups.append(f)
        return f

    def _char_layout(self, force: bool = False) -> None:
        """Put the groups in 1, 2 or 3 columns by the width of the workspace, row by row, then the wide group across the bottom."""
        grid = getattr(self, "_char_grid", None)
        groups: List[ttk.LabelFrame] = getattr(self, "_char_groups", [])
        if grid is None or not groups or not grid.winfo_exists():
            return
        width = self.char_box.winfo_width()
        if width <= 1:
            width = self.char_box.winfo_reqwidth()
        cols = char_columns(width)
        if cols != self._char_cols or force:
            for g in groups:
                g.grid_forget()
            if self._char_wide is not None:
                self._char_wide.grid_forget()
            for c in range(3):
                grid.columnconfigure(c, weight=1 if c < cols else 0, uniform="chargroup" if c < cols else "")
            for i, g in enumerate(groups):
                g.grid(row=i // cols, column=i % cols, sticky="nsew", padx=6, pady=3)
            if self._char_wide is not None:
                self._char_wide.grid(row=(len(groups) + cols - 1) // cols, column=0, columnspan=cols, sticky="ew", padx=6, pady=3)
            self._char_cols = cols
        wrap = max(300, width - 60)
        self._char_hint.configure(wraplength=wrap)
        if getattr(self, "_char_note", None) is not None:
            self._char_note.configure(wraplength=wrap - 30)

    def _char_on_configure(self, _event: Optional[tk.Event] = None) -> None:
        self._char_layout()

    def _jump_matrix(self, f: ttk.LabelFrame, by: Dict[str, cpr.Prop], prefix: str, row0: int) -> None:
        f.columnconfigure(4, weight=1)  # the summary lines take what the numbers leave
        for k, (cid, cname) in enumerate(_JUMP_COLS):
            self._char_label(f, cname, by[f"{prefix}_neutral_{cid}"].description, row0, 1 + k, "Muted.TLabel")
        for r, (d, dn) in enumerate(_DIRS, start=row0 + 1):
            self._char_label(f, dn, prop_tip(by[f"{prefix}_{d}_rise"]), r, 0)
            for k, (cid, _cn) in enumerate(_JUMP_COLS):
                self._char_spin(f, by[f"{prefix}_{d}_{cid}"], r, 1 + k)
        # the peak and time in the air of each row, one line each under the numbers (a column beside them is clipped when narrow)
        self._char_label(f, "Peak and time in the air", FIELD_TOOLTIPS["char_jump_summary"], row0 + 4, 0, "Muted.TLabel", columnspan=5)
        for r, (d, dn) in enumerate(_DIRS, start=row0 + 5):
            self._char_label(f, dn, FIELD_TOOLTIPS["char_jump_summary"], r, 0, "Muted.TLabel")
            var = tk.StringVar()
            lbl = ttk.Label(f, textvariable=var, wraplength=300, justify="left")
            lbl.grid(row=r, column=1, columnspan=4, padx=3, sticky="ew")
            lbl.bind("<Configure>", lambda e, w=lbl: w.configure(wraplength=max(120, e.width - 4)))
            attach_tooltip(lbl, FIELD_TOOLTIPS["char_jump_summary"])
            self.char_jump_text[(prefix, d)] = var
        self._char_label(f, "Speeds in 1/256 dot per frame; gravity is added to the rise speed every frame.", FIELD_TOOLTIPS["char_hint"], row0 + 8, 0, "Muted.TLabel", columnspan=5)

    def _const_rows(self, f: ttk.LabelFrame, cp: cpr.CharProps, group: str, row: int) -> int:
        for c in (x for x in cp.constants if x.group == group):
            self._char_label(f, c.name, const_tip(c), row, 0)
            self._char_const_field(f, c, row, 1)
            self._char_label(f, c.unit, const_tip(c), row, 2, "Muted.TLabel")
            self._char_label(f, f"{c.file}:{c.line}" + ("  (shared)" if c.shared else ""), const_tip(c), row, 3, "Muted.TLabel")
            row += 1
        for ro in (x for x in cp.readonly if x.group == group):
            tip = f"{ro.why}\n\nRead by: {ro.file}:{ro.line} ({ro.function}). Not editable here: {ro.expr}"
            self._char_label(f, ro.name, tip, row, 0)
            self._char_label(f, ro.expr, tip, row, 1, "Muted.TLabel", columnspan=2)
            self._char_label(f, f"{ro.file}:{ro.line}  (read-only)", tip, row, 3, "Muted.TLabel")
            row += 1
        return row

    # -- values and live readouts --------------------------------------
    def _char_equiv(self, f: Dict[str, Any]) -> None:
        lbl = f.get("equiv")
        p = f.get("prop")
        if lbl is None or p is None:
            return
        v = _int(f["var"].get())
        if v is None:
            lbl.configure(text="")
        elif p.scale is not None:
            lbl.configure(text=f"= {v * p.scale:g} {p.dots_unit}")
        else:
            lbl.configure(text=p.unit)

    def _char_mark(self, f: Dict[str, Any], bad: bool) -> None:
        try:
            f["widget"].state(["invalid"] if bad else ["!invalid"])
        except tk.TclError:
            pass

    def _char_value(self, ident: str) -> Optional[int]:
        f = self.char_fields.get(ident)
        if f is None or f.get("prop") is None:
            return None
        v = _int(f["var"].get())
        p = f["prop"]
        return v if v is not None and p.lo <= v <= p.hi else None

    def _char_typed(self, ident: str) -> None:
        if getattr(self, "_char_refreshing", False):
            return
        f = self.char_fields.get(ident)
        if f is not None:
            self._char_equiv(f)
        if ident in _JUMP_LIVE:
            self._char_update_jumps()

    def _char_update_jumps(self) -> None:
        """Peak height and time in the air of each jump row, from what the fields show now (as typed, before Enter)."""
        for (prefix, d), var in self.char_jump_text.items():
            rise = self._char_value(f"{prefix}_{d}_rise")
            grav = self._char_value(f"{prefix}_{d}_grav")
            fall = self._char_value("sjfall") if prefix == "sjump" else None
            if rise is None or grav is None or (prefix == "sjump" and fall is None):
                var.set("-")
                continue
            if rise <= 0:
                var.set("no rise")
                continue
            if grav >= 0:
                var.set("never comes down (gravity is not negative)")
                continue
            peak, frame, air = cpr.simulate_jump(rise, grav, fall)
            tail = "; from the height it starts at" if prefix == "airjump" else ""
            if air >= 2000:
                var.set(f"peak {peak:.1f} ({peak / cpr.DOT_Y:.1f} dots); does not land")
            else:
                var.set(f"peak {peak:.1f} ({peak / cpr.DOT_Y:.1f} dots) at frame {frame}; {air} frames in the air{tail}")

    # -- applying -------------------------------------------------------
    def _char_commit(self, ident: str) -> None:
        f = self.char_fields.get(ident)
        cp = getattr(self, "_char_cp", None)
        if f is None or cp is None:
            return
        v = self._char_value(ident)
        if v is None:
            self._refresh_character_panel()
            return
        try:
            cur = cp.get(ident).value
        except KeyError:
            return
        if v != cur:
            self._stage_op(SrcOp("prop", ident, value=v))

    def _char_commit_const(self, ident: str) -> None:
        f = self.char_fields.get(ident)
        cp = getattr(self, "_char_cp", None)
        if f is None or cp is None:
            return
        c = f["const"]
        text = f["var"].get()
        v: Optional[float] = float(_int(text)) if (c.kind == "frames" and _int(text) is not None) else (None if c.kind == "frames" else _real(text))
        if v is None:
            self._char_mark(f, True)
            self.set_status(f"{c.name}: '{text.strip()}' is not a usable number.")
            return
        if abs(v - c.value) < 1e-9:
            return
        self._stage_op(SrcOp("prop", ident, value=int(v) if c.kind == "frames" else v))
