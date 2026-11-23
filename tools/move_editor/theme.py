"""Colour roles and the light / dark theme of the move editor (no editor state, only Tk).

The window follows the Windows app setting (`AppsUseLightTheme`), or is forced Light or Dark from View > Theme. One
palette of named roles (`ROLES`) feeds every colour: the ttk styles (`clam`, since the native `vista` theme ignores most
colours), the plain Tk widgets through the option database and `Theme.listen`, the canvas drawing, and the tooltips.
The box colours of the canvas are not roles: they identify the box type and stay the same in both themes.
"""
from __future__ import annotations

import ctypes
import sys
import tkinter as tk
from tkinter import ttk
from typing import Callable, Dict, List

MODES = ("follow", "light", "dark")

_REG_PATH = r"Software\Microsoft\Windows\CurrentVersion\Themes\Personalize"
_REG_VALUE = "AppsUseLightTheme"

# One value per role and theme. Roles used in more than one place say where in the comment.
LIGHT: Dict[str, str] = {
    "bg": "#f0f0f0",  # window and panel background
    "fg": "#1a1a1a",  # text
    "field_bg": "#ffffff",  # entries, spinboxes, comboboxes, lists, the trait text
    "field_fg": "#1a1a1a",
    "button_bg": "#e1e1e1",
    "border": "#a0a0a0",
    "select": "#0a64c8",  # selected row / text background
    "select_fg": "#ffffff",
    "muted": "#555555",  # hints and secondary readouts
    "info": "#0a58ca",  # computed readouts
    "info_dark": "#104e8b",  # the move timing and cancel status lines
    "accent": "#a020c0",  # the throw / proximity note
    "warn": "#b02a37",
    "focus": "#0b5fff",  # the outline of the focused control
    "bad_bg": "#ffd0d0",  # a field whose value cannot be used
    "bad_fg": "#600000",
    "tip_bg": "#ffffe6",
    "tip_fg": "#1a1a1a",
    "diff_bg": "#ffb3b3",  # a column where [C] differs from [M]
    "diff_fg": "#111111",
    "canvas_bg": "#f3f4f8",
    "grid": "#dde0e8",
    "ground": "#8892a6",
    "axis": "#a3abbd",
    "origin_fill": "#2e3440",
    "origin_line": "#f3f4f8",
    "handle_fill": "#ffffff",
    "range_box": "#6b7280",
    "traj": "#d6336c",
    "traj_arc": "#e8590c",
    "tl_bg": "#d9dce3",
    "tl_edge": "#8a8f9a",
    "tl_text": "#ffffff",
    "tl_cur": "#111111",
    "tl_hit": "#d9383a",
    "tl_ate": "#2f9e44",
    "tl_ng": "#e67700",
    "tl_atk": "#8f4a4b",
    "tl_idle": "#495057",
    "tl_invuln": "#00e5ff",
    "tl_spawn": "#ffd60a",
    "tl_throw": "#e040fb",
    "tl_marker_edge": "#111111",
}

DARK: Dict[str, str] = {
    "bg": "#202124",
    "fg": "#e8eaed",
    "field_bg": "#2b2d31",
    "field_fg": "#e8eaed",
    "button_bg": "#3a3d42",
    "border": "#5a5d63",
    "select": "#2d6cdf",
    "select_fg": "#ffffff",
    "muted": "#9aa0a6",
    "info": "#7cb7ff",
    "info_dark": "#8ab4f8",
    "accent": "#d58cf0",
    "warn": "#f28b82",
    "focus": "#8ab4f8",
    "bad_bg": "#6b1f1f",
    "bad_fg": "#ffdada",
    "tip_bg": "#3c3f45",
    "tip_fg": "#f1f3f4",
    "diff_bg": "#ffb3b3",
    "diff_fg": "#111111",
    "canvas_bg": "#181a20",
    "grid": "#22252e",
    "ground": "#4c566a",
    "axis": "#3b4252",
    "origin_fill": "#eceff4",
    "origin_line": "#181a20",
    "handle_fill": "#ffffff",
    "range_box": "#aaaaaa",
    "traj": "#ff6b6b",
    "traj_arc": "#ffa8a8",
    "tl_bg": "#22252c",
    "tl_edge": "#444444",
    "tl_text": "#ffffff",
    "tl_cur": "#ffffff",
    "tl_hit": "#d9383a",
    "tl_ate": "#2f9e44",
    "tl_ng": "#e67700",
    "tl_atk": "#8f4a4b",
    "tl_idle": "#495057",
    "tl_invuln": "#00e5ff",
    "tl_spawn": "#ffd60a",
    "tl_throw": "#e040fb",
    "tl_marker_edge": "#111111",
}

ROLES = tuple(LIGHT)


