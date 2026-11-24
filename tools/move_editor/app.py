"""Functional Tkinter desktop GUI for editing UMvSC2 move properties, states, animations, and hitboxes."""

from __future__ import annotations

import copy
import math
import os
import queue
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import tkinter as tk
from dataclasses import dataclass, replace
from pathlib import Path
from tkinter import messagebox, simpledialog, ttk
from typing import Callable, Dict, List, Optional, Set, Tuple

from .backup_git import BackupInfo, BackupManager, GitManager, rebuild_pc_port
from .c_data import (
    ActionEntry,
    BounceRule,
    CGFrame,
    CancelRule,
    CharSequence,
    CharSourceData,
    FrameBox,
    HitBox,
    HitData,
    WhiffGaugeEntry,
    allocate_hit_box,
    clone_frame_box,
    compile_char_bin,
    compile_frame_box_bin,
    compile_hit_box_bin,
    compile_hit_data_bin,
    count_frame_box_users,
    count_hit_box_users,
    load_character,
    parse_atck_gauge_tbl,
    parse_bounce_rules,
    parse_cancel_rules,
    parse_chain_tables,
    save_atck_gauge_tbl,
    save_bounce_rules,
    save_cancel_rules,
    save_char_c,
    save_frame_box_c,
    save_hit_c,
    save_hit_dt_c,
    save_whiff_gauge_entry,
)
from .constants import (
    ANIM_GROUP_MAP,
    ANIM_GROUPS,
    ATK,
    ATE,
    A_GUARD_MASK,
    A_GUARD_NG,
    A_HI,
    A_HYPER,
    A_LO,
    A_NOM,
    A_SPECIAL,
    AERIAL_FINISH,
    BLACK_COMBO,
    BOUNCE_PROP_NAMES,
    BOX_MASK,
    CG_ATCK_NG,
    CHAR_BY_ID,
    CHARACTERS,
    DM_NO_MASK,
    DM_POW_TBL,
    DM_TYPE_NAMES,
    DOT_X_SCALE,
    DOT_Y_SCALE,
    ELEMENT_NAMES,
    FLY_SCREEN,
    GUARD_TYPE_NAMES,
    HIT_MARK_NAMES,
    HIT_SE_NAMES,
    K_BACK_MAX,
    K_ELEM_MASK,
    K_LOW,
    K_LV_MASK,
    NO_CHIP,
    NO_COMBO,
    NO_KO,
    NO_SCALE,
    NO_VEC,
    NO_WEIGHT,
    NO_ZU,
    PUSH_BOX_BASE,
    STANDARD_ATCK_NAMES,
    STRENGTH_LEVEL_NAMES,
    BACK_SPD_TBL,
    compute_move_physics,
)
from .editor_data import (
    CATEGORIES,
    EditorMove,
    build_editor_moves,
    live_row,
    load_measured,
    measured_page_values,
    pl_data_from_char,
    ref_damage,
)
from .field_bits import catch2_lift, choice_label, lift_note, merge_bits, with_catch2_lift
from .frame_data import _body_free, compute_sequence_timing, frame_duration, invuln_label, invuln_spans
from .move_catalog import CharCatalog, MoveEntry, StateInfo, build_catalog
from .state_groups import ActionRow, build_move_tree, editor_key, group_actions, ternary_links
from .src_patch import SrcPatchError
from .src_stage import SrcOp, SrcStage
from . import editor_data as _ed
from . import frame_data as _fd
from . import move_catalog as _mc
from . import override_edit as _oe
from .pl_dat import PlDatArchive, form_labels, patch_pl_dat, rgba_to_png_bytes, scale_rgba_nearest
from .tooltip import FIELD_TOOLTIPS, apply_tooltips, attach_tooltip
from . import keymap
from . import tooltip as _tip
from .move_tree_view import MoveTreeView
from .col_flow import ColumnFlow, WrapFlow
from .fold_group import FoldGroup
from .movelist_table import MlRow, MovelistTable
from .theme import Theme
from .char_panel import CharacterPanelMixin
from .key_actions import KeyActionsMixin
from . import session as _session

import gen_movelists as gm  # noqa: E402  (tools/ is on sys.path once editor_data is imported)


def find_repo_root(start: Optional[Path] = None) -> Path:
    """Locate `mvc2-naomi-dc` root directory."""
    if start is not None and (start / "data").is_dir() and (start / "include" / "fighter.h").exists():
        return start
    here = Path(__file__).resolve()
    for p in [here.parent.parent.parent, Path.cwd(), Path.cwd() / "mvc2-naomi-dc"]:
        if (p / "data").is_dir() and (p / "include" / "fighter.h").exists():
            return p
    raise FileNotFoundError("Could not locate mvc2-naomi-dc repository root.")


# Colors for each hitbox slot
BOX_COLORS: Dict[str, Tuple[str, str]] = {
    "atck_box": ("#ff3b30", "Attack Box 1"),
    "atck_box2": ("#ff9500", "Attack Box 2 / Throw"),
    "body_box0": ("#3898ff", "Hurtbox 0 (Head)"),
    "body_box1": ("#00c7be", "Hurtbox 1 (Torso)"),
    "body_box2": ("#2b6cb0", "Hurtbox 2 (Legs)"),
    "body_box3": ("#5ac8fa", "Hurtbox 3 (Extra)"),
    "catch_box": ("#34c759", "Throw Hurtbox"),
    "push_box": ("#ffd60a", "Pushbox"),
}

BOX_SLOT_ORDER = [
    "atck_box",
    "atck_box2",
    "body_box0",
    "body_box1",
    "body_box2",
    "body_box3",
    "catch_box",
    "push_box",
]

# atck_box2 with bit 15 set is a throw / proximity / counter box, never an attack hitbox (src/hit.c:91).
THROW_PROX_LABEL = "atck_box2 (THROW/PROX 0x8000, not a hitbox)"
THROW_PROX_CANVAS_LABEL = "THROW/PROX 0x8000 (not a hitbox)"

# Timeline marker colours
TL_INVULN_COLOR = "#00e5ff"  # top bar: the frame has no hurtbox
TL_SPAWN_COLOR = "#ffd60a"  # diamond: ftype & 0x80, a projectile / effect spawns here
TL_THROW_COLOR = "#e040fb"  # bottom bar: atck_box2 & 0x8000 (throw / proximity box)

FRAME_TYPE_SPAWN = 0x80  # CGFrame.ftype bit that spawns the move's projectile


ASSIST_LEVELS = {"L": 0, "H": 1}  # atck_level: the light or heavy version of the partner's move
ASSIST_GREEK = {"alpha": "\u03b1", "beta": "\u03b2", "gamma": "\u03b3"}
SRC_DEBOUNCE_MS = 500  # a spinbox applies this long after its last click

LIVE_COLS = ("st", "act", "rec", "hit", "blk")  # the frame data columns of the movelist page
LIVE_DEBOUNCE_MS = 150  # an edit recomputes the readout this long after the last change
LIVE_DIFF_BG = "#ffb3b3"  # a column where [C] differs from [M]


def _parse_int(text: str) -> Optional[int]:
    """A whole number as typed: decimal ("007" is 7) or with a 0x / 0b prefix; None when it is not one."""
    s = text.strip()
    for base in (10, 0):
        try:
            return int(s, base)
        except ValueError:
            continue
    return None


def _parse_float(text: str) -> Optional[float]:
    """A number as typed (a comma works as the point); None when it is not a finite one."""
    try:
        v = float(text.strip().replace(",", "."))
    except ValueError:
        return None
    return v if math.isfinite(v) else None


class _ChoiceModel:
    """The list behind a choice the move tree replaced (Category, Action / State, Move): the part of the ttk.Combobox
    interface the editor's handlers use, with no widget. `current(i)` also sets the linked variable, as a combobox does."""

    def __init__(self, var: Optional[tk.StringVar] = None, values: Optional[List[str]] = None) -> None:
        self.var = var
        self._values: List[str] = list(values or [])
        self._idx = -1

    def configure(self, cnf: Optional[dict] = None, **kw) -> None:
        opts = dict(cnf or {}, **kw)
        if "values" in opts:
            self._values = list(opts["values"])
            self._idx = -1

    config = configure

    def cget(self, key: str):
        if key == "values":
            return tuple(self._values)
        raise KeyError(key)

    def current(self, index: Optional[int] = None) -> int:
        if index is None:
            if 0 <= self._idx < len(self._values) and (self.var is None or self.var.get() == self._values[self._idx]):
                return self._idx
            if self.var is not None and self.var.get() in self._values:
                return self._values.index(self.var.get())
            return -1
        if 0 <= index < len(self._values):
            self._idx = index
            if self.var is not None:
                self.var.set(self._values[index])
        return self._idx


class ScrollableFrame(ttk.Frame):
    """Reusable vertical scrollable container for property panels."""

    def __init__(self, parent: tk.Widget, **kwargs) -> None:
        super().__init__(parent, **kwargs)
        self.canvas = tk.Canvas(self, highlightthickness=0, borderwidth=0)
        self.vbar = ttk.Scrollbar(self, orient="vertical", command=self.canvas.yview)
        self.inner = ttk.Frame(self.canvas)
        self.inner.bind(
            "<Configure>",
            lambda _e: self.canvas.configure(scrollregion=self.canvas.bbox("all")),
        )
        self._win_id = self.canvas.create_window((0, 0), window=self.inner, anchor="nw")
        self.canvas.configure(yscrollcommand=self.vbar.set)
        self._track_after: Optional[str] = None
        self._tracked_w = 0
        self.canvas.bind("<Configure>", self._on_canvas_configure)
        self.canvas.pack(side="left", fill="both", expand=True)
        self.vbar.pack(side="right", fill="y")

        # Mouse wheel scrolling when pointer is over the panel
        self.inner.bind("<Enter>", lambda _e: self._bind_wheel(True))
        self.inner.bind("<Leave>", lambda _e: self._bind_wheel(False))

    def _on_canvas_configure(self, event: tk.Event) -> None:
        """Make the inner frame as wide as the canvas. Resizing the inner frame re-lays-out and repaints every widget in
        it (over a second on a full page), and dragging the window edge sends dozens of resizes; so the first width is
        applied at once and later ones wait until the drag pauses."""
        self._want_w = event.width
        if self._tracked_w == 0:
            self._apply_width()
            return
        if self._track_after is not None:
            self.after_cancel(self._track_after)
        self._track_after = self.after(60, self._apply_width)

    def _apply_width(self) -> None:
        self._track_after = None
        w = getattr(self, "_want_w", 0)
        if w > 0 and w != self._tracked_w:
            self._tracked_w = w
            self.canvas.itemconfigure(self._win_id, width=w)

    def recolor(self, bg: str) -> None:
        self.canvas.configure(background=bg)

    def _bind_wheel(self, bind: bool) -> None:
        if bind:
            self.canvas.bind_all("<MouseWheel>", self._on_mousewheel)
        else:
            self.canvas.unbind_all("<MouseWheel>")

    def _on_mousewheel(self, event) -> None:
        delta = -1 if event.delta > 0 else 1
        self.canvas.yview_scroll(delta * 3, "units")


@dataclass
class _EditorSnapshot:
    """Deep snapshot of mutable character + code-table data for Undo/Redo and Discard Action."""

    sequences: Dict[str, List]
    frame_boxes: List[FrameBox]
    hit_boxes: List[HitBox]
    hit_data: List[HitData]
    bounce_rules: List[BounceRule]
    cancel_rules: List[CancelRule]
    atck_gauge_tbl: List[int]
    edited_whiffs: Dict[Tuple[str, int], Tuple[WhiffGaugeEntry, int]]
    dirty_data: bool
    dirty_src_c: bool
    bounce_dirty: bool
    cancel_dirty: bool
    normal_whiff_dirty: bool
    action_ref: Optional[Tuple[int, int]]
    frame_idx: int
    atck_no: int
    no_active_hit_data: bool
    box_slot: str
    src_ops: Tuple[SrcOp, ...] = ()  # the staged assist / entry / timer edits (src_stage.py)
    overrides: Optional[dict] = None  # the working copy of move_overrides/char_XX.json (override_edit.py)


