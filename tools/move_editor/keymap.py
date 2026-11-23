"""Every keyboard shortcut of the move editor, in one table (no Tk, no editor state).

The app binds the keys that have a handler, the menus show `accel(id)` as the accelerator, and a test fails when two keys
of the same scope share a sequence. Part 2 of the keyboard plan (docs/superpowers/specs/2026-11-22-move-editor-layout.md,
"Keyboard") only has to add handlers: its keys are listed here already, with `part=2`.

scope says where a key acts:
  "global"   everywhere, also in a field (Ctrl+S, F5, F6)
  "text"     everywhere except a multi-line text box, which keeps the key for editing its text (Ctrl+Z, Ctrl+Y)
  "nofield"  only when focus is not in a text or number field (the playback keys); NOFIELD_CLASSES + `skip` say which widgets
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
    part: int = 1  # 1 = built with the layout (V11), 2 = listed, handler still to come
    skip: Tuple[str, ...] = ()  # widget classes that use this key themselves (Space on a button, Home in a tree)


_USES_SPACE = ("TButton", "Button", "TCheckbutton", "Checkbutton", "Treeview", "TScale", "Scale")
_USES_HOME = ("Treeview", "TScale", "Scale")

KEYS: Tuple[Key, ...] = (
    # -- Part 1 ----------------------------------------------------------------------------------------------------
    Key("undo", ("<Control-z>", "<Control-Z>"), "Ctrl+Z", "Undo the last edit (in a text box: undo typing)", "text"),
    Key("redo", ("<Control-y>", "<Control-Y>"), "Ctrl+Y", "Redo (in a text box: redo typing)", "text"),
    Key("redo_alt", ("<Control-Shift-z>", "<Control-Shift-Z>"), "Ctrl+Shift+Z", "Redo, second key", "text"),
    Key("save", ("<Control-s>", "<Control-S>"), "Ctrl+S", "Save (C + BIN + backup)"),
    Key("test_game", ("<F5>",), "F5", "Test in Game (press again to stop and restore)"),
    Key("pane_next", ("<F6>",), "F6", "Move focus to the next pane: tree, canvas, inspector, timeline"),
    Key("pane_prev", ("<Shift-F6>",), "Shift+F6", "Move focus to the previous pane"),
    Key("play", ("<space>",), "Space", "Play or pause the animation", "nofield", skip=_USES_SPACE),
    Key("frame_back", ("<comma>",), ",", "One frame back", "nofield"),
    Key("frame_fwd", ("<period>",), ".", "One frame forward", "nofield"),
    Key("frame_first", ("<Home>",), "Home", "First frame", "nofield", skip=_USES_HOME),
    Key("frame_last", ("<End>",), "End", "Last frame", "nofield", skip=_USES_HOME),
    Key("state_prev", ("<bracketleft>",), "[", "Previous state of the move", "nofield"),
    Key("state_next", ("<bracketright>",), "]", "Next state of the move", "nofield"),
    # -- Part 2 (handlers still to come) ----------------------------------------------------------------------------
    Key("find", ("<Control-f>", "<Control-F>"), "Ctrl+F", "Focus the move search", part=2),
    Key("goto", ("<Control-p>", "<Control-P>"), "Ctrl+P", "Go to a move, group, animation or hit row", part=2),
    Key("ws_1", ("<Control-Key-1>",), "Ctrl+1", "Move workspace", part=2),
    Key("ws_2", ("<Control-Key-2>",), "Ctrl+2", "Character workspace", part=2),
    Key("ws_3", ("<Control-Key-3>",), "Ctrl+3", "Assists & Timers workspace", part=2),
    Key("ws_4", ("<Control-Key-4>",), "Ctrl+4", "Movelist workspace", part=2),
    Key("ws_5", ("<Control-Key-5>",), "Ctrl+5", "Gauge tables workspace", part=2),
    Key("insp_next", ("<Control-Tab>",), "Ctrl+Tab", "Next inspector tab", part=2),
    Key("insp_prev", ("<Control-Shift-Tab>", "<Control-ISO_Left_Tab>"), "Ctrl+Shift+Tab", "Previous inspector tab", part=2),
    Key("tree_pick", ("<Return>",), "Enter", "Select the move or animation", "tree", part=2),
    Key("tree_fold", ("<Left>",), "Left", "Fold the tree row", "tree", part=2),
    Key("tree_unfold", ("<Right>",), "Right", "Unfold the tree row", "tree", part=2),
    Key("box_next", ("<Tab>",), "Tab", "Select the frame's next box", "canvas", part=2),
    Key("box_prev", ("<Shift-Tab>", "<ISO_Left_Tab>"), "Shift+Tab", "Select the frame's previous box", "canvas", part=2),
    Key("box_move", ("<Left>", "<Right>", "<Up>", "<Down>"), "Arrows", "Move the selected box 1 unit (Shift: 8)", "canvas", part=2),
    Key("box_resize", ("<Alt-Left>", "<Alt-Right>", "<Alt-Up>", "<Alt-Down>"), "Alt+Arrows", "Resize the selected box", "canvas", part=2),
    Key("box_delete", ("<Delete>",), "Delete", "Remove the selected box", "canvas", part=2),
    Key("box_add", ("<Insert>",), "Insert", "Add a box in the current slot", "canvas", part=2),
    Key("layer_toggle", tuple(f"<Key-{n}>" for n in range(1, 10)), "1-9", "Show or hide a box layer", "canvas", part=2),
    Key("zoom_in", ("<plus>", "<KP_Add>"), "+", "Zoom in", "canvas", part=2),
    Key("zoom_out", ("<minus>", "<KP_Subtract>"), "-", "Zoom out", "canvas", part=2),
    Key("reload", ("<Control-r>", "<Control-R>"), "Ctrl+R", "Reload the character", part=2),
    Key("rebuild", ("<Control-b>", "<Control-B>"), "Ctrl+B", "Rebuild EXE", part=2),
    Key("measure", ("<Control-m>", "<Control-M>"), "Ctrl+M", "Measure & Update Movelist", part=2),
    Key("dup_frame", ("<Control-d>", "<Control-D>"), "Ctrl+D", "Duplicate the frame", part=2),
    Key("del_frame", ("<Control-Delete>",), "Ctrl+Delete", "Delete the frame", part=2),
    Key("help", ("<F1>",), "F1", "Show every shortcut", part=2),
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
    Part 2's canvas, tree and global scopes may reuse a sequence only across scopes that never overlap."""
    seen: Dict[Tuple[str, str], list] = {}
    for k in KEYS:
        for s in k.seqs:
            seen.setdefault((k.scope, s), []).append(k.id)
    return {sk: tuple(ids) for sk, ids in seen.items() if len(ids) > 1}
