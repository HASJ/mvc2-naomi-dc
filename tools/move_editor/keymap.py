"""Every keyboard shortcut of the move editor, in one table (no Tk, no editor state).

The app binds every key here, the menus show `accel(id)` (or `seq_text(seq)` for one of several sequences) as the
accelerator, the F1 sheet is `sheet()`, and a test fails when two keys of the same scope share a sequence or a key has no
handler or no menu entry (docs/superpowers/specs/2026-11-22-move-editor-layout.md, "Keyboard").

scope says where a key acts:
  "global"   everywhere, also in a field (Ctrl+S, F5, F6)
  "text"     everywhere except a multi-line text box, which keeps the key for editing its text (Ctrl+Z, Ctrl+Y)
  "nofield"  only when focus is not in a text or number field (the playback keys, Ctrl+D, Ctrl+Delete: a field uses those
             keys to edit its own text); NOFIELD_CLASSES + `skip` say which widgets
  "canvas"   only while the canvas has focus
  "tree"     only while the move tree has focus
"""
from __future__ import annotations

from dataclasses import dataclass
from typing import Dict, Optional, Tuple

# Widget classes (Tk `winfo_class`) that take typed text or numbers: a "nofield" key does not act there.
NOFIELD_CLASSES = ("Entry", "TEntry", "Spinbox", "TSpinbox", "Text", "TCombobox", "Combobox")


@dataclass(frozen=True)
class Key:
    id: str  # the command
    seqs: Tuple[str, ...]  # Tk sequences that run it
    accel: str  # how a menu and the help sheet show it
    what: str  # one line for the help sheet
    scope: str = "global"
    skip: Tuple[str, ...] = ()  # widget classes that use this key themselves (Space on a button, Home in a tree)


_USES_SPACE = ("TButton", "Button", "TCheckbutton", "Checkbutton", "Treeview", "TScale", "Scale")
_USES_HOME = ("Treeview", "TScale", "Scale")

KEYS: Tuple[Key, ...] = (
    # -- Files, edit, build --------------------------------------------------------------------------------------
    Key("undo", ("<Control-z>", "<Control-Z>"), "Ctrl+Z", "Undo the last edit (in a text box: undo typing)", "text"),
    Key("redo", ("<Control-y>", "<Control-Y>"), "Ctrl+Y", "Redo (in a text box: redo typing)", "text"),
    Key("redo_alt", ("<Control-Shift-z>", "<Control-Shift-Z>"), "Ctrl+Shift+Z", "Redo, second key", "text"),
    Key("save", ("<Control-s>", "<Control-S>"), "Ctrl+S", "Save (C + BIN + backup)"),
    Key("test_game", ("<F5>",), "F5", "Test in Game (press again to stop and restore)"),
    Key("reload", ("<Control-r>", "<Control-R>"), "Ctrl+R", "Reload the character"),
    Key("rebuild", ("<Control-b>", "<Control-B>"), "Ctrl+B", "Rebuild EXE (runs in the background)"),
    Key("measure", ("<Control-m>", "<Control-M>"), "Ctrl+M", "Measure & Update Movelist (runs in the background)"),
    Key("dup_frame", ("<Control-d>", "<Control-D>"), "Ctrl+D", "Duplicate the frame", "nofield"),
    Key("del_frame", ("<Control-Delete>",), "Ctrl+Delete", "Delete the frame", "nofield"),
    # -- Moving around -------------------------------------------------------------------------------------------
    Key("find", ("<Control-f>", "<Control-F>"), "Ctrl+F", "Focus the move search"),
    Key("goto", ("<Control-p>", "<Control-P>"), "Ctrl+P", "Go to a move, group, animation or hit row"),
    Key("ws_1", ("<Control-Key-1>",), "Ctrl+1", "Move workspace"),
    Key("ws_2", ("<Control-Key-2>",), "Ctrl+2", "Character workspace"),
    Key("ws_3", ("<Control-Key-3>",), "Ctrl+3", "Assists & Timers workspace"),
    Key("ws_4", ("<Control-Key-4>",), "Ctrl+4", "Movelist workspace"),
    Key("ws_5", ("<Control-Key-5>",), "Ctrl+5", "Gauge tables workspace"),
    Key("insp_next", ("<Control-Tab>",), "Ctrl+Tab", "Next inspector tab"),
    Key("insp_prev", ("<Control-Shift-Tab>", "<Control-ISO_Left_Tab>"), "Ctrl+Shift+Tab", "Previous inspector tab"),
    Key("help", ("<F1>",), "F1", "Show every shortcut"),
    Key("pane_next", ("<F6>",), "F6", "Move focus to the next pane: tree, canvas, inspector, timeline"),
    Key("pane_prev", ("<Shift-F6>",), "Shift+F6", "Move focus to the previous pane"),
    Key("play", ("<space>",), "Space", "Play or pause the animation", "nofield", skip=_USES_SPACE),
    Key("frame_back", ("<comma>",), ",", "One frame back", "nofield"),
    Key("frame_fwd", ("<period>",), ".", "One frame forward", "nofield"),
    Key("frame_first", ("<Home>",), "Home", "First frame", "nofield", skip=_USES_HOME),
    Key("frame_last", ("<End>",), "End", "Last frame", "nofield", skip=_USES_HOME),
    Key("state_prev", ("<bracketleft>",), "[", "Previous state of the move", "nofield"),
    Key("state_next", ("<bracketright>",), "]", "Next state of the move", "nofield"),
    # -- The move tree (focus in the tree) ------------------------------------------------------------------------
    Key("tree_pick", ("<Return>",), "Enter", "Select the move or animation", "tree"),
    Key("tree_fold", ("<Left>",), "Left", "Fold the tree row (on a folded row: go to its parent)", "tree"),
    Key("tree_unfold", ("<Right>",), "Right", "Unfold the tree row (on an open row: go to its first child)", "tree"),
    # -- The canvas (focus on the canvas) -------------------------------------------------------------------------
    Key("box_next", ("<Tab>",), "Tab", "Select the frame's next box", "canvas"),
    Key("box_prev", ("<Shift-Tab>", "<ISO_Left_Tab>"), "Shift+Tab", "Select the frame's previous box", "canvas"),
    Key("box_move", ("<Left>", "<Right>", "<Up>", "<Down>"), "Arrows", "Move the selected box 1 unit (Shift: 8)", "canvas"),
    Key("box_resize", ("<Alt-Left>", "<Alt-Right>", "<Alt-Up>", "<Alt-Down>"), "Alt+Arrows",
        "Resize the selected box: Right / Left change its half-width, Down / Up its half-height, 1 unit (Shift: 8)", "canvas"),
    Key("box_delete", ("<Delete>",), "Delete", "Remove the selected box", "canvas"),
    Key("box_add", ("<Insert>",), "Insert", "Add a box in the current slot", "canvas"),
    Key("layer_toggle", tuple(f"<Key-{n}>" for n in range(1, 9)), "1-8", "Show or hide a box layer (the order of the layer bar)", "canvas"),
    Key("zoom_in", ("<plus>", "<KP_Add>", "<equal>"), "+", "Zoom in", "canvas"),
    Key("zoom_out", ("<minus>", "<KP_Subtract>"), "-", "Zoom out", "canvas"),
)