class MoveEditorApp(KeyActionsMixin, CharacterPanelMixin):
    """Main Move Property, State/Animation & Interactive Hitbox Editor window."""

    def __init__(self, root: tk.Tk, repo_root: Path) -> None:
        self.root = root
        self.repo_root = repo_root
        self.backup_mgr = BackupManager(repo_root)
        self.git_mgr = GitManager(repo_root)

        self.root.title("UMvSC2 Move Property & Hitbox Editor (mvc2-naomi-dc)")
        self.root.geometry("1580x940")
        self.root.minsize(1200, 740)

        # Data state
        self.char_id: int = 0x00
        self.palette_idx: int = 0
        self.form_idx: int = 0  # index into pl_dat.form_labels(char_id); 0 is the normal form
        self.char_data: Optional[CharSourceData] = None
        self.char_catalog: Optional[CharCatalog] = None
        self.pl_archive: Optional[PlDatArchive] = None
        self.bounce_rules: List[BounceRule] = parse_bounce_rules(repo_root)
        self.cancel_rules: List[CancelRule] = parse_cancel_rules(repo_root)
        self.chain_tables: Dict[str, List[int]] = {}
        self.plain_redirect: Dict[Tuple[int, int], Tuple[int, int]] = {}  # animation a plain normal really plays -> the catalog's (group, level)
        self.atck_gauge_tbl, _ = parse_atck_gauge_tbl(repo_root)

        self.filtered_actions: List[ActionEntry] = []  # the selectable rows of the Action / State list, in list order
        self._action_rows: List[ActionRow] = []  # every row of it, the move headers included
        self._state_links: Dict[Tuple[int, int], Tuple[str, str]] = {}  # ternary-target links (state_groups.ternary_links)
        self.current_action: Optional[ActionEntry] = None
        self.current_seq: Optional[CharSequence] = None
        self.current_move: Optional[MoveEntry] = None
        # The Move dropdown lists the movelist page's moves (EditorMove); current_move is the catalog move behind one
        self.editor_moves: List[EditorMove] = []
        self._live_after_id: Optional[str] = None
        self.src_stage: Optional[SrcStage] = None  # staged assist / entry / timer edits of the loaded character
        # move_overrides/char_XX.json: the working copy the Movelist Page section edits, and the copy last read/written
        self.overrides: dict = {}
        self._overrides_saved: dict = {}
        self.ov_vars: Dict[str, tk.StringVar] = {}
        self.ov_flags: Dict[str, tk.BooleanVar] = {}
        self.ov_widgets: Dict[str, object] = {}
        self._ov_loading: bool = False  # True while the panel is being filled (its widgets' events are not edits)
        self.assist_widgets: Dict[str, Dict[str, object]] = {}
        self.timer_vars: Dict[str, tk.StringVar] = {}
        self._src_after: Dict[str, str] = {}
        self.live_c: Optional["gm.Row"] = None  # the selected move's computed row (None: no move, or an assist)
        self.live_m: Optional["gm.Measured"] = None
        self.live_diff: Set[str] = set()  # the columns where [C] differs from [M]
        self.current_editor_move: Optional[EditorMove] = None
        self._move_dd: List[Tuple[str, object]] = []  # per dropdown row: ("none"|"head"|"move"|"other", payload)
        self.current_version_key: str = "*"
        self.current_frame_idx: int = 0
        self.current_tick_in_frame: int = 0
        self.current_atck_no: int = 0
        self.no_active_hit_data: bool = False

        # Dirty flags & Undo/Redo
        self.dirty_data: bool = False
        self.dirty_src_c: bool = False
        self.edited_whiffs: Dict[Tuple[str, int], Tuple[WhiffGaugeEntry, int]] = {}
        self.bounce_dirty: bool = False
        self.cancel_dirty: bool = False
        self.normal_whiff_dirty: bool = False
        self.undo_stack: List[_EditorSnapshot] = []
        self.redo_stack: List[_EditorSnapshot] = []
        self.saved_baseline: Optional[_EditorSnapshot] = None
        self._drag_pre_snapshot: Optional[_EditorSnapshot] = None
        self._drag_moved: bool = False
        self._test_proc: Optional[subprocess.Popen] = None
        self._test_backup: Optional[Tuple[List[Tuple[Path, Path]], tempfile.TemporaryDirectory]] = None
        self._test_ml_backup: Optional[_ed.MlBackup] = None  # the game folder's char_XX.ml while Test in Game shows the edited page
        # "Measure & Update Movelist": the worker thread only puts ("line", text) / ("done", ok, msg) on the queue
        self._measure_thread: Optional[threading.Thread] = None
        self._measure_pending = False  # a measurement was started and its result has not been shown yet
        self._measure_queue: "queue.Queue[Tuple]" = queue.Queue()
        self._measure_char: int = 0x00

        # Playback state
        self.is_playing: bool = False
        self._play_after_id: Optional[str] = None
        self._tick_accum: float = 0.0
        self._last_play_time: float = 0.0

        # Canvas & interactive hitbox editing state
        self.sprite_cache: Dict[Tuple[int, int, bool, int, float, float], tk.PhotoImage] = {}
        self.origin_px_x: float = 280.0
        self.origin_px_y: float = 380.0
        self.selected_box_slot: str = "atck_box"
        self.selected_push_stance: int = 0  # 0=Stand, 1=Crouch, 2=Air, 3=Down
        self.box_screen_rects: Dict[str, Tuple[float, float, float, float]] = {}
        self._drag_mode: Optional[str] = None  # "move", "n", "s", "e", "w", "nw", "ne", "sw", "se", "pan"
        self._drag_start_px: Tuple[float, float] = (0.0, 0.0)
        self._drag_orig_dots: Tuple[float, float, float, float] = (0.0, 0.0, 0.0, 0.0)  # (left, top, right, bottom)
        self._drag_pan_origin: Tuple[float, float] = (0.0, 0.0)
        self._drag_cloned_done: bool = False

        # Theme first: the widgets read its colours as they are made
        self.theme = Theme(root)
        self._scrollers: List[ScrollableFrame] = []
        self._menu_items: Dict[str, Tuple[tk.Menu, int]] = {}
        self._key_handlers: Dict[str, Callable[[], None]] = {}
        self._init_key_state()
        self._menu_keys: Set[str] = set()  # the keymap ids that have a menu entry showing their accelerator
        self.state_path: Optional[Path] = None  # where the remembered state lives: run_gui sets it, tests leave it unset
        self._saved_sashes: Dict[str, int] = {}
        self._refreshing_hit_row = False
        self._folded_groups: Set[str] = set()  # the frame-field groups folded shut (remembered in editor_state.json)
        self.frame_groups: Dict[str, FoldGroup] = {}
        self._rebuild_thread: Optional[threading.Thread] = None
        self._rebuild_pending = False  # a rebuild was started and its result has not been shown yet
        self._rebuild_queue: "queue.Queue[Tuple]" = queue.Queue()
        self._bg_t0: float = 0.0  # when the running long command started
        self._em_by_key: Dict[str, EditorMove] = {}
        self._cat_by_key: Dict[str, MoveEntry] = {}
        self._tree_prefer: Optional[str] = None
        self._live_default_bg: str = self.theme.c["field_bg"]

        # Tk variables (initialized before building UI)
        self._init_vars()
        # The Category / Action / Move boxes became the move tree; these keep their lists for the handlers
        cat_vals = ["All Categories"] + [f"{g:02d}: {sym} ({desc})" for g, sym, desc in ANIM_GROUPS]
        self.cb_cat = _ChoiceModel(self.var_category, cat_vals)
        self.cb_cat.current(0)
        self.cb_action = _ChoiceModel(self.var_action)
        self.cb_move = _ChoiceModel(self.var_move)
        self.cb_version = _ChoiceModel(self.var_version)  # the tree's version rows pick it (`_on_version_selected`)
        self.cb_atck = _ChoiceModel(self.var_atck)  # the tree's hit rows and the Hit row box pick it (`_select_atck_no`)
        self._build_ui()
        self._bind_shortcuts()
        self.theme.listen(self._on_theme)
        self._on_theme(self.theme)
        self.root.bind("<FocusIn>", self._on_root_focus_in, add="+")
        self.load_char(0x00)
        self.root.protocol("WM_DELETE_WINDOW", self._on_close)

    # ------------------------------------------------------------------
    # Variable setup
    # ------------------------------------------------------------------

    def _init_vars(self) -> None:
        self.var_char = tk.StringVar()
        self.var_palette = tk.StringVar(value="Color 1 (LP)")
        self.var_form = tk.StringVar(value="")
        self.var_category = tk.StringVar(value="All Categories")
        self.var_action = tk.StringVar()
        self.var_move = tk.StringVar(value="(All / None)")
        self.var_version = tk.StringVar(value="All versions")
        self.var_sync_action_hit = tk.BooleanVar(value=True)
        self.var_update_ml = tk.BooleanVar(value=False)
        self.var_atck = tk.StringVar()
        self.var_hit_row = tk.StringVar(value="0")
        self.var_move_timing = tk.StringVar(value="Select a Move to see chained states and code timers.")
        self.var_move_notes = tk.StringVar(value="")
        self.var_live_props = tk.StringVar(value="")
        self.var_live_measured = tk.StringVar(value="")
        self.var_live_recipe = tk.StringVar(value="")

        # Viewer options
        self.var_zoom = tk.IntVar(value=3)
        self.var_aspect_43 = tk.BooleanVar(value=True)
        self.var_face_right = tk.BooleanVar(value=True)
        self.var_show_traj = tk.BooleanVar(value=True)
        self.var_show_range = tk.BooleanVar(value=False)
        self.var_clone_shared = tk.BooleanVar(value=True)
        self.var_show_layer: Dict[str, tk.BooleanVar] = {
            slot: tk.BooleanVar(value=True) for slot in BOX_SLOT_ORDER
        }

        # Playback options
        self.var_loop = tk.BooleanVar(value=True)
        self.var_speed = tk.DoubleVar(value=1.0)
        self.var_frame_status = tk.StringVar(value="Frame 0/0 | Tick 0/0")
        self.var_timing_summary = tk.StringVar(value="Startup: - | Active: - | Recovery: - | Total: -")

        # Frame Inspector (CG_FRAME)
        self.var_fr_ctr = tk.IntVar(value=1)
        self.var_fr_spr = tk.IntVar(value=0)
        self.var_fr_box = tk.IntVar(value=0)
        self.var_fr_atk = tk.BooleanVar(value=False)
        self.var_fr_ate = tk.BooleanVar(value=False)
        self.var_fr_ng = tk.BooleanVar(value=False)
        self.var_fr_flag1 = tk.IntVar(value=0)
        self.var_fr_se = tk.IntVar(value=0)
        self.var_fr_zoom = tk.IntVar(value=0)
        self.var_fr_prio = tk.IntVar(value=0)
        self.var_fr_shadow = tk.IntVar(value=0)
        self.var_fr_prm = tk.IntVar(value=0)
        self.var_fr_type = tk.IntVar(value=0)
        self.var_fr_spawn = tk.BooleanVar(value=False)  # mirrors bit 0x80 of var_fr_type
        self.var_flag1_text = tk.StringVar(value="flag1 → atck")
        self.var_fr_flag2 = tk.IntVar(value=0)
        self.var_fr_rival = tk.IntVar(value=0)

        # Selected HitBox inspector
        self.var_hb_slot = tk.StringVar(value="atck_box")  # slot key (BOX_SLOT_ORDER); the combobox shows var_hb_slot_disp
        self.var_hb_slot_disp = tk.StringVar(value="atck_box")
        self.var_hb_slot_note = tk.StringVar(value="")
        self.var_hb_id = tk.IntVar(value=0)
        self.var_hb_x = tk.IntVar(value=0)
        self.var_hb_w = tk.IntVar(value=0)
        self.var_hb_y = tk.IntVar(value=0)
        self.var_hb_h = tk.IntVar(value=0)
        self.var_hb_throw_bit = tk.BooleanVar(value=False)
        self.var_hb_body3_type = tk.StringVar(value="0x0000 (Type 4)")
        self.var_hb_lift_on = tk.BooleanVar(value=False)
        self.var_hb_lift = tk.IntVar(value=0)
        self.var_hb_lift_note = tk.StringVar(value="")
        self.var_hb_push_stance = tk.StringVar(value="0: Stand (252)")
        self.var_hb_share_info = tk.StringVar(value="")

        # Move Properties (HIT_DATA + Bounce + Whiff)
        self.var_hd_comment = tk.StringVar(value="")
        self.var_hd_summary = tk.StringVar(value="")
        self.var_hd_damage = tk.IntVar(value=0)
        self.var_hd_chip_info = tk.StringVar(value="Chip: 0")
        self.var_hd_special = tk.BooleanVar(value=False)
        self.var_hd_hyper = tk.BooleanVar(value=False)
        self.var_hd_cls40 = tk.BooleanVar(value=False)
        self.var_hd_cls80 = tk.BooleanVar(value=False)

        self.var_hd_no_chip = tk.BooleanVar(value=False)
        self.var_hd_no_weight = tk.BooleanVar(value=False)
        self.var_hd_no_scale = tk.BooleanVar(value=False)
        self.var_hd_no_combo = tk.BooleanVar(value=False)
        self.var_hd_no_ko = tk.BooleanVar(value=False)
        self.var_hd_black_combo = tk.BooleanVar(value=False)
        self.var_hd_aerial_fin = tk.BooleanVar(value=False)

        self.var_hd_shc = tk.IntVar(value=0)
        self.var_hd_shc_nogauge = tk.BooleanVar(value=False)
        self.var_hd_meter_info = tk.StringVar(value="")
        self.var_whiff_normal = [tk.IntVar(value=v) for v in self.atck_gauge_tbl[:4]]
        self.var_whiff_sp_amt = tk.IntVar(value=0)
        self.var_whiff_sp_label = tk.StringVar(value="No special whiff call matched")

        self.var_hd_guard = tk.StringVar(value=GUARD_TYPE_NAMES[0])
        self.var_hd_strength = tk.StringVar(value=STRENGTH_LEVEL_NAMES[0x10])
        self.var_hd_k_low = tk.BooleanVar(value=False)
        self.var_hd_k_back_max = tk.BooleanVar(value=False)
        self.var_hd_element = tk.StringVar(value=ELEMENT_NAMES[0])

        self.var_hd_hit_stop = tk.IntVar(value=0)
        self.var_hd_guard_time = tk.IntVar(value=0)
        self.var_hd_guard_time_eff = tk.StringVar(value="")
        self.var_hd_sandbag_time = tk.IntVar(value=0)
        self.var_hd_sleep_time = tk.IntVar(value=0)
        self.var_hd_catch_ng = tk.IntVar(value=0)
        self.var_hd_piyo = tk.IntVar(value=0)
        self.var_hd_hit_cnt = tk.IntVar(value=0)
        self.var_hd_jug = tk.IntVar(value=0)
        self.var_hd_abyss_jug = tk.IntVar(value=0)

        self.var_hd_kd_preset = tk.StringVar(value="Select preset to apply...")
        self.var_hd_dm_no = tk.StringVar(value=DM_TYPE_NAMES[0][0])
        self.var_hd_dm_desc = tk.StringVar(value="")
        self.var_hd_fly_screen = tk.BooleanVar(value=False)
        self.var_hd_no_vec = tk.BooleanVar(value=False)
        self.var_hd_no_zu = tk.BooleanVar(value=False)
        self.var_hd_power = tk.IntVar(value=0)
        self.var_hd_vector = tk.IntVar(value=0)
        self.var_hd_physics_detail = tk.StringVar(value="")

        # Bounce variables
        self.var_bounce_prop = tk.StringVar(value=f"0: {BOUNCE_PROP_NAMES[0][1]} ({BOUNCE_PROP_NAMES[0][2]})")
        self.var_bounce_need_air = tk.BooleanVar(value=True)
        self.var_bounce_no_fly = tk.BooleanVar(value=True)
        self.var_bounce_height = tk.StringVar(value="0.0")

        # Cancel options variables
        self.var_cancel_status = tk.StringVar(value="Cancel Options: -")
        self.var_cancel_jump = tk.BooleanVar(value=False)
        self.var_cancel_special = tk.BooleanVar(value=False)
        self.var_cancel_hyper = tk.BooleanVar(value=False)

        # Presentation & AI
        self.var_hd_mark = tk.IntVar(value=0)
        self.var_hd_se = tk.IntVar(value=0)
        self.var_hd_score = tk.IntVar(value=4)
        self.var_hd_range = tk.IntVar(value=0x60)
        self.var_hd_cpu_ans = tk.IntVar(value=0)
        self.var_hd_rbox1 = tk.IntVar(value=0)
        self.var_hd_rbox2 = tk.IntVar(value=0)
        self.var_hd_unk13 = tk.IntVar(value=0)
        self.var_hd_unk15 = tk.IntVar(value=0)
        self.var_hd_unk1a0 = tk.IntVar(value=0)
        self.var_hd_unk1a1 = tk.IntVar(value=0)

        self.var_status = tk.StringVar(value="Ready.")
        self.var_theme = tk.StringVar(value=self.theme.mode)
        self._suppress_callbacks = False

    # ------------------------------------------------------------------
    # UI Construction
    # ------------------------------------------------------------------

    # ------------------------------------------------------------------
    # Keyboard (every key is in keymap.KEYS; the handlers are named here)
    # ------------------------------------------------------------------

    def _key_actions(self) -> Dict[str, Callable[[], None]]:
        return {
            "undo": self.undo,
            "redo": self.redo,
            "redo_alt": self.redo,
            "save": self.save_all,
            "test_game": self.test_in_game,
            "pane_next": lambda: self._cycle_pane(1),
            "pane_prev": lambda: self._cycle_pane(-1),
            "play": self.toggle_play,
            "frame_back": self.prev_frame,
            "frame_fwd": self.next_frame,
            "frame_first": self.first_frame,
            "frame_last": self.last_frame,
            "state_prev": lambda: self._step_state(-1),
            "state_next": lambda: self._step_state(1),
            "reload": lambda: self.load_char(self.char_id, prompt_dirty=True),
            "rebuild": self._on_rebuild_exe,
            "measure": self.measure_movelist,
            "dup_frame": self._duplicate_current_frame,
            "del_frame": self._delete_current_frame,
            "find": self.key_find,
            "goto": self.key_goto,
            "insp_next": self.key_inspector_next,
            "insp_prev": self.key_inspector_prev,
            "help": self.key_help,
            "tree_pick": self.key_tree_pick,
            "tree_fold": self.key_tree_fold,
            "tree_unfold": self.key_tree_unfold,
            "box_next": self.key_box_next,
            "box_prev": self.key_box_prev,
            "box_move": self.key_box_move,
            "box_resize": self.key_box_resize,
            "box_delete": self.key_box_delete,
            "box_add": self.key_box_add,
            "layer_toggle": self.key_layer,
            "zoom_in": self.key_zoom_in,
            "zoom_out": self.key_zoom_out,
            **{f"ws_{n}": self.key_workspace_n(n) for n in range(1, 6)},
        }

    # Keys that a text or number field also binds for itself (Tk's emacs-style Ctrl+F / Ctrl+B / Ctrl+P / Ctrl+D, the
    # notebook's and the text box's Ctrl+Tab): the field's own binding would run first, so the editor's command is bound
    # on those widget classes too. Ctrl+D / Ctrl+Delete are "nofield" keys: a field keeps them.
    _CLASS_OVERRIDES = {
        "find": ("Entry", "TEntry", "Spinbox", "TSpinbox", "TCombobox", "Text"),
        "goto": ("Entry", "TEntry", "Spinbox", "TSpinbox", "TCombobox", "Text"),
        "rebuild": ("Entry", "TEntry", "Spinbox", "TSpinbox", "TCombobox", "Text"),
        "insp_next": ("Text", "TNotebook"),
        "insp_prev": ("Text", "TNotebook"),
    }

    def _bind_shortcuts(self) -> None:
        actions = self._key_actions()
        self._key_handlers = actions
        scoped = {"canvas": self.canvas, "tree": self.move_tree.view}  # these keys act only with focus on that widget
        for key in keymap.KEYS:
            if key.id not in actions:
                continue
            for seq in key.seqs:
                handler = lambda e, k=key: self._on_key_event(e, k)  # noqa: E731
                widget = scoped.get(key.scope)
                if widget is not None:
                    widget.bind(seq, handler, add="+")
                    continue
                self.root.bind_all(seq, handler)
                for cls in self._CLASS_OVERRIDES.get(key.id, ()):
                    self.root.bind_class(cls, seq, handler)  # replaces the class default: a "+" script would follow its `break`

        def _step_combobox(event, delta: int):
            w = event.widget
            if not isinstance(w, ttk.Combobox):
                return None
            try:
                popdown = w.tk.call("ttk::combobox::PopdownWindow", w)
                if int(w.tk.call("winfo", "ismapped", popdown)):
                    return None  # let open dropdown navigate normally
            except Exception:
                pass
            vals = w.cget("values")
            if not vals:
                return "break"
            cur = w.current()
            if cur < 0:
                nxt = 0
            else:
                nxt = max(0, min(len(vals) - 1, cur + delta))
            if nxt != cur:
                w.current(nxt)
                w.event_generate("<<ComboboxSelected>>")
            return "break"

        self.root.bind_class("TCombobox", "<Up>", lambda e: _step_combobox(e, -1))
        self.root.bind_class("TCombobox", "<Down>", lambda e: _step_combobox(e, 1))

    @staticmethod
    def _widget_class(widget) -> Optional[str]:
        try:
            return widget.winfo_class()
        except (tk.TclError, AttributeError):
            return None

    def _on_key_event(self, event, key: "keymap.Key") -> Optional[str]:
        """Run the command of a key when its scope allows it where the focus is. "break" when it ran, so the widget
        under the focus does not also act on the key (a text box and a number field keep their own keys)."""
        if not keymap.applies(key, self._widget_class(getattr(event, "widget", None))):
            return None
        state = int(getattr(event, "state", 0) or 0)
        if key.scope in ("canvas", "tree") and state & 0x4 and not any("Control" in q for q in key.seqs):
            return None  # Ctrl+Tab, Ctrl+1 ... belong to the global key, not to the plain key under it
        fn = self._key_handlers.get(key.id)
        if fn is None:
            return None
        self._key_ctx = (str(getattr(event, "keysym", "") or ""), state)
        try:
            fn()
        finally:
            self._key_ctx = ("", 0)
        return "break"

    def press_key(self, spec: str, widget=None, state: int = 0) -> bool:
        """What pressing a key does with the focus in `widget` (the canvas by default): the same path as a real key
        press, for tests and scripts. `spec` is a keysym ("Left", "space") or a full Tk sequence ("<Alt-Left>",
        "<Control-Tab>"); `state` adds modifiers the spec does not name (1 = Shift, 4 = Control). True when a command ran."""
        w = widget if widget is not None else self.canvas
        where = "canvas" if w is self.canvas else "tree" if w is self.move_tree.view else None
        for key in keymap.KEYS:
            if key.id not in self._key_handlers or (key.scope in ("canvas", "tree") and key.scope != where):
                continue
            for seq in key.seqs:
                if seq in (spec, f"<{spec}>", f"<Key-{spec}>"):
                    parts = seq.strip("<>").split("-")
                    st = state | (1 if "Shift" in parts[:-1] else 0) | (4 if "Control" in parts[:-1] else 0)
                    ev = type("KeyEvent", (), {"widget": w, "keysym": parts[-1], "state": st})()
                    return self._on_key_event(ev, key) == "break"
        return False

    def _panes(self) -> List[Tuple[str, tk.Misc, tk.Misc]]:
        """The four panes F6 cycles: (name, container, the widget that takes the focus)."""
        return [
            ("tree", self._pane_tree, self.move_tree.view),
            ("canvas", self._pane_centre, self.canvas),
            ("inspector", self._pane_inspector, self.insp),
            ("timeline", self._pane_dock, self.timeline),
        ]

    def _current_pane(self) -> int:
        try:
            w = self.root.focus_get()
        except (KeyError, tk.TclError):
            w = None
        panes = self._panes()
        while w is not None:
            for i, (_n, box, _t) in enumerate(panes):
                if w is box:
                    return i
            w = getattr(w, "master", None)
        return -1

    def _cycle_pane(self, delta: int) -> None:
        if str(self.workspaces.select()) != str(self.ws_move):
            self.workspaces.select(self.ws_move)
            self._panes()[0][2].focus_set()
            return
        panes = self._panes()
        cur = self._current_pane()
        nxt = 0 if cur < 0 else (cur + delta) % len(panes)
        panes[nxt][2].focus_set()
        self.set_status(f"Focus: {panes[nxt][0]} pane.")

    def _step_state(self, delta: int) -> None:
        """[ and ]: the previous / next state of the selected move (of the Action / State list when no move is selected)."""
        if not self.char_data or self.current_action is None:
            return
        cur = (self.current_action.group, self.current_action.anim_idx)
        refs: List[Tuple[int, int]] = []
        if self.current_move is not None:
            air = _ed.move_air(self.current_move, self.current_editor_move)
            states = self.current_move.states_for(self.current_version_key, air, vc=True) or self.current_move.states  # the states a Variable Counter plays are in the list
            refs = [s.ref for s in states]
        elif self.current_editor_move is not None:
            refs = [(g, a) for g, a, _eff in self.current_editor_move.states]
        if cur not in refs:
            refs = [(a.group, a.anim_idx) for a in self.filtered_actions]
        if cur not in refs:
            return
        nxt = refs[max(0, min(len(refs) - 1, refs.index(cur) + delta))]
        if nxt != cur:
            self._jump_to_state(nxt[0], nxt[1], sync_hit=self.var_sync_action_hit.get())

    def _wire_field(self, w, var: tk.Variable, apply: Callable[[], None], lo: Optional[int] = None,
                    hi: Optional[int] = None, name: str = "", real: bool = False) -> None:
        """One behaviour for every number or text field: it applies on Enter and when it loses the focus, Escape puts
        the text back, Shift+Up / Shift+Down step a number by 10, and a value that cannot be used turns the field red
        with the reason in the status bar (nothing is applied until it is usable). `real` makes it a decimal number (Shift
        steps it by 1.0, the arrows by the spinbox's own increment)."""
        numeric = lo is not None and hi is not None
        parse = _parse_float if real else _parse_int
        label = name or "Value"
        state: Dict[str, Optional[str]] = {"orig": None}

        def check(text: str) -> Optional[str]:
            if not numeric:
                return None
            v = parse(text)
            if v is None:
                return f"{label}: '{text.strip()}' is not {'a number' if real else 'a whole number'} (use {lo:g} to {hi:g})."
            if not lo <= v <= hi:  # type: ignore[operator]
                return f"{label}: {v} is outside {lo} to {hi}."
            return None

        def set_invalid(bad: bool) -> None:
            try:
                w.state(["invalid"] if bad else ["!invalid"])
            except (tk.TclError, AttributeError):
                pass

        def commit(trigger: str) -> None:
            text = w.get()
            if trigger == "focusout" and state["orig"] is not None and text == state["orig"]:
                return  # nothing was typed
            reason = check(text)
            if reason:
                set_invalid(True)
                self.set_status(reason)
                return
            set_invalid(False)
            state["orig"] = text
            apply()

        def on_focus_in(_e) -> None:
            state["orig"] = w.get()

        def on_escape(_e) -> Optional[str]:
            if state["orig"] is None:
                return None
            var.set(state["orig"])
            set_invalid(False)
            return "break"

        def step(_e, delta: int) -> str:
            cur = parse(w.get())
            if cur is None:
                cur = lo  # type: ignore[assignment]
            if real:
                var.set(f"{max(lo, min(hi, round(cur + delta / 10, 6))):g}")  # type: ignore[type-var,arg-type]
            else:
                var.set(max(lo, min(hi, cur + delta)))  # type: ignore[type-var,arg-type]
            commit("enter")
            return "break"

        def on_write(*_a) -> None:
            try:
                if check(w.get()) is None:
                    set_invalid(False)
            except tk.TclError:
                pass

        w.bind("<FocusIn>", on_focus_in, add="+")
        w.bind("<Return>", lambda _e: commit("enter"), add="+")
        w.bind("<KP_Enter>", lambda _e: commit("enter"), add="+")
        w.bind("<FocusOut>", lambda _e: commit("focusout"), add="+")
        w.bind("<Escape>", on_escape, add="+")
        if numeric:
            w.bind("<Shift-Up>", lambda e: step(e, 10), add="+")
            w.bind("<Shift-Down>", lambda e: step(e, -10), add="+")
            var.trace_add("write", on_write)
        if isinstance(w, ttk.Spinbox):  # an arrow click applies the same way, and counts as the text being applied
            w.configure(command=lambda: commit("spin"))
        w._mv_commit = commit  # type: ignore[attr-defined]  # tests and scripts apply a field like Enter would
        # what the key bindings run, for tests (a withdrawn window has no focus to send key events to)
        w._mv_focus_in = lambda: on_focus_in(None)  # type: ignore[attr-defined]
        w._mv_escape = lambda: on_escape(None)  # type: ignore[attr-defined]
        w._mv_step = lambda delta: step(None, delta)  # type: ignore[attr-defined]

    # ------------------------------------------------------------------
    # Theme
    # ------------------------------------------------------------------

    def _on_theme(self, th: Theme) -> None:
        """Re-colour what the ttk styles do not reach: the canvases, the plain Tk widgets, the tooltips, the tree."""
        c = th.c
        _tip.set_tip_colors(c["tip_bg"], c["tip_fg"])
        self._live_default_bg = c["field_bg"]
        if not hasattr(self, "canvas"):
            return
        self.canvas.configure(bg=c["canvas_bg"], highlightbackground=c["canvas_bg"], highlightcolor=c["focus"])
        self.timeline.configure(bg=c["tl_bg"], highlightbackground=c["tl_edge"], highlightcolor=c["focus"])
        for sf in self._scrollers:
            sf.recolor(c["bg"])
        th.recolor(self.root)
        self.move_tree.apply_theme(th)
        self.var_theme.set(th.mode)
        if self.char_data is None:
            return
        try:
            self._refresh_live_readout()
            self._refresh_timeline()
            self._redraw_canvas()
        except tk.TclError:
            pass

    def set_theme(self, mode: str) -> None:
        """View > Theme: follow Windows, or force light or dark."""
        self.theme.set_mode(mode)
        self.set_status(f"Theme: {'follow Windows (' + ('dark' if self.theme.dark else 'light') + ')' if mode == 'follow' else mode}.")

    def _on_root_focus_in(self, event) -> None:
        if event.widget is self.root:
            self.theme.refresh()

    # ------------------------------------------------------------------
    # UI Construction
    # ------------------------------------------------------------------

    def _mcmd(self, menu: tk.Menu, name: str, label: str, command: Callable[[], None], key_id: str = "",
              accel: Optional[str] = None) -> None:
        """A menu entry. `key_id` names its keymap entry, which supplies the accelerator shown; `accel` replaces that text
        for an item that stands for one of several sequences of the same key (the four arrows, the eight layers)."""
        text = accel if accel is not None else (keymap.accel(key_id) if key_id else "")
        menu.add_command(label=label, command=command, accelerator=text)
        self._menu_items[name] = (menu, menu.index("end"))
        if key_id:
            self._menu_keys.add(key_id)

    def _menu_state(self, name: str, enabled: bool) -> None:
        item = self._menu_items.get(name)
        if item is not None:
            item[0].entryconfigure(item[1], state="normal" if enabled else "disabled")

    def _build_menus(self) -> None:
        mb = tk.Menu(self.root)
        self.menubar = mb
        m_file = tk.Menu(mb, tearoff=False)
        self._mcmd(m_file, "save", "Save (C + BIN + backup)", self.save_all, "save")
        self._mcmd(m_file, "reload", "Reload character", lambda: self.load_char(self.char_id, prompt_dirty=True), "reload")
        m_file.add_separator()
        self._mcmd(m_file, "backups", "Backups / Restore...", self._open_backup_dialog)
        self._mcmd(m_file, "git", "Git Commit...", self._open_git_dialog)
        m_file.add_separator()
        self._mcmd(m_file, "quit", "Quit", self._on_close)
        mb.add_cascade(label="File", menu=m_file, underline=0)

        m_edit = tk.Menu(mb, tearoff=False)
        self._mcmd(m_edit, "undo", "Undo", self.undo, "undo")
        self._mcmd(m_edit, "redo", "Redo", self.redo, "redo")
        self._mcmd(m_edit, "redo_alt", "Redo (second key)", self.redo, "redo_alt")
        m_edit.add_separator()
        self._mcmd(m_edit, "dup_frame", "Duplicate Frame", self._duplicate_current_frame, "dup_frame")
        self._mcmd(m_edit, "del_frame", "Delete Frame", self._delete_current_frame, "del_frame")
        m_edit.add_separator()
        self._mcmd(m_edit, "find", "Find Move", self.key_find, "find")
        self._mcmd(m_edit, "goto", "Go to...", self.key_goto, "goto")
        m_edit.add_separator()
        self._mcmd(m_edit, "discard", "Discard Action", self.discard_selected_action)
        mb.add_cascade(label="Edit", menu=m_edit, underline=0)

        m_build = tk.Menu(mb, tearoff=False)
        self._mcmd(m_build, "test_game", "Test in Game", self.test_in_game, "test_game")
        self._mcmd(m_build, "rebuild", "Rebuild EXE", self._on_rebuild_exe, "rebuild")
        m_build.add_separator()
        self._mcmd(m_build, "measure", "Measure & Update Movelist", self.measure_movelist, "measure")
        m_build.add_checkbutton(label="Update movelist (.ml) on Save", variable=self.var_update_ml)
        mb.add_cascade(label="Build", menu=m_build, underline=0)

        m_view = tk.Menu(mb, tearoff=False)
        m_ws = tk.Menu(m_view, tearoff=False)
        for n, title in enumerate(("Move", "Character", "Assists & Timers", "Movelist", "Gauge tables"), start=1):
            self._mcmd(m_ws, f"ws_{n}", title, self.key_workspace_n(n), f"ws_{n}")
        m_view.add_cascade(label="Workspace", menu=m_ws)
        m_insp = tk.Menu(m_view, tearoff=False)
        self._mcmd(m_insp, "insp_next", "Next tab", self.key_inspector_next, "insp_next")
        self._mcmd(m_insp, "insp_prev", "Previous tab", self.key_inspector_prev, "insp_prev")
        m_view.add_cascade(label="Inspector", menu=m_insp)
        m_pane = tk.Menu(m_view, tearoff=False)
        self._mcmd(m_pane, "pane_next", "Next pane", lambda: self._cycle_pane(1), "pane_next")
        self._mcmd(m_pane, "pane_prev", "Previous pane", lambda: self._cycle_pane(-1), "pane_prev")
        m_view.add_cascade(label="Focus pane", menu=m_pane)
        m_tree = tk.Menu(m_view, tearoff=False)
        self._mcmd(m_tree, "tree_pick", "Select Move", self.key_tree_pick, "tree_pick")
        self._mcmd(m_tree, "tree_fold", "Fold Row", self.key_tree_fold, "tree_fold")
        self._mcmd(m_tree, "tree_unfold", "Unfold Row", self.key_tree_unfold, "tree_unfold")
        m_view.add_cascade(label="Move tree", menu=m_tree)
        m_play = tk.Menu(m_view, tearoff=False)
        for kid, label, fn in (
            ("play", "Play / Pause", self.toggle_play),
            ("frame_back", "Frame back", self.prev_frame),
            ("frame_fwd", "Frame forward", self.next_frame),
            ("frame_first", "First frame", self.first_frame),
            ("frame_last", "Last frame", self.last_frame),
            ("state_prev", "Previous state", lambda: self._step_state(-1)),
            ("state_next", "Next state", lambda: self._step_state(1)),
        ):
            self._mcmd(m_play, kid, label, fn, kid)
        m_view.add_cascade(label="Playback", menu=m_play)
        m_view.add_separator()
        self._mcmd(m_view, "zoom_in", "Zoom In", self.key_zoom_in, "zoom_in")
        self._mcmd(m_view, "zoom_out", "Zoom Out", self.key_zoom_out, "zoom_out")
        self._mcmd(m_view, "center", "Center View", self._center_canvas)
        m_theme = tk.Menu(m_view, tearoff=False)
        for mode, label in (("follow", "Follow Windows"), ("light", "Light"), ("dark", "Dark")):
            m_theme.add_radiobutton(label=label, value=mode, variable=self.var_theme, command=lambda m=mode: self.set_theme(m))
        m_view.add_cascade(label="Theme", menu=m_theme)
        mb.add_cascade(label="View", menu=m_view, underline=0)

        m_box = tk.Menu(mb, tearoff=False)
        self._mcmd(m_box, "box_next", "Next Box", self.key_box_next, "box_next")
        self._mcmd(m_box, "box_prev", "Previous Box", self.key_box_prev, "box_prev")
        self._mcmd(m_box, "box_add", "Add Box", self.key_box_add, "box_add")
        self._mcmd(m_box, "box_delete", "Remove Box", self.key_box_delete, "box_delete")
        m_box.add_separator()
        m_mv = tk.Menu(m_box, tearoff=False)
        m_rs = tk.Menu(m_box, tearoff=False)
        for sym, word, d in (("Left", "left", (-1, 0)), ("Right", "right", (1, 0)), ("Up", "up", (0, -1)), ("Down", "down", (0, 1))):
            self._mcmd(m_mv, f"box_move_{sym}", f"Move {word}", lambda d=d: self._nudge_box(d[0], d[1], 0, 0, "move"),
                       "box_move", keymap.seq_for("box_move", sym))
            what = {"Left": "Narrow", "Right": "Widen", "Up": "Shorten", "Down": "Heighten"}[sym]
            self._mcmd(m_rs, f"box_resize_{sym}", what, lambda d=d: self._nudge_box(0, 0, d[0], d[1], "resize"),
                       "box_resize", keymap.seq_for("box_resize", sym))
        m_box.add_cascade(label="Move Box", menu=m_mv)
        m_box.add_cascade(label="Resize Box", menu=m_rs)
        m_lay = tk.Menu(m_box, tearoff=False)
        for n, slot in enumerate(BOX_SLOT_ORDER, start=1):
            self._mcmd(m_lay, f"layer_{n}", f"{slot}", lambda n=n: self.toggle_layer(n), "layer_toggle", str(n))
        m_box.add_cascade(label="Toggle Layer", menu=m_lay)
        mb.add_cascade(label="Box", menu=m_box, underline=0)

        m_help = tk.Menu(mb, tearoff=False)
        self._mcmd(m_help, "help", "Keyboard Shortcuts", self.key_help, "help")
        mb.add_cascade(label="Help", menu=m_help, underline=0)
        self.root.configure(menu=mb)

    def _set_test_button(self, running: bool) -> None:
        """The Test in Game button and its Build menu entry say what a press does now."""
        text = "Stop Test & Restore" if running else "Test in Game"
        self.btn_test_game.configure(text=text)
        item = self._menu_items.get("test_game")
        if item is not None:
            item[0].entryconfigure(item[1], label=text)

    def _set_measure_state(self, busy: bool) -> None:
        self.btn_measure.configure(state="disabled" if busy else "normal", text="Measuring..." if busy else "Measure & Update Movelist")
        self._menu_state("measure", not busy)
        self._progress(busy)

    def _progress(self, busy: bool) -> None:
        """The status bar's activity bar: it moves while a long command runs in the background."""
        bar = getattr(self, "progress_bar", None)
        if bar is None:
            return
        if busy:
            self._bg_t0 = time.monotonic()
            if not bar.winfo_manager():
                bar.pack(side="right", padx=(6, 0), before=self._status_lbl)
            bar.start(18)
        else:
            bar.stop()
            bar.pack_forget()

    def _elapsed(self) -> str:
        sec = int(time.monotonic() - self._bg_t0)
        return f"{sec // 60}:{sec % 60:02d}"

    def _unsaved_areas(self) -> List[str]:
        """What has unsaved edits: the character data, the source tables and overrides Save writes."""
        areas: List[str] = []
        if self.dirty_data:
            areas.append("character data")
        staged = self.src_stage.ops if self.src_stage is not None else []
        props_staged = any(op.kind == "prop" for op in staged)
        if props_staged:
            areas.append("character properties")
        if any(op.kind != "prop" for op in staged) or (self.dirty_src_c and not props_staged):
            areas.append("source")
        if self.bounce_dirty:
            areas.append("bounces")
        if self.cancel_dirty:
            areas.append("cancels")
        if self.normal_whiff_dirty or self.edited_whiffs:
            areas.append("gauge")
        if self._overrides_dirty():
            areas.append("movelist page")
        return areas

    def _refresh_statusbar(self) -> None:
        if not hasattr(self, "var_sb_char"):
            return
        name, _ = CHAR_BY_ID.get(self.char_id, (f"pl{self.char_id:02x}", ""))
        self.var_sb_char.set(f"{self.char_id:02X}: {name}")
        try:
            areas = self._unsaved_areas()
        except Exception:  # the stage or overrides are mid-load
            areas = []
        self.var_sb_dirty.set(f"Unsaved: {len(areas)} ({', '.join(areas)})" if areas else "No unsaved changes")

    def _build_ui(self) -> None:
        self._build_menus()
        self._build_toolbar()
        self._build_statusbar()  # packed at the bottom before the workspaces, so it keeps its room

        self.workspaces = ttk.Notebook(self.root)
        self.workspaces.pack(fill="both", expand=True, padx=6, pady=(2, 2))
        self.ws_move = ttk.Frame(self.workspaces)
        self.ws_char = ttk.Frame(self.workspaces, padding=10)
        self.ws_assist = ttk.Frame(self.workspaces)
        self.ws_movelist = ttk.Frame(self.workspaces, padding=6)
        self.ws_gauge = ttk.Frame(self.workspaces, padding=10)
        for page, title in (
            (self.ws_move, "Move"),
            (self.ws_char, "Character"),
            (self.ws_assist, "Assists & Timers"),
            (self.ws_movelist, "Movelist"),
            (self.ws_gauge, "Gauge tables"),
        ):
            self.workspaces.add(page, text=title)
        self.workspace_pages: Dict[str, ttk.Frame] = {
            "Move": self.ws_move,
            "Character": self.ws_char,
            "Assists & Timers": self.ws_assist,
            "Movelist": self.ws_movelist,
            "Gauge tables": self.ws_gauge,
        }
        self._build_move_workspace(self.ws_move)
        self._build_character_workspace(self.ws_char)
        self._build_assist_workspace(self.ws_assist)
        self._build_movelist_workspace(self.ws_movelist)
        self._build_gauge_workspace(self.ws_gauge)
        self._apply_tooltips()
        self._add_key_hints()

    def _build_toolbar(self) -> None:
        top = ttk.Frame(self.root, padding=(6, 4))
        top.pack(fill="x")

        ttk.Label(top, text="Character:").pack(side="left")
        char_vals = [f"{cid:02X}: {name}" for cid, name, _ in CHARACTERS]
        self.cb_char = ttk.Combobox(top, textvariable=self.var_char, values=char_vals, state="readonly", width=20)
        self.cb_char.pack(side="left", padx=(2, 8))
        self.cb_char.bind("<<ComboboxSelected>>", self._on_char_selected)
        attach_tooltip(self.cb_char, FIELD_TOOLTIPS["char"])

        ttk.Label(top, text="Palette:").pack(side="left")
        self.cb_pal = ttk.Combobox(
            top,
            textvariable=self.var_palette,
            values=[f"Color {i+1}" for i in range(6)],
            state="readonly",
            width=9,
        )
        self.cb_pal.current(0)
        self.cb_pal.pack(side="left", padx=(2, 8))
        self.cb_pal.bind("<<ComboboxSelected>>", self._on_palette_selected)
        attach_tooltip(self.cb_pal, FIELD_TOOLTIPS["palette"])

        # Form: shown only for characters whose palette changes with a form flag (pl_dat.FORM_PALETTES)
        self.frm_form = ttk.Frame(top)
        ttk.Label(self.frm_form, text="Form:").pack(side="left")
        self.cb_form = ttk.Combobox(self.frm_form, textvariable=self.var_form, values=[], state="readonly", width=12)
        self.cb_form.pack(side="left", padx=(2, 8))
        self.cb_form.bind("<<ComboboxSelected>>", self._on_form_selected)
        attach_tooltip(self.cb_form, FIELD_TOOLTIPS["form"])

        self.btn_undo = ttk.Button(top, text="Undo", command=self.undo, state="disabled")
        self.btn_undo.pack(side="left", padx=(8, 2))
        attach_tooltip(self.btn_undo, FIELD_TOOLTIPS["undo"])
        self.btn_redo = ttk.Button(top, text="Redo", command=self.redo, state="disabled")
        self.btn_redo.pack(side="left", padx=2)
        attach_tooltip(self.btn_redo, FIELD_TOOLTIPS["redo"])
        self.btn_save = ttk.Button(top, text="Save", command=self.save_all)
        self.btn_save.pack(side="left", padx=(8, 2))
        self.btn_test_game = ttk.Button(top, text="Test in Game", command=self.test_in_game)
        self.btn_test_game.pack(side="left", padx=2)
        attach_tooltip(self.btn_test_game, FIELD_TOOLTIPS["test_in_game"])

    def _build_statusbar(self) -> None:
        bar = ttk.Frame(self.root, padding=(6, 2))
        bar.pack(fill="x", side="bottom")
        self.var_sb_char = tk.StringVar(value="")
        self.var_sb_dirty = tk.StringVar(value="No unsaved changes")
        self.var_sb_version = tk.StringVar(value=self._mod_version())
        for var, tip in ((self.var_sb_char, "sb_char"), (self.var_sb_dirty, "sb_dirty"), (self.var_sb_version, "sb_version")):
            lbl = ttk.Label(bar, textvariable=var, style="Status.TLabel")
            lbl.pack(side="left", padx=(0, 4))
            attach_tooltip(lbl, FIELD_TOOLTIPS[tip])
        status_lbl = ttk.Label(bar, textvariable=self.var_status, style="Status.TLabel", anchor="w")
        status_lbl.pack(side="left", fill="x", expand=True)
        attach_tooltip(status_lbl, FIELD_TOOLTIPS["status"])
        self._status_lbl = status_lbl
        self.progress_bar = ttk.Progressbar(bar, mode="indeterminate", length=120)  # packed only while a long command runs
        attach_tooltip(self.progress_bar, "A long command (Rebuild EXE, Measure & Update Movelist) is running in the background; the editor stays usable.")

    def _mod_version(self) -> str:
        try:
            return (self.repo_root / "VERSION").read_text(encoding="utf-8").strip()
        except OSError:
            return ""

    def _apply_tooltips(self) -> None:
        """Tooltips for every widget that has none yet (tooltip.apply_tooltips): by variable, then label text, then
        the label before an input. Run again after a panel is rebuilt."""
        names = {str(v): k for k, v in vars(self).items() if k.startswith("var_") and isinstance(v, tk.Variable)}
        apply_tooltips(self.root, names)

    # -- Move workspace --------------------------------------------------
    def _build_move_workspace(self, page: ttk.Frame) -> None:
        self._move_vp = ttk.PanedWindow(page, orient="vertical")
        self._move_vp.pack(fill="both", expand=True)
        self._move_top = ttk.PanedWindow(self._move_vp, orient="horizontal")
        self._pane_dock = ttk.Frame(self._move_vp, padding=(0, 2, 0, 0))
        self._move_vp.add(self._move_top, weight=5)
        self._move_vp.add(self._pane_dock, weight=2)
        self._pane_tree = ttk.Frame(self._move_top)
        self._pane_centre = ttk.Frame(self._move_top)
        self._pane_inspector = ttk.Frame(self._move_top)
        self._move_top.add(self._pane_tree, weight=2)
        self._move_top.add(self._pane_centre, weight=5)
        self._move_top.add(self._pane_inspector, weight=4)

        self.move_tree = MoveTreeView(self._pane_tree, self._on_tree_pick)
        self.move_tree.pack(fill="both", expand=True, padx=(0, 3))
        self._build_tree_foot(self._pane_tree)  # made after the tree (Tab goes tree, then foot), packed above it (pack order)
        attach_tooltip(self.move_tree.view, FIELD_TOOLTIPS["move_tree"])
        attach_tooltip(self.move_tree.status, FIELD_TOOLTIPS["tree_status"])
        self._build_centre(self._pane_centre)
        self._build_inspector(self._pane_inspector)
        self._build_dock(self._pane_dock)
        self._sash_tries = 0
        self.root.after(80, self._place_sashes)

    def _place_sashes(self) -> None:
        """Give the tree, the canvas and the inspector their first widths once the window is shown."""
        try:
            w, h = self._move_top.winfo_width(), self._move_vp.winfo_height()
            if w < 500 or h < 300:
                self._sash_tries += 1
                if self._sash_tries < 25:
                    self.root.after(120, self._place_sashes)
                return
            if self._saved_sashes and self._apply_saved_sashes():
                return
            self._move_top.sashpos(0, 300)
            self._move_top.sashpos(1, max(700, w - 560))
            self._move_vp.sashpos(0, max(300, h - 300))
        except tk.TclError:
            pass

    def _build_tree_foot(self, parent: ttk.Frame) -> None:
        """Under the tree: the version and hit row now picked (the tree's version and hit-row rows pick them), a Hit row box
        for the rows no tree row lists (a new or empty one), and the sync, discard and new-attack controls."""
        foot = ttk.Frame(parent)
        foot.pack(side="bottom", fill="x", padx=(0, 3), pady=(4, 0), before=self.move_tree)
        foot.columnconfigure(1, weight=1)
        ttk.Label(foot, text="Version:").grid(row=0, column=0, sticky="w")
        lbl_ver = ttk.Label(foot, textvariable=self.var_version, style="Info.TLabel", wraplength=220, justify="left")
        lbl_ver.grid(row=0, column=1, columnspan=2, sticky="ew", padx=(4, 0))
        lbl_ver.bind("<Configure>", lambda e, w=lbl_ver: w.configure(wraplength=max(80, e.width - 4)))
        attach_tooltip(lbl_ver, FIELD_TOOLTIPS["version"])
        ttk.Label(foot, text="Hit row:").grid(row=1, column=0, sticky="w", pady=(3, 0))
        self.sp_hit_row = ttk.Spinbox(foot, from_=0, to=255, textvariable=self.var_hit_row, width=5, command=self._on_hit_row_spin)
        self.sp_hit_row.grid(row=1, column=1, sticky="w", padx=(4, 0), pady=(3, 0))
        self._wire_field(self.sp_hit_row, self.var_hit_row, self._on_hit_row_spin, 0, 255, "Hit row")
        attach_tooltip(self.sp_hit_row, FIELD_TOOLTIPS["atck"])
        lbl_hit = ttk.Label(foot, textvariable=self.var_atck, style="Info.TLabel", wraplength=220, justify="left")
        lbl_hit.grid(row=2, column=0, columnspan=3, sticky="ew", pady=(1, 0))
        lbl_hit.bind("<Configure>", lambda e, w=lbl_hit: w.configure(wraplength=max(80, e.width - 4)))
        attach_tooltip(lbl_hit, FIELD_TOOLTIPS["atck"])
        chk_sync = ttk.Checkbutton(foot, text="Sync Action <-> Hit Data", variable=self.var_sync_action_hit, command=self._on_sync_toggled)
        chk_sync.grid(row=3, column=0, columnspan=3, sticky="w", pady=(3, 0))
        attach_tooltip(chk_sync, FIELD_TOOLTIPS["sync_toggle"])
        btns = ttk.Frame(foot)
        btns.grid(row=4, column=0, columnspan=3, sticky="w", pady=(3, 0))
        self.btn_discard_action = ttk.Button(btns, text="Discard Action", command=self.discard_selected_action)
        self.btn_discard_action.pack(side="left", padx=(0, 4))
        attach_tooltip(self.btn_discard_action, FIELD_TOOLTIPS["discard_action"])
        ttk.Button(btns, text="+ New Attack", command=self._add_hit_data_entry).pack(side="left")

    def _on_hit_row_spin(self) -> None:
        """The Hit row box: select that hit row (any row of the character, listed in the tree or not)."""
        if self._refreshing_hit_row or not self.char_data:
            return
        try:
            row = int(str(self.var_hit_row.get()).strip(), 0)
        except ValueError:
            return
        n = len(self.char_data.hit_data)
        if 0 <= row < n:
            if row != self.current_atck_no:
                self._select_atck_no(row, from_sync=False)
        else:
            self.set_status(f"Hit row {row}: this character has rows 0 to {n - 1}.")
            self.var_hit_row.set(str(self.current_atck_no))

    def _build_centre(self, parent: ttk.Frame) -> None:
        # Canvas display options bar
        opts = ttk.Frame(parent)
        opts.pack(fill="x", pady=(0, 2))
        ttk.Label(opts, text="Zoom:").pack(side="left")
        sp_z = ttk.Spinbox(opts, from_=1, to=8, textvariable=self.var_zoom, width=3, command=self._redraw_canvas)
        sp_z.pack(side="left", padx=(2, 6))
        attach_tooltip(sp_z, FIELD_TOOLTIPS["zoom"])
        for txt, var, tip_key in [
            ("4:3 Aspect", self.var_aspect_43, "aspect_43"),
            ("Face Right (P1)", self.var_face_right, "face_right"),
            ("Trajectory Arc", self.var_show_traj, "traj"),
            ("AI Range", self.var_show_range, "ai_range"),
        ]:
            cb = ttk.Checkbutton(opts, text=txt, variable=var, command=self._redraw_canvas)
            cb.pack(side="left", padx=2)
            attach_tooltip(cb, FIELD_TOOLTIPS[tip_key])
        cb_cs = ttk.Checkbutton(opts, text="Clone Shared on Edit", variable=self.var_clone_shared)
        cb_cs.pack(side="left", padx=6)
        attach_tooltip(cb_cs, FIELD_TOOLTIPS["clone_shared"])
        ttk.Button(opts, text="Center View", command=self._center_canvas).pack(side="right")

        # Box layer toggles
        layers = ttk.Frame(parent)
        layers.pack(fill="x", pady=(0, 2))
        for slot in BOX_SLOT_ORDER:
            color, title = BOX_COLORS[slot]
            f = ttk.Frame(layers)
            f.pack(side="left", padx=3)
            swatch = tk.Label(f, text="  ", bg=color, relief="solid", borderwidth=1)
            swatch.pack(side="left", padx=(0, 2))
            layer_name = slot.replace("body_box", "body").replace("atck_box", "atk")
            cb_layer = ttk.Checkbutton(
                f,
                text=layer_name,
                variable=self.var_show_layer[slot],
                command=self._redraw_canvas,
            )
            cb_layer.pack(side="left")
            attach_tooltip(swatch, FIELD_TOOLTIPS["layer_" + layer_name])
            attach_tooltip(cb_layer, FIELD_TOOLTIPS["layer_" + layer_name])

        # Interactive Canvas
        cwrap = ttk.Frame(parent, relief="sunken", borderwidth=1)
        cwrap.pack(fill="both", expand=True)
        c = self.theme.c
        self.canvas = tk.Canvas(cwrap, bg=c["canvas_bg"], highlightthickness=2, highlightbackground=c["canvas_bg"],
                                highlightcolor=c["focus"], takefocus=True)
        self.canvas.pack(fill="both", expand=True)
        attach_tooltip(self.canvas, FIELD_TOOLTIPS["canvas"])
        self.canvas.bind("<ButtonPress-1>", lambda _e: self.canvas.focus_set())
        self.canvas.bind("<ButtonPress-1>", self._on_canvas_lpress, add="+")
        self.canvas.bind("<B1-Motion>", self._on_canvas_ldrag)
        self.canvas.bind("<ButtonRelease-1>", self._on_canvas_lrelease)
        self.canvas.bind("<Motion>", self._on_canvas_hover)
        self.canvas.bind("<ButtonPress-3>", self._on_canvas_pan_start)
        self.canvas.bind("<B3-Motion>", self._on_canvas_pan_move)
        self.canvas.bind("<ButtonPress-2>", self._on_canvas_pan_start)
        self.canvas.bind("<B2-Motion>", self._on_canvas_pan_move)
        self.canvas.bind("<Configure>", lambda _e: self._redraw_canvas())

        # Hitbox Editor Bar directly under Canvas
        hb_frame = ttk.LabelFrame(parent, text="Hitbox Editor (drag edges/corners on the canvas or edit the numbers)", padding=4)
        hb_frame.pack(fill="x", pady=3)

        hb_r0 = ttk.Frame(hb_frame)
        hb_r0.pack(fill="x", pady=(0, 3))
        ttk.Label(hb_r0, text="Slot:").pack(side="left")
        # The combobox lists display labels (atck_box2 is relabelled when its 0x8000 bit is set); var_hb_slot keeps the key.
        self.cb_hb_slot = ttk.Combobox(hb_r0, textvariable=self.var_hb_slot_disp, values=BOX_SLOT_ORDER, state="readonly", width=34)
        self.cb_hb_slot.pack(side="left", padx=(2, 6))
        self.cb_hb_slot.bind("<<ComboboxSelected>>", self._on_hb_slot_selected)
        attach_tooltip(self.cb_hb_slot, FIELD_TOOLTIPS["hb_slot"])
        lbl_note = ttk.Label(hb_r0, textvariable=self.var_hb_slot_note, style="Accent.TLabel", font=("Segoe UI", 8, "bold"))
        lbl_note.pack(side="left")
        attach_tooltip(lbl_note, FIELD_TOOLTIPS["hb_throw_prox"])

        hb_r1 = ttk.Frame(hb_frame)
        hb_r1.pack(fill="x")
        ttk.Button(hb_r1, text="Add Box", command=self._add_box_to_slot).pack(side="left", padx=2)
        ttk.Button(hb_r1, text="Remove Box", command=self._remove_box_from_slot).pack(side="left", padx=2)
        ttk.Button(hb_r1, text="Clone FrameBox", command=self._clone_current_frame_box).pack(side="left", padx=(2, 8))

        ttk.Label(hb_r1, text="HitBox ID:").pack(side="left")
        sp_hbid = ttk.Spinbox(hb_r1, from_=0, to=8191, textvariable=self.var_hb_id, width=5, command=self._on_hb_id_changed)
        sp_hbid.pack(side="left", padx=(2, 6))
        self._wire_field(sp_hbid, self.var_hb_id, self._on_hb_id_changed, 0, 8191, "HitBox ID")

        ttk.Checkbutton(hb_r1, text="Throw Box (0x8000)", variable=self.var_hb_throw_bit, command=self._on_hb_flags_changed).pack(side="left", padx=4)
        ttk.Label(hb_r1, text="Body3 Type:").pack(side="left")
        cb_b3 = ttk.Combobox(
            hb_r1,
            textvariable=self.var_hb_body3_type,
            values=["0x0000 (Type 4)", "0x2000 (Type 5)", "0x4000 (Type 6)", "0x6000 (Type 7)"],
            state="readonly",
            width=15,
        )
        cb_b3.pack(side="left", padx=2)
        cb_b3.bind("<<ComboboxSelected>>", lambda _e: self._on_hb_flags_changed())

        hb_r2 = ttk.Frame(hb_frame)
        hb_r2.pack(fill="x", pady=(3, 0))
        for lbl, var in [("X:", self.var_hb_x), ("Half-W:", self.var_hb_w), ("Y:", self.var_hb_y), ("Half-H:", self.var_hb_h)]:
            ttk.Label(hb_r2, text=lbl).pack(side="left")
            sp = ttk.Spinbox(hb_r2, from_=-2048, to=2048, textvariable=var, width=6, command=self._on_hb_coords_changed)
            sp.pack(side="left", padx=(2, 6))
            self._wire_field(sp, var, self._on_hb_coords_changed, -2048, 2048, lbl.rstrip(":"))

        ttk.Label(hb_r2, text="Push Stance:").pack(side="left")
        cb_ps = ttk.Combobox(
            hb_r2,
            textvariable=self.var_hb_push_stance,
            values=["0: Stand (252)", "1: Crouch (253)", "2: Air (254)", "3: Down (255)"],
            state="readonly",
            width=16,
        )
        cb_ps.pack(side="left", padx=(2, 6))
        cb_ps.bind("<<ComboboxSelected>>", self._on_push_stance_changed)
        ttk.Label(hb_r2, textvariable=self.var_hb_share_info, style="Muted.TLabel").pack(side="left", padx=4)

        hb_r3 = ttk.Frame(hb_frame)
        hb_r3.pack(fill="x", pady=(3, 0))
        ttk.Checkbutton(hb_r3, text="Turned lift", variable=self.var_hb_lift_on, command=self._on_hb_flags_changed).pack(side="left", padx=4)
        ttk.Label(hb_r3, text="Lift:").pack(side="left")
        sp_lift = ttk.Spinbox(hb_r3, from_=0, to=255, textvariable=self.var_hb_lift, width=4, command=self._on_hb_lift_changed)
        sp_lift.pack(side="left", padx=(2, 6))
        self._wire_field(sp_lift, self.var_hb_lift, self._on_hb_lift_changed, 0, 255, "Lift")
        ttk.Label(hb_r3, textvariable=self.var_hb_lift_note, style="Muted.TLabel").pack(side="left", padx=4)

    # -- Inspector (right) ------------------------------------------------
    def _build_inspector(self, parent: ttk.Frame) -> None:
        sum_box = ttk.LabelFrame(parent, text="Move Property Summary", padding=5)
        sum_box.pack(fill="x", pady=(0, 4))
        ttk.Label(sum_box, textvariable=self.var_hd_summary, font=("Consolas", 9), justify="left", wraplength=480).pack(fill="x")

        self.insp = ttk.Notebook(parent)
        self.insp.pack(fill="both", expand=True)

        self._insp_flows: List[ColumnFlow] = []

        def tab(title: str) -> ColumnFlow:
            """A tab of the inspector. Its sections are cells made in reading order (`flow.cell()`): side by side as
            columns when the pane is wide, one under the other when it is narrow."""
            sf = ScrollableFrame(self.insp)
            self.insp.add(sf, text=title)
            self._scrollers.append(sf)
            flow = ColumnFlow(sf.inner)
            self._insp_flows.append(flow)
            return flow

        # Helper to trigger property writeback on spinbox/entry
        def bind_var_spin(parent_w, label: str, var: tk.Variable, lo: int, hi: int, width: int = 6, tip_key: str = ""):
            lbl_w = ttk.Label(parent_w, text=label)
            lbl_w.pack(side="left")
            sp = ttk.Spinbox(parent_w, from_=lo, to=hi, textvariable=var, width=width, command=self._on_hit_data_changed)
            sp.pack(side="left", padx=(2, 8))
            self._wire_field(sp, var, self._on_hit_data_changed, lo, hi, label.rstrip(":"))
            if tip_key and tip_key in FIELD_TOOLTIPS:
                attach_tooltip(lbl_w, FIELD_TOOLTIPS[tip_key])
                attach_tooltip(sp, FIELD_TOOLTIPS[tip_key])
            return sp

        def add_chk(parent_w, text: str, var: tk.BooleanVar, cmd, tip_key: str = "", padx: int = 2):
            chk = ttk.Checkbutton(parent_w, text=text, variable=var, command=cmd)
            chk.pack(side="left", padx=padx)
            if tip_key and tip_key in FIELD_TOOLTIPS:
                attach_tooltip(chk, FIELD_TOOLTIPS[tip_key])
            return chk

        # -- Hit, Guard & Stun: the cells are Hit (identity, damage, attack class) and Guard & Stun
        t_hit = tab(_session.INSPECTOR_TABS[0])
        p = t_hit.cell()
        f_id = ttk.LabelFrame(p, text="Attack Identity", padding=5)
        f_id.pack(fill="x", padx=4, pady=3)
        r_id = ttk.Frame(f_id)
        r_id.pack(fill="x")
        ttk.Label(r_id, text="Name / Note:").pack(side="left")
        ent_c = ttk.Entry(r_id, textvariable=self.var_hd_comment)
        ent_c.pack(side="left", fill="x", expand=True, padx=4)
        self._wire_field(ent_c, self.var_hd_comment, self._on_hit_data_changed, name="Name / Note")
        attach_tooltip(ent_c, FIELD_TOOLTIPS["hd_comment"])

        f_dmg = ttk.LabelFrame(p, text="Damage, Chip & Attack Class", padding=5)
        f_dmg.pack(fill="x", padx=4, pady=3)
        r1 = ttk.Frame(f_dmg)
        r1.pack(fill="x")
        bind_var_spin(r1, "Damage on Hit:", self.var_hd_damage, 0, 255, 6, "hd_damage")
        ttk.Label(r1, textvariable=self.var_hd_chip_info, style="Info.TLabel").pack(side="left", padx=4)

        r2 = ttk.Frame(f_dmg)
        r2.pack(fill="x", pady=(3, 0))
        add_chk(r2, "Special Move (Chip + Meter)", self.var_hd_special, self._on_hit_data_changed, "hd_special")
        add_chk(r2, "Hyper Combo (Chip + Scaling)", self.var_hd_hyper, self._on_hit_data_changed, "hd_hyper")
        r2b = ttk.Frame(f_dmg)
        r2b.pack(fill="x", pady=(3, 0))
        add_chk(r2b, "Cmd/Throw (0x40)", self.var_hd_cls40, self._on_hit_data_changed, "hd_cls40")
        add_chk(r2b, "Chip Bit (0x80)", self.var_hd_cls80, self._on_hit_data_changed, "hd_cls80")

        r3 = ttk.Frame(f_dmg)
        r3.pack(fill="x", pady=(3, 0))
        add_chk(r3, "No Chip Damage", self.var_hd_no_chip, self._on_hit_data_changed, "hd_no_chip")
        add_chk(r3, "No Combo Scaling", self.var_hd_no_scale, self._on_hit_data_changed, "hd_no_scale")
        r3b = ttk.Frame(f_dmg)
        r3b.pack(fill="x", pady=(3, 0))
        add_chk(r3b, "Don't Count Combo", self.var_hd_no_combo, self._on_hit_data_changed, "hd_no_combo")
        add_chk(r3b, "Non-Lethal (No KO)", self.var_hd_no_ko, self._on_hit_data_changed, "hd_no_ko")

        # -- Guard & Stun
        p = t_hit.cell()
        f_grd = ttk.LabelFrame(p, text="Guard, Strength, Stun & Timing", padding=5)
        f_grd.pack(fill="x", padx=4, pady=3)
        rg1 = ttk.Frame(f_grd)
        rg1.pack(fill="x")
        ttk.Label(rg1, text="Guard:").pack(side="left")
        cb_g = ttk.Combobox(rg1, textvariable=self.var_hd_guard, values=list(GUARD_TYPE_NAMES.values()), state="readonly", width=24)
        cb_g.pack(side="left", padx=(2, 8))
        cb_g.bind("<<ComboboxSelected>>", lambda _e: self._on_hit_data_changed())
        attach_tooltip(cb_g, FIELD_TOOLTIPS["hd_guard"])

        rg1b = ttk.Frame(f_grd)
        rg1b.pack(fill="x", pady=(3, 0))
        ttk.Label(rg1b, text="Strength:").pack(side="left")
        cb_s = ttk.Combobox(rg1b, textvariable=self.var_hd_strength, values=list(STRENGTH_LEVEL_NAMES.values()), state="readonly", width=24)
        cb_s.pack(side="left", padx=2)
        cb_s.bind("<<ComboboxSelected>>", lambda _e: self._on_hit_data_changed())
        attach_tooltip(cb_s, FIELD_TOOLTIPS["hd_strength"])

        rg2 = ttk.Frame(f_grd)
        rg2.pack(fill="x", pady=(3, 0))
        add_chk(rg2, "Lower-Body Hit Anim (K_LOW)", self.var_hd_k_low, self._on_hit_data_changed, "hd_k_low")
        add_chk(rg2, "Max Block Push (K_BACK_MAX)", self.var_hd_k_back_max, self._on_hit_data_changed, "hd_k_back_max", padx=6)
        rg2b = ttk.Frame(f_grd)
        rg2b.pack(fill="x", pady=(3, 0))
        ttk.Label(rg2b, text="Element:").pack(side="left", padx=(0, 2))
        cb_el = ttk.Combobox(rg2b, textvariable=self.var_hd_element, values=list(ELEMENT_NAMES.values()), state="readonly", width=20)
        cb_el.pack(side="left")
        cb_el.bind("<<ComboboxSelected>>", lambda _e: self._on_hit_data_changed())
        attach_tooltip(cb_el, FIELD_TOOLTIPS["hd_element"])

        rg3 = ttk.Frame(f_grd)
        rg3.pack(fill="x", pady=(4, 0))
        bind_var_spin(rg3, "Hitstop:", self.var_hd_hit_stop, 0, 255, 5, "hd_hit_stop")
        bind_var_spin(rg3, "Blockstun (0=default):", self.var_hd_guard_time, 0, 255, 5, "hd_guard_time")
        ttk.Label(rg3, textvariable=self.var_hd_guard_time_eff, style="Info.TLabel").pack(side="left")

        rg4 = ttk.Frame(f_grd)
        rg4.pack(fill="x", pady=(3, 0))
        bind_var_spin(rg4, "Air Tech Lockout:", self.var_hd_sandbag_time, 0, 255, 5, "hd_sandbag")
        bind_var_spin(rg4, "Down Time:", self.var_hd_sleep_time, 0, 255, 5, "hd_sleep")
        rg4b = ttk.Frame(f_grd)
        rg4b.pack(fill="x", pady=(3, 0))
        bind_var_spin(rg4b, "Throw Invuln:", self.var_hd_catch_ng, 0, 63, 4, "hd_catch_ng")

        rg5 = ttk.Frame(f_grd)
        rg5.pack(fill="x", pady=(3, 0))
        bind_var_spin(rg5, "Dizzy/Stun:", self.var_hd_piyo, 0, 255, 4, "hd_piyo")
        bind_var_spin(rg5, "Hit Count:", self.var_hd_hit_cnt, 0, 255, 4, "hd_hit_cnt")
        rg5b = ttk.Frame(f_grd)
        rg5b.pack(fill="x", pady=(3, 0))
        bind_var_spin(rg5b, "Armor Damage:", self.var_hd_jug, 0, 255, 4, "hd_jug")
        bind_var_spin(rg5b, "Abyss Armor Dmg:", self.var_hd_abyss_jug, 0, 255, 4, "hd_abyss_jug")

        # -- Knockback & Bounce: the cells are Knockback and Bounce
        t_kb = tab(_session.INSPECTOR_TABS[1])
        p = t_kb.cell()
        f_kb = ttk.LabelFrame(p, text="Knockback, Launch Trajectory & Knockdown (On Hit / On Block)", padding=5)
        f_kb.pack(fill="x", padx=4, pady=3)

        rk0 = ttk.Frame(f_kb)
        rk0.pack(fill="x")
        ttk.Label(rk0, text="Knockdown Preset:").pack(side="left")
        presets = [
            "Ground Hitstun (ZU = 0)",
            "Air Launch - Techable (BU_O = 1)",
            "Soft Knockdown - No Air Tech (dm_no = 2)",
            "Hard Knockdown - No Air/Ground Tech (dm_no = 21)",
            "Sweep Knockdown (AS = 4)",
            "Launcher - Super Jump Cancel (BLACK_COMBO)",
            "Air Combo Finisher (AERIAL_FINISH)",
            "Slam - Soft Knockdown (dm_no = 17)",
            "Dizzy Crumple (dm_no = 16)",
            "Snapback (dm_no = 12)",
        ]
        self.cb_kd_preset = ttk.Combobox(rk0, textvariable=self.var_hd_kd_preset, values=presets, state="readonly", width=34)
        self.cb_kd_preset.pack(side="left", padx=4)
        attach_tooltip(self.cb_kd_preset, FIELD_TOOLTIPS["hd_kd_preset"])
        ttk.Button(rk0, text="Apply Preset", command=self._apply_kd_preset).pack(side="left")

        rk1 = ttk.Frame(f_kb)
        rk1.pack(fill="x", pady=(4, 0))
        ttk.Label(rk1, text="Reaction Type:").pack(side="left")
        dm_vals = [pair[0] for pair in DM_TYPE_NAMES.values()]
        cb_dm = ttk.Combobox(rk1, textvariable=self.var_hd_dm_no, values=dm_vals, state="readonly", width=38)
        cb_dm.pack(side="left", padx=4, fill="x", expand=True)
        cb_dm.bind("<<ComboboxSelected>>", lambda _e: self._on_hit_data_changed())
        attach_tooltip(cb_dm, FIELD_TOOLTIPS["hd_dm_no"])
        ttk.Label(f_kb, textvariable=self.var_hd_dm_desc, style="Muted.TLabel", wraplength=480, justify="left").pack(anchor="w", pady=(1, 2))

        rk2 = ttk.Frame(f_kb)
        rk2.pack(fill="x")
        add_chk(rk2, "Launcher (Super Jump Cancel)", self.var_hd_black_combo, self._on_hit_data_changed, "hd_black_combo")
        add_chk(rk2, "Aerial Finisher", self.var_hd_aerial_fin, self._on_hit_data_changed, "hd_aerial_fin")
        rk2b = ttk.Frame(f_kb)
        rk2b.pack(fill="x", pady=(2, 0))
        add_chk(rk2b, "Camera Follow Offscreen", self.var_hd_fly_screen, self._on_hit_data_changed, "hd_fly_screen")

        rk3 = ttk.Frame(f_kb)
        rk3.pack(fill="x", pady=(2, 0))
        add_chk(rk3, "Fixed Angle (NO_VEC)", self.var_hd_no_vec, self._on_hit_data_changed, "hd_no_vec")
        add_chk(rk3, "No Corner Pushback (NO_ZU)", self.var_hd_no_zu, self._on_hit_data_changed, "hd_no_zu")
        rk3b = ttk.Frame(f_kb)
        rk3b.pack(fill="x", pady=(2, 0))
        add_chk(rk3b, "Ignore Weight (NO_WEIGHT)", self.var_hd_no_weight, self._on_hit_data_changed, "hd_no_weight")

        rk4 = ttk.Frame(f_kb)
        rk4.pack(fill="x", pady=(4, 0))
        bind_var_spin(rk4, "Knockback Power (0..15):", self.var_hd_power, 0, 15, 5, "hd_power")
        rk5 = ttk.Frame(f_kb)
        rk5.pack(fill="x", pady=(3, 0))
        bind_var_spin(rk5, "Launch Angle (0..31):", self.var_hd_vector, -128, 127, 5, "hd_vector")
        sc_vec = ttk.Scale(rk5, from_=0, to=31, variable=self.var_hd_vector, orient="horizontal", length=110, command=lambda _v: self._on_vector_slider())
        sc_vec.pack(side="left", padx=4)
        attach_tooltip(sc_vec, FIELD_TOOLTIPS["hd_vector"])

        ttk.Label(f_kb, textvariable=self.var_hd_physics_detail, font=("Consolas", 9), justify="left",
                  style="InfoDark.TLabel").pack(anchor="w", pady=(3, 0))

        # -- Bounce
        p = t_kb.cell()
        f_bnc = ttk.LabelFrame(p, text="Ground Bounce & Wall Bounce (src/pl_bounce.c)", padding=5)
        f_bnc.pack(fill="x", padx=4, pady=3)
        rb1 = ttk.Frame(f_bnc)
        rb1.pack(fill="x")
        ttk.Label(rb1, text="Bounce Property:").pack(side="left")
        b_vals = [f"{pid}: {sym} ({desc})" for pid, sym, desc in BOUNCE_PROP_NAMES]
        cb_b = ttk.Combobox(rb1, textvariable=self.var_bounce_prop, values=b_vals, state="readonly", width=36)
        cb_b.pack(side="left", padx=4)
        cb_b.bind("<<ComboboxSelected>>", lambda _e: self._on_bounce_changed())
        attach_tooltip(cb_b, FIELD_TOOLTIPS["hd_bounce_prop"])

        rb2 = ttk.Frame(f_bnc)
        rb2.pack(fill="x", pady=(3, 0))
        add_chk(rb2, "Require Airborne Target", self.var_bounce_need_air, self._on_bounce_changed, "hd_bounce_air")
        add_chk(rb2, "Suppress Offscreen Camera", self.var_bounce_no_fly, self._on_bounce_changed, "hd_bounce_nofly", padx=6)
        rb3 = ttk.Frame(f_bnc)
        rb3.pack(fill="x", pady=(3, 0))
        ttk.Label(rb3, text="Bounce Height:").pack(side="left", padx=(0, 2))
        e_bh = ttk.Entry(rb3, textvariable=self.var_bounce_height, width=6)
        e_bh.pack(side="left")
        self._wire_field(e_bh, self.var_bounce_height, self._on_bounce_changed, name="Bounce Height")
        attach_tooltip(e_bh, FIELD_TOOLTIPS["hd_bounce_height"])

        # -- Gauge, Cancels & Other: the cells are Gauge, Cancels and Other
        t_gauge = tab(_session.INSPECTOR_TABS[2])
        p = t_gauge.cell()
        f_met = ttk.LabelFrame(p, text="Gauge Generation (On Hit / On Whiff / On Block) [144 = 1 Bar]", padding=5)
        f_met.pack(fill="x", padx=4, pady=3)
        rm1 = ttk.Frame(f_met)
        rm1.pack(fill="x")
        bind_var_spin(rm1, "On Hit Base (0..63):", self.var_hd_shc, 0, 63, 5, "hd_shc")
        rm1b = ttk.Frame(f_met)
        rm1b.pack(fill="x", pady=(3, 0))
        add_chk(rm1b, "No Attacker Meter on Hit", self.var_hd_shc_nogauge, self._on_hit_data_changed, "hd_shc_nogauge", padx=0)
        ttk.Label(f_met, textvariable=self.var_hd_meter_info, style="Plain.TLabel", wraplength=480, justify="left").pack(anchor="w", pady=(2, 2))

        rm3 = ttk.Frame(f_met)
        rm3.pack(fill="x", pady=(3, 0))
        lbl_ws = ttk.Label(rm3, text="On Whiff (Special Move):")
        lbl_ws.pack(side="left")
        attach_tooltip(lbl_ws, FIELD_TOOLTIPS["whiff_sp"])
        sp_ws = ttk.Spinbox(rm3, from_=-144, to=144, textvariable=self.var_whiff_sp_amt, width=5)
        sp_ws.pack(side="left", padx=4)
        attach_tooltip(sp_ws, FIELD_TOOLTIPS["whiff_sp"])
        ttk.Button(rm3, text="Update pl_gauge_add", command=self._apply_special_whiff).pack(side="left", padx=2)
        ttk.Label(f_met, textvariable=self.var_whiff_sp_label, style="Muted.TLabel", wraplength=480, justify="left").pack(anchor="w", pady=(2, 0))
        lbl_wn_note = ttk.Label(f_met, text="On Whiff for normals is one table for every character: Gauge tables workspace.",
                                style="Muted.TLabel", wraplength=480, justify="left")
        lbl_wn_note.pack(anchor="w", pady=(4, 0))
        attach_tooltip(lbl_wn_note, FIELD_TOOLTIPS["gauge_note"])
        ttk.Label(f_met, text="On Block Gain: +0 extra hit meter (block only grants startup whiff gauge if applicable; chip via Guard Flags).",
                  style="Muted.TLabel", wraplength=480, justify="left").pack(anchor="w", pady=(2, 0))

        # -- Cancels
        p = t_gauge.cell()
        f_cnc = ttk.LabelFrame(p, text="Cancel Options (Current & Custom Overrides in src/pl_com.c)", padding=5)
        f_cnc.pack(fill="x", padx=4, pady=3)
        ttk.Label(f_cnc, textvariable=self.var_cancel_status, font=("Consolas", 8), justify="left", wraplength=480,
                  style="InfoDark.TLabel").pack(anchor="w", pady=(0, 3))
        rc1 = ttk.Frame(f_cnc)
        rc1.pack(fill="x")
        add_chk(rc1, "Grant Jump Cancel", self.var_cancel_jump, self._on_cancel_changed, "cancel_jump", padx=2)
        add_chk(rc1, "Grant Special Cancel", self.var_cancel_special, self._on_cancel_changed, "cancel_special", padx=8)
        rc2 = ttk.Frame(f_cnc)
        rc2.pack(fill="x", pady=(3, 0))
        add_chk(rc2, "Grant Hyper Cancel", self.var_cancel_hyper, self._on_cancel_changed, "cancel_hyper", padx=2)

        # -- Other
        p = t_gauge.cell()
        f_ai = ttk.LabelFrame(p, text="Hit Spark, Sound, AI & Other Fields", padding=5)
        f_ai.pack(fill="x", padx=4, pady=3)
        ra1 = ttk.Frame(f_ai)
        ra1.pack(fill="x")
        bind_var_spin(ra1, "Hit Spark:", self.var_hd_mark, 0, 255, 5, "hd_mark")
        bind_var_spin(ra1, "Hit Sound:", self.var_hd_se, 0, 255, 5, "hd_se")
        ra1b = ttk.Frame(f_ai)
        ra1b.pack(fill="x", pady=(3, 0))
        bind_var_spin(ra1b, "Score:", self.var_hd_score, 0, 255, 5, "hd_score")
        bind_var_spin(ra1b, "Range Byte:", self.var_hd_range, 0, 255, 5, "hd_range")

        ra2 = ttk.Frame(f_ai)
        ra2.pack(fill="x", pady=(3, 0))
        bind_var_spin(ra2, "AI Answer:", self.var_hd_cpu_ans, 0, 255, 5, "hd_cpu_ans")
        ra2b = ttk.Frame(f_ai)
        ra2b.pack(fill="x", pady=(3, 0))
        bind_var_spin(ra2b, "AI Range Box 1:", self.var_hd_rbox1, 0, 255, 5, "hd_rbox1")
        bind_var_spin(ra2b, "AI Range Box 2:", self.var_hd_rbox2, 0, 255, 5, "hd_rbox2")

        ra3 = ttk.Frame(f_ai)
        ra3.pack(fill="x", pady=(3, 0))
        bind_var_spin(ra3, "Special Flag (unk_13):", self.var_hd_unk13, 0, 255, 4, "hd_unk13")
        bind_var_spin(ra3, "Hyper/Move ID (unk_15):", self.var_hd_unk15, 0, 255, 4, "hd_unk15")
        ra3b = ttk.Frame(f_ai)
        ra3b.pack(fill="x", pady=(3, 0))
        bind_var_spin(ra3b, "Pad [0] (unk_1a[0]):", self.var_hd_unk1a0, 0, 255, 4, "hd_unk1a0")
        bind_var_spin(ra3b, "Pad [1] (unk_1a[1]):", self.var_hd_unk1a1, 0, 255, 4, "hd_unk1a1")

    # -- Timeline dock (bottom, full width) -------------------------------
    def _build_dock(self, parent: ttk.Frame) -> None:
        left = ttk.LabelFrame(parent, text="Animation Player & Frame Data", padding=4)
        left.pack(side="left", fill="both", expand=True)
        right = ttk.LabelFrame(parent, text="Move Timeline & Chained States", padding=4)
        right.pack(side="left", fill="y", padx=(6, 0))
        anim_frame, mv_frame = left, right

        ctrl = ttk.Frame(anim_frame)
        ctrl.pack(fill="x")
        ttk.Button(ctrl, text="|<", width=3, command=self.first_frame).pack(side="left", padx=1)
        ttk.Button(ctrl, text="< Frame", width=7, command=self.prev_frame).pack(side="left", padx=1)
        ttk.Button(ctrl, text="< Tick", width=6, command=self.prev_tick).pack(side="left", padx=1)
        self.btn_play = ttk.Button(ctrl, text="Play", width=7, command=self.toggle_play)
        self.btn_play.pack(side="left", padx=2)
        ttk.Button(ctrl, text="Tick >", width=6, command=self.next_tick).pack(side="left", padx=1)
        ttk.Button(ctrl, text="Frame >", width=7, command=self.next_frame).pack(side="left", padx=1)
        ttk.Button(ctrl, text=">|", width=3, command=self.last_frame).pack(side="left", padx=1)
        ttk.Checkbutton(ctrl, text="Loop", variable=self.var_loop).pack(side="left", padx=4)

        ttk.Label(ctrl, text="Speed:").pack(side="left", padx=(6, 2))
        for sp_val in (0.1, 0.25, 0.5, 1.0, 2.0):
            ttk.Button(ctrl, text=f"{sp_val}x", width=4, command=lambda v=sp_val: self.var_speed.set(v)).pack(side="left", padx=1)
        ttk.Spinbox(ctrl, from_=0.02, to=10.0, increment=0.05, textvariable=self.var_speed, width=5).pack(side="left", padx=2)
        ttk.Scale(ctrl, from_=0.05, to=4.0, variable=self.var_speed, orient="horizontal", length=90).pack(side="left", padx=2)

        # Frame counts & status
        stat_row = ttk.Frame(anim_frame)
        stat_row.pack(fill="x", pady=(2, 2))
        ttk.Label(stat_row, textvariable=self.var_frame_status, font=("Consolas", 9, "bold")).pack(side="left")
        ttk.Label(stat_row, textvariable=self.var_timing_summary, font=("Consolas", 9)).pack(side="right")

        # Visual Timeline Strip
        c = self.theme.c
        self.timeline = tk.Canvas(anim_frame, height=26, bg=c["tl_bg"], highlightthickness=1, highlightbackground=c["tl_edge"],
                                  highlightcolor=c["focus"], takefocus=True)
        self.timeline.pack(fill="x", pady=(0, 3))
        self.timeline.bind("<Button-1>", lambda _e: self.timeline.focus_set())
        self.timeline.bind("<Button-1>", self._on_timeline_click, add="+")
        attach_tooltip(self.timeline, FIELD_TOOLTIPS["timeline"])

        # CG_FRAME fields, in groups: Timing, Look, Boxes, Sound / Attack phase, Signals
        fields = WrapFlow(anim_frame)  # side by side while they fit the width, one under the other when they do not
        fields.pack(fill="x")
        self.frame_flow = fields

        def group(title: str, row: int = 0, col: int = 0, span: int = 1) -> ttk.Frame:
            lf = FoldGroup(fields, title, on_change=self._on_frame_group_folded)
            fields.add(lf)
            self.frame_groups[title] = lf
            attach_tooltip(lf.header, FIELD_TOOLTIPS["frame_group"])
            if title in self._folded_groups:
                lf.set_folded(True, notify=False)
            return lf.body

        def spin(parent_w, lbl: str, var: tk.Variable, lo: int, hi: int, width: int) -> ttk.Spinbox:
            ttk.Label(parent_w, text=lbl).pack(side="left")
            sp = ttk.Spinbox(parent_w, from_=lo, to=hi, textvariable=var, width=width, command=self._on_frame_fields_changed)
            sp.pack(side="left", padx=(2, 5))
            self._wire_field(sp, var, self._on_frame_fields_changed, lo, hi, lbl.rstrip(":"))
            return sp

        spin(group("Timing", 0, 0), "Duration (ctr):", self.var_fr_ctr, -1, 255, 4)
        g_look = group("Look", 0, 1)
        spin(g_look, "Sprite:", self.var_fr_spr, -1, 65535, 6)
        spin(g_look, "zoom:", self.var_fr_zoom, 0, 31, 3)
        spin(g_look, "prio:", self.var_fr_prio, -128, 127, 5)
        spin(g_look, "shadow:", self.var_fr_shadow, 0, 255, 4)
        spin(group("Boxes", 0, 2), "FrameBox:", self.var_fr_box, 0, 8191, 5)
        spin(group("Sound", 0, 3), "se:", self.var_fr_se, 0, 255, 4)

        g_atk = group("Attack phase", 1, 0, 2)
        ttk.Checkbutton(g_atk, text="ATK", variable=self.var_fr_atk, command=self._on_frame_fields_changed).pack(side="left", padx=2)
        ttk.Checkbutton(g_atk, text="ATE", variable=self.var_fr_ate, command=self._on_frame_fields_changed).pack(side="left", padx=2)
        ttk.Checkbutton(g_atk, text="NG", variable=self.var_fr_ng, command=self._on_frame_fields_changed).pack(side="left", padx=2)
        spin(g_atk, "flag1:", self.var_fr_flag1, 0, 255, 4)
        self.btn_flag1_jump = ttk.Button(g_atk, textvariable=self.var_flag1_text, command=self._jump_to_flag1_atck, state="disabled")
        self.btn_flag1_jump.pack(side="left", padx=(2, 6))
        self._tip_flag1_jump = attach_tooltip(self.btn_flag1_jump, FIELD_TOOLTIPS["fr_flag1_jump"])

        g_sig = group("Signals", 1, 2, 2)
        spin(g_sig, "prm:", self.var_fr_prm, -128, 127, 4)
        spin(g_sig, "type:", self.var_fr_type, -128, 127, 4)
        self.chk_fr_spawn = ttk.Checkbutton(g_sig, text="spawn 0x80", variable=self.var_fr_spawn, command=self._on_spawn_toggled)
        self.chk_fr_spawn.pack(side="left", padx=(0, 6))
        attach_tooltip(self.chk_fr_spawn, FIELD_TOOLTIPS["fr_spawn"])
        spin(g_sig, "flag2:", self.var_fr_flag2, 0, 255, 4)
        spin(g_sig, "rival:", self.var_fr_rival, -32768, 65535, 6)
        fields.request_layout()  # the groups are filled now, so their widths are known

        fr_btns = ttk.Frame(anim_frame)
        fr_btns.pack(fill="x", pady=(2, 0))
        ttk.Button(fr_btns, text="Duplicate Frame", command=self._duplicate_current_frame).pack(side="left", padx=2)
        ttk.Button(fr_btns, text="Delete Frame", command=self._delete_current_frame).pack(side="left", padx=2)

        # Move Timeline & Chained States panel
        mv_top = ttk.Frame(mv_frame)
        mv_top.pack(fill="x")
        ttk.Label(mv_top, textvariable=self.var_move_timing, font=("Consolas", 8, "bold"), style="InfoDark.TLabel",
                  wraplength=440, justify="left").pack(side="left")

        dur_bar = ttk.Frame(mv_frame)
        dur_bar.pack(fill="x", pady=(2, 0))
        ttk.Label(dur_bar, text="State Speed:").pack(side="left", padx=(0, 2))
        for txt, mult, delta in [("-25%", 0.75, 0), ("-1F", 1.0, -1), ("+1F", 1.0, 1), ("+25%", 1.25, 0)]:
            b = ttk.Button(dur_bar, text=txt, width=5, command=lambda m=mult, d=delta: self._scale_current_state_duration(m, d))
            b.pack(side="left", padx=1)
            attach_tooltip(b, "Adjust all non-hold frame durations in the currently selected Action/State.")

        # Live [C]omputed vs [M]easured frame data of the selected move (see _refresh_live_readout)
        live = ttk.Frame(mv_frame)
        live.pack(fill="x", pady=(3, 0))
        mono = ("Consolas", 9)
        for col_i, col in enumerate(LIVE_COLS, 1):
            ttk.Label(live, text=col, font=("Consolas", 8, "bold"), anchor="center").grid(row=0, column=col_i)
        self.live_cells: Dict[str, Dict[str, tk.Label]] = {"C": {}, "M": {}}
        for r, tag in enumerate(("C", "M"), 1):
            ttk.Label(live, text=f"[{tag}]", font=("Consolas", 9, "bold")).grid(row=r, column=0, padx=(0, 4))
            for col_i, col in enumerate(LIVE_COLS, 1):
                lb = tk.Label(live, text="-", width=6, font=mono, relief="groove", bd=1, bg=c["field_bg"], fg=c["field_fg"])
                lb.grid(row=r, column=col_i, padx=1, pady=1)
                self.live_cells[tag][col] = lb
                attach_tooltip(lb, FIELD_TOOLTIPS["live_" + col] + "\n" + FIELD_TOOLTIPS["live_row_" + tag.lower()])
        self._live_default_bg = c["field_bg"]
        ttk.Label(live, textvariable=self.var_live_props, font=mono, wraplength=260, justify="left").grid(row=1, column=len(LIVE_COLS) + 1, sticky="w", padx=8)
        ttk.Label(live, textvariable=self.var_live_measured, font=mono, wraplength=260, justify="left").grid(row=2, column=len(LIVE_COLS) + 1, sticky="w", padx=8)
        ttk.Label(mv_frame, textvariable=self.var_live_recipe, style="Muted.TLabel", font=("Consolas", 8), wraplength=440, justify="left").pack(anchor="w")
        attach_tooltip(live, FIELD_TOOLTIPS["live_cm"])

        self.move_states_bar = ttk.Frame(mv_frame)
        self.move_states_bar.pack(fill="x", pady=(2, 0))
        ttk.Label(mv_frame, textvariable=self.var_move_notes, style="Muted.TLabel", font=("Segoe UI", 8), wraplength=440, justify="left").pack(anchor="w", pady=(1, 0))

    # -- The other workspaces ----------------------------------------------
    def _build_character_workspace(self, page: ttk.Frame) -> None:
        sf = ScrollableFrame(page)
        sf.pack(fill="both", expand=True)
        self._scrollers.append(sf)
        self.char_box = ttk.Frame(sf.inner)  # filled by _build_character_panel when a character is loaded
        self.char_box.pack(fill="x", anchor="nw")
        self.char_box.bind("<Configure>", self._char_on_configure)  # 1, 2 or 3 columns by width (char_panel.char_columns)
        self._char_groups = []
        self._char_wide = None
        self._char_cols = 0
        self.char_fields = {}
        self.char_jump_text = {}
        self.char_sig = ()
        self._char_cp = None
        self._char_refreshing = False

    def _build_assist_workspace(self, page: ttk.Frame) -> None:
        sf = ScrollableFrame(page)
        sf.pack(fill="both", expand=True)
        self._scrollers.append(sf)
        f_as = ttk.LabelFrame(sf.inner, text="Assists & Timers (src/s_plXX.c, src/chrdef.c, src/sel_light.c)", padding=5)
        f_as.pack(fill="x", padx=6, pady=4)
        hint = ttk.Label(
            f_as,
            text="Edits are staged: Save writes them to src/ (with a backup), then rebuild the EXE. Undo/Redo cover them.",
            style="Muted.TLabel",
            wraplength=900,
            justify="left",
        )
        hint.pack(anchor="w")
        attach_tooltip(hint, FIELD_TOOLTIPS["assist_panel"])
        self.assist_box = ttk.Frame(f_as)  # one frame per slot, side by side
        self.assist_box.pack(fill="x", pady=(4, 0))
        self.timer_box = ttk.Frame(f_as)  # one row per timer
        self.timer_box.pack(fill="x", pady=(8, 0))

    def _build_movelist_workspace(self, page: ttk.Frame) -> None:
        f_ms = ttk.LabelFrame(page, text="Measure", padding=5)
        f_ms.pack(fill="x", pady=(0, 4))
        self.btn_measure = ttk.Button(f_ms, text="Measure & Update Movelist", command=self.measure_movelist)
        self.btn_measure.pack(side="left", padx=(0, 6))
        attach_tooltip(self.btn_measure, FIELD_TOOLTIPS["measure_movelist"])
        self.chk_update_ml = ttk.Checkbutton(f_ms, text="Update movelist (.ml) on Save", variable=self.var_update_ml)
        self.chk_update_ml.pack(side="left")
        attach_tooltip(self.chk_update_ml, FIELD_TOOLTIPS["update_ml_on_save"])
        self._build_override_panel(page)

    def _build_gauge_workspace(self, page: ttk.Frame) -> None:
        f = ttk.LabelFrame(page, text="On-whiff gauge of normals (atck_gauge_tbl in src/pl_act.c) [144 = 1 Bar]", padding=8)
        f.pack(anchor="nw", fill="x")
        lbl_note = ttk.Label(f, text="One table for every character: the meter a normal grants when it misses, by button strength.",
                             style="Muted.TLabel", wraplength=700, justify="left")
        lbl_note.pack(anchor="w", pady=(0, 4))
        attach_tooltip(lbl_note, FIELD_TOOLTIPS["gauge_note"])
        rm2 = ttk.Frame(f)
        rm2.pack(fill="x")
        lbl_wn = ttk.Label(rm2, text="On Whiff (Normals - src/pl_act.c):")
        lbl_wn.pack(side="left")
        attach_tooltip(lbl_wn, FIELD_TOOLTIPS["whiff_normal"])
        for lbl, var in zip(["L:", "M:", "H:", "Ex:"], self.var_whiff_normal):
            ttk.Label(rm2, text=lbl).pack(side="left", padx=(4, 1))
            sp_wn = ttk.Spinbox(rm2, from_=0, to=144, textvariable=var, width=4)
            sp_wn.pack(side="left")
            attach_tooltip(sp_wn, FIELD_TOOLTIPS["whiff_normal"])
        ttk.Button(rm2, text="Apply Normals", command=self._apply_normal_whiff_table).pack(side="left", padx=6)

    def _build_override_panel(self, p) -> None:
        """The hand-written fields of the movelist page (move_overrides/char_XX.json)."""
        body = ttk.Frame(p)
        body.pack(fill="both", expand=True, pady=3)
        body.columnconfigure(1, weight=1)
        body.rowconfigure(0, weight=1)
        # left: the character's traits; right: the table of the page and the fields of the selected move
        f_tr = ttk.LabelFrame(body, text="Traits", padding=5)
        f_tr.grid(row=0, column=0, sticky="ns", padx=(0, 6))
        hint = ttk.Label(
            f_tr,
            text="The character's traits, shown on the movelist page. Save writes the override file (with a backup). Undo/Redo cover them.",
            style="Muted.TLabel",
            wraplength=260,
            justify="left",
        )
        hint.pack(anchor="w")
        attach_tooltip(hint, FIELD_TOOLTIPS["override_panel"])
        # undo=True: Ctrl+Z / Ctrl+Y in this box edit its text (keymap scope "text"); the editor's Undo runs elsewhere
        self.txt_traits = tk.Text(f_tr, height=10, width=34, wrap="word", undo=True, maxundo=200)
        self.txt_traits.pack(fill="both", expand=True, pady=(4, 0))
        self.txt_traits.bind("<FocusOut>", lambda _e: self._override_traits_edited())
        attach_tooltip(self.txt_traits, FIELD_TOOLTIPS["ov_traits"])

        right = ttk.Frame(body)
        right.grid(row=0, column=1, sticky="nsew")
        f_tbl = ttk.LabelFrame(right, text="Moves on the page (tools/move_editor/move_overrides/char_XX.json): double-click a cell, or Enter on a row, to edit", padding=4)
        f_tbl.pack(fill="both", expand=True)
        self.ml_table = MovelistTable(f_tbl, self._on_ml_pick, self._on_ml_edit, self._on_ml_blocked)
        self.ml_table.pack(fill="both", expand=True)
        attach_tooltip(self.ml_table.view, FIELD_TOOLTIPS["ml_table"])
        f_ov = ttk.LabelFrame(right, text="Selected move", padding=5)
        f_ov.pack(fill="x", pady=(4, 0))

        self.var_ov_title = tk.StringVar(value="")
        ttk.Label(f_ov, textvariable=self.var_ov_title, font=("TkDefaultFont", 9, "bold")).pack(anchor="w", pady=(6, 2))
        self.var_ov_note = tk.StringVar(value="")
        for field, label in (
            ("name", "Name:"),
            ("properties", "Properties:"),
            ("input", "Measure input:"),
            ("distance", "Distance:"),
            ("setup", "Setup:"),
        ):
            row = ttk.Frame(f_ov)
            row.pack(fill="x", pady=1)
            ttk.Label(row, text=label, width=14).pack(side="left")
            var = tk.StringVar()
            self.ov_vars[field] = var
            if field == "distance":
                w: tk.Widget = ttk.Combobox(row, textvariable=var, values=["", *_oe.DISTANCES], width=8, state="readonly")
                w.bind("<<ComboboxSelected>>", lambda _e: self._override_field_edited("distance"))
                w.pack(side="left")
            else:
                w = ttk.Entry(row, textvariable=var)
                w.pack(side="left", fill="x", expand=True)
                self._wire_field(w, var, lambda f=field: self._override_field_edited(f), name=label.rstrip(":"))
            self.ov_widgets[field] = w
            attach_tooltip(w, FIELD_TOOLTIPS[f"ov_{field}"])
        rf = ttk.Frame(f_ov)
        rf.pack(fill="x", pady=(2, 0))
        for flag, label in (("non_attack", "No hitbox (non-attack)"), ("attack", "Force attack"), ("skip", "Unused (skip)")):
            var_b = tk.BooleanVar(value=False)
            self.ov_flags[flag] = var_b
            cb = ttk.Checkbutton(rf, text=label, variable=var_b, command=lambda f=flag: self._override_flag_edited(f))
            cb.pack(side="left", padx=(0, 10))
            self.ov_widgets[flag] = cb
            attach_tooltip(cb, FIELD_TOOLTIPS[f"ov_{flag}"])
        ttk.Label(f_ov, textvariable=self.var_ov_note, style="Muted.TLabel", wraplength=900, justify="left").pack(anchor="w", pady=(3, 0))

    # ------------------------------------------------------------------
    # The move tree (what the Category / Action / Move / Hit row boxes were)
    # ------------------------------------------------------------------

    def _populate_move_tree(self) -> None:
        """Fill the tree for the loaded character and index its entries by key."""
        self._em_by_key = {editor_key(em): em for em in self.editor_moves}
        self._cat_by_key = {}
        if self.char_catalog:
            for m in self.char_catalog.moves:
                self._cat_by_key[f"{m.key}@{m.form or ''}"] = m
        tree = build_move_tree(self.repo_root, self.char_id, self.char_data, self.char_catalog, self.editor_moves, self._state_links)
        self.move_tree.set_tree(tree)

    def _adopt_entry(self, entry) -> None:
        """Make the move of a tree entry the selected move (nothing for a group of common animations)."""
        if not self.char_catalog:
            return
        em = self._em_by_key.get(entry.key)
        if em is not None:
            self.current_editor_move = em
            if em.form_index is not None:
                self.set_form(em.form_index)
            mv = self.char_catalog.move_by_key(em.catalog_key) if em.catalog_key else None
            self.current_move = mv
            if mv is not None and mv.version(em.vkey) is not None:
                self.current_version_key = em.vkey
            else:
                self.current_version_key = mv.versions[0].key if mv is not None and mv.versions else "*"
            self._refresh_version_dropdown()
            self._refresh_override_panel()
            return
        mv = self._cat_by_key.get(entry.key)
        if mv is not None:
            self.current_editor_move = None
            self.current_move = mv
            forms = list(self.char_catalog.forms.forms) if self.char_catalog.forms else []
            if mv.form in forms:
                self.set_form(forms.index(mv.form))
            if not any(v.key == self.current_version_key for v in mv.versions):
                self.current_version_key = mv.versions[0].key if mv.versions else "*"
            self._refresh_version_dropdown()
            self._refresh_override_panel()

    def _on_tree_pick(self, entry, item) -> None:
        """A row of the move tree was picked: select that move, animation state or hit row."""
        if not self.char_data:
            return
        self._tree_prefer = entry.key
        sync = self.var_sync_action_hit.get()
        if item is None:
            em = self._em_by_key.get(entry.key)
            if em is not None:
                self._pick_editor_move(em)
                return
            mv = self._cat_by_key.get(entry.key)
            if mv is not None:
                self._select_catalog_move(mv)
                return
            first = next((i for i in entry.items if i.kind == "anim"), None)
            if first is not None:
                self._jump_to_state(first.ref[0], first.ref[1], sync_hit=sync)
            return
        self._adopt_entry(entry)
        if item.kind == "anim":
            self._jump_to_state(item.ref[0], item.ref[1], sync_hit=sync)
        elif item.kind == "ver":  # a version of the move: what the Version box did
            self._set_version(item.key)
        else:
            self._select_atck_no(item.ref[0], from_sync=False)

    def _sync_tree_highlight(self) -> None:
        """Highlight the selected state in the tree (under the entry that was picked, else under the selected move)."""
        if not hasattr(self, "move_tree") or self.current_action is None:
            return
        prefer = self._tree_prefer
        self._tree_prefer = None
        if prefer is None:
            if self.current_editor_move is not None:
                prefer = editor_key(self.current_editor_move)
            elif self.current_move is not None:
                prefer = f"{self.current_move.key}@{self.current_move.form or ''}"
        iid = self.move_tree.find(kind="anim", ref=(self.current_action.group, self.current_action.anim_idx), prefer_entry=prefer)
        self.move_tree.highlight(iid)

    def _capture_snapshot(self) -> Optional[_EditorSnapshot]:
        if not self.char_data:
            return None
        seqs: Dict[str, List] = {}
        for k, seq in self.char_data.sequences.items():
            seqs[k] = [it.clone() if isinstance(it, CGFrame) else copy.copy(it) for it in seq.items]
        act_ref = (self.current_action.group, self.current_action.anim_idx) if self.current_action else None
        return _EditorSnapshot(
            sequences=seqs,
            frame_boxes=[fb.clone() for fb in self.char_data.frame_boxes],
            hit_boxes=[hb.clone() for hb in self.char_data.hit_boxes],
            hit_data=[copy.copy(hd) for hd in self.char_data.hit_data],
            bounce_rules=[copy.copy(r) for r in self.bounce_rules],
            cancel_rules=[copy.copy(r) for r in self.cancel_rules],
            atck_gauge_tbl=list(self.atck_gauge_tbl),
            edited_whiffs={k: (w, amt) for k, (w, amt) in self.edited_whiffs.items()},
            dirty_data=self.dirty_data,
            dirty_src_c=self.dirty_src_c,
            bounce_dirty=self.bounce_dirty,
            cancel_dirty=self.cancel_dirty,
            normal_whiff_dirty=self.normal_whiff_dirty,
            action_ref=act_ref,
            frame_idx=self.current_frame_idx,
            atck_no=self.current_atck_no,
            no_active_hit_data=self.no_active_hit_data,
            box_slot=self.selected_box_slot,
            src_ops=tuple(self.src_stage.ops) if self.src_stage is not None else (),
            overrides=copy.deepcopy(self.overrides),
        )

    def _restore_snapshot(self, snap: _EditorSnapshot) -> None:
        if not self.char_data:
            return
        self.stop_play()
        for k, items in snap.sequences.items():
            if k in self.char_data.sequences:
                self.char_data.sequences[k].items = [
                    it.clone() if isinstance(it, CGFrame) else copy.copy(it) for it in items
                ]
        self.char_data.frame_boxes = [fb.clone() for fb in snap.frame_boxes]
        self.char_data.hit_boxes = [hb.clone() for hb in snap.hit_boxes]
        self.char_data.hit_data = [copy.copy(hd) for hd in snap.hit_data]
        self.bounce_rules = [copy.copy(r) for r in snap.bounce_rules]
        self.cancel_rules = [copy.copy(r) for r in snap.cancel_rules]
        self.atck_gauge_tbl = list(snap.atck_gauge_tbl)
        self.edited_whiffs = {k: (w, amt) for k, (w, amt) in snap.edited_whiffs.items()}
        self.dirty_data = snap.dirty_data
        self.dirty_src_c = snap.dirty_src_c
        self.bounce_dirty = snap.bounce_dirty
        self.cancel_dirty = snap.cancel_dirty
        self.normal_whiff_dirty = snap.normal_whiff_dirty
        self.selected_box_slot = snap.box_slot
        if self.src_stage is not None and tuple(self.src_stage.ops) != tuple(snap.src_ops):
            self.src_stage.reset(snap.src_ops)
            self._refresh_src_panels()
        if snap.overrides is not None and snap.overrides != self.overrides:
            self.overrides = copy.deepcopy(snap.overrides)
            self._apply_overrides_to_page()

        if snap.action_ref is not None:
            self._jump_to_state(snap.action_ref[0], snap.action_ref[1], sync_hit=False)
            # the jump shows frame 0 first, and that frame may have no box in the selected slot, so the slot was moved to
            # the first one that has: put it back, and `_sync_frame_to_ui` below only moves it when the real frame lacks it
            self.selected_box_slot = snap.box_slot
        n_frames = len(self._current_frames())
        self.current_frame_idx = min(snap.frame_idx, n_frames - 1) if n_frames else snap.frame_idx
        self.current_tick_in_frame = 0
        self.no_active_hit_data = snap.no_active_hit_data
        self.current_atck_no = snap.atck_no
        self._refresh_atck_dropdown()
        self._sync_frame_to_ui()
        self._sync_hit_data_to_ui()
        self._refresh_timeline()
        self._refresh_move_timeline()
        self._redraw_canvas()
        self._update_undo_buttons()

    def _push_undo(self) -> None:
        self._schedule_live_readout()  # every edit pushes undo first; the debounce lets it finish before the recompute
        snap = self._capture_snapshot()
        if snap is None:
            return
        self.undo_stack.append(snap)
        if len(self.undo_stack) > 60:
            self.undo_stack.pop(0)
        self.redo_stack.clear()
        self._update_undo_buttons()

    def _update_undo_buttons(self) -> None:
        if hasattr(self, "btn_undo"):
            self.btn_undo.configure(state="normal" if self.undo_stack else "disabled")
        if hasattr(self, "btn_redo"):
            self.btn_redo.configure(state="normal" if self.redo_stack else "disabled")
        self._menu_state("undo", bool(self.undo_stack))
        self._menu_state("redo", bool(self.redo_stack))
        self._refresh_statusbar()

    def undo(self) -> None:
        if not self.undo_stack or not self.char_data:
            return
        cur = self._capture_snapshot()
        if cur is not None:
            self.redo_stack.append(cur)
        snap = self.undo_stack.pop()
        self._restore_snapshot(snap)
        self.set_status("Undid last change.")

    def redo(self) -> None:
        if not self.redo_stack or not self.char_data:
            return
        cur = self._capture_snapshot()
        if cur is not None:
            self.undo_stack.append(cur)
        snap = self.redo_stack.pop()
        self._restore_snapshot(snap)
        self.set_status("Redid change.")

    def discard_selected_action(self) -> None:
        if not self.char_data or not self.current_action or not self.saved_baseline:
            return
        act = self.current_action
        base = self.saved_baseline
        self._push_undo()

        # Revert sequence frames
        if act.seq_name in base.sequences and act.seq_name in self.char_data.sequences:
            self.char_data.sequences[act.seq_name].items = [
                it.clone() if isinstance(it, CGFrame) else copy.copy(it)
                for it in base.sequences[act.seq_name]
            ]

        # Revert FrameBoxes & HitBoxes referenced by the restored (and current) sequence
        fb_indices: Set[int] = set()
        for fr in self.char_data.sequences[act.seq_name].frames():
            fb_indices.add(fr.box)
        hb_indices: Set[int] = set()
        for fb_idx in fb_indices:
            if 0 <= fb_idx < len(base.frame_boxes) and fb_idx < len(self.char_data.frame_boxes):
                self.char_data.frame_boxes[fb_idx] = base.frame_boxes[fb_idx].clone()
                fb = self.char_data.frame_boxes[fb_idx]
                slots = [fb.atck_box, fb.atck_box2, fb.body_box0, fb.body_box1, fb.body_box2, fb.body_box3, fb.catch_box]
                if 0 < fb.catch_box2 < 0x8000:
                    slots.append(fb.catch_box2)
                for slot_val in slots:
                    hi = slot_val & BOX_MASK
                    if hi > 0:
                        hb_indices.add(hi)
        for hb_idx in hb_indices:
            if 0 <= hb_idx < len(base.hit_boxes) and hb_idx < len(self.char_data.hit_boxes):
                self.char_data.hit_boxes[hb_idx] = base.hit_boxes[hb_idx].clone()

        # Revert linked HitData and bounce rules
        atck_ids: Set[int] = set(act.atck_candidates)
        if not self.no_active_hit_data and 0 <= self.current_atck_no < len(self.char_data.hit_data):
            atck_ids.add(self.current_atck_no)
        for aid in atck_ids:
            if 0 <= aid < len(base.hit_data) and aid < len(self.char_data.hit_data):
                self.char_data.hit_data[aid] = copy.copy(base.hit_data[aid])
            self.bounce_rules = [r for r in self.bounce_rules if not (r.pl_type == self.char_id and r.atck_no == aid)]
            for br in base.bounce_rules:
                if br.pl_type == self.char_id and br.atck_no == aid:
                    self.bounce_rules.append(copy.copy(br))

        # Revert whiff edits tied to this action
        for w in act.whiff_entries:
            key = (str(w.file_path), w.line_no)
            self.edited_whiffs.pop(key, None)

        self.current_frame_idx = 0
        self.current_tick_in_frame = 0
        self._refresh_atck_dropdown()
        self._sync_frame_to_ui()
        self._sync_hit_data_to_ui()
        self._refresh_timeline()
        self._refresh_move_timeline()
        self._redraw_canvas()
        self.set_status(f"Discarded unsaved changes for [{act.group:02d}:{act.anim_idx:02d}] {act.seq_name} (Ctrl+Z to undo).")

    # ------------------------------------------------------------------
    # Loading & Navigation
    # ------------------------------------------------------------------

    def load_char(self, char_id: int, prompt_dirty: bool = True) -> None:
        if prompt_dirty and (self.dirty_data or self.dirty_src_c or self._overrides_dirty()) and self.char_data is not None:
            if not messagebox.askyesno("Unsaved Changes", "You have unsaved changes. Discard and switch character?"):
                # Revert char combobox display
                name, _ = CHAR_BY_ID[self.char_id]
                self.var_char.set(f"{self.char_id:02X}: {name}")
                return

        self.stop_play()
        self.char_id = char_id
        name, _ = CHAR_BY_ID.get(char_id, (f"pl{char_id:02x}", ""))
        self.var_char.set(f"{char_id:02X}: {name}")

        self.char_data = load_character(self.repo_root, char_id)
        self.chain_tables = parse_chain_tables(self.repo_root, char_id)
        self.plain_redirect = {
            (g, a): key for key, (g, a, _sym, _no) in _fd.extract_plain_normals(self.repo_root, char_id).items() if (g, a) != key
        }
        acts_meta = [
            (a.group, a.anim_idx, a.seq_name, self.char_data.sequences[a.seq_name].comment if a.seq_name in self.char_data.sequences else "")
            for a in self.char_data.actions
        ]
        self._acts_meta = acts_meta
        self._overrides_saved = _mc.load_overrides(char_id)
        self.overrides = copy.deepcopy(self._overrides_saved)
        self.char_catalog = build_catalog(self.repo_root, char_id, acts_meta, overrides=self.overrides)
        self._state_links = ternary_links(self.repo_root, char_id, self.char_catalog)
        dat_path = self.repo_root / "ports" / "build-dist" / "disc" / f"PL{char_id:02X}_DAT.BIN"
        self.pl_archive = PlDatArchive(dat_path) if dat_path.exists() else None
        self.sprite_cache.clear()
        self._refresh_form_selector()
        self.dirty_data = False
        self.dirty_src_c = False
        self.bounce_dirty = False
        self.cancel_dirty = False
        self.normal_whiff_dirty = False
        self.edited_whiffs.clear()
        self.undo_stack.clear()
        self.redo_stack.clear()
        self.current_move = None
        self.current_editor_move = None
        self.current_version_key = "*"
        self.no_active_hit_data = False
        self.editor_moves = build_editor_moves(self.repo_root, char_id, self.char_data, self.char_catalog, self.bounce_rules, overrides=self.overrides)
        if self.src_stage is not None:
            self.src_stage.close()
        self.src_stage = SrcStage(self.repo_root, char_id)

        self.var_category.set("All Categories")
        self._refresh_src_panels(rebuild=True)
        self._refresh_move_dropdown()
        self._populate_move_tree()
        self._refresh_override_panel()
        self._refresh_action_list()
        self._refresh_atck_dropdown()
        self._center_canvas()
        self.saved_baseline = self._capture_snapshot()
        self._update_undo_buttons()
        self.set_status(f"Loaded {char_id:02X}: {name} ({len(self.char_data.actions)} animations/states, {len(self.char_catalog.moves)} moves)")

    def _on_char_selected(self, _evt=None) -> None:
        s = self.var_char.get()
        if not s:
            return
        cid = int(s.split(":", 1)[0], 16)
        if cid != self.char_id or self.char_data is None:
            self.load_char(cid)

    def _on_palette_selected(self, _evt=None) -> None:
        idx = self.cb_pal.current()
        self.palette_idx = max(0, min(5, idx))
        self.sprite_cache.clear()
        self._redraw_canvas()

    def _refresh_form_selector(self) -> None:
        """Show the Form selector for a character with forms, reset to its normal form, and hide it otherwise."""
        labels = form_labels(self.char_id)
        self.form_idx = 0
        if labels:
            self.cb_form.configure(values=list(labels))
            self.cb_form.current(0)
            if not self.frm_form.winfo_manager():
                self.frm_form.pack(side="left", after=self.cb_pal)
        else:
            self.var_form.set("")
            self.frm_form.pack_forget()

    def set_form(self, form_idx: int) -> None:
        """Preview a form's palette. The hook for per-form moves: picking one will call this."""
        labels = form_labels(self.char_id)
        if not labels:
            return
        form_idx = max(0, min(len(labels) - 1, form_idx))
        self.cb_form.current(form_idx)
        if form_idx != self.form_idx:
            self.form_idx = form_idx
            self.sprite_cache.clear()
            self._redraw_canvas()

    def _on_form_selected(self, _evt=None) -> None:
        self.set_form(self.cb_form.current())

    def _action_dropdown_label(self, act: ActionEntry) -> str:
        if self.char_catalog:
            st_lbl = self.char_catalog.state_label(act.group, act.anim_idx)
            if st_lbl:
                return f"[{act.group:02d}:{act.anim_idx:02d}] {st_lbl}"
        return act.display_label

    def _action_row_index(self, act: Optional[ActionEntry]) -> int:
        """The Action / State list row of `act` (-1 when it is not listed)."""
        for i, row in enumerate(self._action_rows):
            if row.action is act:
                return i
        return -1

    def _refresh_action_list(self, keep_current: bool = False) -> None:
        if not self.char_data:
            return
        cat_str = self.var_category.get()
        grp_filter: Optional[int] = None
        if cat_str != "All Categories" and ":" in cat_str:
            grp_filter = int(cat_str.split(":", 1)[0])
        shown = [act for act in self.char_data.actions if grp_filter is None or act.group == grp_filter]
        # a header per move, then its states together (state_groups.py); what no move links keeps its raw name
        self._action_rows = group_actions(shown, self.char_catalog, self._state_links)
        self.filtered_actions = [r.action for r in self._action_rows if r.action is not None]
        self.cb_action.configure(values=[r.text for r in self._action_rows])
        if not self.filtered_actions:
            return
        if keep_current and self.current_action in self.filtered_actions:
            self.cb_action.current(self._action_row_index(self.current_action))
            return
        # Prefer standing idle (0, 0) on fresh load if present
        first = next((a for a in self.filtered_actions if (a.group, a.anim_idx) == (0, 0)), self.filtered_actions[0])
        self.cb_action.current(self._action_row_index(first))
        self._select_action(first)

    def _on_action_selected(self, _evt=None) -> None:
        idx = self.cb_action.current()
        if not 0 <= idx < len(self._action_rows):
            return
        row = self._action_rows[idx]
        if row.action is None:  # a move header is a label, not a choice: put the previous selection back
            back = self._action_row_index(self.current_action)
            if back >= 0:
                self.cb_action.current(back)
            return
        self._select_action(row.action)

    def _jump_to_state(self, group: int, anim_idx: int, sync_hit: bool = True) -> bool:
        if not self.char_data:
            return False
        target = next((a for a in self.char_data.actions if a.group == group and a.anim_idx == anim_idx), None)
        if target is None:
            return False
        if target not in self.filtered_actions:
            self.var_category.set("All Categories")
            self._refresh_action_list(keep_current=True)
        if target in self.filtered_actions:
            self.cb_action.current(self._action_row_index(target))
        self._select_action(target, sync_hit=sync_hit)
        return True

    def _refresh_move_dropdown(self) -> None:
        if not self.char_catalog:
            self.cb_move.configure(values=["(None)"])
            self.var_move.set("(None)")
            return
        # Rows: (All / None), then a non-selectable header per category with its moves, then the catalog moves the
        # movelist page does not list (taunts, unassigned states, ...) so every catalog move stays reachable.
        rows: List[Tuple[str, object]] = [("none", None)]
        vals = ["(All / None)"]
        for cat_name in CATEGORIES:
            group = [m for m in self.editor_moves if m.category == cat_name]
            if not group:
                continue
            rows.append(("head", cat_name))
            vals.append(f"── {cat_name} ──")
            for m in group:
                rows.append(("move", m))
                vals.append(self._editor_move_label(m))
        listed = {m.catalog_key for m in self.editor_moves if m.catalog_key}
        others = [m for m in self.char_catalog.moves if m.key not in listed]
        if others:
            rows.append(("head", "Other"))
            vals.append("── Other ──")
            for m in others:
                rows.append(("other", m))
                vals.append("  " + m.dropdown_label())
        self._move_dd = rows
        self.cb_move.configure(values=vals)
        pick = 0
        if self.current_editor_move is not None:
            pick = next((i for i, (k, p) in enumerate(rows) if k == "move" and p is self.current_editor_move), 0)
        elif self.current_move is not None:
            pick = next((i for i, (k, p) in enumerate(rows) if k == "other" and p is self.current_move), 0)
        self.cb_move.current(pick)

    @staticmethod
    def _editor_move_label(m: EditorMove) -> str:
        tag = "  [UNUSED IN ENGINE]" if m.unused else ""
        return f"  {m.label}  [{m.input}]{tag}"

    def _editor_move_for_state(self, group: int, anim: int) -> Optional[EditorMove]:
        """The move a state belongs to: the selected one when it owns the state, else the best match for the
        selected catalog move and version, else the first one in dropdown order."""
        pool = [m for m in self.editor_moves if any(s[0] == group and s[1] == anim for s in m.states)]
        if not pool:
            return None
        key = self.current_move.key if self.current_move else ""
        cur = self.current_editor_move
        if cur is not None and cur in pool and cur.catalog_key == key:
            return cur
        for keep in (
            lambda m: m.catalog_key == key,
            lambda m: m.vkey == self.current_version_key,
        ):
            narrowed = [m for m in pool if keep(m)]
            if narrowed:
                pool = narrowed
        return pool[0]

    def _refresh_version_dropdown(self) -> None:
        if not self.current_move or not self.current_move.versions:
            self.cb_version.configure(values=["All versions"])
            self.var_version.set("All versions")
            self.current_version_key = "*"
            return
        vals = [v.label for v in self.current_move.versions]
        self.cb_version.configure(values=vals)
        pick = next((i for i, v in enumerate(self.current_move.versions) if v.key == self.current_version_key), 0)
        self.cb_version.current(pick)
        self.current_version_key = self.current_move.versions[pick].key

    def _on_move_selected(self, _evt=None) -> None:
        if not self.char_catalog:
            return
        idx = self.cb_move.current()
        kind, payload = self._move_dd[idx] if 0 <= idx < len(self._move_dd) else ("none", None)
        if kind == "head":  # a category header is a label, not a choice: put the previous selection back
            self._refresh_move_dropdown()
            return
        if kind == "none":
            self.current_move = None
            self.current_editor_move = None
            self._refresh_version_dropdown()
            self._refresh_move_timeline()
            self._refresh_override_panel()
            return
        if kind == "move":
            self._pick_editor_move(payload)  # type: ignore[arg-type]
            return
        self._select_catalog_move(payload)  # type: ignore[arg-type]

    def _select_catalog_move(self, mv: MoveEntry) -> None:
        """Select a catalog move the movelist page does not list, and show its main state."""
        self.current_editor_move = None
        self.current_move = mv
        forms = list(self.char_catalog.forms.forms) if self.char_catalog and self.char_catalog.forms else []
        if mv.form in forms:  # a move of one form: preview that form (form None keeps the pick)
            self.set_form(forms.index(mv.form))
        self._refresh_override_panel()
        self.current_version_key = mv.versions[0].key if mv.versions else "*"
        self._refresh_version_dropdown()
        if mv.states:
            # Prefer first non-effect state with attack frames, else first state
            v_states = mv.states_for(self.current_version_key, _ed.move_air(mv)) or mv.states  # no row: its command's stance
            prim = self._pick_primary_state(v_states)
            self._jump_to_state(prim.group, prim.anim, sync_hit=self.var_sync_action_hit.get())
        else:
            self._refresh_move_timeline()

    def _pick_editor_move(self, em: EditorMove) -> None:
        """Select a move of the movelist page: its catalog move and version (specials, hypers, follow-ups, assists)
        fill the version dropdown, then the view jumps to the move's state."""
        self.current_editor_move = em
        if em.form_index is not None:  # a move of one form: preview it in that form's palette (a shared move keeps the pick)
            self.set_form(em.form_index)
        self._refresh_override_panel()
        mv = self.char_catalog.move_by_key(em.catalog_key) if self.char_catalog and em.catalog_key else None
        self.current_move = mv
        if mv is not None and mv.version(em.vkey) is not None:
            self.current_version_key = em.vkey
        else:
            self.current_version_key = mv.versions[0].key if mv is not None and mv.versions else "*"
        self._refresh_version_dropdown()
        states = [StateInfo(g, a, effect=eff) for g, a, eff in em.states]
        if states:
            # The first state with an attack hitbox, else the move's primary state (a dash into a slash opens the slash)
            prim = self._pick_primary_state(states)
            self._jump_to_state(prim.group, prim.anim, sync_hit=self.var_sync_action_hit.get())
            if self.current_editor_move is not em:  # the state mapped to another entry (shared states): keep the pick
                self.current_editor_move = em
                self._refresh_move_dropdown()
                self._refresh_override_panel()
        else:  # e.g. an air throw: nothing in the animation scripts to show
            self._refresh_move_timeline()
            self.set_status(f"{em.label}: no animation state of its own.")

    @staticmethod
    def _has_attack_hitbox(fb: FrameBox) -> bool:
        """True iff this FrameBox has an active attack hitbox (src/hit.c:84,91: atck_box2 < 0 is a throw/proximity box)."""
        atck2 = fb.atck_box2 - 0x10000 if fb.atck_box2 >= 0x8000 else fb.atck_box2
        return bool((fb.atck_box & BOX_MASK) or (atck2 > 0 and (atck2 & BOX_MASK)))

    def _pick_primary_state(self, states: List[StateInfo]) -> StateInfo:
        if self.char_data:
            for st in states:
                if st.effect:
                    continue
                act = next((a for a in self.char_data.actions if a.group == st.group and a.anim_idx == st.anim), None)
                if act and act.seq_name in self.char_data.sequences:
                    for fr in self.char_data.sequences[act.seq_name].frames():
                        fb = self._get_frame_box(fr.box)
                        if self._has_attack_hitbox(fb) and not (fr.atck & ATE):
                            return st
        return next((s for s in states if not s.effect), states[0])

    def _on_version_selected(self, _evt=None) -> None:
        """The version in the version model changed (`cb_version.current(i)`): select it."""
        if not self.current_move or not self.current_move.versions:
            return
        idx = self.cb_version.current()
        if 0 <= idx < len(self.current_move.versions):
            self._set_version(self.current_move.versions[idx].key)

    def _set_version(self, vkey: str) -> None:
        """Select a version of the selected move (a version row of the tree): its matching movelist row, state and hit row."""
        if not self.current_move or self.current_move.version(vkey) is None:
            return
        self.current_version_key = vkey
        self._refresh_version_dropdown()
        # The version picks the matching entry of the Move dropdown (Hadouken (LP) -> Hadouken (HP))
        cur = self.current_editor_move
        if cur is not None:
            same = [m for m in self.editor_moves if m.catalog_key == self.current_move.key and m.vkey == self.current_version_key]
            same = [m for m in same if m.category == cur.category] or same
            if same and cur not in same and cur.category in ("Specials", "Hypers", "Assists"):
                self.current_editor_move = same[0]
                self._refresh_move_dropdown()
        # If current state isn't valid for this version, switch to matching state
        air = _ed.move_air(self.current_move, self.current_editor_move)  # the stance of the version's row
        if self.current_action:
            cur_ref = (self.current_action.group, self.current_action.anim_idx)
            v_states = self.current_move.states_for(self.current_version_key, air, vc=True)  # a Variable Counter's state is valid too
            if v_states and not any(s.ref == cur_ref for s in v_states):
                prim = self._pick_primary_state(v_states)
                self._jump_to_state(prim.group, prim.anim, sync_hit=self.var_sync_action_hit.get())
                return
        if self.var_sync_action_hit.get():
            hid = self.current_move.primary_hit(self.current_version_key, air)
            if hid is not None:
                self._select_atck_no(hid, from_sync=True)
        self._refresh_move_timeline()

    def _on_sync_toggled(self) -> None:
        if self.var_sync_action_hit.get() and self.current_action:
            self._sync_hit_from_action(self.current_action)

    def _sync_hit_from_action(self, act: ActionEntry) -> None:
        chosen: Optional[int] = None
        # 1) Check move catalog state hits for current version
        if self.current_move:
            for st in self.current_move.states:
                if st.ref == (act.group, act.anim_idx):
                    v_hits = st.hits.get(self.current_version_key) or st.hits.get("*")
                    if not v_hits and st.hits:
                        v_hits = next(iter(st.hits.values()))
                    if v_hits:
                        chosen = v_hits[0]
                    break
        # 2) The movelist page's hit row of the move that owns the state (command normals have no catalog move,
        #    and their states carry no atck_no in the source the candidates are read from)
        em = self.current_editor_move
        if chosen is None and em is not None and em.atck_no is not None and any(
            s[0] == act.group and s[1] == act.anim_idx for s in em.states
        ):
            chosen = em.atck_no
        # 3) Fallback to ActionEntry's detected candidates
        if chosen is None and act.atck_candidates:
            chosen = act.atck_candidates[0]

        if chosen is not None and self.char_data and 0 <= chosen < len(self.char_data.hit_data):
            self.no_active_hit_data = False
            self._select_atck_no(chosen, from_sync=True)
        else:
            self.no_active_hit_data = True
            self._sync_whiff_special_ui()
            self._update_physics_readouts()

    def _select_action(self, act: ActionEntry, sync_hit: bool = True) -> None:
        self.stop_play()
        self.current_action = act
        self.current_seq = self.char_data.sequences.get(act.seq_name) if self.char_data else None
        self.current_frame_idx = 0
        self.current_tick_in_frame = 0

        # Update Move & Version dropdowns if this state belongs to a cataloged move
        if self.char_catalog:
            matches = self.char_catalog.state_info(act.group, act.anim_idx)
            if matches:
                if self.current_move and any(m is self.current_move for m, _ in matches):
                    mv, st = next((m, s) for m, s in matches if m is self.current_move)
                else:
                    mv, st = matches[0]
                    self.current_move = mv
                if st.versions and self.current_version_key not in st.versions:
                    self.current_version_key = next((v.key for v in mv.versions if v.key in st.versions), mv.versions[0].key if mv.versions else "*")
            else:
                self.current_move = None
                self.current_version_key = "*"
            self.current_editor_move = self._editor_move_for_state(act.group, act.anim_idx)
            self._refresh_move_dropdown()
            self._refresh_version_dropdown()

        self._sync_frame_to_ui()
        self._refresh_timeline()
        self._refresh_move_timeline()
        self._sync_tree_highlight()

        if sync_hit and self.var_sync_action_hit.get():
            self._sync_hit_from_action(act)
        else:
            self.no_active_hit_data = False
            self._sync_whiff_special_ui()
        self._sync_cancel_to_ui()
        self._redraw_canvas()

    def _schedule_live_readout(self) -> None:
        """Recompute the [C]/[M] readout shortly after the last change (frame, hit, box and bounce edits, undo/redo)."""
        if self._live_after_id is not None:
            try:
                self.root.after_cancel(self._live_after_id)
            except tk.TclError:
                pass
        self._live_after_id = self.root.after(LIVE_DEBOUNCE_MS, self._flush_live_readout)

    def _flush_live_readout(self) -> None:
        """Run a scheduled recompute now (the debounce timer's target; tests call it instead of waiting)."""
        if self._live_after_id is not None:
            try:
                self.root.after_cancel(self._live_after_id)
            except tk.TclError:
                pass
            self._live_after_id = None
        try:
            self._refresh_live_readout()
        except tk.TclError:  # the window is going away
            pass

    def _refresh_live_readout(self) -> None:
        """[C] st/act/rec/hit/blk + properties of the selected move computed from the edited data, [M] from the
        measured results, and a highlight on each column where they differ."""
        em = self.current_editor_move
        self.live_c, self.live_m, self.live_diff = None, None, set()
        c_vals = {k: "-" for k in LIVE_COLS}
        m_vals: Optional[Dict[str, str]] = None
        props_txt = measured_txt = recipe_txt = ""
        if em is None or not self.char_data:
            props_txt = "No move selected"
        elif em.row is None:  # an assist entry: no frame data row of its own
            props_txt = "Props: " + (", ".join(em.props) or "-")
            measured_txt = "Assist entry: no frame data row of its own"
        else:
            row = live_row(pl_data_from_char(self.char_data), em, ref_damage(self.repo_root), self.bounce_rules)
            self.live_c = row
            c_vals = row.values()
            props_txt = "Props: " + (", ".join(row.props) or "-")
            recipe_txt = f"Measure: setup={row.setup or '-'}  input={row.measure_input or row.input or '-'}  guard={row.guard}"
            meas = load_measured(self.repo_root).get((self.char_id, em.move_id))
            self.live_m = meas
            if meas is None:
                measured_txt = "[M] not measured"
            elif meas.status != "OK":
                measured_txt = f"[M] {meas.status}" + (f" ({meas.note})" if meas.note else "")
            else:
                m_vals = measured_page_values(meas, row.computed or c_vals)
                self.live_diff = {k for k in LIVE_COLS if m_vals[k] != c_vals[k]}
                measured_txt = "[M] OK" + (f" ({meas.note})" if meas.note else "")
                if self.live_diff:
                    measured_txt += "  differs: " + ", ".join(k for k in LIVE_COLS if k in self.live_diff)
                else:
                    measured_txt += "  matches [C]"
        for col in LIVE_COLS:
            bad = col in self.live_diff
            bg = LIVE_DIFF_BG if bad else self._live_default_bg
            fg = self.theme.c["diff_fg"] if bad else self.theme.c["field_fg"]
            self.live_cells["C"][col].configure(text=c_vals[col], bg=bg, fg=fg)
            self.live_cells["M"][col].configure(text=m_vals[col] if m_vals else "-", bg=bg, fg=fg)
        self.var_live_props.set(props_txt)
        self.var_live_measured.set(measured_txt)
        self.var_live_recipe.set(recipe_txt)

    def _refresh_move_timeline(self) -> None:
        self._schedule_live_readout()
        for w in self.move_states_bar.winfo_children():
            w.destroy()
        mv = self.current_move
        if not mv or not self.char_data:
            self.var_move_timing.set("No Move selected (standalone state).")
            self.var_move_notes.set("")
            return

        # Sum timing across main (non-effect) states for current version, in the stance of its row
        states = mv.states_for(self.current_version_key, _ed.move_air(mv, self.current_editor_move)) or mv.states
        total_f = 0
        main_count = 0
        for st in states:
            if st.effect:
                continue
            main_count += 1
            act = next((a for a in self.char_data.actions if a.group == st.group and a.anim_idx == st.anim), None)
            if act and act.seq_name in self.char_data.sequences:
                total_f += sum(self._frame_dur(fr) for fr in self.char_data.sequences[act.seq_name].frames())

        timer_bits: List[str] = []
        for t in mv.timers:
            val = t.values.get(self.current_version_key)
            if val is None and t.values:
                val = next(iter(t.values.values()))
            if val is not None:
                timer_bits.append(f"{t.func}:{t.line} {t.field_name}={val}F")
        timer_str = (" | Code timers: " + ", ".join(timer_bits)) if timer_bits else ""
        self.var_move_timing.set(f"{mv.name} [{self.current_version_key}]: {main_count} main states, {total_f}F anim total{timer_str}")

        notes = list(mv.notes)
        self.var_move_notes.set(" • ".join(notes[:3]) if notes else "")

        # Clickable state buttons
        cur_ref = (self.current_action.group, self.current_action.anim_idx) if self.current_action else None
        for idx, st in enumerate(states[:14]):
            short = st.label.split(":", 1)[-1].strip() if ":" in st.label else f"{st.group}:{st.anim:02d}"
            if len(short) > 22:
                short = short[:21] + "…"
            prefix = "▶ " if st.ref == cur_ref else ""
            btn = ttk.Button(
                self.move_states_bar,
                text=f"{prefix}{st.group}:{st.anim:02d} {short}",
                command=lambda g=st.group, a=st.anim: self._jump_to_state(g, a, sync_hit=self.var_sync_action_hit.get()),
            )
            btn.pack(side="left", padx=1, pady=1)
            attach_tooltip(btn, f"{st.label}\nFuncs: {', '.join(st.funcs)}")

    def _scale_current_state_duration(self, mult: float, delta: int) -> None:
        if not self.current_seq:
            return
        frs = self._current_frames()
        if not frs:
            return
        self._push_undo()
        changed = False
        for fr in frs:
            c = fr.ctr & 0xFF
            if fr.ctr < 0 or c == 255:
                continue  # preserve hold sentinel
            new_c = max(1, min(254, int(round(c * mult)) + delta))
            if new_c != c:
                fr.ctr = new_c
                changed = True
        if changed:
            self.dirty_data = True
            self._sync_frame_to_ui()
            self._refresh_timeline()
            self._refresh_move_timeline()
            self.set_status("Adjusted frame durations for current state (Ctrl+Z to undo).")

    def _refresh_atck_dropdown(self) -> None:
        if not self.char_data:
            return
        vals: List[str] = []
        for idx, hd in enumerate(self.char_data.hit_data):
            cat_lbl = self.char_catalog.hit_label(idx) if self.char_catalog else ""
            nm = cat_lbl or hd.comment or self.char_data.atck_names.get(idx, "")
            tag = "[empty]" if hd.is_empty() else f"dmg={hd.damage}"
            vals.append(f"0x{idx:02X} ({idx:3d}) {tag} — {nm[:56]}")
        self.cb_atck.configure(values=vals)
        if 0 <= self.current_atck_no < len(vals):
            self.cb_atck.current(self.current_atck_no)
        self._refreshing_hit_row = True
        try:
            self.var_hit_row.set(str(self.current_atck_no))
            if hasattr(self, "sp_hit_row"):
                self.sp_hit_row.configure(to=max(0, len(vals) - 1))
        finally:
            self._refreshing_hit_row = False

    def _select_atck_no(self, atck_no: int, from_sync: bool = False) -> None:
        if not self.char_data:
            return
        if 0 <= atck_no < len(self.char_data.hit_data):
            self.no_active_hit_data = False
            self.current_atck_no = atck_no
            self._refresh_atck_dropdown()
            self.cb_atck.current(atck_no)
            self._sync_hit_data_to_ui()
            self._redraw_canvas()

            if not from_sync and self.var_sync_action_hit.get():
                # Jump to the move's primary state for this atck_no
                if self.char_catalog:
                    mvs = self.char_catalog.moves_for_hit(atck_no)
                    if mvs:
                        mv = mvs[0]
                        self.current_move = mv
                        # Pick a version that uses this atck_no
                        hi = next((h for h in mv.hits if h.atck_no == atck_no), None)
                        if hi and hi.versions:
                            self.current_version_key = next((v.key for v in mv.versions if v.key in hi.versions), self.current_version_key)
                        # the stance that plays this hit row, else the move's own
                        v_states = mv.states_for(self.current_version_key, _ed.move_air(mv, self.current_editor_move, hi)) or mv.states
                        if v_states:
                            prim = self._pick_primary_state(v_states)
                            self._jump_to_state(prim.group, prim.anim, sync_hit=False)
                            return
                # Fallback: first ActionEntry listing this atck_no
                cand = next((a for a in self.char_data.actions if atck_no in a.atck_candidates), None)
                if cand is not None:
                    self._jump_to_state(cand.group, cand.anim_idx, sync_hit=False)

    def _add_hit_data_entry(self) -> None:
        if not self.char_data:
            return
        self._push_undo()
        # Find first empty slot >= 0x12 or append
        slot = next((i for i in range(0x12, len(self.char_data.hit_data)) if self.char_data.hit_data[i].is_empty()), -1)
        if slot < 0:
            slot = len(self.char_data.hit_data)
            self.char_data.hit_data.append(HitData(damage=10, hit_stop=10, guard_time=0, damage_kind=0x20, hit_mark=1, score=8, hit_se=6, comment="Custom Attack"))
        else:
            self.char_data.hit_data[slot] = HitData(damage=10, hit_stop=10, guard_time=0, damage_kind=0x20, hit_mark=1, score=8, hit_se=6, comment="Custom Attack")
        self.dirty_data = True
        self._refresh_atck_dropdown()
        self._select_atck_no(slot, from_sync=True)
        self.set_status(f"Created new attack entry at atck_no 0x{slot:02X} ({slot}).")

    # ------------------------------------------------------------------
    # Frame Helpers & Animation Player
    # ------------------------------------------------------------------

    def _current_frames(self) -> List[CGFrame]:
        return self.current_seq.frames() if self.current_seq else []

    def _current_frame(self) -> Optional[CGFrame]:
        frs = self._current_frames()
        if not frs:
            return None
        if self.current_frame_idx >= len(frs):
            self.current_frame_idx = len(frs) - 1
        if self.current_frame_idx < 0:
            self.current_frame_idx = 0
        return frs[self.current_frame_idx]

    def _frame_dur(self, fr: CGFrame) -> int:
        return frame_duration(fr)[0]

    def _compute_timing_summary(self) -> None:
        frs = self._current_frames()
        if not frs:
            self.var_timing_summary.set("No frames")
            return
        boxes = self.char_data.frame_boxes if self.char_data else []
        t = compute_sequence_timing(frs, boxes, count_atk_flag=False)
        inv = invuln_label(self._current_invuln_spans())
        inv_txt = f" | {inv}" if inv else ""
        if t.startup is not None:
            act_str = f"{t.active}F ({t.active_hits}F hit)" if t.active_gaps > 0 else f"{t.active}F"
            self.var_timing_summary.set(
                f"Startup: {t.startup}F | Active: {act_str} | Recovery: {t.recovery}F | Total: {t.total}F{inv_txt}"
            )
        else:
            self.var_timing_summary.set(f"Non-attack / Neutral | Frames: {len(frs)} | Total: {t.total}F{inv_txt}")

    def _current_state_is_effect(self) -> bool:
        """True when the selected state is played by a projectile / effect object, not by the fighter."""
        act = self.current_action
        if act is None:
            return False
        if self.current_move:
            for st in self.current_move.states:
                if st.ref == (act.group, act.anim_idx):
                    return st.effect
        return act.group == 23  # Char_Effect

    def _current_invuln_spans(self) -> List[Tuple[int, int]]:
        """1-based inclusive tick spans of the current state with no hurtbox, via frame_data.invuln_spans.

        Effect states (projectiles) are skipped: their empty hurtboxes are not invulnerability.
        """
        frs = self._current_frames()
        act = self.current_action
        if not frs or act is None or not self.char_data or self._current_state_is_effect():
            return []
        return invuln_spans(pl_data_from_char(self.char_data), [(act.group, act.anim_idx, False)])

    def _sync_frame_to_ui(self) -> None:
        frs = self._current_frames()
        fr = self._current_frame()
        self._compute_timing_summary()
        if not fr:
            self.var_frame_status.set("No animation frames")
            return

        total_ticks = sum(self._frame_dur(f) for f in frs)
        dur = self._frame_dur(fr)
        tick_pos = sum(self._frame_dur(frs[i]) for i in range(self.current_frame_idx)) + (self.current_tick_in_frame + 1 if dur else 0)
        hold_note = " (HOLD)" if (fr.ctr & 0xFF) == 255 else ""
        self.var_frame_status.set(
            f"Step {self.current_frame_idx + 1}/{len(frs)} (step tick {self.current_tick_in_frame + 1 if dur else 0}/{dur}{hold_note}) | Total {tick_pos}/{total_ticks}F"
        )

        # If this active frame carries a specific multi-hit atck_no in flag1, display hint/switch if appropriate
        self._suppress_callbacks = True
        try:
            self.var_fr_ctr.set(fr.ctr if fr.ctr < 128 else fr.ctr - 256)
            self.var_fr_spr.set(fr.spr)
            self.var_fr_box.set(fr.box)
            self.var_fr_atk.set(bool(fr.atck & ATK))
            self.var_fr_ate.set(bool(fr.atck & ATE))
            self.var_fr_ng.set(bool(fr.atck & CG_ATCK_NG))
            self.var_fr_flag1.set(fr.flag1)
            self.var_fr_se.set(fr.se)
            self.var_fr_zoom.set(fr.zoom)
            self.var_fr_prio.set(fr.prio if fr.prio < 128 else fr.prio - 256)
            self.var_fr_shadow.set(fr.shadow)
            self.var_fr_prm.set(fr.prm if fr.prm < 128 else fr.prm - 256)
            self.var_fr_type.set(fr.ftype if fr.ftype < 128 else fr.ftype - 256)
            self.var_fr_spawn.set(bool(fr.ftype & FRAME_TYPE_SPAWN))
            self.var_fr_flag2.set(fr.flag2)
            self.var_fr_rival.set(fr.rival)
        finally:
            self._suppress_callbacks = False
        self._update_flag1_button(fr)

        # Auto-pick meaningful hitbox slot if current has 0
        fb = self._get_frame_box(fr.box)
        if self.selected_box_slot != "push_box" and (self._get_slot_raw(fb, self.selected_box_slot) & BOX_MASK) == 0:
            for s in BOX_SLOT_ORDER[:-1]:
                if (self._get_slot_raw(fb, s) & BOX_MASK) != 0:
                    self.selected_box_slot = s
                    break
        self.var_hb_slot.set(self.selected_box_slot)
        self._sync_hitbox_fields_to_ui()

    def _on_frame_fields_changed(self) -> None:
        if self._suppress_callbacks:
            return
        fr = self._current_frame()
        if not fr:
            return
        self._push_undo()
        fr.ctr = int(self.var_fr_ctr.get()) & 0xFF
        fr.spr = int(self.var_fr_spr.get())
        fr.box = max(0, int(self.var_fr_box.get()))
        if self.char_data:
            while fr.box >= len(self.char_data.frame_boxes):
                self.char_data.frame_boxes.append(FrameBox())
        atck = 0
        if self.var_fr_atk.get():
            atck |= ATK
        if self.var_fr_ate.get():
            atck |= ATE
        if self.var_fr_ng.get():
            atck |= CG_ATCK_NG
        fr.atck = merge_bits(fr.atck, atck, 0xE0)
        fr.flag1 = int(self.var_fr_flag1.get()) & 0xFF
        fr.se = int(self.var_fr_se.get()) & 0xFF
        fr.zoom = int(self.var_fr_zoom.get()) & 0xFF
        fr.prio = int(self.var_fr_prio.get()) & 0xFF
        fr.shadow = int(self.var_fr_shadow.get()) & 0xFF
        fr.prm = int(self.var_fr_prm.get()) & 0xFF
        fr.ftype = int(self.var_fr_type.get()) & 0xFF
        fr.flag2 = int(self.var_fr_flag2.get()) & 0xFF
        fr.rival = int(self.var_fr_rival.get()) & 0xFFFF
        self.dirty_data = True
        self._sync_frame_to_ui()
        self._refresh_timeline()
        self._redraw_canvas()

    def _on_spawn_toggled(self) -> None:
        """The 'spawn 0x80' checkbox sets / clears bit 0x80 of the frame's type byte (var_fr_type is the signed view)."""
        if self._suppress_callbacks:
            return
        cur = int(self.var_fr_type.get()) & 0xFF
        new = (cur | FRAME_TYPE_SPAWN) if self.var_fr_spawn.get() else (cur & ~FRAME_TYPE_SPAWN & 0xFF)
        self.var_fr_type.set(new if new < 128 else new - 256)
        self._on_frame_fields_changed()

    def _flag1_target_atck(self, fr: CGFrame) -> Optional[int]:
        """The HIT_DATA entry a frame's flag1 selects, or None.

        The engine copies flag1 into cg_flag1 when the frame starts (include/pl_data.h:109, CHAR_DATA) and each
        character's move code reads it: most do `pl_w->atck_no = pl_w->cg_flag1; HIT_RESET(pl_w);` (a direct
        atck_no, e.g. s_pl00.c:1630, s_pl0a.c:699, s_pl1e.c:1168); a few add a base (s_pl03.c:1650 +49,
        s_pl15.c:1132 +0x33, s_pl20.c:1919 +73, s_pl07.c:1511 level*2+75). Here the direct reading is used.
        """
        if not self.char_data or not fr.flag1:
            return None
        n = fr.flag1
        if 0 < n < len(self.char_data.hit_data) and not self.char_data.hit_data[n].is_empty():
            return n
        return None

    def _update_flag1_button(self, fr: CGFrame) -> None:
        if not hasattr(self, "btn_flag1_jump"):
            return
        n = self._flag1_target_atck(fr)
        if n is None:
            self.var_flag1_text.set("flag1 → atck")
            self.btn_flag1_jump.configure(state="disabled")
            self._tip_flag1_jump.set_text(FIELD_TOOLTIPS["fr_flag1_jump"])
            return
        known = {h.atck_no for h in self.current_move.hits} if self.current_move else set()
        listed = not known or n in known
        self.var_flag1_text.set(f"flag1 → atck 0x{n:02X}" + ("" if listed else " (?)"))
        self.btn_flag1_jump.configure(state="normal")
        tip = FIELD_TOOLTIPS["fr_flag1_jump"]
        if not listed:
            tip += " This atck_no is not listed for the selected move: its code may add a base offset, so check before editing."
        self._tip_flag1_jump.set_text(tip)

    def _jump_to_flag1_atck(self) -> None:
        fr = self._current_frame()
        if fr is None:
            return
        n = self._flag1_target_atck(fr)
        if n is None:
            return
        # from_sync=True: only select the Hit Data entry; do not jump away from the state being edited.
        self._select_atck_no(n, from_sync=True)
        self.set_status(f"Selected Hit Data 0x{n:02X} ({n}) named by this frame's flag1.")

    def _duplicate_current_frame(self) -> None:
        if not self.current_seq:
            return
        fr = self._current_frame()
        if not fr:
            return
        self._push_undo()
        # Find position in seq.items
        seen = -1
        for i, it in enumerate(self.current_seq.items):
            if isinstance(it, CGFrame):
                seen += 1
                if seen == self.current_frame_idx:
                    dup = fr.clone()
                    # Clear END_OF_DATA on earlier frame if inserting before last
                    if dup.end & 0x80:
                        dup.end &= ~0x80
                    self.current_seq.items.insert(i, dup)
                    self.dirty_data = True
                    self.current_frame_idx += 1
                    self._sync_frame_to_ui()
                    self._refresh_timeline()
                    self._redraw_canvas()
                    return

    def _delete_current_frame(self) -> None:
        if not self.current_seq:
            return
        frs = self._current_frames()
        if len(frs) <= 1:
            messagebox.showinfo("Delete Frame", "Cannot delete the only frame in a sequence.")
            return
        self._push_undo()
        seen = -1
        for i, it in enumerate(self.current_seq.items):
            if isinstance(it, CGFrame):
                seen += 1
                if seen == self.current_frame_idx:
                    was_end = bool(it.end & 0x80)
                    self.current_seq.items.pop(i)
                    rem = self.current_seq.frames()
                    if was_end and rem:
                        rem[-1].end |= 0x80
                    self.current_frame_idx = min(self.current_frame_idx, len(rem) - 1)
                    self.current_tick_in_frame = 0
                    self.dirty_data = True
                    self._sync_frame_to_ui()
                    self._refresh_timeline()
                    self._redraw_canvas()
                    return

    def _refresh_timeline(self) -> None:
        self.timeline.delete("all")
        frs = self._current_frames()
        if not frs:
            return
        w = max(200, self.timeline.winfo_width() or 600)
        h = max(18, self.timeline.winfo_height() or 26)
        durs = [self._frame_dur(fr) for fr in frs]
        total = max(1, sum(durs))
        show_invuln = not self._current_state_is_effect()
        tc = self.theme.c
        x = 0.0
        for idx, (fr, dur) in enumerate(zip(frs, durs)):
            if not dur:
                continue
            bw = (dur / total) * w
            fb = self._get_frame_box(fr.box)
            if self._has_attack_hitbox(fb) and not (fr.atck & ATE):
                col = tc["tl_hit"]
            elif fr.atck & ATE:
                col = tc["tl_ate"]
            elif fr.atck & CG_ATCK_NG:
                col = tc["tl_ng"]
            elif fr.atck & ATK:
                col = tc["tl_atk"]
            else:
                col = tc["tl_idle"]
            outline = tc["tl_cur"] if idx == self.current_frame_idx else tc["tl_marker_edge"]
            lw = 2 if idx == self.current_frame_idx else 1
            self.timeline.create_rectangle(x, 1, x + bw, h - 1, fill=col, outline=outline, width=lw)
            if bw >= 16:
                self.timeline.create_text(x + bw / 2, h / 2 + 2, text=f"{dur}", fill=tc["tl_text"], font=("Consolas", 8))
            # No hurtbox (same test as frame_data.invuln_spans): cyan bar along the top.
            if show_invuln and _body_free(fb):
                self.timeline.create_rectangle(x + 1, 2, x + bw - 1, 6, fill=tc["tl_invuln"], outline="", tags=("invuln_bar",))
            # atck_box2 with 0x8000 is a throw / proximity box, not an active hitbox: purple bar along the bottom.
            if (fb.atck_box2 & 0x8000) and (fb.atck_box2 & BOX_MASK):
                self.timeline.create_rectangle(x + 1, h - 6, x + bw - 1, h - 2, fill=tc["tl_throw"], outline="", tags=("throw_bar",))
            # ftype & 0x80: the projectile / effect spawns on this frame: yellow diamond at its start.
            if fr.ftype & FRAME_TYPE_SPAWN:
                cx, cy = x + min(6.0, bw / 2.0), 10.0
                self.timeline.create_polygon(
                    cx, cy - 4, cx + 4, cy, cx, cy + 4, cx - 4, cy, fill=tc["tl_spawn"], outline=tc["tl_marker_edge"], tags=("spawn_marker",)
                )
            x += bw

    def _on_timeline_click(self, event) -> None:
        frs = self._current_frames()
        if not frs:
            return
        w = max(1, self.timeline.winfo_width())
        durs = [self._frame_dur(fr) for fr in frs]
        total = sum(durs)
        target_tick = (event.x / w) * total
        acc = 0
        for idx, dur in enumerate(durs):
            if dur and (target_tick < acc + dur or not any(durs[idx + 1:])):
                self.current_frame_idx = idx
                self.current_tick_in_frame = max(0, min(dur - 1, int(target_tick - acc)))
                self._sync_frame_to_ui()
                self._refresh_timeline()
                self._redraw_canvas()
                return
            acc += dur

    def first_frame(self) -> None:
        self.stop_play()
        self.current_frame_idx = 0
        self.current_tick_in_frame = 0
        self._sync_frame_to_ui()
        self._refresh_timeline()
        self._redraw_canvas()

    def last_frame(self) -> None:
        self.stop_play()
        frs = self._current_frames()
        if not frs:
            return
        self.current_frame_idx = len(frs) - 1
        self.current_tick_in_frame = 0
        self._sync_frame_to_ui()
        self._refresh_timeline()
        self._redraw_canvas()

    def prev_frame(self) -> None:
        self.stop_play()
        frs = self._current_frames()
        if not frs:
            return
        self.current_frame_idx = (self.current_frame_idx - 1) % len(frs)
        self.current_tick_in_frame = 0
        self._sync_frame_to_ui()
        self._refresh_timeline()
        self._redraw_canvas()

    def next_frame(self) -> None:
        self.stop_play()
        frs = self._current_frames()
        if not frs:
            return
        self.current_frame_idx = (self.current_frame_idx + 1) % len(frs)
        self.current_tick_in_frame = 0
        self._sync_frame_to_ui()
        self._refresh_timeline()
        self._redraw_canvas()

    def prev_tick(self) -> None:
        self.stop_play()
        frs = self._current_frames()
        if not frs:
            return
        if self.current_tick_in_frame > 0:
            self.current_tick_in_frame -= 1
        else:
            for _ in frs:
                self.current_frame_idx = (self.current_frame_idx - 1) % len(frs)
                if self._frame_dur(frs[self.current_frame_idx]):
                    break
            self.current_tick_in_frame = max(0, self._frame_dur(frs[self.current_frame_idx]) - 1)
        self._sync_frame_to_ui()
        self._refresh_timeline()
        self._redraw_canvas()

    def next_tick(self) -> None:
        self.stop_play()
        self._advance_ticks(1)

    def _advance_ticks(self, ticks: int) -> None:
        frs = self._current_frames()
        if not frs or ticks <= 0:
            return
        changed_frame = False
        for _ in range(ticks):
            if not any(self._frame_dur(fr) for fr in frs):
                self.stop_play()
                break
            while not self._frame_dur(frs[self.current_frame_idx]):
                if self.current_frame_idx + 1 < len(frs):
                    self.current_frame_idx += 1
                elif self.var_loop.get():
                    self.current_frame_idx = 0
                else:
                    self.stop_play()
                    break
                changed_frame = True
            if not self._frame_dur(frs[self.current_frame_idx]):
                break
            dur = self._frame_dur(frs[self.current_frame_idx])
            self.current_tick_in_frame += 1
            if self.current_tick_in_frame >= dur:
                self.current_tick_in_frame = 0
                if self.current_frame_idx + 1 < len(frs):
                    self.current_frame_idx += 1
                    changed_frame = True
                elif self.var_loop.get():
                    self.current_frame_idx = 0
                    changed_frame = True
                else:
                    self.current_tick_in_frame = max(0, dur - 1)
                    self.stop_play()
                    break
                # Zero-duration rows are crossed in this same tick.
                while not self._frame_dur(frs[self.current_frame_idx]):
                    if self.current_frame_idx + 1 < len(frs):
                        self.current_frame_idx += 1
                    elif self.var_loop.get():
                        self.current_frame_idx = 0
                    else:
                        self.stop_play()
                        break
        self._sync_frame_to_ui()
        self._refresh_timeline()
        if changed_frame or not self.is_playing:
            self._redraw_canvas()

    def toggle_play(self) -> None:
        if self.is_playing:
            self.stop_play()
        else:
            if not self._current_frames():
                return
            import time
            self.is_playing = True
            self.btn_play.configure(text="Pause")
            self._tick_accum = 0.0
            self._last_play_time = time.perf_counter()
            self._play_step()

    def stop_play(self) -> None:
        self.is_playing = False
        if self._play_after_id is not None:
            try:
                self.root.after_cancel(self._play_after_id)
            except Exception:
                pass
            self._play_after_id = None
        self.btn_play.configure(text="Play")

    def _play_step(self) -> None:
        if not self.is_playing:
            return
        import time
        now = time.perf_counter()
        dt = min(0.1, max(0.001, now - self._last_play_time))
        self._last_play_time = now
        speed = max(0.01, float(self.var_speed.get() or 1.0))
        self._tick_accum += dt * 60.0 * speed
        step = int(self._tick_accum)
        if step >= 1:
            self._tick_accum -= step
            self._advance_ticks(step)
        if self.is_playing:
            self._play_after_id = self.root.after(16, self._play_step)

    # ------------------------------------------------------------------
    # Canvas Rendering & Interactive Hitbox Drag/Drop
    # ------------------------------------------------------------------

    def _aspect_scales(self) -> Tuple[float, float]:
        z = max(1, int(self.var_zoom.get() or 3))
        if self.var_aspect_43.get():
            return z * 1.0, z * (DOT_Y_SCALE / DOT_X_SCALE)  # Relative aspect 1.2857x taller, preserving dot readability
        return float(z), float(z)

    def _center_canvas(self) -> None:
        cw = self.canvas.winfo_width() or 680
        ch = self.canvas.winfo_height() or 520
        self.origin_px_x = cw * 0.45
        self.origin_px_y = ch * 0.78
        self._redraw_canvas()

    def _get_frame_box(self, fb_idx: int) -> FrameBox:
        if not self.char_data or fb_idx < 0 or fb_idx >= len(self.char_data.frame_boxes):
            return FrameBox()
        return self.char_data.frame_boxes[fb_idx]

    def _get_slot_raw(self, fb: FrameBox, slot: str) -> int:
        if slot == "push_box":
            return PUSH_BOX_BASE + self.selected_push_stance
        return getattr(fb, slot, 0)

    def _set_slot_raw(self, fb: FrameBox, slot: str, value: int) -> None:
        if slot != "push_box":
            setattr(fb, slot, value & 0xFFFF)

    def _resolve_box_for_slot(self, fb: FrameBox, slot: str) -> Tuple[int, Optional[HitBox]]:
        if not self.char_data:
            return 0, None
        raw = self._get_slot_raw(fb, slot)
        hb_idx = raw if slot == "push_box" else (raw & BOX_MASK)
        if hb_idx <= 0 or hb_idx >= len(self.char_data.hit_boxes):
            return hb_idx, None
        return hb_idx, self.char_data.hit_boxes[hb_idx]

    def _dots_rect_for_box(self, hb: HitBox, is_push: bool) -> Tuple[float, float, float, float]:
        """Return (left, top, right, bottom) in viewer dot space around origin (0,0) (with Face-Right mirror if active)."""
        # Native coords: x negative = forward (left), y negative = up (pushbox y is positive up so negated like hit_box_disp)
        ny = -hb.y if is_push else hb.y
        nx = -hb.x if self.var_face_right.get() else hb.x
        return (float(nx - hb.w), float(ny - hb.h), float(nx + hb.w), float(ny + hb.h))

    def _redraw_canvas(self) -> None:
        self.canvas.delete("all")
        self.box_screen_rects.clear()
        cw = self.canvas.winfo_width() or 680
        ch = self.canvas.winfo_height() or 520
        sx, sy = self._aspect_scales()
        ox, oy = self.origin_px_x, self.origin_px_y

        # Background grid + ground line + origin crosshairs
        tc = self.theme.c
        step_x = 32 * sx
        step_y = 32 * sy
        if step_x >= 16:
            gx = ox % step_x
            while gx < cw:
                self.canvas.create_line(gx, 0, gx, ch, fill=tc["grid"])
                gx += step_x
        if step_y >= 16:
            gy = oy % step_y
            while gy < ch:
                self.canvas.create_line(0, gy, cw, gy, fill=tc["grid"])
                gy += step_y

        self.canvas.create_line(0, oy, cw, oy, fill=tc["ground"], width=2)
        self.canvas.create_line(ox, 0, ox, ch, fill=tc["axis"], dash=(4, 4))

        fr = self._current_frame()
        if not fr or not self.char_data:
            return

        # Render sprite
        face_right = self.var_face_right.get()
        if self.pl_archive and fr.spr >= 0:
            prm = self.char_data.spr_prm[fr.zoom] if 0 <= fr.zoom < len(self.char_data.spr_prm) else None
            key = (fr.spr, self.palette_idx, self.form_idx, face_right, fr.zoom, round(sx, 3), round(sy, 3))
            img = self.sprite_cache.get(key)
            if img is None:
                rendered = self.pl_archive.render_sprite(
                    fr.spr, self.palette_idx, flip_h=face_right, spr_prm=prm, form=self.form_idx
                )
                if rendered is not None:
                    rw, rh, rgba, rox, roy = rendered
                    rw_s, rh_s, rgba_s, _, _ = scale_rgba_nearest(rw, rh, rgba, rox, roy, sx, sy)
                    png = rgba_to_png_bytes(rw_s, rh_s, rgba_s)
                    img = tk.PhotoImage(data=png, format="png")
                    if len(self.sprite_cache) > 250:
                        self.sprite_cache.clear()
                    self.sprite_cache[key] = img
                    # Cache anchor offsets on image object
                    img._rox_s = rox * sx  # type: ignore[attr-defined]
                    img._roy_s = roy * sy  # type: ignore[attr-defined]
            if img is not None:
                rox_s = getattr(img, "_rox_s", 0.0)
                roy_s = getattr(img, "_roy_s", 0.0)
                self.canvas.create_image(ox - rox_s, oy - roy_s, image=img, anchor="nw")

        # Draw origin marker on top of sprite base
        self.canvas.create_oval(ox - 4, oy - 4, ox + 4, oy + 4, fill=tc["origin_fill"], outline=tc["origin_line"])

        # Draw collision boxes
        fb = self._get_frame_box(fr.box)
        draw_order = [
            "push_box",
            "catch_box",
            "body_box0",
            "body_box1",
            "body_box2",
            "body_box3",
            "atck_box2",
            "atck_box",
        ]
        # Draw selected box last so handles sit on top
        if self.selected_box_slot in draw_order:
            draw_order.remove(self.selected_box_slot)
            draw_order.append(self.selected_box_slot)

        atk_center: Optional[Tuple[float, float]] = None
        for slot in draw_order:
            if not self.var_show_layer[slot].get():
                continue
            hb_idx, hb = self._resolve_box_for_slot(fb, slot)
            if hb is None or (hb.w == 0 and hb.h == 0 and slot != self.selected_box_slot):
                continue
            dl, dt, dr, db = self._dots_rect_for_box(hb, is_push=(slot == "push_box"))
            x0, y0, x1, y1 = ox + dl * sx, oy + dt * sy, ox + dr * sx, oy + db * sy
            self.box_screen_rects[slot] = (x0, y0, x1, y1)
            if slot == "atck_box":
                atk_center = ((x0 + x1) / 2.0, (y0 + y1) / 2.0)

            base_col, _ = BOX_COLORS[slot]
            is_throw2 = slot == "atck_box2" and bool(fb.atck_box2 & 0x8000)
            if is_throw2:
                base_col = "#e040fb"  # Purple for Throw / Proximity box (never an attack hitbox)
            is_sel = (slot == self.selected_box_slot)
            width = 3 if is_sel else 2
            dash = () if is_sel else ((4, 3) if slot == "push_box" else ())
            if is_throw2:
                dash = (7, 3)  # dashed: visibly not a solid attack box
            self.canvas.create_rectangle(x0, y0, x1, y1, outline=base_col, width=width, dash=dash)
            self.canvas.create_text(
                x0 + 3,
                y0 + 2,
                text=f"{slot}#{hb_idx} {THROW_PROX_CANVAS_LABEL}" if is_throw2 else f"{slot}#{hb_idx}",
                anchor="nw",
                fill=base_col,
                font=("Consolas", 8, "bold" if is_sel else "normal"),
            )
            if is_sel:
                # Draw 8 resize handles
                for hx in (x0, (x0 + x1) / 2, x1):
                    for hy in (y0, (y0 + y1) / 2, y1):
                        if hx == (x0 + x1) / 2 and hy == (y0 + y1) / 2:
                            continue
                        self.canvas.create_rectangle(hx - 4, hy - 4, hx + 4, hy + 4, fill=tc["handle_fill"], outline=base_col)

        # Optional AI range boxes
        if self.var_show_range.get() and 0 <= self.current_atck_no < len(self.char_data.hit_data):
            hd = self.char_data.hit_data[self.current_atck_no]
            for rslot, ridx in [("AI_Range1", hd.range_box), ("AI_Range2", hd.range_box2)]:
                if 0 < ridx < len(self.char_data.hit_boxes):
                    rhb = self.char_data.hit_boxes[ridx]
                    dl, dt, dr, db = self._dots_rect_for_box(rhb, is_push=False)
                    self.canvas.create_rectangle(
                        ox + dl * sx,
                        oy + dt * sy,
                        ox + dr * sx,
                        oy + db * sy,
                        outline=tc["range_box"],
                        dash=(3, 4),
                        width=1,
                    )

        # Optional Knockback / Launch Trajectory Vector Arrow & Parabolic Arc
        if self.var_show_traj.get() and 0 <= self.current_atck_no < len(self.char_data.hit_data):
            hd = self.char_data.hit_data[self.current_atck_no]
            dm_no = hd.damage_type & DM_NO_MASK
            start_px, start_py = atk_center if atk_center is not None else (ox + (30 if face_right else -30) * sx, oy - 50 * sy)
            ang_idx = (40 - (hd.vector & 31)) & 31
            ang_rad = ang_idx * (2.0 * math.pi / 32.0)
            pow_val = DM_POW_TBL[hd.power & 15]
            vx_d = pow_val * math.cos(ang_rad) / 150.0  # -X is away when facing Left; negate X if face_right so knockback goes rightward
            vy_d = pow_val * math.sin(ang_rad) / 125.0  # +Y is UP in world, which is -Y on screen!
            dir_sign = -1.0 if face_right else 1.0  # In native sprite (facing Left), cos(180)=-1 is backward RIGHT; mirrored Face Right negates X
            disp_vx = vx_d * dir_sign
            disp_vy = -vy_d  # screen Y down

            if dm_no in (1, 2, 3, 7, 8, 10, 11, 12, 14, 17, 18, 21) or hd.damage_type == 0:
                arrow_end_x = start_px + disp_vx * 5.0 * sx
                arrow_end_y = start_py + disp_vy * 5.0 * sy
                self.canvas.create_line(
                    start_px, start_py, arrow_end_x, arrow_end_y,
                    fill=tc["traj"], width=2, arrow=tk.LAST,
                )
                # Parabolic arc preview for 45 frames
                pts = []
                for t in range(0, 46, 3):
                    px_arc = start_px + disp_vx * t * sx
                    py_arc = start_py + (disp_vy * t + 0.5 * 0.375 * t * t) * sy
                    pts.extend([px_arc, py_arc])
                    if py_arc > oy + 20:
                        break
                if len(pts) >= 4:
                    self.canvas.create_line(*pts, fill=tc["traj_arc"], dash=(3, 3), width=1, smooth=True)

    # ------------------------------------------------------------------
    # Mouse Hitbox Resizing & Moving
    # ------------------------------------------------------------------

    def _hit_test_handles(self, px: float, py: float) -> Optional[str]:
        rect = self.box_screen_rects.get(self.selected_box_slot)
        if not rect:
            return None
        x0, y0, x1, y1 = rect
        tol = 7.0
        on_l = abs(px - x0) <= tol and (y0 - tol <= py <= y1 + tol)
        on_r = abs(px - x1) <= tol and (y0 - tol <= py <= y1 + tol)
        on_t = abs(py - y0) <= tol and (x0 - tol <= px <= x1 + tol)
        on_b = abs(py - y1) <= tol and (x0 - tol <= px <= x1 + tol)
        if on_t and on_l:
            return "nw"
        if on_t and on_r:
            return "ne"
        if on_b and on_l:
            return "sw"
        if on_b and on_r:
            return "se"
        if on_t:
            return "n"
        if on_b:
            return "s"
        if on_l:
            return "w"
        if on_r:
            return "e"
        if x0 <= px <= x1 and y0 <= py <= y1:
            return "move"
        return None

    def _find_box_at_point(self, px: float, py: float) -> Optional[str]:
        # Prefer smallest enclosing box, checking top layers first
        order = ["atck_box", "atck_box2", "body_box0", "body_box1", "body_box2", "body_box3", "catch_box", "push_box"]
        for slot in order:
            rect = self.box_screen_rects.get(slot)
            if not rect:
                continue
            x0, y0, x1, y1 = rect
            if x0 - 4 <= px <= x1 + 4 and y0 - 4 <= py <= y1 + 4:
                return slot
        return None

    def _on_canvas_hover(self, event) -> None:
        mode = self._hit_test_handles(event.x, event.y)
        cursor_map = {
            "nw": "size_nw_se",
            "se": "size_nw_se",
            "ne": "size_ne_sw",
            "sw": "size_ne_sw",
            "n": "sb_v_double_arrow",
            "s": "sb_v_double_arrow",
            "e": "sb_h_double_arrow",
            "w": "sb_h_double_arrow",
            "move": "fleur",
        }
        self.canvas.configure(cursor=cursor_map.get(mode or "", ""))

    def _on_canvas_lpress(self, event) -> None:
        mode = self._hit_test_handles(event.x, event.y)
        if mode is None:
            clicked = self._find_box_at_point(event.x, event.y)
            if clicked is not None:
                self.selected_box_slot = clicked
                self.var_hb_slot.set(clicked)
                self._sync_hitbox_fields_to_ui()
                self._redraw_canvas()
                mode = self._hit_test_handles(event.x, event.y)
        if mode is None:
            return
        fr = self._current_frame()
        if not fr or not self.char_data:
            return
        fb = self._get_frame_box(fr.box)
        hb_idx, hb = self._resolve_box_for_slot(fb, self.selected_box_slot)
        if hb is None or hb_idx <= 0:
            return
        self._drag_mode = mode
        self._drag_cloned_done = False
        self._drag_moved = False
        self._drag_pre_snapshot = self._capture_snapshot()
        self._drag_start_px = (float(event.x), float(event.y))
        self._drag_orig_dots = self._dots_rect_for_box(hb, is_push=(self.selected_box_slot == "push_box"))

    def _ensure_unshared_for_drag(self) -> None:
        if self._drag_cloned_done or not self.var_clone_shared.get() or not self.char_data:
            return
        self._drag_cloned_done = True
        if self.selected_box_slot == "push_box":
            return
        fr = self._current_frame()
        if not fr:
            return
        if len(count_frame_box_users(self.char_data, fr.box)) > 1:
            new_fb = clone_frame_box(self.char_data, fr.box)
            fr.box = new_fb
            self._suppress_callbacks = True
            self.var_fr_box.set(new_fb)
            self._suppress_callbacks = False
        fb = self.char_data.frame_boxes[fr.box]
        raw = self._get_slot_raw(fb, self.selected_box_slot)
        hb_idx = raw & BOX_MASK
        flags = raw & ~BOX_MASK
        if hb_idx > 0 and len(count_hit_box_users(self.char_data, hb_idx)) > 1:
            new_hb_idx = allocate_hit_box(self.char_data, self.char_data.hit_boxes[hb_idx].clone())
            self._set_slot_raw(fb, self.selected_box_slot, flags | new_hb_idx)

    def _on_canvas_ldrag(self, event) -> None:
        if not self._drag_mode or not self.char_data:
            return
        self._ensure_unshared_for_drag()
        fr = self._current_frame()
        if not fr:
            return
        fb = self._get_frame_box(fr.box)
        hb_idx, hb = self._resolve_box_for_slot(fb, self.selected_box_slot)
        if hb is None or hb_idx <= 0:
            return

        sx, sy = self._aspect_scales()
        dx = (event.x - self._drag_start_px[0]) / sx
        dy = (event.y - self._drag_start_px[1]) / sy
        l, t, r, b = self._drag_orig_dots
        m = self._drag_mode
        if m == "move":
            l, r = l + dx, r + dx
            t, b = t + dy, b + dy
        else:
            if "w" in m:
                l = min(r - 1.0, l + dx)
            if "e" in m:
                r = max(l + 1.0, r + dx)
            if "n" in m:
                t = min(b - 1.0, t + dy)
            if "s" in m:
                b = max(t + 1.0, b + dy)

        new_nx = int(round((l + r) / 2.0))
        new_w = max(1, int(round((r - l) / 2.0)))
        new_ny = int(round((t + b) / 2.0))
        new_h = max(1, int(round((b - t) / 2.0)))

        hb.x = -new_nx if self.var_face_right.get() else new_nx
        hb.w = new_w
        hb.y = -new_ny if (self.selected_box_slot == "push_box") else new_ny
        hb.h = new_h

        self._drag_moved = True
        self.dirty_data = True
        self._sync_hitbox_fields_to_ui()
        self._redraw_canvas()

    def _on_canvas_lrelease(self, _event) -> None:
        if self._drag_moved and self._drag_pre_snapshot is not None:
            self.undo_stack.append(self._drag_pre_snapshot)
            if len(self.undo_stack) > 60:
                self.undo_stack.pop(0)
            self.redo_stack.clear()
            self._update_undo_buttons()
        self._drag_mode = None
        self._drag_cloned_done = False
        self._drag_moved = False
        self._drag_pre_snapshot = None

    def _on_canvas_pan_start(self, event) -> None:
        self._drag_pan_origin = (event.x - self.origin_px_x, event.y - self.origin_px_y)

    def _on_canvas_pan_move(self, event) -> None:
        self.origin_px_x = event.x - self._drag_pan_origin[0]
        self.origin_px_y = event.y - self._drag_pan_origin[1]
        self._redraw_canvas()

    # ------------------------------------------------------------------
    # Hitbox Slot Controls (Add / Remove / Clone / Spinboxes)
    # ------------------------------------------------------------------

    def _on_hb_slot_selected(self, _evt=None) -> None:
        idx = self.cb_hb_slot.current()
        if 0 <= idx < len(BOX_SLOT_ORDER):  # the combobox shows display labels; map back to the slot key
            self.var_hb_slot.set(BOX_SLOT_ORDER[idx])
        self.selected_box_slot = self.var_hb_slot.get()
        self._sync_hitbox_fields_to_ui()
        self._redraw_canvas()

    def _refresh_hb_slot_selector(self, fb: FrameBox) -> None:
        """Relabel the slot selector: atck_box2 with bit 0x8000 is a throw / proximity box, not a hitbox."""
        is_throw2 = bool(fb.atck_box2 & 0x8000)
        labels = [THROW_PROX_LABEL if (s == "atck_box2" and is_throw2) else s for s in BOX_SLOT_ORDER]
        self.cb_hb_slot.configure(values=labels)
        slot = self.var_hb_slot.get()
        self.var_hb_slot_disp.set(labels[BOX_SLOT_ORDER.index(slot)] if slot in BOX_SLOT_ORDER else slot)
        self.var_hb_slot_note.set("Throw/proximity box: bit 0x8000 makes the engine ignore it as an attack hitbox." if is_throw2 else "")

    def _on_push_stance_changed(self, _evt=None) -> None:
        self.selected_push_stance = max(0, min(3, int(self.var_hb_push_stance.get().split(":")[0])))
        self.selected_box_slot = "push_box"
        self.var_hb_slot.set("push_box")
        self._sync_hitbox_fields_to_ui()
        self._redraw_canvas()

    def _sync_hitbox_fields_to_ui(self) -> None:
        fr = self._current_frame()
        if not fr or not self.char_data:
            return
        fb = self._get_frame_box(fr.box)
        hb_idx, hb = self._resolve_box_for_slot(fb, self.selected_box_slot)
        self._refresh_hb_slot_selector(fb)
        self._suppress_callbacks = True
        try:
            self.var_hb_id.set(hb_idx)
            if hb is not None:
                self.var_hb_x.set(hb.x)
                self.var_hb_w.set(hb.w)
                self.var_hb_y.set(hb.y)
                self.var_hb_h.set(hb.h)
            else:
                self.var_hb_x.set(0)
                self.var_hb_w.set(0)
                self.var_hb_y.set(0)
                self.var_hb_h.set(0)
            self.var_hb_throw_bit.set(bool(fb.atck_box2 & 0x8000))
            b3_hi = fb.body_box3 & 0x6000
            b3_map = {
                0x0000: "0x0000 (Type 4)",
                0x2000: "0x2000 (Type 5)",
                0x4000: "0x4000 (Type 6)",
                0x6000: "0x6000 (Type 7)",
            }
            self.var_hb_body3_type.set(b3_map.get(b3_hi, "0x0000 (Type 4)"))
            lift = catch2_lift(fb.catch_box2)
            self.var_hb_lift_on.set(lift is not None)
            self.var_hb_lift.set(0 if lift is None else lift)
            group = self.current_action.group if self.current_action else -1
            self.var_hb_lift_note.set(lift_note(group, self.current_frame_idx, fr.box))
            fb_users = len(count_frame_box_users(self.char_data, fr.box))
            hb_users = len(count_hit_box_users(self.char_data, hb_idx))
            self.var_hb_share_info.set(f"FrameBox#{fr.box} shared by {fb_users} seqs | HitBox#{hb_idx} by {hb_users} fboxes")
        finally:
            self._suppress_callbacks = False

    def _clone_current_frame_box(self) -> None:
        fr = self._current_frame()
        if not fr or not self.char_data:
            return
        self._push_undo()
        new_fb = clone_frame_box(self.char_data, fr.box)
        fr.box = new_fb
        self.dirty_data = True
        self._sync_frame_to_ui()
        self._redraw_canvas()
        self.set_status(f"Cloned FrameBox into new row #{new_fb} for current frame.")

    def _add_box_to_slot(self) -> None:
        fr = self._current_frame()
        if not fr or not self.char_data:
            return
        if self.selected_box_slot == "push_box":
            messagebox.showinfo("Pushbox", "Pushbox slots (252..255) always exist; edit its coordinates directly.")
            return
        self._push_undo()
        if self.var_clone_shared.get() and len(count_frame_box_users(self.char_data, fr.box)) > 1:
            fr.box = clone_frame_box(self.char_data, fr.box)
        fb = self.char_data.frame_boxes[fr.box]
        default_hb = HitBox(-40, 28, -55, 22) if "atck" in self.selected_box_slot else HitBox(0, 26, -50, 30)
        new_id = allocate_hit_box(self.char_data, default_hb)
        flags = self._get_slot_raw(fb, self.selected_box_slot) & ~BOX_MASK
        self._set_slot_raw(fb, self.selected_box_slot, flags | new_id)
        self.dirty_data = True
        self._sync_frame_to_ui()
        self._refresh_timeline()
        self._redraw_canvas()
        self.set_status(f"Added HitBox #{new_id} to {self.selected_box_slot} (FrameBox #{fr.box}).")

    def _remove_box_from_slot(self) -> None:
        fr = self._current_frame()
        if not fr or not self.char_data:
            return
        if self.selected_box_slot == "push_box":
            messagebox.showinfo("Pushbox", "Pushbox cannot be removed; set w=0, h=0 if needed.")
            return
        self._push_undo()
        if self.var_clone_shared.get() and len(count_frame_box_users(self.char_data, fr.box)) > 1:
            fr.box = clone_frame_box(self.char_data, fr.box)
        fb = self.char_data.frame_boxes[fr.box]
        self._set_slot_raw(fb, self.selected_box_slot, 0)
        self.dirty_data = True
        self._sync_frame_to_ui()
        self._refresh_timeline()
        self._redraw_canvas()
        self.set_status(f"Cleared {self.selected_box_slot} on FrameBox #{fr.box}.")

    def _on_hb_id_changed(self) -> None:
        if self._suppress_callbacks or not self.char_data:
            return
        fr = self._current_frame()
        if not fr or self.selected_box_slot == "push_box":
            return
        self._push_undo()
        new_id = max(0, int(self.var_hb_id.get())) & BOX_MASK
        while new_id >= len(self.char_data.hit_boxes):
            self.char_data.hit_boxes.append(HitBox())
        if self.var_clone_shared.get() and len(count_frame_box_users(self.char_data, fr.box)) > 1:
            fr.box = clone_frame_box(self.char_data, fr.box)
        fb = self.char_data.frame_boxes[fr.box]
        flags = self._get_slot_raw(fb, self.selected_box_slot) & ~BOX_MASK
        self._set_slot_raw(fb, self.selected_box_slot, flags | new_id)
        self.dirty_data = True
        self._sync_frame_to_ui()
        self._refresh_timeline()
        self._redraw_canvas()

    def _on_hb_flags_changed(self) -> None:
        if self._suppress_callbacks or not self.char_data:
            return
        fr = self._current_frame()
        if not fr:
            return
        self._push_undo()
        if self.var_clone_shared.get() and len(count_frame_box_users(self.char_data, fr.box)) > 1:
            fr.box = clone_frame_box(self.char_data, fr.box)
        fb = self.char_data.frame_boxes[fr.box]
        fb.atck_box2 = merge_bits(fb.atck_box2, 0x8000 if self.var_hb_throw_bit.get() else 0, 0x8000)
        b3_hi = int(self.var_hb_body3_type.get().split()[0], 16)
        fb.body_box3 = merge_bits(fb.body_box3, b3_hi, 0x6000)
        lift = max(0, min(255, int(self.var_hb_lift.get()))) if self.var_hb_lift_on.get() else None
        fb.catch_box2 = with_catch2_lift(fb.catch_box2, lift)
        self.dirty_data = True
        self._sync_frame_to_ui()
        self._redraw_canvas()

    def _on_hb_lift_changed(self) -> None:
        """The Lift number. With "Turned lift" unticked the word holds no lift, so the number waits until the box is ticked."""
        if self.var_hb_lift_on.get():
            self._on_hb_flags_changed()

    def _on_hb_coords_changed(self) -> None:
        if self._suppress_callbacks or not self.char_data:
            return
        fr = self._current_frame()
        if not fr:
            return
        self._push_undo()
        if self.selected_box_slot != "push_box":
            if self.var_clone_shared.get() and len(count_frame_box_users(self.char_data, fr.box)) > 1:
                fr.box = clone_frame_box(self.char_data, fr.box)
            fb = self.char_data.frame_boxes[fr.box]
            raw = self._get_slot_raw(fb, self.selected_box_slot)
            hb_idx = raw & BOX_MASK
            if hb_idx <= 0:
                return
            if self.var_clone_shared.get() and len(count_hit_box_users(self.char_data, hb_idx)) > 1:
                new_id = allocate_hit_box(self.char_data, self.char_data.hit_boxes[hb_idx].clone())
                self._set_slot_raw(fb, self.selected_box_slot, (raw & ~BOX_MASK) | new_id)
                hb_idx = new_id
        else:
            hb_idx = PUSH_BOX_BASE + self.selected_push_stance

        hb = self.char_data.hit_boxes[hb_idx]
        hb.x = int(self.var_hb_x.get())
        hb.w = max(0, int(self.var_hb_w.get()))
        hb.y = int(self.var_hb_y.get())
        hb.h = max(0, int(self.var_hb_h.get()))
        self.dirty_data = True
        self._sync_hitbox_fields_to_ui()
        self._redraw_canvas()

    # ------------------------------------------------------------------
    # HIT_DATA, Whiff Meter & Bounce Synchronization
    # ------------------------------------------------------------------

    def _current_hit_data(self) -> Optional[HitData]:
        if not self.char_data:
            return None
        if 0 <= self.current_atck_no < len(self.char_data.hit_data):
            return self.char_data.hit_data[self.current_atck_no]
        return None

    def _sync_whiff_special_ui(self) -> None:
        for i, v in enumerate(self.var_whiff_normal):
            v.set(self.atck_gauge_tbl[i] if i < len(self.atck_gauge_tbl) else 0)
        whiffs = self.current_action.whiff_entries if self.current_action else []
        if not whiffs and self.char_data:
            # Show first character special whiff if any
            whiffs = [w for w in self.char_data.whiff_gauges if w.group == (self.current_action.group if self.current_action else -1)]
        if whiffs:
            w = whiffs[0]
            key = (str(w.file_path), w.line_no)
            amt = self.edited_whiffs[key][1] if key in self.edited_whiffs else w.amount
            self.var_whiff_sp_amt.set(amt)
            self.var_whiff_sp_label.set(f"{w.func_name} (s_pl{self.char_id:02x}.c:{w.line_no})")
        else:
            self.var_whiff_sp_amt.set(0)
            if self.current_atck_no < 0x12 and self.current_atck_no in STANDARD_ATCK_NAMES:
                lvl = self.current_atck_no % 3
                self.var_whiff_sp_label.set(f"Normal uses atck_gauge_tbl[{lvl}] = {self.atck_gauge_tbl[lvl]}")
            else:
                self.var_whiff_sp_label.set("No pl_gauge_add call found on this animation")

    def _sync_bounce_to_ui(self) -> None:
        rule = next((r for r in self.bounce_rules if r.pl_type == self.char_id and r.atck_no == self.current_atck_no), None)
        self._suppress_callbacks = True
        try:
            if rule is None:
                self.var_bounce_prop.set(f"0: {BOUNCE_PROP_NAMES[0][1]} ({BOUNCE_PROP_NAMES[0][2]})")
                self.var_bounce_need_air.set(True)
                self.var_bounce_no_fly.set(True)
                self.var_bounce_height.set("0.0")
            else:
                _, sym, desc = BOUNCE_PROP_NAMES[rule.prop] if 0 <= rule.prop < len(BOUNCE_PROP_NAMES) else BOUNCE_PROP_NAMES[0]
                self.var_bounce_prop.set(f"{rule.prop}: {sym} ({desc})")
                self.var_bounce_need_air.set(bool(rule.need_air))
                self.var_bounce_no_fly.set(bool(rule.no_fly_screen))
                self.var_bounce_height.set(f"{rule.height:g}")
        finally:
            self._suppress_callbacks = False

    def _sync_hit_data_to_ui(self) -> None:
        hd = self._current_hit_data()
        self._sync_whiff_special_ui()
        self._sync_bounce_to_ui()
        self._sync_cancel_to_ui()
        if hd is None:
            return
        self._suppress_callbacks = True
        try:
            self.var_hd_comment.set(hd.comment)
            self.var_hd_damage.set(hd.damage)
            self.var_hd_special.set(bool(hd.atck_kind & A_SPECIAL))
            self.var_hd_hyper.set(bool(hd.atck_kind & A_HYPER))
            self.var_hd_cls40.set(bool(hd.atck_kind & 0x40))
            self.var_hd_cls80.set(bool(hd.atck_kind & 0x80))

            self.var_hd_no_chip.set(bool(hd.hit_flag & NO_CHIP))
            self.var_hd_no_weight.set(bool(hd.hit_flag & NO_WEIGHT))
            self.var_hd_no_scale.set(bool(hd.hit_flag & NO_SCALE))
            self.var_hd_no_combo.set(bool(hd.hit_flag & NO_COMBO))
            self.var_hd_no_ko.set(bool(hd.hit_flag & NO_KO))
            self.var_hd_black_combo.set(bool(hd.hit_flag & BLACK_COMBO))
            self.var_hd_aerial_fin.set(bool(hd.hit_flag & AERIAL_FINISH))

            self.var_hd_shc.set(hd.shc & 63)
            self.var_hd_shc_nogauge.set(bool(hd.shc & 0x40))

            g = hd.atck_kind & A_GUARD_MASK
            self.var_hd_guard.set(choice_label(GUARD_TYPE_NAMES, g))

            lv = hd.damage_kind & K_LV_MASK
            self.var_hd_strength.set(choice_label(STRENGTH_LEVEL_NAMES, lv, 2))
            self.var_hd_k_low.set(bool(hd.damage_kind & K_LOW))
            self.var_hd_k_back_max.set(bool(hd.damage_kind & K_BACK_MAX))
            elem = hd.damage_kind & K_ELEM_MASK
            self.var_hd_element.set(ELEMENT_NAMES.get(elem, ELEMENT_NAMES[0]))

            self.var_hd_hit_stop.set(hd.hit_stop)
            self.var_hd_guard_time.set(hd.guard_time)
            self.var_hd_sandbag_time.set(hd.sandbag_time)
            self.var_hd_sleep_time.set(hd.sleep_time)
            self.var_hd_catch_ng.set(hd.catch_ng_time & 0x3F)
            self.var_hd_piyo.set(hd.piyo)
            self.var_hd_hit_cnt.set(hd.hit_cnt)
            self.var_hd_jug.set(hd.jug)
            self.var_hd_abyss_jug.set(hd.abyss_jug)

            dm_no = hd.damage_type & DM_NO_MASK
            dm_pair = DM_TYPE_NAMES.get(dm_no, (f"{dm_no}: Unknown", ""))
            self.var_hd_dm_no.set(dm_pair[0])
            self.var_hd_dm_desc.set(dm_pair[1])
            self.var_hd_fly_screen.set(bool(hd.damage_type & FLY_SCREEN))
            self.var_hd_no_vec.set(bool(hd.damage_type & NO_VEC))
            self.var_hd_no_zu.set(bool(hd.damage_type & NO_ZU))

            self.var_hd_power.set(hd.power & 15)
            self.var_hd_vector.set(hd.vector)

            self.var_hd_mark.set(hd.hit_mark)
            self.var_hd_se.set(hd.hit_se)
            self.var_hd_score.set(hd.score)
            self.var_hd_range.set(hd.atck_range)
            self.var_hd_cpu_ans.set(hd.cpu_answer_no)
            self.var_hd_rbox1.set(hd.range_box)
            self.var_hd_rbox2.set(hd.range_box2)
            self.var_hd_unk13.set(hd.unk_13)
            self.var_hd_unk15.set(hd.unk_15)
            self.var_hd_unk1a0.set(hd.unk_1a_0)
            self.var_hd_unk1a1.set(hd.unk_1a_1)
        finally:
            self._suppress_callbacks = False
        self._update_physics_readouts()

    def _on_vector_slider(self) -> None:
        if self._suppress_callbacks:
            return
        self.var_hd_vector.set(int(round(float(self.var_hd_vector.get()))))
        self._on_hit_data_changed()

    def _on_hit_data_changed(self) -> None:
        if self._suppress_callbacks or not self.char_data or self.no_active_hit_data:
            return
        hd = self._current_hit_data()
        if hd is None:
            return
        self._push_undo()

        hd.comment = self.var_hd_comment.get().strip()
        hd.damage = max(0, min(255, int(self.var_hd_damage.get())))

        g_val = int(self.var_hd_guard.get().split(":", 1)[0])
        ak = g_val & A_GUARD_MASK
        if self.var_hd_special.get():
            ak |= A_SPECIAL
        if self.var_hd_hyper.get():
            ak |= A_HYPER
        if self.var_hd_cls40.get():
            ak |= 0x40
        if self.var_hd_cls80.get():
            ak |= 0x80
        hd.atck_kind = ak

        hf = 0
        if self.var_hd_no_chip.get():
            hf |= NO_CHIP
        if self.var_hd_no_weight.get():
            hf |= NO_WEIGHT
        if self.var_hd_no_scale.get():
            hf |= NO_SCALE
        if self.var_hd_no_combo.get():
            hf |= NO_COMBO
        if self.var_hd_no_ko.get():
            hf |= NO_KO
        if self.var_hd_black_combo.get():
            hf |= BLACK_COMBO
        if self.var_hd_aerial_fin.get():
            hf |= AERIAL_FINISH
        hd.hit_flag = merge_bits(hd.hit_flag, hf, 0xFE)

        hd.shc = merge_bits(hd.shc, (int(self.var_hd_shc.get()) & 63) | (0x40 if self.var_hd_shc_nogauge.get() else 0), 0x7F)

        lv = int(self.var_hd_strength.get().split(":", 1)[0], 0) & K_LV_MASK
        el = int(self.var_hd_element.get().split(":", 1)[0], 0) & K_ELEM_MASK
        dk = lv | el
        if self.var_hd_k_low.get():
            dk |= K_LOW
        if self.var_hd_k_back_max.get():
            dk |= K_BACK_MAX
        hd.damage_kind = dk

        hd.hit_stop = max(0, min(255, int(self.var_hd_hit_stop.get())))
        hd.guard_time = max(0, min(255, int(self.var_hd_guard_time.get())))
        hd.sandbag_time = max(0, min(255, int(self.var_hd_sandbag_time.get())))
        hd.sleep_time = max(0, min(255, int(self.var_hd_sleep_time.get())))
        hd.catch_ng_time = merge_bits(hd.catch_ng_time, max(0, min(63, int(self.var_hd_catch_ng.get()))), 0x3F)
        hd.piyo = max(0, min(255, int(self.var_hd_piyo.get())))
        hd.hit_cnt = max(0, min(255, int(self.var_hd_hit_cnt.get())))
        hd.jug = max(0, min(255, int(self.var_hd_jug.get())))
        hd.abyss_jug = max(0, min(255, int(self.var_hd_abyss_jug.get())))

        dm_no = int(self.var_hd_dm_no.get().split(":", 1)[0]) & DM_NO_MASK
        dt = dm_no
        if self.var_hd_fly_screen.get():
            dt |= FLY_SCREEN
        if self.var_hd_no_vec.get():
            dt |= NO_VEC
        if self.var_hd_no_zu.get():
            dt |= NO_ZU
        hd.damage_type = dt
        self.var_hd_dm_desc.set(DM_TYPE_NAMES.get(dm_no, ("", ""))[1])

        hd.power = merge_bits(hd.power, max(0, min(15, int(self.var_hd_power.get()))), 0x0F)
        vec = int(self.var_hd_vector.get())
        hd.vector = max(-128, min(127, vec))

        hd.hit_mark = max(0, min(255, int(self.var_hd_mark.get())))
        hd.hit_se = max(0, min(255, int(self.var_hd_se.get())))
        hd.score = max(0, min(255, int(self.var_hd_score.get())))
        hd.atck_range = max(0, min(255, int(self.var_hd_range.get())))
        hd.cpu_answer_no = max(0, min(255, int(self.var_hd_cpu_ans.get())))
        hd.range_box = max(0, min(255, int(self.var_hd_rbox1.get())))
        hd.range_box2 = max(0, min(255, int(self.var_hd_rbox2.get())))
        hd.unk_13 = max(0, min(255, int(self.var_hd_unk13.get())))
        hd.unk_15 = max(0, min(255, int(self.var_hd_unk15.get())))
        hd.unk_1a_0 = max(0, min(255, int(self.var_hd_unk1a0.get())))
        hd.unk_1a_1 = max(0, min(255, int(self.var_hd_unk1a1.get())))

        self.dirty_data = True
        self._update_physics_readouts()
        self._redraw_canvas()

    def _apply_kd_preset(self) -> None:
        preset = self.var_hd_kd_preset.get()
        hd = self._current_hit_data()
        if hd is None or "Select preset" in preset:
            return
        if "ZU = 0" in preset:
            self.var_hd_dm_no.set(DM_TYPE_NAMES[0][0])
            self.var_hd_black_combo.set(False)
            self.var_hd_aerial_fin.set(False)
        elif "BU_O = 1" in preset:
            self.var_hd_dm_no.set(DM_TYPE_NAMES[1][0])
            self.var_hd_black_combo.set(False)
        elif "dm_no = 2" in preset:
            self.var_hd_dm_no.set(DM_TYPE_NAMES[2][0])
        elif "dm_no = 21" in preset:
            self.var_hd_dm_no.set(DM_TYPE_NAMES[21][0])
        elif "AS = 4" in preset:
            self.var_hd_dm_no.set(DM_TYPE_NAMES[4][0])
        elif "BLACK_COMBO" in preset:
            self.var_hd_dm_no.set(DM_TYPE_NAMES[1][0])
            self.var_hd_no_vec.set(True)
            self.var_hd_no_weight.set(True)
            self.var_hd_black_combo.set(True)
            self.var_hd_vector.set(0)
            self.var_hd_power.set(11)
        elif "AERIAL_FINISH" in preset:
            self.var_hd_dm_no.set(DM_TYPE_NAMES[1][0])
            self.var_hd_no_vec.set(True)
            self.var_hd_aerial_fin.set(True)
        elif "dm_no = 17" in preset:
            self.var_hd_dm_no.set(DM_TYPE_NAMES[17][0])
        elif "dm_no = 16" in preset:
            self.var_hd_dm_no.set(DM_TYPE_NAMES[16][0])
        elif "dm_no = 12" in preset:
            self.var_hd_dm_no.set(DM_TYPE_NAMES[12][0])
        self._on_hit_data_changed()

    def _on_bounce_changed(self) -> None:
        if self._suppress_callbacks or not self.char_data or self.no_active_hit_data:
            return
        self._push_undo()
        prop = int(self.var_bounce_prop.get().split(":", 1)[0])
        need_air = 1 if self.var_bounce_need_air.get() else 0
        no_fly = 1 if self.var_bounce_no_fly.get() else 0
        try:
            height = max(0.0, float(self.var_bounce_height.get().strip()))
        except ValueError:
            height = 0.0

        existing = next((i for i, r in enumerate(self.bounce_rules) if r.pl_type == self.char_id and r.atck_no == self.current_atck_no), -1)
        if prop == 0:
            if existing >= 0:
                self.bounce_rules.pop(existing)
        else:
            hd = self._current_hit_data()
            cmt = f"{CHAR_BY_ID[self.char_id][0]} {hd.comment if hd and hd.comment else f'0x{self.current_atck_no:02x}'}"
            new_rule = BounceRule(self.char_id, self.current_atck_no, need_air, prop, no_fly, height, cmt[:48])
            if existing >= 0:
                self.bounce_rules[existing] = new_rule
            else:
                self.bounce_rules.append(new_rule)

        self.bounce_dirty = True
        self.dirty_src_c = True
        self._update_physics_readouts()

    def _current_cancel_key(self) -> Optional[Tuple[int, int, str]]:
        """Return `(act_kind, move_id, label)` for the active move/attack, or None."""
        act = self.current_action
        mv = self.current_move
        if act and act.group == 21 and mv and mv.sp_types:
            return (1, mv.sp_types[0], mv.name)
        if not self.no_active_hit_data and self.char_data and 0 <= self.current_atck_no < len(self.char_data.hit_data):
            hd = self.char_data.hit_data[self.current_atck_no]
            lbl = hd.comment or f"0x{self.current_atck_no:02x}"
            return (0, self.current_atck_no, lbl)
        if mv and mv.sp_types:
            return (1, mv.sp_types[0], mv.name)
        return None

    def _sync_cancel_to_ui(self) -> None:
        key = self._current_cancel_key()
        rule = (
            next((r for r in self.cancel_rules if r.pl_type == self.char_id and r.act_kind == key[0] and r.move_id == key[1]), None)
            if key
            else None
        )
        self._suppress_callbacks = True
        try:
            flags = rule.flags if rule else 0
            self.var_cancel_jump.set(bool(flags & 0x01))
            self.var_cancel_special.set(bool(flags & 0x02))
            self.var_cancel_hyper.set(bool(flags & 0x04))
        finally:
            self._suppress_callbacks = False

        # Compute human-readable summary of all current cancel options
        act = self.current_action
        frs = self._current_frames()
        has_atk = any((fr.atck & ATK) and not (fr.atck & (ATE | CG_ATCK_NG)) for fr in frs)
        all_ng = bool(frs) and all(bool(fr.atck & CG_ATCK_NG) for fr in frs)
        hd = None if self.no_active_hit_data else self._current_hit_data()

        lines: List[str] = []
        nml_key = self.plain_redirect.get((act.group, act.anim_idx), (act.group, act.anim_idx)) if act else (-1, -1)
        if act and nml_key[0] in (7, 8, 9, 10, 11, 12):
            # Normal attack: check chain_tbl (a normal the code plays another animation for, Ryu's air LK, by its catalog slot)
            tbl_map = {
                (7, 0): "lp_tbl", (7, 1): "mp_tbl", (7, 2): "hp_tbl",
                (8, 0): "lk_tbl", (8, 1): "mk_tbl", (8, 2): "hk_tbl",
                (9, 0): "lp_tbl", (9, 1): "mp_tbl", (9, 2): "hp_tbl",
                (10, 0): "lk_tbl", (10, 1): "mk_tbl", (10, 2): "hk_tbl",
                (11, 0): "j_lp_tbl", (11, 1): "j_mp_tbl", (11, 2): "j_hp_tbl",
                (11, 3): "sj_lp_tbl", (11, 4): "sj_mp_tbl", (11, 5): "sj_hp_tbl",
                (12, 0): "j_lk_tbl", (12, 1): "j_mk_tbl", (12, 2): "j_hk_tbl",
                (12, 3): "sj_lk_tbl", (12, 4): "sj_mk_tbl", (12, 5): "sj_hk_tbl",
            }
            tname = tbl_map.get(nml_key)
            tbl = self.chain_tables.get(tname) if tname else None
            if tbl:
                btn_names = ["LP", "HP", "LK", "HK"]
                chains = [b for b, v in zip(btn_names, tbl) if v >= 0]
                lines.append(f"Normal Chain: {', '.join(chains) if chains else 'None'}")
            sp_ok = (not all_ng) or bool(flags & 0x02)
            hyp_ok = (not all_ng) or bool(flags & 0x04)
            is_launcher = bool(hd and (hd.hit_flag & BLACK_COMBO))
            sj_ok = is_launcher or bool(flags & 0x01)
            sj_reason = "Launcher (BLACK_COMBO)" if is_launcher else ("Custom Override" if (flags & 0x01) else "No")
            lines.append(
                f"Special: {'Yes' if sp_ok else 'No (CG_ATCK_NG)'} | "
                f"Hyper: {'Yes' if hyp_ok else 'No (CG_ATCK_NG)'} | "
                f"Super Jump: {sj_reason}"
            )
        elif act and act.group == 21:
            j_ok = bool(flags & 0x01)
            sp_ok = bool(flags & 0x02)
            if flags & 0x04:
                hyp_str = "Yes (Custom Override)"
            elif has_atk and not all_ng:
                hyp_str = "Yes (on ATK frames)"
            elif all_ng:
                hyp_str = "No (CG_ATCK_NG)"
            else:
                hyp_str = "No (needs ATK frame or Override)"
            lines.append(
                f"Special Move — Jump: {'Yes (Override)' if j_ok else 'No'} | "
                f"Special: {'Yes (Override)' if sp_ok else 'No'} | "
                f"Hyper: {hyp_str}"
            )
        elif act and act.group == 22:
            lines.append("Hyper Combo — DHC (Delayed Hyper Combo) into partner if meter >= 1; Jump/Special/Hyper: No")
        else:
            sp_ok = (not all_ng) or bool(flags & 0x02)
            hyp_ok = (not all_ng) or bool(flags & 0x04)
            j_ok = bool(flags & 0x01) or bool(hd and (hd.hit_flag & BLACK_COMBO))
            lines.append(
                f"Jump: {'Yes' if j_ok else 'No'} | Special: {'Yes' if sp_ok else 'No'} | Hyper: {'Yes' if hyp_ok else 'No'}"
            )
        self.var_cancel_status.set("\n".join(lines))

    def _on_cancel_changed(self) -> None:
        if self._suppress_callbacks or not self.char_data:
            return
        key = self._current_cancel_key()
        if key is None:
            return
        self._push_undo()
        act_kind, move_id, lbl = key
        flags = (
            (0x01 if self.var_cancel_jump.get() else 0)
            | (0x02 if self.var_cancel_special.get() else 0)
            | (0x04 if self.var_cancel_hyper.get() else 0)
        )
        existing = next(
            (i for i, r in enumerate(self.cancel_rules) if r.pl_type == self.char_id and r.act_kind == act_kind and r.move_id == move_id),
            -1,
        )
        if flags == 0:
            if existing >= 0:
                self.cancel_rules.pop(existing)
        else:
            cmt = f"{CHAR_BY_ID[self.char_id][0]} {lbl}"
            new_rule = CancelRule(self.char_id, act_kind, move_id, flags, cmt[:48])
            if existing >= 0:
                self.cancel_rules[existing] = new_rule
            else:
                self.cancel_rules.append(new_rule)

        self.cancel_dirty = True
        self.dirty_src_c = True
        self._sync_cancel_to_ui()

    def _apply_normal_whiff_table(self) -> None:
        self._push_undo()
        self.atck_gauge_tbl = [int(v.get()) for v in self.var_whiff_normal]
        self.normal_whiff_dirty = True
        self.dirty_src_c = True
        self._sync_whiff_special_ui()
        self._update_physics_readouts()
        self.set_status("Updated atck_gauge_tbl in memory (Save & Rebuild EXE to apply in game).")

    def _apply_special_whiff(self) -> None:
        whiffs = self.current_action.whiff_entries if self.current_action else []
        if not whiffs:
            messagebox.showinfo("Special Whiff Meter", "No pl_gauge_add(pl_w, N) call was matched directly to this animation.")
            return
        self._push_undo()
        amt = int(self.var_whiff_sp_amt.get())
        for w in whiffs:
            self.edited_whiffs[(str(w.file_path), w.line_no)] = (w, amt)
        self.dirty_src_c = True
        self._update_physics_readouts()
        self.set_status(f"Staged special whiff meter = {amt} for {whiffs[0].func_name} (Save & Rebuild EXE to apply).")

    def _update_physics_readouts(self) -> None:
        if self.no_active_hit_data:
            act_lbl = self._action_dropdown_label(self.current_action) if self.current_action else "this state"
            self.var_hd_summary.set(
                f"No Attack Hitbox on {act_lbl} (movement / teleport / visual clone).\n"
                "Move Hit Data is N/A. Select an attacking state or uncheck 'Sync Action <-> Hit Data' to inspect a HIT_DATA entry."
            )
            return
        hd = self._current_hit_data()
        if hd is None:
            self.var_hd_summary.set("No HIT_DATA selected.")
            return
        whiff_est = None
        if self.current_atck_no < 0x12 and self.current_atck_no in STANDARD_ATCK_NAMES:
            whiff_est = self.atck_gauge_tbl[self.current_atck_no % 3]
        elif self.current_action and self.current_action.whiff_entries:
            w = self.current_action.whiff_entries[0]
            key = (str(w.file_path), w.line_no)
            whiff_est = self.edited_whiffs[key][1] if key in self.edited_whiffs else w.amount

        phys = compute_move_physics(
            hd.damage,
            hd.damage_type,
            hd.atck_kind,
            hd.damage_kind,
            hd.vector,
            hd.power,
            hd.guard_time,
            hd.shc,
            hd.hit_flag,
            whiff_gauge=whiff_est,
        )
        self.var_hd_chip_info.set(f"Chip: {phys.chip_reason}")
        self.var_hd_guard_time_eff.set(
            f"Effective: {phys.blockstun_frames}F" + (" (default)" if phys.blockstun_is_default else " (custom)")
        )
        self.var_hd_meter_info.set(phys.hit_meter_note)

        pow_raw = DM_POW_TBL[hd.power & 15]
        spd_slide = BACK_SPD_TBL[hd.power & 15] / 256.0
        self.var_hd_physics_detail.set(
            f"Angle: {phys.launch_angle_deg:6.2f} deg | Speed: ({phys.launch_vx_dots:+.2f}, {phys.launch_vy_dots:+.2f}) dots/f | dm_pow={pow_raw}\n"
            f"Launch Peak Height: {phys.launch_peak_height_dots:5.1f} dots | Hang Time: {phys.launch_air_time_frames:4.1f}F | Horiz Dist: {phys.launch_horiz_distance_dots:5.1f} dots\n"
            f"On-Hit Ground Slide: {spd_slide:+.2f} dots/f (~{phys.ground_pushback_total_dots:.1f} dots) | On-Block Pushback: {phys.block_pushback_dots} dots (Tier {phys.block_pushback_tier})"
        )

        # Top summary banner
        b_prop = int(self.var_bounce_prop.get().split(":", 1)[0])
        b_str = BOUNCE_PROP_NAMES[b_prop][2] if b_prop > 0 else "No Bounce"
        guard_short = GUARD_TYPE_NAMES.get(hd.atck_kind & A_GUARD_MASK, "Mid")
        whiff_disp = f"+{whiff_est}" if whiff_est is not None else "N/A"
        self.var_hd_summary.set(
            f"Hit 0x{self.current_atck_no:02X}: Dmg {phys.raw_damage} (Chip {phys.chip_damage}) | Guard: {guard_short}\n"
            f"On Hit: {phys.knockdown_label} | Bounce: {b_str}\n"
            f"On Block: {phys.blockstun_frames}F stun, {phys.block_pushback_dots} dots push | "
            f"Meter (Hit/Whiff/Blk): +{phys.hit_meter_attacker} (def +{phys.hit_meter_defender}) / {whiff_disp} / +0"
        )

    # ------------------------------------------------------------------
    # Save (C source + PLXX_DAT.BIN + Backups), Restore, Git & Rebuild
    # ------------------------------------------------------------------

    # ------------------------------------------------------------------
    # Assists & Timers: staged edits of the game's C source (src_stage.py)
    # ------------------------------------------------------------------

    def _error_dialog(self, title: str, msg: str) -> None:
        messagebox.showerror(title, msg)

    def _confirm(self, title: str, msg: str) -> bool:
        return bool(messagebox.askyesno(title, msg))

    def _sp_label(self, macro: str) -> str:
        name = _fd.move_names(self.repo_root, self.char_id).get(macro) or _mc.humanize(macro)
        return f"{name} ({macro})"

    @staticmethod
    def _sp_macro(text: str) -> str:
        m = re.search(r"\((pl[0-9a-f]{2}_sp_\w+)\)\s*$", text.strip())
        return m.group(1) if m else text.strip()

    def _sp_choices(self, *current: str) -> List[str]:
        """Every move of the character a slot can name, as "Name (plXX_sp_macro)", plus the ones it holds now."""
        prefix = f"pl{self.char_id:02x}_sp_"
        macros = {m for m in _fd.move_names(self.repo_root, self.char_id) if m.startswith(prefix)}
        macros.update(m for m in current if m)
        return sorted((self._sp_label(m) for m in macros), key=str.lower)

    @staticmethod
    def _level_text(level: Optional[int]) -> str:
        return "" if level is None else {0: "L", 1: "H"}.get(level, str(level))

    def _refresh_assist_panel(self) -> None:
        """Rebuild the Assists & Timers section from the staged source (what Save will write)."""
        if not hasattr(self, "assist_box"):
            return
        for box in (self.assist_box, self.timer_box):
            for w in box.winfo_children():
                w.destroy()
        self.assist_widgets = {}
        self.timer_vars = {}
        stage = self.src_stage
        if stage is None or not self.char_data:
            return
        infos = stage.assists()
        entries = stage.unison_entries()
        type_names = stage.type_names()
        if not infos:
            ttk.Label(self.assist_box, text="This character has no assist slots.", style="Muted.TLabel").pack(anchor="w")
        for idx, slot in enumerate(_fd.ASSIST_NAMES):
            info = infos.get(slot)
            if info is None:
                continue
            self._build_assist_slot(idx, slot, info, entries, type_names)
        self._build_timer_rows(stage)
        self._apply_tooltips()

    def _build_assist_slot(self, idx: int, slot: str, info, entries, type_names: List[str]) -> None:
        w: Dict[str, object] = {}
        lf = ttk.LabelFrame(self.assist_box, text=f"{ASSIST_GREEK.get(slot, '')} {slot.title()}", padding=4)
        lf.pack(side="left", fill="y", anchor="n", padx=2, pady=2)
        choices = self._sp_choices(info.macro, info.counter_macro, *[m for m, _ in entries.values()])

        def level_box(parent, var: tk.StringVar, field: str, entry=None) -> ttk.Combobox:
            cb = ttk.Combobox(parent, textvariable=var, values=list(ASSIST_LEVELS), width=3, state="readonly")
            cb.bind("<<ComboboxSelected>>", lambda _e: self._assist_changed(slot, field, entry))
            return cb

        def move_box(parent, var: tk.StringVar, field: str, entry=None) -> ttk.Combobox:
            cb = ttk.Combobox(parent, textvariable=var, values=choices, width=26, state="readonly")
            cb.bind("<<ComboboxSelected>>", lambda _e: self._assist_changed(slot, field, entry))
            return cb

        r1 = ttk.Frame(lf)
        r1.pack(fill="x")
        ttk.Label(r1, text="Assist move:", width=12).pack(side="left")
        w["move"] = tk.StringVar(value=self._sp_label(info.macro))
        move_box(r1, w["move"], "move").pack(side="left", padx=(0, 4))
        w["level"] = tk.StringVar(value=self._level_text(info.level))
        lb = level_box(r1, w["level"], "level")
        if info.level is None:
            lb.configure(state="disabled")
        lb.pack(side="left", padx=(0, 8))
        ttk.Button(r1, text="Jump to Assist Move", command=lambda: self._jump_to_assist_move(slot)).pack(side="left")

        r2 = ttk.Frame(lf)
        r2.pack(fill="x", pady=(2, 0))
        ttk.Label(r2, text="Type:", width=12).pack(side="left")
        w["type"] = tk.StringVar(value=info.kind)
        cb_t = ttk.Combobox(r2, textvariable=w["type"], values=type_names, width=14, state="readonly")
        cb_t.bind("<<ComboboxSelected>>", lambda _e: self._assist_changed(slot, "type"))
        cb_t.pack(side="left", padx=(0, 8))
        ttk.Label(r2, text="Entry offset:").pack(side="left")
        w["offset"] = tk.StringVar(value="" if info.offset is None else str(info.offset))
        sp = ttk.Spinbox(r2, from_=-32768, to=32767, textvariable=w["offset"], width=7,
                         command=lambda: self._defer_src_edit(f"{slot}:offset", lambda: self._assist_changed(slot, "offset")))
        sp.bind("<Return>", lambda _e: self._assist_changed(slot, "offset"))
        sp.bind("<FocusOut>", lambda _e: self._assist_changed(slot, "offset"))
        sp.pack(side="left", padx=(2, 0))
        attach_tooltip(sp, FIELD_TOOLTIPS["assist_offset"])

        # The team hyper combo hyper(s): one entry per slot, or several for a slot that picks by element
        thc_keys = sorted(k for k in entries if k >= 2) if idx == 2 and len(entries) > 3 else ([idx] if idx in entries else [])
        w["thc"] = []
        for k in thc_keys:
            macro, level = entries[k]
            arg = k if len(thc_keys) > 1 else None
            r3 = ttk.Frame(lf)
            r3.pack(fill="x", pady=(2, 0))
            ttk.Label(r3, text="THC hyper:" if arg is None else f"THC hyper {k}:", width=12).pack(side="left")
            mvar, lvar = tk.StringVar(value=self._sp_label(macro)), tk.StringVar(value=self._level_text(level))
            move_box(r3, mvar, "thc_move", k).pack(side="left", padx=(0, 4))
            lb3 = level_box(r3, lvar, "thc_level", k)
            if level is None:
                lb3.configure(state="disabled")
            lb3.pack(side="left", padx=(0, 8))
            ttk.Button(r3, text="Jump to THC Hyper", command=lambda m=macro, lv=level: self._jump_to_macro(m, lv)).pack(side="left")
            w["thc"].append((k, arg, mvar, lvar))  # type: ignore[union-attr]

        if info.counter_macro:
            r4 = ttk.Frame(lf)
            r4.pack(fill="x", pady=(2, 0))
            ttk.Label(r4, text="Counter:", width=12).pack(side="left")
            if info.counter_differs:
                w["cmove"] = tk.StringVar(value=self._sp_label(info.counter_macro))
                move_box(r4, w["cmove"], "counter_move").pack(side="left", padx=(0, 4))  # type: ignore[arg-type]
                w["clevel"] = tk.StringVar(value=self._level_text(info.counter_level))
                clb = level_box(r4, w["clevel"], "counter_level")  # type: ignore[arg-type]
                if info.counter_level is None:
                    clb.configure(state="disabled")
                clb.pack(side="left", padx=(0, 8))
                ttk.Label(r4, text="(not the assist's move: edited on its own)", style="Muted.TLabel").pack(side="left")
            else:
                ttk.Label(r4, text="same move as the assist (changes with it)", style="Muted.TLabel").pack(side="left")

        em = next((m for m in self.editor_moves if m.assist is not None and m.assist.slot == slot), None)
        props = ", ".join(em.assist.row.props) if em is not None and em.assist is not None else ""
        pending = self.src_stage is not None and any(op.key == slot for op in self.src_stage.ops)
        note = "  [saved source: Save to refresh]" if pending else ""
        ttk.Label(lf, text=f"Props: {props or '-'}{note}", font=("Consolas", 8), style="Muted.TLabel", wraplength=420,
                  justify="left").pack(anchor="w", pady=(2, 0))
        self.assist_widgets[slot] = w

    def _build_timer_rows(self, stage: SrcStage) -> None:
        timers = stage.timers()
        if not timers:
            return
        ttk.Label(self.timer_box, text="Timers & installs (Timer_Gauge_Set)", font=("TkDefaultFont", 9, "bold")).pack(anchor="w")
        for macro, td in timers.items():
            row = ttk.Frame(self.timer_box)
            row.pack(fill="x", pady=1)
            row_lbl = ttk.Label(row, text=f"{self._sp_label(macro)}  {td.label}  ({td.file}:{td.line})", width=64)
            row_lbl.pack(side="left")
            attach_tooltip(row_lbl, FIELD_TOOLTIPS["timer_row"])
            if td.patchable:
                var = tk.StringVar(value=str(td.frames))
                sp = ttk.Spinbox(row, from_=1, to=32767, textvariable=var, width=7,
                                 command=lambda m=macro: self._defer_src_edit(f"timer:{m}", lambda: self._timer_changed(m)))
                sp.bind("<Return>", lambda _e, m=macro: self._timer_changed(m))
                sp.bind("<FocusOut>", lambda _e, m=macro: self._timer_changed(m))
                sp.pack(side="left")
                ttk.Label(row, text="frames").pack(side="left", padx=2)
                attach_tooltip(sp, FIELD_TOOLTIPS["timer_frames"])
                self.timer_vars[macro] = var
            else:
                ttk.Label(row, text="no single number to edit in the source", style="Muted.TLabel").pack(side="left")

    def _defer_src_edit(self, key: str, fn: Callable[[], None]) -> None:
        """A spinbox click applies after a short pause, so a run of clicks stages one edit."""
        old = self._src_after.pop(key, None)
        if old is not None:
            try:
                self.root.after_cancel(old)
            except tk.TclError:
                pass
        self._src_after[key] = self.root.after(SRC_DEBOUNCE_MS, fn)

    def _assist_changed(self, slot: str, field: str, entry: Optional[int] = None) -> None:
        """A widget of one assist slot changed: stage the matching writer call."""
        w = self.assist_widgets.get(slot)
        stage = self.src_stage
        if not w or stage is None:
            return
        info = stage.assists().get(slot)
        if info is None:
            return
        op: Optional[SrcOp] = None
        if field in ("move", "level"):
            twin = bool(info.counter_macro) and not info.counter_differs  # the counter follows unless it is its own move
            macro = self._sp_macro(str(w["move"].get()))  # type: ignore[union-attr]
            level = ASSIST_LEVELS.get(str(w["level"].get()))  # type: ignore[union-attr]
            if field == "move" and macro != info.macro:
                op = SrcOp("assist", slot, macro=macro, twin=twin)
            elif field == "level" and level is not None and level != info.level:
                op = SrcOp("assist", slot, level=level, twin=twin)
        elif field == "type":
            names = stage.type_names()
            text = str(w["type"].get())  # type: ignore[union-attr]
            if text in names and text != info.kind:
                op = SrcOp("type", slot, value=names.index(text))
        elif field == "offset":
            try:
                value = int(str(w["offset"].get()).strip())  # type: ignore[union-attr]
            except ValueError:
                self._refresh_assist_panel()
                return
            if value != info.offset:
                op = SrcOp("offset", slot, value=value)
        elif field in ("thc_move", "thc_level"):
            row = next((r for r in w["thc"] if r[0] == entry), None)  # type: ignore[union-attr]
            cur = stage.unison_entries().get(entry) if entry is not None else None
            if row is not None and cur is not None:
                _k, arg, mvar, lvar = row
                macro = self._sp_macro(str(mvar.get()))
                level = ASSIST_LEVELS.get(str(lvar.get()))
                if field == "thc_move" and macro != cur[0]:
                    op = SrcOp("unison", slot, macro=macro, entry=arg)
                elif field == "thc_level" and level is not None and level != cur[1]:
                    op = SrcOp("unison", slot, level=level, entry=arg)
        elif field in ("counter_move", "counter_level") and "cmove" in w:
            macro = self._sp_macro(str(w["cmove"].get()))  # type: ignore[union-attr]
            level = ASSIST_LEVELS.get(str(w["clevel"].get()))  # type: ignore[union-attr]
            if field == "counter_move" and macro != info.counter_macro:
                op = SrcOp("counter", slot, macro=macro)
            elif field == "counter_level" and level is not None and level != info.counter_level:
                op = SrcOp("counter", slot, level=level)
        if op is None:
            return
        self._stage_op(op)

    def _timer_changed(self, macro: str) -> None:
        stage = self.src_stage
        var = self.timer_vars.get(macro)
        td = stage.timers().get(macro) if stage is not None else None
        if stage is None or var is None or td is None:
            return
        try:
            frames = int(var.get().strip())
        except ValueError:
            self._refresh_assist_panel()
            return
        if frames != td.frames:
            self._stage_op(SrcOp("timer", macro, value=frames))

    def _stage_op(self, op: SrcOp) -> bool:
        """Stage one source edit (undoable). A refusal of the writer (`SrcPatchError`) is shown as it is worded, and
        nothing changes. Returns True when the edit was staged."""
        stage = self.src_stage
        if stage is None:
            return False
        self._push_undo()
        pushed = True
        ok = False
        try:
            try:
                ok = bool(stage.apply(op))
            except SrcPatchError as exc:
                if op.kind in ("assist", "unison") and op.twin and "twin=False" in str(exc):
                    routine = "plXX_sp_assist" if op.kind == "assist" else "plXX_sp_unison"
                    if self._confirm("Change one routine only?", f"{exc}\n\nChange {routine} alone and leave the twin routine as it is?"):
                        ok = bool(stage.apply(replace(op, twin=False)))
                else:
                    raise
        except SrcPatchError as exc:
            self._error_dialog("Cannot change the source", str(exc))
        if not ok and pushed and self.undo_stack:
            self.undo_stack.pop()  # nothing changed: no undo step
            self._update_undo_buttons()
        if ok:
            self.dirty_src_c = True
            self.set_status(f"Staged {op.describe()} (Save writes it to src/ and backs it up; then Rebuild EXE).")
        self._refresh_src_panels()
        return ok

    def _jump_to_assist_move(self, slot: str) -> None:
        em = next((m for m in self.editor_moves if m.assist is not None and m.assist.slot == slot), None)
        info = self.src_stage.assists().get(slot) if self.src_stage is not None else None
        if info is not None:
            self._jump_to_macro(info.macro, info.level)
        elif em is not None:
            self._pick_editor_move(em)

    def _jump_to_macro(self, macro: str, level: Optional[int]) -> None:
        """Open the animation state of a move named by its macro (what the slot holds, staged edits included)."""
        if not self.char_catalog:
            return
        defs = _mc._parse_defs(self.repo_root, self.char_id)
        mv = _ed._move_for_macro(self.char_catalog, defs, macro)
        if mv is None:
            self.set_status(f"{macro}: no move of that name in the catalog.")
            return
        vkey = gm._assist_version(mv, level)
        listed = [m for m in self.editor_moves if m.catalog_key == mv.key and m.category != "Assists"]
        em = next((m for m in listed if m.vkey == vkey), listed[0] if listed else None)
        if em is not None:
            self._pick_editor_move(em)
            self._refresh_move_dropdown()
            return
        states = mv.states_for(vkey, _ed.move_air(mv)) or mv.states  # no page row: its command's stance
        if states:
            prim = self._pick_primary_state(states)
            self._jump_to_state(prim.group, prim.anim, sync_hit=self.var_sync_action_hit.get())
        else:
            self.set_status(f"{macro}: no animation state of its own.")

    # ------------------------------------------------------------------
    # Movelist Page: move_overrides/char_XX.json (override_edit.py)
    # ------------------------------------------------------------------

    def _overrides_dirty(self) -> bool:
        return self.overrides != self._overrides_saved

    def _refresh_override_panel(self) -> None:
        """Fill section 10 from the working overrides and the selected move; a field the kind of move has no place
        for is disabled, and the note under the fields says where the enabled ones are stored."""
        if not hasattr(self, "txt_traits"):
            return
        self._ov_loading = True
        self._refresh_movelist_table()
        try:
            self.txt_traits.delete("1.0", "end")
            self.txt_traits.insert("1.0", _oe.traits_text(self.overrides))
            em = self.current_editor_move
            fields = _oe.describe(em, self.overrides) if em is not None else {}
            if em is not None:
                self.var_ov_title.set(f"{em.label}  [{em.input}]")
            elif self.current_move is not None:
                self.var_ov_title.set(f"{self.current_move.name}: not on the movelist page (pick it from a category)")
            else:
                self.var_ov_title.set("Pick a move of the movelist page in the Move list to edit its name and hints.")
            for f in _oe.TEXT_FIELDS:
                st = fields.get(f)
                on = st is not None and st.enabled
                self.ov_vars[f].set(str(st.value) if on else "")
                self.ov_widgets[f].configure(state=("readonly" if f == "distance" else "normal") if on else "disabled")  # type: ignore[attr-defined]
            for f in _oe.FLAG_FIELDS:
                st = fields.get(f)
                on = st is not None and st.enabled
                self.ov_flags[f].set(bool(st.value) if on else False)
                self.ov_widgets[f].configure(state="normal" if on else "disabled")  # type: ignore[attr-defined]
            notes: List[str] = []
            if fields:
                stored = [f"{f} \u2192 {st.note}" for f, st in fields.items() if st.enabled and f in ("name", "properties")]
                if stored:
                    notes.append("Stored in: " + "; ".join(stored))
                off: Dict[str, List[str]] = {}
                for f, st in fields.items():
                    if not st.enabled and st.note:
                        off.setdefault(st.note, []).append(f)
                notes.extend(f"{', '.join(fs)}: {why}" for why, fs in off.items())
            self.var_ov_note.set("\n".join(notes))
        finally:
            self._ov_loading = False

    # ---- the table of the movelist page ----

    def _refresh_movelist_table(self) -> None:
        """Show every row of the page: the override file's value where it has a place for the field, else what the page
        derives, plus the page input, [C] (the computed st / act / rec) and [M] (the measurement). Select the move's row."""
        tbl = getattr(self, "ml_table", None)
        if tbl is None:
            return
        rows: List[MlRow] = []
        if self.char_data:
            measured = load_measured(self.repo_root)
            for em in self.editor_moves:
                st = _oe.describe(em, self.overrides)
                vals: Dict[str, str] = {}
                can: Dict[str, bool] = {}
                for f in ("name", "properties", "input", "setup"):
                    fs = st.get(f)
                    can[f] = fs is not None and fs.enabled
                    vals[f] = str(fs.value) if can[f] else {"name": em.label, "properties": ", ".join(em.props), "input": "", "setup": em.setup}[f]
                row = em.row
                vals["c"] = "/".join(row.values()[k] for k in ("st", "act", "rec")) if row is not None else "-"
                meas = measured.get((self.char_id, em.move_id)) if em.move_id else None
                vals["m"] = "-" if row is None else ("not measured" if meas is None else meas.status)
                rows.append(MlRow(editor_key(em), em.category, em.input, vals, can, em))
        tbl.set_rows(rows)
        em = self.current_editor_move
        tbl.select_key(editor_key(em) if em is not None else None)

    def _on_ml_pick(self, row: MlRow) -> None:
        """A row of the table was picked: select that move in the Move workspace (nothing when it already is the one)."""
        em = row.ref
        if em is None or not self.char_data:
            return
        cur = self.current_editor_move
        if cur is not None and editor_key(cur) == row.key:
            return
        self._tree_prefer = row.key
        self._pick_editor_move(em)

    def _on_ml_blocked(self, row: MlRow, field: str) -> None:
        if field in ("c", "m"):
            self.set_status("[C] and [M] are results, not fields: Measure & Update Movelist refreshes [M].")
            return
        st = _oe.describe(row.ref, self.overrides).get(field) if row.ref is not None else None
        self.set_status(f"{row.values.get('name', row.key)}: {field} has no place for this kind of move" + (f" ({st.note})." if st is not None and st.note else "."))

    def _on_ml_edit(self, row: MlRow, field: str, text: str) -> None:
        """A cell was edited in place: select the move, then apply the value as the per-move field would (one undo step)."""
        em = row.ref
        if em is None or not self.char_data or field not in self.ov_vars:
            return
        self._on_ml_pick(row)
        em = self.current_editor_move
        if em is None or editor_key(em) != row.key:
            return
        self.ov_vars[field].set(text)
        self._override_field_edited(field)
        self._refresh_override_panel()

    def _apply_overrides_to_page(self) -> None:
        """Build the catalog and the movelist entries again from the working overrides (what Save writes), so a new
        name shows in the Move list at once, and keep the selection."""
        if not self.char_data:
            return
        old = self.current_editor_move
        key = (old.category, old.move_id, old.input) if old is not None else None
        mv_key = self.current_move.key if self.current_move is not None else None
        self.char_catalog = build_catalog(self.repo_root, self.char_id, self._acts_meta, overrides=self.overrides)
        self._state_links = ternary_links(self.repo_root, self.char_id, self.char_catalog)
        self.editor_moves = build_editor_moves(
            self.repo_root, self.char_id, self.char_data, self.char_catalog, self.bounce_rules, overrides=self.overrides
        )
        self.current_editor_move = next((m for m in self.editor_moves if (m.category, m.move_id, m.input) == key), None) if key else None
        self.current_move = self.char_catalog.move_by_key(mv_key) if mv_key else None
        self._refresh_move_dropdown()
        self._refresh_version_dropdown()
        self._refresh_override_panel()
        self._schedule_live_readout()

    def _commit_overrides(self, trial: dict, status: str, rebuild: bool = True) -> None:
        """Make `trial` the working overrides (the undo snapshot is the state before) and show the result."""
        self._push_undo()
        self.overrides = trial
        if rebuild:
            self._apply_overrides_to_page()
        self.set_status(status)

    def _override_field_edited(self, field: str) -> None:
        em = self.current_editor_move
        if self._ov_loading or em is None or not self.char_data:
            return
        st = _oe.describe(em, self.overrides).get(field)
        if st is None or not st.enabled:
            return
        if field in _oe.FLAG_FIELDS:
            value: object = bool(self.ov_flags[field].get())
        else:
            value = self.ov_vars[field].get().strip()
        if value == st.value:
            return
        trial = copy.deepcopy(self.overrides)
        try:
            changed = _oe.set_field(em, trial, field, value)
        except ValueError as exc:
            self.set_status(str(exc))
            self._refresh_override_panel()
            return
        if not changed:
            self._refresh_override_panel()
            return
        self._commit_overrides(trial, f"{em.label}: {field} changed ({st.note}). Save writes it.")

    def _override_flag_edited(self, flag: str) -> None:
        self._override_field_edited(flag)

    def _override_traits_edited(self) -> None:
        if self._ov_loading or not self.char_data:
            return
        trial = copy.deepcopy(self.overrides)
        if not _oe.set_traits(trial, self.txt_traits.get("1.0", "end")):
            return
        self._commit_overrides(trial, "Traits changed. Save writes them.", rebuild=False)

    def _write_src_stage(self) -> bool:
        """Write the staged assist / entry / timer edits to src/ (the caller has backed the files up). True when a
        file changed. The stage restarts from the files as they are now."""
        stage = self.src_stage
        if stage is None or not stage.ops:
            return False
        written = stage.commit()
        stage.reset(())
        self._refresh_src_panels()
        return bool(written)

    def _rebuild_editor_moves(self) -> None:
        """Read the movelist entries again (an assist's label and properties come from the source just written)."""
        old = self.current_editor_move
        key = (old.category, old.move_id, old.input) if old is not None else None
        self.editor_moves = build_editor_moves(
            self.repo_root, self.char_id, self.char_data, self.char_catalog, self.bounce_rules, overrides=self.overrides
        )
        self.current_editor_move = next((m for m in self.editor_moves if (m.category, m.move_id, m.input) == key), None) if key else None
        self._refresh_move_dropdown()
        self._refresh_movelist_table()

    def save_all(self) -> None:
        if not self.char_data:
            return
        if self._measure_running():
            self._error_dialog("Save", "A measurement is running in the game folder. Wait for it to finish, then save.")
            return
        if not self.no_active_hit_data:
            self._on_hit_data_changed()
        if self.src_stage is not None and self.src_stage.ops:
            try:
                self.src_stage.preflight()  # the staged edits must still apply to the files on disk
            except SrcPatchError as exc:
                self._error_dialog("Cannot save the assist and timer edits", f"{exc}\n\nNothing was saved.")
                return

        hx = f"{self.char_id:02x}"
        HX = f"{self.char_id:02X}"
        char_name, _ = CHAR_BY_ID.get(self.char_id, (f"pl{hx}", ""))
        dat_path = self.repo_root / "ports" / "build-dist" / "disc" / f"PL{HX}_DAT.BIN"

        files_to_backup = [
            p
            for p in [
                dat_path,
                self.repo_root / "data" / f"char_{hx}.c",
                self.repo_root / "data" / f"frame_box{hx}.c",
                self.repo_root / "data" / f"hit_{hx}.c",
                self.repo_root / "data" / f"hit_dt{hx}.c",
            ]
            if p.exists()
        ]
        for w, _amt in self.edited_whiffs.values():
            if w.file_path not in files_to_backup and w.file_path.exists():
                files_to_backup.append(w.file_path)
        if self.normal_whiff_dirty:
            files_to_backup.append(self.repo_root / "src" / "pl_act.c")
        if self.bounce_dirty:
            files_to_backup.append(self.repo_root / "src" / "pl_bounce.c")
        if self.cancel_dirty:
            files_to_backup.append(self.repo_root / "src" / "pl_com.c")
        if self.src_stage is not None:
            for fp in self.src_stage.backup_files():
                if fp not in files_to_backup and fp.exists():
                    files_to_backup.append(fp)
        ov_path = _mc.override_path(self.char_id)
        if self._overrides_dirty() and ov_path.exists():
            files_to_backup.append(ov_path)

        # 1. Original baseline + timestamped snapshot BEFORE writing
        snap = self.backup_mgr.create_snapshot(
            self.char_id,
            label="pre_save",
            summary=f"Pre-save backup for {char_name} (atck 0x{self.current_atck_no:02x})",
            files=files_to_backup,
        )

        # 2. Write C source files
        save_hit_c(self.repo_root, self.char_data)
        save_frame_box_c(self.repo_root, self.char_data)
        save_hit_dt_c(self.repo_root, self.char_data)
        save_char_c(self.repo_root, self.char_data)

        code_changed = False
        if self.normal_whiff_dirty:
            save_atck_gauge_tbl(self.repo_root, self.atck_gauge_tbl)
            code_changed = True
            self.normal_whiff_dirty = False
        for (fp, ln), (w, amt) in list(self.edited_whiffs.items()):
            save_whiff_gauge_entry(w, amt)
            code_changed = True
        self.edited_whiffs.clear()
        had_src_ops = self.src_stage is not None and bool(self.src_stage.ops)
        if had_src_ops:
            try:
                if self._write_src_stage():
                    code_changed = True
            except SrcPatchError as exc:
                self._error_dialog("Assist and timer edits not fully written", f"{exc}\n\nSome of them may already be in src/; the backup has the originals.")
                code_changed = True
        if self._overrides_dirty():
            try:
                _mc.save_overrides(self.char_id, self.overrides)
                self._overrides_saved = copy.deepcopy(self.overrides)
            except (OSError, TypeError, ValueError) as exc:
                self._error_dialog("Movelist page not saved", f"{ov_path.name} could not be written: {exc}\n\nThe backup has the original.")
        if self.bounce_dirty:
            save_bounce_rules(self.repo_root, self.bounce_rules)
            code_changed = True
            self.bounce_dirty = False
        if self.cancel_dirty:
            save_cancel_rules(self.repo_root, self.cancel_rules)
            code_changed = True
            self.cancel_dirty = False

        # 3. Compile Parts 5..8 & patch PLXX_DAT.BIN
        if dat_path.exists():
            p5 = compile_char_bin(self.char_data)
            p6 = compile_frame_box_bin(self.char_data.frame_boxes)
            p7 = compile_hit_box_bin(self.char_data.hit_boxes)
            p8 = compile_hit_data_bin(self.char_data.hit_data)
            patch_pl_dat(dat_path, p5, p6, p7, p8)
            self.pl_archive = PlDatArchive(dat_path)

        self.dirty_data = False
        if had_src_ops:
            self._rebuild_editor_moves()
        self.saved_baseline = self._capture_snapshot()
        if code_changed:
            self.dirty_src_c = True
            self.set_status(f"Saved C + PL{HX}_DAT.BIN + Backup ({snap.backup_dir.name}). Click 'Rebuild EXE' to compile src/*.c edits.")
            if messagebox.askyesno(
                "C Code Edited",
                "Changes were written to src/*.c (bounce rules or whiff meter). Rebuild mvc2dc.exe now so the PC port uses them?",
            ):
                self._on_rebuild_exe()
        else:
            self.set_status(f"Saved C sources, patched PL{HX}_DAT.BIN, and kept backup '{snap.backup_dir.name}'.")

        self._measure_after_save(dat_path.exists())

    def _measure_after_save(self, bin_installed: bool) -> None:
        """The 'Update movelist (.ml) on Save' checkbox: measure the saved character once the save is done."""
        if not self.var_update_ml.get() or not bin_installed:
            return
        if self.dirty_src_c:  # src/ edits are not in the executables yet: a measurement would show the old behaviour
            self.set_status(self.var_status.get() + " Movelist not updated: rebuild the EXE first, then use Measure & Update Movelist.")
            return
        self._start_measure(self.char_id)

    # ------------------------------------------------------------------
    # Measure & Update Movelist (worker thread)
    # ------------------------------------------------------------------

    def _measure_running(self) -> bool:
        """A measurement is in progress until its result is shown, not only while its thread lives: the thread can end up to
        200 ms before the poll shows the result, and a second one started in that gap would race the first one's poll."""
        return self._measure_pending or (self._measure_thread is not None and self._measure_thread.is_alive())

    def measure_movelist(self) -> None:
        """Toolbar button: measure the current character in the game, then regenerate its movelist page."""
        if not self.char_data:
            return
        if self._measure_running():
            self.set_status("A measurement is already running.")
            return
        if self._rebuild_running():
            self._error_dialog("Measure & Update Movelist", "A rebuild is replacing mvc2dc.exe. Wait for it to finish, then measure.")
            return
        if self._test_proc is not None and self._test_proc.poll() is None:
            self._error_dialog("Measure & Update Movelist", "Close the test game first: the measurement starts the game from the same folder.")
            return
        if not (self.repo_root / "ports" / "build-dist" / "mvc2dc.exe").exists():
            self._error_dialog("Measure & Update Movelist", "Could not find ports/build-dist/mvc2dc.exe.\nBuild and install the PC port first.")
            return
        if self.dirty_data and not self._confirm(
            "Unsaved changes",
            "The measurement uses the installed PLXX_DAT.BIN, which does not have your unsaved edits.\n\nSave first (turn on 'Update movelist (.ml) on Save' to measure after saving). Measure the installed data anyway?",
        ):
            return
        self._start_measure(self.char_id)

    def _start_measure(self, char_id: int) -> None:
        """Run `editor_data.measure_and_sync` on a worker thread; the Tk side polls a queue (no Tk call from the thread)."""
        if self._measure_running():
            return
        self._measure_char = char_id
        self._measure_last = ""
        self._measure_queue = q = queue.Queue()
        repo_root = self.repo_root

        def work() -> None:
            try:
                ok, msg = _ed.measure_and_sync(repo_root, char_id, on_line=lambda ln: q.put(("line", ln)))
            except Exception as exc:  # a crash in the pipeline must reach the user, not die in the thread
                ok, msg = False, f"{type(exc).__name__}: {exc}"
            q.put(("done", ok, msg))

        self._measure_pending = True
        self._set_measure_state(True)
        self.set_status(f"Measuring pl{char_id:02x} in the game (takes minutes; the game window stays minimized)...")
        self._measure_thread = threading.Thread(target=work, name="measure_movelist", daemon=True)
        self._measure_thread.start()
        self.root.after(200, self._poll_measure)

    def _poll_measure(self) -> None:
        """Show the latest output line in the status bar; when the worker is done, finish on the Tk thread."""
        done: Optional[Tuple[bool, str]] = None
        last = ""
        while True:
            try:
                item = self._measure_queue.get_nowait()
            except queue.Empty:
                break
            if item[0] == "line":
                last = item[1]
            else:
                done = (item[1], item[2])
        if done is not None:
            self._finish_measure(*done)
            return
        if last.strip():
            self._measure_last = last.strip()[:140]
        self.set_status(f"Measuring pl{self._measure_char:02x} ({self._elapsed()}): {getattr(self, '_measure_last', 'starting...')}")
        self.root.after(200, self._poll_measure)

    def _finish_measure(self, ok: bool, msg: str) -> None:
        self._measure_pending = False
        self._set_measure_state(False)
        cid = self._measure_char
        self.set_status(f"pl{cid:02x} movelist {'updated' if ok else 'NOT updated'}: {msg}")
        if cid == self.char_id and self.char_data:
            self._flush_live_readout()  # load_measured dropped its cache: show the new [M] now
        if ok:
            messagebox.showinfo("Measure & Update Movelist", f"pl{cid:02x}: {msg}")
        else:
            self._error_dialog("Measure & Update Movelist", f"pl{cid:02x}: {msg}")

    def _rebuild_running(self) -> bool:
        """A rebuild is in progress until its result is shown, not only while its thread lives: the thread can end up to
        250 ms before the poll shows the result, and a second build started in that gap would race the first one's poll."""
        return self._rebuild_pending or (self._rebuild_thread is not None and self._rebuild_thread.is_alive())

    def _on_rebuild_exe(self) -> None:
        """Rebuild the PC port on a worker thread: the window stays live, the status bar shows the elapsed time and an
        activity bar, and the result arrives as a dialog. Only one rebuild runs at a time."""
        if self._measure_running():
            self._error_dialog("Rebuild EXE", "A measurement is using mvc2dc.exe. Wait for it to finish, then rebuild.")
            return
        if self._rebuild_running():
            self.set_status("A rebuild is already running.")
            return
        self._rebuild_queue = q = queue.Queue()
        repo_root = self.repo_root

        def work() -> None:
            try:
                ok, msg = rebuild_pc_port(repo_root)
            except Exception as exc:  # a crash must reach the user, not die in the thread
                ok, msg = False, f"{type(exc).__name__}: {exc}"
            q.put((ok, msg))

        self._rebuild_pending = True
        self._menu_state("rebuild", False)
        self._progress(True)
        self.set_status("Rebuilding mvc2dc.exe (0:00)...")
        self._rebuild_thread = threading.Thread(target=work, name="rebuild_exe", daemon=True)
        self._rebuild_thread.start()
        self.root.after(250, self._poll_rebuild)

    def _poll_rebuild(self) -> None:
        try:
            ok, msg = self._rebuild_queue.get_nowait()
        except queue.Empty:
            self.set_status(f"Rebuilding mvc2dc.exe ({self._elapsed()})...")
            self.root.after(250, self._poll_rebuild)
            return
        self._rebuild_pending = False
        self._menu_state("rebuild", True)
        self._progress(False)
        if ok:
            self.dirty_src_c = False
            self.set_status(msg)
            messagebox.showinfo("Build Complete", msg)
        else:
            self.set_status("Build failed (see error dialog).")
            messagebox.showerror("Build Failed", msg)

    def _open_backup_dialog(self) -> None:
        dlg = tk.Toplevel(self.root)
        dlg.title("Backups & Restore (Originals + Snapshots)")
        dlg.geometry("760x460")
        dlg.transient(self.root)
        dlg.grab_set()

        filter_char = tk.BooleanVar(value=True)
        top = ttk.Frame(dlg, padding=6)
        top.pack(fill="x")
        ttk.Checkbutton(top, text=f"Show only backups for pl{self.char_id:02x}", variable=filter_char, command=lambda: populate()).pack(side="left")
        ttk.Button(
            top,
            text="Create Manual Backup Now",
            command=lambda: (
                self.backup_mgr.create_snapshot(
                    self.char_id,
                    label="manual",
                    summary=f"Manual backup for pl{self.char_id:02x}",
                ),
                populate(),
            ),
        ).pack(side="right")

        tree = ttk.Treeview(dlg, columns=("kind", "time", "char", "label", "summary"), show="headings")
        for col, txt, w in [
            ("kind", "Type", 75),
            ("time", "Timestamp", 135),
            ("char", "Char", 55),
            ("label", "Label", 150),
            ("summary", "Summary", 320),
        ]:
            tree.heading(col, text=txt)
            tree.column(col, width=w)
        tree.pack(fill="both", expand=True, padx=6, pady=4)

        backups_ref: List[BackupInfo] = []

        def populate() -> None:
            tree.delete(*tree.get_children())
            backups_ref.clear()
            cid = self.char_id if filter_char.get() else None
            for i, b in enumerate(self.backup_mgr.list_backups(cid)):
                backups_ref.append(b)
                cstr = f"pl{b.char_id:02x}" if b.char_id is not None else "all"
                tree.insert("", "end", iid=str(i), values=(b.kind.upper(), b.timestamp, cstr, b.label, b.summary))

        def do_restore() -> None:
            sel = tree.selection()
            if not sel:
                return
            info = backups_ref[int(sel[0])]
            if not messagebox.askyesno(
                "Confirm Restore",
                f"Restore {len(info.files)} file(s) from '{info.label}' ({info.timestamp})?\nA safety backup of the current files will be saved first.",
                parent=dlg,
            ):
                return
            restored, _ = self.backup_mgr.restore_backup(info)
            self.bounce_rules = parse_bounce_rules(self.repo_root)
            self.atck_gauge_tbl, _ = parse_atck_gauge_tbl(self.repo_root)
            self.load_char(self.char_id, prompt_dirty=False)
            self.set_status(f"Restored {len(restored)} files from backup '{info.backup_dir.name}'.")
            messagebox.showinfo("Restore Complete", f"Restored {len(restored)} files:\n" + "\n".join(restored), parent=dlg)
            populate()

        btns = ttk.Frame(dlg, padding=6)
        btns.pack(fill="x")
        ttk.Button(btns, text="Restore Selected Backup", command=do_restore).pack(side="left")
        ttk.Button(btns, text="Close", command=dlg.destroy).pack(side="right")
        populate()

    def _open_git_dialog(self) -> None:
        if not self.git_mgr.is_repo():
            messagebox.showerror("Git", f"Not a git repository: {self.repo_root}")
            return

        dlg = tk.Toplevel(self.root)
        dlg.title("Git Commit Changes (Single-Responsibility Commits)")
        dlg.geometry("860x580")
        dlg.transient(self.root)
        dlg.grab_set()

        status_items = self.git_mgr.get_status()
        groups = self.git_mgr.suggest_commit_groups(status_items, active_char_id=self.char_id)

        top = ttk.Frame(dlg, padding=6)
        top.pack(fill="x")
        ttk.Label(top, text="Logical Commit Group Preset:").pack(side="left")
        group_names = ["All Modified Files"] + [f"{g[0]} ({len(g[2])} files)" for g in groups]
        var_group = tk.StringVar(value=group_names[1] if len(group_names) > 1 else group_names[0])
        cb_grp = ttk.Combobox(top, textvariable=var_group, values=group_names, state="readonly", width=44)
        cb_grp.pack(side="left", padx=6)

        mid = ttk.PanedWindow(dlg, orient="horizontal")
        mid.pack(fill="both", expand=True, padx=6, pady=4)

        left_f = ttk.LabelFrame(mid, text="Files to Include", padding=4)
        right_f = ttk.LabelFrame(mid, text="Diff Preview", padding=4)
        mid.add(left_f, weight=1)
        mid.add(right_f, weight=2)

        file_vars: Dict[str, tk.BooleanVar] = {}
        sf = ScrollableFrame(left_f)
        sf.pack(fill="both", expand=True)
        for st, rel_p in status_items:
            v = tk.BooleanVar(value=False)
            file_vars[rel_p] = v
            ttk.Checkbutton(
                sf.inner,
                text=f"[{st.strip() or 'M'}] {rel_p}",
                variable=v,
                command=lambda: update_diff(),
            ).pack(anchor="w")

        diff_txt = tk.Text(right_f, font=("Consolas", 9), wrap="none")
        diff_txt.pack(fill="both", expand=True)

        msg_row = ttk.Frame(dlg, padding=6)
        msg_row.pack(fill="x")
        ttk.Label(msg_row, text="Commit Message:").pack(side="left")
        var_msg = tk.StringVar(value="")
        ttk.Entry(msg_row, textvariable=var_msg).pack(side="left", fill="x", expand=True, padx=6)

        def apply_group(_e=None) -> None:
            idx = cb_grp.current()
            if idx <= 0:
                for p, v in file_vars.items():
                    v.set(True)
                var_msg.set(f"pl{self.char_id:02x} ({CHAR_BY_ID[self.char_id][0]}): update move properties and hitboxes")
            else:
                _, smsg, paths = groups[idx - 1]
                pset = set(paths)
                for p, v in file_vars.items():
                    v.set(p in pset)
                var_msg.set(smsg)
            update_diff()

        def update_diff() -> None:
            sel = [p for p, v in file_vars.items() if v.get()]
            txt = self.git_mgr.get_diff(sel) if sel else "(Select files on the left to inspect diff)"
            diff_txt.delete("1.0", "end")
            diff_txt.insert("1.0", txt or "(New untracked files or binary changes)")

        def do_commit() -> None:
            sel = [p for p, v in file_vars.items() if v.get()]
            ok, out = self.git_mgr.commit_files(sel, var_msg.get())
            if ok:
                messagebox.showinfo("Git Commit", out, parent=dlg)
                self.set_status(f"Git commit created: {var_msg.get()}")
                dlg.destroy()
            else:
                messagebox.showerror("Git Commit Failed", out, parent=dlg)

        cb_grp.bind("<<ComboboxSelected>>", apply_group)
        if not status_items:
            var_msg.set("(Working tree clean - no changes to commit)")
        else:
            apply_group()

        bot = ttk.Frame(dlg, padding=6)
        bot.pack(fill="x")
        recent = "Recent: " + " | ".join(self.git_mgr.get_recent_commits(3))
        ttk.Label(bot, text=recent[:95], style="Muted.TLabel").pack(side="left")
        ttk.Button(bot, text="Cancel", command=dlg.destroy).pack(side="right", padx=2)
        ttk.Button(bot, text="Commit Selected Files", command=do_commit).pack(side="right", padx=2)

    def _prepare_temp_test_patch(self, include_src_c: bool = True) -> Tuple[Optional[Path], Optional[str]]:
        """Back up PLXX_DAT.BIN (and optionally src/*.c + EXEs) to temp dir, apply in-memory edits, and rebuild if needed."""
        if not self.char_data:
            return None, "No character loaded."
        HX = f"{self.char_id:02X}"
        dat_path = self.repo_root / "ports" / "build-dist" / "disc" / f"PL{HX}_DAT.BIN"
        if not dat_path.exists():
            return None, f"Could not find {dat_path}."
        td = tempfile.TemporaryDirectory(prefix="mvc2_test_")
        bak_files: List[Tuple[Path, Path]] = []

        def _bak(p: Path, tag: str) -> None:
            if p.exists():
                dst = Path(td.name) / f"{tag}_{p.name}"
                shutil.copy2(p, dst)
                bak_files.append((p, dst))

        _bak(dat_path, "dat")

        # The training movelist overlay (Ctrl+5 / Ctrl+M in the game) shows the edited page, not the one on disk.
        # Render it BEFORE patching PLXX_DAT.BIN: a measured value stays on a row only while the row's computed values
        # equal those of the installed data, and the patched file would make every edited row look unchanged.
        try:
            self._test_ml_backup = _ed.write_temp_ml(
                self.repo_root, self.char_id, self.char_data, self.char_catalog, self.bounce_rules, overrides=self.overrides
            )
        except Exception as exc:  # the test game still runs with the edited PLXX_DAT.BIN
            self._test_ml_backup = None
            self.set_status(f"Test in Game: the movelist page was not updated ({type(exc).__name__}: {exc}).")

        p5 = compile_char_bin(self.char_data)
        p6 = compile_frame_box_bin(self.char_data.frame_boxes)
        p7 = compile_hit_box_bin(self.char_data.hit_boxes)
        p8 = compile_hit_data_bin(self.char_data.hit_data)
        patch_pl_dat(dat_path, p5, p6, p7, p8)

        if include_src_c and self.dirty_src_c:
            src_backups: List[Tuple[Path, Path]] = []

            def _bak_src(p: Path) -> None:
                if p.exists() and all(x[0] != p for x in src_backups):
                    dst = Path(td.name) / f"src_{p.name}"
                    shutil.copy2(p, dst)
                    src_backups.append((p, dst))

            dist_dir = self.repo_root / "ports" / "build-dist"
            _bak(dist_dir / "mvc2.exe", "exe")
            _bak(dist_dir / "mvc2dc.exe", "exe")

            try:
                if self.bounce_dirty:
                    p_bnc = self.repo_root / "src" / "pl_bounce.c"
                    _bak_src(p_bnc)
                    save_bounce_rules(self.repo_root, self.bounce_rules)
                if self.cancel_dirty:
                    p_com = self.repo_root / "src" / "pl_com.c"
                    _bak_src(p_com)
                    save_cancel_rules(self.repo_root, self.cancel_rules)
                if self.normal_whiff_dirty:
                    p_act = self.repo_root / "src" / "pl_act.c"
                    _bak_src(p_act)
                    save_atck_gauge_tbl(self.repo_root, self.atck_gauge_tbl)
                for (_fp, _ln), (w, amt) in self.edited_whiffs.items():
                    _bak_src(w.file_path)
                    orig_amt = w.amount
                    save_whiff_gauge_entry(w, amt)
                    w.amount = orig_amt  # keep in-memory object untouched since not saved

                self.set_status("Building temporary test mvc2dc.exe (bounce/whiff edits, C files will be restored)...")
                self.root.update_idletasks()
                ok, msg = rebuild_pc_port(self.repo_root)
            finally:
                # Immediately restore src/*.c so C source files remain unsaved
                for orig_p, bak_p in src_backups:
                    if bak_p.exists():
                        shutil.copy2(bak_p, orig_p)

            if not ok:
                self._test_backup = (bak_files, td)
                self._restore_temp_test_patch()
                return None, f"Temporary build failed:\n{msg}"

        self._test_backup = (bak_files, td)
        return dat_path, None

    def _restore_temp_test_patch(self) -> bool:
        """Restore PLXX_DAT.BIN, any temporary test EXEs and the game folder's movelist page from backup and clean up."""
        ml_restored = False
        if self._test_ml_backup is not None:
            ml_backup, self._test_ml_backup = self._test_ml_backup, None
            try:
                _ed.restore_ml(ml_backup)
                ml_restored = True
            except OSError as exc:
                self.set_status(f"Could not restore {ml_backup.path}: {exc}")
        if self._test_backup is None:
            return ml_restored
        bak_files, td = self._test_backup
        self._test_backup = None
        try:
            for orig_p, bak_p in bak_files:
                if bak_p.exists():
                    shutil.copy2(bak_p, orig_p)
        finally:
            try:
                td.cleanup()
            except Exception:
                pass
        return True

    def test_in_game(self) -> None:
        if not self.char_data:
            return
        if self._test_proc is not None and self._test_proc.poll() is None:
            try:
                self._test_proc.terminate()
                self._test_proc.wait(timeout=3)
            except Exception:
                pass
            self._test_proc = None
            self._restore_temp_test_patch()
            self._set_test_button(False)
            self.set_status("Stopped test game and restored original files (unsaved changes remain in editor).")
            return

        if self._measure_running():
            self._error_dialog("Test in Game", "A measurement is running in the game folder. Wait for it to finish, then test.")
            return

        dist_dir = self.repo_root / "ports" / "build-dist"
        # PLXX_DAT.BIN edits and the training movelist exist only in the Dreamcast program
        exe_path = dist_dir / "mvc2dc.exe"
        if not exe_path.exists():
            messagebox.showerror("Test in Game", f"Could not find {exe_path}.\nBuild the PC port first.")
            return

        dat_path, err = self._prepare_temp_test_patch(include_src_c=True)
        if dat_path is None:
            messagebox.showerror("Test in Game", err or "Failed to prepare temporary test build.")
            return

        try:
            self._test_proc = subprocess.Popen([str(exe_path)], cwd=str(dist_dir))
        except Exception as exc:
            self._restore_temp_test_patch()
            messagebox.showerror("Test in Game", f"Failed to launch {exe_path.name}:\n{exc}")
            return

        self._set_test_button(True)
        self.set_status(
            f"Testing unsaved changes in {exe_path.name} (C files untouched; will auto-restore when game closes)."
        )
        self.root.after(250, self._poll_test_proc)

    def _poll_test_proc(self) -> None:
        if self._test_proc is None:
            return
        if self._test_proc.poll() is None:
            self.root.after(250, self._poll_test_proc)
            return
        self._test_proc = None
        restored = self._restore_temp_test_patch()
        self._set_test_button(False)
        if restored:
            self.set_status("Test game closed; restored original PLXX_DAT.BIN (unsaved edits kept in editor).")

    def set_status(self, msg: str) -> None:
        self.var_status.set(msg)
        self._refresh_statusbar()

    def _on_close(self) -> None:
        """Window close and File > Quit: ask about a running command and about unsaved edits first; nothing is stopped
        or restored until the user has agreed to close, so Cancel leaves everything as it was."""
        if self._measure_running() and not self._confirm(
            "Measurement running",
            "A measurement is still running. Closing the editor does not stop the game or the scripts it started, and the last step (copying the page into the game folder) would be skipped.\n\nClose anyway?",
        ):
            return
        if self._rebuild_running() and not self._confirm(
            "Rebuild running",
            "A rebuild is still running. Closing the editor does not stop the compiler, so ports/build-dist may be left half installed.\n\nClose anyway?",
        ):
            return
        areas = self._unsaved_areas()
        save_first = False
        if areas:
            res = messagebox.askyesnocancel("Unsaved Changes", "Save changes before closing?\n\nUnsaved: " + ", ".join(areas) + ".")
            if res is None:
                return
            save_first = bool(res)
        if self._test_proc is not None and self._test_proc.poll() is None:
            try:
                self._test_proc.terminate()
                self._test_proc.wait(timeout=3)
            except Exception:
                pass
            self._test_proc = None
        self._restore_temp_test_patch()
        if save_first:
            self.save_all()
        self.save_state()
        self.stop_play()
        self.root.destroy()

    # ------------------------------------------------------------------
    # Remembered state (window, workspace, character, theme, tree search)
    # ------------------------------------------------------------------

    def state_snapshot(self) -> Dict[str, object]:
        """What is remembered between runs (session.clean_state keeps what is valid)."""
        st: Dict[str, object] = {"char": self.char_id, "theme": self.theme.mode, "tree_search": self.move_tree.var_search.get()}
        m = re.match(r"(\d+)x(\d+)\+(-?\d+)\+(-?\d+)", self.root.geometry())
        if m:
            win: Dict[str, object] = {"w": int(m.group(1)), "h": int(m.group(2)), "x": int(m.group(3)), "y": int(m.group(4))}
            try:
                if self.root.state() == "zoomed":
                    win["zoomed"] = True
            except tk.TclError:
                pass
            st["window"] = win
        try:
            st["workspace"] = self.workspaces.tab(self.workspaces.select(), "text")
            st["inspector"] = self.insp.tab(self.insp.select(), "text")
        except tk.TclError:
            pass
        if self._folded_groups:
            st["folded"] = sorted(self._folded_groups)
        sashes: Dict[str, int] = {}
        try:
            for name, pw, i in (("tree", self._move_top, 0), ("inspector", self._move_top, 1), ("dock", self._move_vp, 0)):
                v = int(pw.sashpos(i))
                if v > 0:
                    sashes[name] = v
        except tk.TclError:
            sashes = {}
        if sashes:
            st["sashes"] = sashes
        return st

    def save_state(self) -> bool:
        """Write the remembered state to `state_path` (nothing when it is unset, as in the tests). False on a write error."""
        if self.state_path is None:
            return False
        try:
            return _session.save_state(self.state_path, self.state_snapshot())
        except Exception:  # remembering must never stop the editor from closing
            return False

    def restore_state(self, state: Optional[Dict[str, object]] = None) -> Dict[str, object]:
        """Apply the remembered state (read from `state_path`, or the dict given). Returns what was applied."""
        st = _session.clean_state(state) if state is not None else _session.load_state(self.state_path)
        if not st:
            return {}
        win = st.get("window")
        if isinstance(win, dict):
            try:
                self.root.geometry(_session.fit_geometry(win, self.root.winfo_screenwidth(), self.root.winfo_screenheight()))
                if win.get("zoomed"):
                    self.root.state("zoomed")
            except tk.TclError:
                pass
        if st.get("theme") and st["theme"] != self.theme.mode:
            self.set_theme(str(st["theme"]))
        cid = st.get("char")
        if isinstance(cid, int) and cid != self.char_id:
            self.load_char(cid, prompt_dirty=False)
        if "tree_search" in st:
            self.move_tree.set_search(str(st["tree_search"]))
        if "folded" in st:
            self.set_folded_groups(list(st["folded"]))  # type: ignore[call-overload]
        for nb, key in ((self.workspaces, "workspace"), (self.insp, "inspector")):
            want = _session.inspector_tab_name(st.get(key)) if key == "inspector" else st.get(key)  # an old name maps to its merged tab
            for tab in nb.tabs():
                if nb.tab(tab, "text") == want:
                    nb.select(tab)
        if isinstance(st.get("sashes"), dict):
            self._saved_sashes = dict(st["sashes"])  # type: ignore[arg-type]
            self._apply_saved_sashes()
        return st

    def _on_frame_group_folded(self, group: FoldGroup) -> None:
        """A frame-field group was folded or unfolded by the user: remember the folded set."""
        if group.folded:
            self._folded_groups.add(group.title)
        else:
            self._folded_groups.discard(group.title)
        self.frame_flow.request_layout()

    def set_folded_groups(self, names) -> None:
        """Fold exactly the frame-field groups in `names` (unknown names are kept for the next run, not shown)."""
        self._folded_groups = set(names)
        for title, g in self.frame_groups.items():
            g.set_folded(title in self._folded_groups, notify=False)
        self.frame_flow.request_layout()

    def _apply_saved_sashes(self) -> bool:
        sh = self._saved_sashes
        if not sh:
            return False
        try:
            if "tree" in sh:
                self._move_top.sashpos(0, sh["tree"])
            if "inspector" in sh:
                self._move_top.sashpos(1, sh["inspector"])
            if "dock" in sh:
                self._move_vp.sashpos(0, sh["dock"])
        except tk.TclError:
            return False
        return True


def run_gui(repo_root: Optional[Path] = None, char_id: int = 0x00) -> None:
    root_path = find_repo_root(repo_root)
    _session.enable_dpi_awareness()  # before the first Tk window exists, or Windows has already scaled the process
    tk_root = tk.Tk()
    scaling = _session.sane_scaling(tk_root.tk.call("tk", "scaling"))
    tk_root.tk.call("tk", "scaling", scaling)
    app = MoveEditorApp(tk_root, root_path)
    f = _session.dpi_factor(scaling)  # the window's pixel sizes were written for 96 dpi: a scaled display gets a larger one
    if f > 1.0:
        tk_root.minsize(int(1200 * f), int(740 * f))
        tk_root.geometry(_session.fit_geometry({"w": int(1580 * f), "h": int(940 * f)}, tk_root.winfo_screenwidth(), tk_root.winfo_screenheight()))
    app.state_path = _session.default_path()
    app.restore_state()
    if char_id != 0x00:
        app.load_char(char_id, prompt_dirty=False)  # a character named on the command line beats the remembered one
    tk_root.mainloop()