def windows_uses_dark() -> bool:
    """True when Windows' app mode is Dark (AppsUseLightTheme = 0). A missing value or another OS means light."""
    if not sys.platform.startswith("win"):
        return False
    try:
        import winreg

        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, _REG_PATH) as key:
            value, _kind = winreg.QueryValueEx(key, _REG_VALUE)
        return int(value) == 0
    except (OSError, ImportError, ValueError):
        return False


def set_dark_title_bar(root: tk.Misc, dark: bool) -> bool:
    """DWMWA_USE_IMMERSIVE_DARK_MODE (attribute 20) on the window's frame, so the title bar matches. False when the
    system has no such setting (not Windows, or Windows 10 before 20H1)."""
    if not sys.platform.startswith("win"):
        return False
    try:
        root.update_idletasks()
        hwnd = int(root.wm_frame(), 16)
        value = ctypes.c_int(1 if dark else 0)
        res = ctypes.windll.dwmapi.DwmSetWindowAttribute(  # type: ignore[attr-defined]
            ctypes.c_void_p(hwnd), 20, ctypes.byref(value), ctypes.sizeof(value)
        )
        return res == 0
    except (OSError, AttributeError, ValueError, tk.TclError):
        return False


class Theme:
    """The window's colours. `mode` is follow / light / dark; `dark` is what is applied now; `c` maps role to colour."""

    def __init__(self, root: tk.Tk, mode: str = "follow") -> None:
        self.root = root
        self.mode = mode if mode in MODES else "follow"
        self.dark = False
        self.c: Dict[str, str] = dict(LIGHT)
        self.title_bar_ok = False
        self._listeners: List[Callable[["Theme"], None]] = []
        self._style = ttk.Style(root)
        self.apply()

    # -- state ---------------------------------------------------------
    def wants_dark(self) -> bool:
        return windows_uses_dark() if self.mode == "follow" else self.mode == "dark"

    def listen(self, fn: Callable[["Theme"], None]) -> None:
        """Call `fn(theme)` after every apply: the plain Tk widgets re-colour themselves there."""
        self._listeners.append(fn)

    def set_mode(self, mode: str) -> None:
        if mode in MODES:
            self.mode = mode
            self.apply()

    def refresh(self) -> bool:
        """Re-read the Windows setting (the window got focus). True when the applied theme changed."""
        if self.mode != "follow" or windows_uses_dark() == self.dark:
            return False
        self.apply()
        return True

    # -- apply ---------------------------------------------------------
    def apply(self) -> None:
        self.dark = self.wants_dark()
        self.c = dict(DARK if self.dark else LIGHT)
        self._configure_ttk()
        self._configure_option_db()
        self.title_bar_ok = set_dark_title_bar(self.root, self.dark)
        for fn in list(self._listeners):
            fn(self)

    def _configure_ttk(self) -> None:
        c, st = self.c, self._style
        if "clam" in st.theme_names():
            st.theme_use("clam")
        self.root.configure(background=c["bg"])
        st.configure(".", background=c["bg"], foreground=c["fg"], fieldbackground=c["field_bg"],
                     bordercolor=c["border"], lightcolor=c["bg"], darkcolor=c["border"], troughcolor=c["field_bg"],
                     selectbackground=c["select"], selectforeground=c["select_fg"], insertcolor=c["field_fg"],
                     focuscolor=c["focus"])
        st.map(".", foreground=[("disabled", c["muted"])], background=[("disabled", c["bg"])])
        st.configure("TButton", background=c["button_bg"], foreground=c["fg"], bordercolor=c["border"],
                     lightcolor=c["button_bg"], darkcolor=c["button_bg"], padding=(6, 2))
        st.map("TButton", background=[("pressed", c["select"]), ("active", c["border"]), ("disabled", c["bg"])],
               foreground=[("pressed", c["select_fg"]), ("disabled", c["muted"])],
               bordercolor=[("focus", c["focus"])], lightcolor=[("focus", c["focus"])],
               darkcolor=[("focus", c["focus"])])
        for name in ("TEntry", "TSpinbox", "TCombobox"):
            st.configure(name, fieldbackground=c["field_bg"], foreground=c["field_fg"], background=c["button_bg"],
                         bordercolor=c["border"], lightcolor=c["field_bg"], darkcolor=c["field_bg"],
                         arrowcolor=c["fg"], insertcolor=c["field_fg"], selectbackground=c["select"],
                         selectforeground=c["select_fg"])
            st.map(name, fieldbackground=[("invalid", c["bad_bg"]), ("readonly", c["field_bg"]), ("disabled", c["bg"])],
                   foreground=[("invalid", c["bad_fg"]), ("disabled", c["muted"])],
                   selectbackground=[("readonly", c["select"])], selectforeground=[("readonly", c["select_fg"])],
                   bordercolor=[("invalid", c["warn"]), ("focus", c["focus"])],
                   lightcolor=[("focus", c["focus"])], darkcolor=[("focus", c["focus"])])
        st.configure("TCheckbutton", background=c["bg"], foreground=c["fg"], indicatorbackground=c["field_bg"],
                     indicatorforeground=c["fg"], upperbordercolor=c["border"], lowerbordercolor=c["border"])
        st.map("TCheckbutton", background=[("active", c["bg"])], indicatorbackground=[("selected", c["select"])],
               foreground=[("disabled", c["muted"])])
        st.configure("TLabelframe", background=c["bg"], bordercolor=c["border"], lightcolor=c["border"],
                     darkcolor=c["border"])
        st.configure("TLabelframe.Label", background=c["bg"], foreground=c["fg"])
        st.configure("TNotebook", background=c["bg"], bordercolor=c["border"], lightcolor=c["bg"],
                     darkcolor=c["bg"], tabmargins=(2, 4, 2, 0))
        st.configure("TNotebook.Tab", background=c["button_bg"], foreground=c["fg"], bordercolor=c["border"],
                     lightcolor=c["button_bg"], darkcolor=c["button_bg"], padding=(10, 3))
        st.map("TNotebook.Tab", background=[("selected", c["bg"]), ("active", c["border"])],
               foreground=[("selected", c["fg"])], lightcolor=[("selected", c["bg"])])
        st.configure("Treeview", background=c["field_bg"], fieldbackground=c["field_bg"], foreground=c["field_fg"],
                     bordercolor=c["border"], lightcolor=c["field_bg"], darkcolor=c["field_bg"], rowheight=20)
        st.map("Treeview", background=[("selected", c["select"])], foreground=[("selected", c["select_fg"])],
               bordercolor=[("focus", c["focus"])], lightcolor=[("focus", c["focus"])],
               darkcolor=[("focus", c["focus"])])
        st.configure("Treeview.Heading", background=c["button_bg"], foreground=c["fg"], bordercolor=c["border"])
        st.configure("TScrollbar", background=c["button_bg"], troughcolor=c["bg"], bordercolor=c["border"],
                     arrowcolor=c["fg"], lightcolor=c["button_bg"], darkcolor=c["button_bg"])
        st.configure("TScale", background=c["bg"], troughcolor=c["field_bg"], bordercolor=c["border"],
                     lightcolor=c["button_bg"], darkcolor=c["button_bg"])
        st.configure("TPanedwindow", background=c["bg"])
        st.configure("Sash", background=c["border"], bordercolor=c["border"], lightcolor=c["border"],
                     darkcolor=c["border"], sashthickness=5, handlesize=0)
        st.configure("TSeparator", background=c["border"])
        st.configure("Status.TLabel", background=c["button_bg"], foreground=c["fg"], padding=(6, 2))
        # Label roles: a hint (muted), a computed readout (info), the move timing line (info_dark), a note (accent)
        for style, role in (("Muted.TLabel", "muted"), ("Info.TLabel", "info"), ("InfoDark.TLabel", "info_dark"),
                            ("Accent.TLabel", "accent"), ("Warn.TLabel", "warn"), ("Plain.TLabel", "fg")):
            st.configure(style, foreground=c[role])

    def _configure_option_db(self) -> None:
        """Plain Tk widgets made after this call, and the combobox drop-down list (a Tk listbox), pick these up."""
        c, r = self.c, self.root
        for pattern, role in (
            ("*TCombobox*Listbox.background", "field_bg"), ("*TCombobox*Listbox.foreground", "field_fg"),
            ("*TCombobox*Listbox.selectBackground", "select"), ("*TCombobox*Listbox.selectForeground", "select_fg"),
            ("*Text.background", "field_bg"), ("*Text.foreground", "field_fg"), ("*Text.insertBackground", "field_fg"),
            ("*Text.selectBackground", "select"), ("*Text.selectForeground", "select_fg"),
            ("*Listbox.background", "field_bg"), ("*Listbox.foreground", "field_fg"),
            ("*Menu.background", "bg"), ("*Menu.foreground", "fg"),
            ("*Menu.activeBackground", "select"), ("*Menu.activeForeground", "select_fg"),
        ):
            r.option_add(pattern, c[role], 80)

    # -- helpers for the plain Tk widgets ----------------------------------
    def recolor(self, widget: tk.Misc) -> None:
        """Re-colour a plain Tk widget (and its children) that was made before the last theme change."""
        c = self.c
        try:
            cls = widget.winfo_class()
            if cls == "Text":
                widget.configure(background=c["field_bg"], foreground=c["field_fg"], insertbackground=c["field_fg"],
                                 selectbackground=c["select"], selectforeground=c["select_fg"])
            elif cls == "Menu":
                widget.configure(background=c["bg"], foreground=c["fg"], activebackground=c["select"],
                                 activeforeground=c["select_fg"])
        except tk.TclError:
            return
        for child in widget.winfo_children():
            self.recolor(child)