BY_ID: Dict[str, Key] = {k.id: k for k in KEYS}


def accel(key_id: str) -> str:
    """The accelerator text of a command ("" when it has no key)."""
    k = BY_ID.get(key_id)
    return k.accel if k else ""


def applies(key: Key, widget_class: Optional[str]) -> bool:
    """True when `key` acts with focus in a widget of Tk class `widget_class` (None: no focus)."""
    cls = widget_class or ""
    if key.scope == "text":
        return cls != "Text"
    if key.scope == "nofield":
        return cls not in NOFIELD_CLASSES and cls not in key.skip
    return True


def clashes() -> Dict[Tuple[str, str], Tuple[str, ...]]:
    """Sequences that two keys of the same scope share: {(scope, seq): (ids...)}. Empty when the table is sound.
    The canvas and tree scopes reuse sequences (Left, Tab) the global scopes also hold, which is fine: they are bound on
    their own widget and the handler of a plain key stands back when Control is held."""
    seen: Dict[Tuple[str, str], list] = {}
    for k in KEYS:
        for s in k.seqs:
            seen.setdefault((k.scope, s), []).append(k.id)
    return {sk: tuple(ids) for sk, ids in seen.items() if len(ids) > 1}


# Names Tk uses for a key that a person calls something else.
_KEY_WORDS = {"Key": "", "space": "Space", "comma": ",", "period": ".", "bracketleft": "[", "bracketright": "]", "plus": "+",
              "minus": "-", "equal": "=", "KP_Add": "Num +", "KP_Subtract": "Num -", "ISO_Left_Tab": "Shift+Tab",
              "Control": "Ctrl", "Return": "Enter"}


def seq_text(seq: str) -> str:
    """A Tk sequence as a person writes it: "<Alt-Left>" -> "Alt+Left", "<Control-Key-1>" -> "Ctrl+1"."""
    parts = [p for p in seq.strip("<>").split("-") if p]
    words = [_KEY_WORDS.get(p, p) for p in parts]
    return "+".join(w for w in words if w)


def seq_for(key_id: str, keysym: str) -> str:
    """The sequence of `key_id` that ends with `keysym` ("" when it has none): the menu shows it next to one item of a
    key that has several (the four arrows of the box keys)."""
    k = BY_ID.get(key_id)
    if k is None:
        return ""
    for s in k.seqs:
        if s.strip("<>").split("-")[-1] == keysym:
            return seq_text(s)
    return ""


SCOPE_TITLES = {
    "global": "Everywhere",
    "text": "Everywhere except inside a text box (which keeps the key for its own text)",
    "nofield": "Whenever focus is not in a text or number field",
    "tree": "In the move tree (focus in the tree)",
    "canvas": "On the canvas (focus on the canvas)",
}
SCOPE_ORDER = ("global", "text", "nofield", "tree", "canvas")


def sheet() -> "list[tuple[str, list[tuple[str, str]]]]":
    """The F1 sheet: [(heading, [(keys, what), ...]), ...] grouped by scope, in table order. Nothing is written twice: it
    is generated from KEYS, so a key added to the table shows up here."""
    out = []
    for scope in SCOPE_ORDER:
        rows = [(k.accel, k.what) for k in KEYS if k.scope == scope]
        if rows:
            out.append((SCOPE_TITLES[scope], rows))
    return out
