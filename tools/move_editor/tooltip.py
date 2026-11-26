"""Lightweight hover tooltips for Tkinter / ttk widgets."""

from __future__ import annotations

import tkinter as tk
from typing import Dict, Optional


TIP_COLORS: Dict[str, str] = {"bg": "#ffffe6", "fg": "#1a1a1a"}  # the tip_bg / tip_fg roles of theme.py


def set_tip_colors(bg: str, fg: str) -> None:
    """The theme sets these; a tip shown after the change uses them."""
    TIP_COLORS["bg"], TIP_COLORS["fg"] = bg, fg


def show_tip_window(master: tk.Widget, text: str, x: int, y: int, wrap_px: int = 340) -> tk.Toplevel:
    """The one tooltip look: a borderless, topmost window at screen place (x, y) with `text` in the theme's tip colours."""
    win = tk.Toplevel(master)
    win.wm_overrideredirect(True)
    win.wm_geometry(f"+{x}+{y}")
    try:
        win.attributes("-topmost", True)
    except Exception:
        pass
    lbl = tk.Label(
        win,
        text=text,
        justify="left",
        wraplength=wrap_px,
        background=TIP_COLORS["bg"],
        foreground=TIP_COLORS["fg"],
        relief="solid",
        borderwidth=1,
        padx=6,
        pady=4,
        font=("Segoe UI", 9),
    )
    lbl.pack()
    return win


class ToolTip:
    """Shows a delayed, readable tooltip popup when hovering over a widget."""

    def __init__(self, widget: tk.Widget, text: str, delay_ms: int = 400, wrap_px: int = 340) -> None:
        self.widget = widget
        self.text = text
        self.delay_ms = delay_ms
        self.wrap_px = wrap_px
        self._after_id: Optional[str] = None
        self._win: Optional[tk.Toplevel] = None
        widget._mv_tooltip = self  # type: ignore[attr-defined]  # lets has_tooltip() find it (the coverage test)
        widget.bind("<Enter>", self._schedule, add="+")
        widget.bind("<Leave>", self._hide, add="+")
        widget.bind("<ButtonPress>", self._hide, add="+")

    def set_text(self, text: str) -> None:
        self.text = text

    def _schedule(self, _evt=None) -> None:
        self._cancel()
        if not self.text:
            return
        self._after_id = self.widget.after(self.delay_ms, self._show)

    def _cancel(self) -> None:
        if self._after_id is not None:
            try:
                self.widget.after_cancel(self._after_id)
            except Exception:
                pass
            self._after_id = None

    def _show(self) -> None:
        if self._win is not None or not self.text:
            return
        try:
            x = self.widget.winfo_rootx() + 14
            y = self.widget.winfo_rooty() + self.widget.winfo_height() + 4
        except Exception:
            return
        self._win = show_tip_window(self.widget, self.text, x, y, self.wrap_px)

    def _hide(self, _evt=None) -> None:
        self._cancel()
        if self._win is not None:
            try:
                self._win.destroy()
            except Exception:
                pass
            self._win = None


class PointerTip:
    """A tooltip for one widget whose text depends on where the pointer is (the rows of a tree). `point` names the
    spot under the pointer (`key`) and its text; the tip shows after the delay, below the pointer, and goes when the
    key changes, the text is empty, or `hide` runs. `text` is what the tip shows or is about to show ("" when none)."""

    def __init__(self, widget: tk.Widget, delay_ms: int = 400, wrap_px: int = 340) -> None:
        self.widget = widget
        self.delay_ms = delay_ms
        self.wrap_px = wrap_px
        self.text = ""
        self._key: object = None
        self._at = (0, 0)
        self._after_id: Optional[str] = None
        self.window: Optional[tk.Toplevel] = None

    def point(self, key: object, text: str, x_root: int, y_root: int) -> None:
        if not text:
            self.hide()
            return
        if key == self._key and text == self.text:
            return  # still on the same spot: keep the tip (or the wait for it)
        self.hide()
        wide = getattr(self.widget, "_mv_tooltip", None)  # the widget-wide tip would cover this one
        if wide is not None:
            wide._hide()
        self._key, self.text, self._at = key, text, (x_root + 14, y_root + 18)
        self._after_id = self.widget.after(self.delay_ms, self._show)

    def _show(self) -> None:
        self._after_id = None
        if self.window is None and self.text:
            self.window = show_tip_window(self.widget, self.text, self._at[0], self._at[1], self.wrap_px)

    def hide(self) -> None:
        if self._after_id is not None:
            try:
                self.widget.after_cancel(self._after_id)
            except Exception:
                pass
            self._after_id = None
        if self.window is not None:
            try:
                self.window.destroy()
            except Exception:
                pass
            self.window = None
        self._key, self.text = None, ""


def attach_tooltip(widget: tk.Widget, text: str) -> ToolTip:
    return ToolTip(widget, text)


def has_tooltip(widget: tk.Widget) -> bool:
    """True when `widget` has a tooltip with text (set by attach_tooltip)."""
    tip = getattr(widget, "_mv_tooltip", None)
    return bool(tip is not None and tip.text)


# Human-readable explanations for all editor fields and controls
FIELD_TOOLTIPS: Dict[str, str] = {
    # Top navigation
    "char": "Select the character (00..3A) to load its animations, hitboxes, and move hit data.",
    "palette": "Preview palette (Color 1-6) used when rendering character sprites on the canvas.",
    "form": "Which form's palette the preview shows (Sakura / Dark Sakura). Only characters with forms have this.",
    "category": "Filter the Action / State dropdown by animation group (e.g. Standing Punches, Special Moves, Projectiles).",
    "action": "Select a specific animation sequence / state ([Group:Index] Name). Use the Move dropdown to see all states that belong to the same special/hyper move.",
    "move": "The moves of this character's movelist page, grouped by category (Normals, Specials, Hypers, Assists, ...). Picking one opens its animation state; a move the game never starts is tagged [UNUSED IN ENGINE]. Specials and hypers group their projectiles/shadow clones (e.g. Vajra, Warp, Formation A).",
    "live_cm": "[C] is the selected move's frame data computed from the data in the editor (edits included): startup, active, recovery, advantage on hit and on block. [M] is what the headless harness measured in the game (tools/movelist_measured/char_XX.txt). A column where they differ is highlighted. Measure: is the recipe the harness used (setup, input, guard).",
    "frame_group": "Click this heading, or press Enter or Space on it, to fold the group of frame fields shut or open it again. The folded groups are remembered between runs.",
    "version": "The version of the move now selected (Light LP/LK vs Heavy HP/HK, Punch vs Kick, or one button). Pick another one from the move's \"version\" rows in the tree: it updates the linked hit row and shows which states and timers belong to that version.",
    "sync_toggle": "When ON, selecting an Action/State automatically selects its matching Move Hit Data, and selecting Move Hit Data jumps to its primary Action/State.",
    "atck": "The hit row (HIT_DATA entry: damage, stun, knockback, guard type, meter gain, ...) the inspector edits. Pick it from a move's \"hit row\" rows in the tree, or type its number in the Hit row box for a row no tree row lists (a new or empty one).",
    "undo": "Undo the last edit to animations, hitboxes, move hit data, bounce rules, or whiff meter (Ctrl+Z).",
    "redo": "Redo the last undone edit (Ctrl+Shift+Z).",
    "discard_action": "Revert all unsaved changes made to the currently selected Action/State (its frames, its used FrameBoxes/HitBoxes, and its linked Hit Data) back to the last saved state. This action itself can be undone with Ctrl+Z.",
    "test_in_game": "Temporarily patch PLXX_DAT.BIN in-memory/temp and launch mvc2dc.exe (the Dreamcast program: the edited character data and the training movelist exist only there) to test your unsaved animation, hitbox, and Move Hit Data changes without saving to C files. The movelist page in the game (Ctrl+5 / Ctrl+M in training) shows your edited frame data. Automatically restores PLXX_DAT.BIN and the movelist page when the game closes.",
    "measure_movelist": "Measure this character's moves in the game (mvc2dc.exe, started minimized without taking focus), merge the results into tools/movelist_measured/char_XX.txt, regenerate its movelist page and copy it to ports/build-dist/movelists/. It takes minutes and runs in the background. The measurement uses the installed PLXX_DAT.BIN, so Save first.",
    "update_ml_on_save": "After Save, measure this character and update its movelist page (same as the Measure & Update Movelist button). It takes minutes, so it is off by default. Skipped while src/ edits are not yet rebuilt into the EXE.",

    # Viewer & Hitbox editor
    "zoom": "Canvas zoom multiplier (1x..8x).",
    "aspect_43": "Scale vertically by MvC2's native 4:3 arcade pixel aspect ratio (DOT_Y_SCALE / DOT_X_SCALE).",
    "face_right": "Mirror sprite and boxes to face right (Player 1 side).",
    "traj": "Show predicted launch/knockback velocity vector and parabolic trajectory arc.",
    "ai_range": "Show AI range detection boxes (range_box / range_box2) if defined on the current Hit Data.",
    "clone_shared": "When ON, editing a FrameBox or HitBox that is shared by multiple animations automatically clones it first so other moves are not accidentally modified.",
    "hb_slot": "Which box of this frame's FrameBox row (include/pl_data.h FRAME_BOX) you are viewing and editing: atck_box (red) and atck_box2 (orange/purple) are attack boxes, body_box0..3 (blue) are the hurtboxes, catch_box (green) is what a throw grabs, push_box (yellow) keeps the two characters apart.\nRead by: src/hit.c:hit_ck_work (atck_box, atck_box2), hit_box_ck_all (body_box0..3), catch_ck (catch_box, catch_box2); src/pl_sub.c:pl_push (the push box).",
    "hb_throw_prox": "atck_box2 is a signed 16-bit field. With bit 0x8000 set it is negative: hit_ck_work only tests atck_box2 > 0 for a hitbox, so it never hurts anyone, and pl_catch_ck / pl_catch_ck2 read it instead as the throw's reach (no &= 0x1fff) against the target's catch_box. It is drawn purple and dashed here and is not counted as an active frame in the timing.\nRead by: src/hit.c:hit_ck_work, pl_catch_ck, pl_catch_ck2, push_ck.",
    "timeline": "Animation timeline, one cell per frame, width = duration. Red = active attack hitbox, green = ATE recovery, orange = NG, dark red = ATK flag only. Cyan top bar = this frame has no hurtbox (invulnerable; same test as the movelist Invuln:). Yellow diamond = projectile/effect spawns here (type & 0x80). Purple bottom bar = atck_box2 throw/proximity box (0x8000, not a hitbox). Click to jump to a frame.",
    "hb_id": "Which row of the character's HIT_BOX table (data/hit_XX.c) the selected slot of this frame's FrameBox points to. 0 means no box in that slot. The push box slot works on the global push box rows 252..255 instead.\nRead by: src/hit.c:hit_box_ck and box_ck index the work's hit_box_tbl with it.",
    "hb_throw": "Bit 0x8000 of atck_box2: makes the box a throw's reach (a negative number) instead of a second attack hitbox. hit_ck_work only hits with atck_box2 > 0; pl_catch_ck and pl_catch_ck2 use a negative atck_box2 (box number in the low 13 bits) to find the opponent's catch_box.\nRead by: src/hit.c:hit_ck_work, pl_catch_ck, pl_catch_ck2.",
    "hb_body3": "The two bits 0x6000 of body_box3 pick a type 4..7: the hit box number the defender reports (dm_w->hit_box_no = ((body_box3 & 0x6000) >> 13) | 4) when this box is the one hit. The box number itself is the low 13 bits (BOX_MASK). Boxes 0..2 report types 1..3. What the type changes is up to the code that reads hit_box_no.\nRead by: src/hit.c:hit_set (the type is built there).",
    "hb_lift_on": "Bit 0x8000 of catch_box2 makes the word a lift, not a box: its low byte is the lift. While the character is turned, the game takes the first frame of the held animation it is in (group 16), reads that frame's FrameBox row and sets rot_ofs_y = -lift / 2. Without bit 0x8000 a non-zero catch_box2 is a second catch box, which this form leaves as it is unless Turned lift is ticked.",
    "hb_lift": "Bit 0x8000 of catch_box2 makes the word a lift, not a box: its low byte is the lift. While the character is turned, the game takes the first frame of the held animation it is in (group 16), reads that frame's FrameBox row and sets rot_ofs_y = -lift / 2. Without bit 0x8000 a non-zero catch_box2 is a second catch box, which this form leaves as it is unless Turned lift is ticked.",
    "hb_x": "Where the box's centre is, in dots, from the fighter's position. The game multiplies it by the fighter's scale and 1.6667, flips its sign when the fighter is turned (disp_dir) and adds the fighter's pos.x, so the number is relative to the facing side.\nRead by: src/hit.c:hit_box_ck, box_ck; include/pl_data.h HIT_BOX.x.",
    "hb_w": "Half the box's width, in dots. Two boxes overlap when the sum of their half widths (each times scale.x * 1.6667) is greater than the distance between their centres; a defender box of half width 0 never gets hit.\nRead by: src/hit.c:hit_box_ck; include/pl_data.h HIT_BOX.w.",
    "hb_y": "Where the box's centre is, in dots, from the fighter's position. The game computes the centre as pos.y - y * scale.y * 2.142857 (the sign is flipped before adding), so a larger Y puts the box lower in pos.y terms.\nRead by: src/hit.c:hit_box_ck, box_ck; include/pl_data.h HIT_BOX.y.",
    "hb_h": "Half the box's height, in dots, scaled by scale.y * 2.142857. The same overlap test as Half-W on the vertical axis; a defender box of half height 0 never gets hit.\nRead by: src/hit.c:hit_box_ck; include/pl_data.h HIT_BOX.h.",
    "hb_push": "Which of the four global push boxes to view and edit: 252 stand, 253 crouch, 254 air, 255 down (PUSH_BOX = 252 plus the character's pl_stance). They are the body's box that keeps two characters apart.\nRead by: src/pl_sub.c:pl_push (hit_box_tbl + pl_stance + PUSH_BOX); src/sprite.c:hit_box_disp.",

    # Frame editor
    "fr_ctr": "Duration of this animation frame in game frames (60 per second). The engine loads it into cg_ctr (a signed byte) and counts it down once per tick; when it reaches 0 the next frame is loaded. A frame stored as 0 is skipped (the loader keeps reading until it finds a non-zero one). 255 is stored as -1 and simply counts up to 0, 255 ticks later.\nRead by: src/pl_char.c:pl_char_move / pl_char_set.",
    "fr_spr": "The sprite drawn on this frame: its number in the character's sprite list (SPR_NO_MASK = low 15 bits). -1 draws nothing.\nRead by: include/pl_data.h CHAR_DATA.spr_no, copied to the work's spr_no by pl_char_set / pl_char_move (src/pl_char.c).",
    "fr_box": "This frame's entry in the character's FRAME_BOX table (data/frame_box_XX.c): the attack, body and catch boxes active on it. Several frames and moves can share one entry.\nRead by: src/pl_char.c:pl_char_move sets pl_w->frame_box = frame_box_tbl[frame_box_no]; the hit and body checks in src/hit.c read it.",
    "fr_atk": "ATK (0x80, CG_ATCK_ON): the frames of the attack where its boxes are out. The attack bits (ATK 0x80, ATE 0x40, NG 0x20) together are cg_atck_flag & CG_ATCK_ALL: while any is set the player is 'in an attack', and commands marked COM_ATCK_NG are refused (src/pl_com.c:1242). The jump cancel and the hyper cancel on hit only work while the phase is exactly ATK (src/pl_com.c:405, 1350).\nRead by: src/pl_com.c (command checks), src/pl_act.c:242, src/pl_dmg.c:515,523.",
    "fr_ate": "ATE (0x40): the frames after the last ATK frame that still count as part of the attack (recovery). Any attack bit makes commands marked COM_ATCK_NG refuse (src/pl_com.c:1242), and the jump and hyper cancels that need exactly ATK (src/pl_com.c:405, 1350) fail on ATE frames. The editor's timeline shows it green and counts it as recovery.\nRead by: cg_atck_flag & CG_ATCK_ALL, include/pl_work.h; src/pl_com.c.",
    "fr_ng": "CG_ATCK_NG (0x20): on this frame there is no chain, special cancel or hyper cancel; the special and hyper command checks return 0 while it is set, unless a custom cancel rule for the move allows it (src/pl_com.c:1278, 1342; src/pl_act.c:177).\nRead by: src/pl_com.c, src/pl_act.c; include/pl_work.h CG_ATCK_NG.",
    "fr_flag1": "A number the animation hands to the character's move code (cg_flag1, 'set by the animation'). Most characters' routines read it and reset it to 0: for multi-hit moves it is the next hit's HIT_DATA number (atck_no = cg_flag1, e.g. Ryu's Shinkuu Tatsumaki, src/s_pl00.c:shinkuu_tatsu_hit); for Sentinel, Abyss and heavy-armor forms a non-zero flag1 makes the screen shake (src/pl_sub.c:814). The shared engine gives it no other meaning.\nRead by: the character files src/s_plXX.c and effect files (67 files reference cg_flag1).",
    "fr_se": "The sound this frame asks for when it starts: 1..63 is a voice line, 0x80 and up a sound effect (se - 0x80 must be at most 80). 0 is none.\nRead by: src/pl_char.c:pl_char_move / pl_char_set call cg_se_req (src/sound.c:cg_se_req).",
    "fr_zoom": "Index of a SPR_PRM record (data/char_XX.c, SPR_PRM in include/char_tbl.h) that rescales and moves the sprite: width and height in thousandths (zm_x, zm_y), an added angle, the point it turns about (ofs_x, ofs_y) and a flip. 0 uses none.\nRead by: src/disp.c (the w->cg_zoom blocks near lines 512 and 555).",
    "fr_prio": "cg_prio: a signed byte added to the fighter's draw priority on every frame, prio = depth + cg_prio - pl_no + team_no * 5 - prio_ofs. The field shows it signed; the data files write it as a byte, so -128 is 0x80, the commonest value.",
    "fr_shadow": "cg_shadow: 0xFF draws no shadow. Otherwise the low 5 bits pick the sideways offset in the character's row of shadow_ofs_tbl, and the top 3 bits pick the size pair in shadow_size_tbl.",
    "fr_prm": "A signed byte beside the type code that character code reads as a number (a speed, an attack number, a voice); 0 is none. A negative value (0x80 set) is a frame jump code: when the frame ends, pl_frame_jump steps the animation back or forward (bit 0x40 clear: back by the low 4 bits minus 1 frames; set: forward by (prm & 0x3f) * 4 bytes).\nRead by: src/pl_sub.c:pl_frame_jump (jump code) and the character files src/s_plXX.c (81 files reference cg_prm).",
    "fr_type": "A signed byte the frame passes to the program (cg_type). The shared engine only tests whether the low 4 bits are non-zero in a few places (src/pl_main.c:531,751, src/pl_act.c:295) and treats cg_type != 0 as a pause for walking heavy characters (src/pl_sub.c:819); every other meaning is character-specific (src/s_plXX.c, src/plsXX_YY.c). Bit 0x80 is the projectile or effect spawn marker the editor uses (spawn 0x80 box).\nRead by: src/pl_main.c:act_jump and act_sjump (low 4 bits), src/pl_act.c:pl_air_jump_ck, src/pl_sub.c:pl_walk_spd_set, and each character's src/s_plXX.c / src/plsXX_YY.c (cg_type).",
    "fr_spawn": "Bit 0x80 of the type byte: cg_type is a signed byte, so the bit makes it negative. What it does is each move's own code: Ryu's moves test cg_type (nonzero) to start the next hit or spawn the fireball and clear it (docs/HOW_THE_GAME_WORKS.md, the fireball), Tatsumaki counts a spin on cg_type < 0 (src/s_pl00.c:tatsu_spin). The editor marks the frame because frame_data.py treats the first such frame as the projectile's spawn tick.\nRead by: src/s_pl00.c (per move), src/pls1c_00.c, src/pls1e_04.c, src/pls35_02.c (cg_type < 0).",
    "fr_flag1_jump": "Selects the Hit Data entry this frame's flag1 names. The engine copies flag1 into cg_flag1 when the frame starts, and the character's code decides what it means; most do atck_no = cg_flag1 for a later hit of a multi-hit move, a few add a base. Enabled when flag1 is non-zero and that Hit Data entry exists; only the Hit Data panel changes, the current state stays.\nRead by: include/pl_work.h cg_flag1 ('set by the animation'); the code of each character in src/s_plXX.c.",
    "fr_flag2": "A second code for the character's effects (cg_flag2). The shared engine never reads it; the effect and shot files that do pick a sub-type from it: src/pls15_02.c, src/pls1f_02.c (which hit kind), src/shl04_02.c, src/shl09_04.c.\nRead by: src/pls15_02.c, src/pls1f_02.c, src/shl04_02.c, src/shl09_04.c only.",
    "fr_rival": "Two bytes in one value (cg_rival). The low byte is the grip: which CATCH_POS record of the thrower holds the victim (catch_pos_tbl[victim type][low byte], src/pl_dm.c). The high byte is a code for the character's effects (for example src/pls00_00.c, src/pls03_02.c).\nRead by: src/pl_dm.c (low byte), src/pls00_00.c, src/pls00_01.c, src/pls03_02.c (high byte).",

    # Hit Data properties
    "hd_comment": "A name or note for this HIT_DATA entry. It is saved as a comment in hit_dtXX.c and is only for you.\nRead by: nothing in the game; the editor writes it to data/hit_dtXX.c.",
    "hd_damage": "Raw damage dealt on a clean hit (before combo scaling and guts/defense). Score points = damage / 5.",
    "hd_special": "A_SPECIAL (0x10): marks move as a Special Move (grants chip damage on block and special meter scaling).",
    "hd_hyper": "A_HYPER (0x20): marks move as a Hyper Combo (uses hyper chip/scaling rules, breaks super armor).",
    "hd_cls40": "Attack class bit 0x40: used for command grabs / throws (grants 8 meter on hit).",
    "hd_cls80": "Attack class bit 0x80: enables chip damage even without A_SPECIAL/A_HYPER.",
    "hd_no_chip": "NO_CHIP (0x02): guarded hits deal 0 chip damage.",
    "hd_no_scale": "NO_SCALE (0x08): damage is not reduced by combo hit-count scaling.",
    "hd_no_combo": "NO_COMBO (0x10): hit does not increment the combo counter.",
    "hd_no_ko": "NO_KO (0x20): hit cannot KO the opponent (leaves at least 1 HP).",
    "hd_shc": "Base Hyper Combo gauge gained by the attacker on hit (144 = 1 full bar).",
    "hd_shc_nogauge": "Bit 0x40 on shc: attacker gains 0 meter on hit.",
    "whiff_normal": "Global normal-move whiff meter table (atck_gauge_tbl in src/pl_act.c) for Light, Medium, Heavy, and Extra normals.",
    "whiff_sp": "Meter added when starting this special move (pl_gauge_add call in src/s_plXX.c).",
    "hd_guard": "How the opponent must block this attack: Mid (stand or crouch), Overhead (must stand-block), Low (must crouch-block), or Unblockable.",
    "hd_strength": "Hit strength level (Light/Medium/Heavy): sets default blockstun (11F/14F/18F), hitstop, and pushback tier. "
    "Level 0x40 (Hulk's and Chun-Li's heavy punches, some hypers) uses the fourth pushback row, back_step_3, with Heavy's 18F blockstun, but the light hit and guard animations and the small hit mark, because those test for 0x20 and 0x30 only.",
    "hd_k_low": "K_LOW (0x80): forces standing opponents into the lower-body hitstun animation.",
    "hd_k_back_max": "K_BACK_MAX (0x08): uses maximum block pushback regardless of strength level.",
    "hd_element": "Elemental hit effect (Normal, Fire burn, Ice freeze, Electric shock, Dark, etc.).",
    "hd_hit_stop": "Freeze frames (hitstop) applied to both attacker and defender on hit/block.",
    "hd_guard_time": "Custom blockstun duration in frames. 0 = use default for Strength (11F Light, 14F Medium, 18F Heavy).",
    "hd_sandbag": "Frames before an airborne hit victim is allowed to air-tech (recover).",
    "hd_sleep": "Extra frames the victim stays lying down on the ground after knockdown.",
    "hd_catch_ng": "Frames of throw invulnerability granted to the victim after being hit.",
    "hd_piyo": "Dizzy / stun gauge damage dealt to the victim.",
    "hd_hit_cnt": "Number of combo hits this attack counts for (0 = counts as 1 hit).",
    "hd_jug": "How much this attack adds to the target's armour hit count (armor_cnt). When armor_cnt reaches the target's armor_max the armour breaks and the hit goes through; below it the hit is absorbed.\nRead by: src/pl_dmg.c:armor_ck (armor_cnt += hd->jug); include/pl_data.h HIT_DATA.jug.",
    "hd_abyss_jug": "What this attack adds to the armour count of Abyss instead of Armor Damage. 0 means use Armor Damage.\nRead by: src/pl_dmg.c:abyss_damage (no = abyss_jug ? abyss_jug : jug); include/pl_data.h HIT_DATA.abyss_jug.",
    "hd_kd_preset": "Fills Reaction Type and the knockdown flags (Launcher, Aerial Finisher, Camera Follow, Fixed Angle ...) with a common combination, for the Apply Preset button. It is only a shortcut: the row stores the resulting fields, not the preset. See Reaction Type and each flag for what the game reads.",
    "hd_dm_no": "Reaction handler (dm_no 0..21) determining hitstun, air launch, soft knockdown, hard knockdown, sweep, snapback, etc.",
    "hd_black_combo": "BLACK_COMBO (0x40): launcher flash; allows attacker to super-jump cancel on hit.",
    "hd_aerial_fin": "AERIAL_FINISH (0x80): air combo finisher camera/knockback behavior.",
    "hd_fly_screen": "FLY_SCREEN (0x20): victim flies off-screen and camera follows.",
    "hd_no_vec": "NO_VEC (0x40): uses fixed knockback speed instead of the Vector angle.",
    "hd_no_zu": "NO_ZU (0x80): disables corner pushback on the attacker when hitting near the wall.",
    "hd_no_weight": "NO_WEIGHT (0x04): ignores defender character weight when calculating launch/knockback.",
    "hd_power": "Knockback speed magnitude index (0..15, looked up in DM_POW_TBL / BACK_SPD_TBL).",
    "hd_vector": "Launch angle in 32 steps (0..31) when NO_VEC is unchecked.",
    "hd_bounce_prop": "Custom UMvSC2 ground/wall bounce rule in src/pl_bounce.c for this move.",
    "hd_bounce_air": "If checked, the bounce only triggers if the victim was airborne when hit.",
    "hd_bounce_nofly": "If checked, suppresses FLY_SCREEN camera behavior during the bounce.",
    "hd_bounce_height": "Rebound vertical velocity in DOT_Y units (0 = default: 8.0 ground, 5.5/7.5 wall).",
    "cancel_jump": "Grant Jump Cancel on hit (Super Jump on ground, Air Jump in air if character has one). Stored in src/pl_com.c cancel_rules[].",
    "cancel_special": "Grant Special Cancel (ignores CG_ATCK_NG on normals, and allows cancelling this special into another special on hit). Stored in src/pl_com.c cancel_rules[].",
    "cancel_hyper": "Grant Hyper Cancel (ignores CG_ATCK_NG and cancel_timer restrictions on hit/block). Stored in src/pl_com.c cancel_rules[].",
    "hd_mark": "Visual hit spark graphic ID (0=Small, 1=Medium, 2=Heavy, 4/5=Slash, 128/255=None).",
    "hd_se": "Hit sound effect ID (played via hit_se_tbl).",
    "hd_score": "Not read by the game: include/pl_data.h HIT_DATA.score ('its score, SC100 to SC300; not read: the points come from damage'). Meaning not found in the source beyond that comment; no routine in src/ reads it.",
    "hd_range": "Legacy attack reach byte (not read by engine).",
    "hd_cpu_ans": "AI response index when the CPU is hit/blocked by this attack.",
    "hd_rbox1": "Primary HIT_BOX index used by the CPU AI to measure this attack's reach (0 = none).",
    "hd_rbox2": "Secondary HIT_BOX index used by the CPU AI to measure this attack's reach (0 = none).",
    "hd_unk13": "Legacy CPS2 special/hyper hit flag (0 or 1). Checked by an empty branch in dm_data_set() (src/pl_dmg.c); has no effect at runtime.",
    "hd_unk15": "Unread legacy Hyper Combo / signature-grab ID (1..55 in data tables; never read by the engine).",
    "hd_unk1a0": "Unused 4-byte alignment padding byte 0 (0 on all clean rows; never read by the engine).",
    "hd_unk1a1": "Unused 4-byte alignment padding byte 1 (0 on all clean rows; never read by the engine).",
    "assist_panel": "Assists and timers of this character, read from src/s_plXX.c, src/chrdef.c and src/sel_light.c. Changes are staged like every other edit: Save backs the files up and writes them, then rebuild the EXE. Undo and Redo cover them.",
    "ml_table": "Every row of this character's movelist page. Click a row to select that move in the Move workspace. Double-click a Name, Properties, Measure input or Setup cell (or press Enter on the row; Enter edits the cell last clicked) to edit it in place: Enter or leaving the cell applies, Esc cancels, Tab applies and moves to the next cell. A cell the kind of move has no place for does not open. The edit is an undo step and Save writes it to the override file. [C] is the computed start-up / active / recovery, [M] the measurement's status.",
    "override_panel": "The hand-written part of this character's movelist page, stored in tools/move_editor/move_overrides/char_XX.json. A field left empty falls back to the automatic value. The Move list shows edits at once; Save writes the file (after a backup) and the next Measure & Update Movelist or Test in Game uses it. A kind of move that has no place for a field greys it out.",
    "ov_traits": "Character traits shown at the top of the movelist page, one per line. Empty removes them.",
    "ov_name": "Display name of the move. A special or hyper keeps one name for all its strengths (the (LP)/(HP) suffix is added by the page); a target combo's name is shared by every combo row. Empty goes back to the automatic name.",
    "ov_properties": "Extra combat properties of the move, comma separated (Overhead, Throw, Armor...). They are added to the ones the page detects.",
    "ov_input": "The input the measurement harness performs for this move (numpad notation with +, e.g. 236+LP). Empty uses the move's own command.",
    "ov_distance": "Where the harness puts the dummy: close, or mid (centre of the screen). Empty keeps the automatic choice.",
    "ov_setup": "Measure setup tokens, comma separated: close, mid, left, air:N, gauge:N, charge_back:N, pre:<input>|<frames or wait_act>, form:<id> (the character first changes to that form, for example form:dark), non_attack, skip. Empty uses the automatic recipe.",
    "ov_non_attack": "The move has no hitbox (a warp, a buff): the page measures the time until P1 can act again instead of startup and active frames.",
    "ov_attack": "Force the move to be measured as an attack although the data shows no hitbox (cancels an automatic non-attack).",
    "ov_skip": "The game never starts this move: the page lists it as unused and does not measure it.",
    "assist_offset":"Entry offset: dots (signed) added to the assist's x position when it is called in, before it slides in from 640 dots away over 21 frames. The sign is mirrored when it faces the other way, and the offset is skipped when it is against the wall on that side. One value per character and pl_personal (3 per character).\nRead by: src/pl_act.c:pl_assist_in_set (change_in_ofs_tbl in src/chrdef.c).",
    "timer_frames": "Length in frames of the timer or install this move sets with Timer_Gauge_Set (the number in the source).\nRead by: src/gauge.c:Timer_Gauge_Set shows the timer as a gauge (it keeps the pointer); the move's own code in src/s_plXX.c sets and counts it.",
}


# --- Editor controls: what each button / readout does. These are not game fields, so there is no "Read by". ---
FIELD_TOOLTIPS.update({
    "btn_new_attack": "Adds a new HIT_DATA row (damage 10, hitstop 10, hit spark 1, hit sound 6) in the first empty row from 0x12 up, or appends one, and selects it. A row only matters once a move uses it: a work's atck_no picks the row (docs/HOW_THE_GAME_WORKS.md), set by the character's code or by a frame's flag1.",
    "btn_save": "Writes this character's data/char_XX.c, frame_boxXX.c, hit_XX.c and hit_dtXX.c, the src/ files with staged edits (cancel rules, bounce rules, whiff meter, assists, timers), the movelist page edits, and patches ports/build-dist/disc/PLXX_DAT.BIN, after a pre-save backup. Edits to src/ only reach the game after Rebuild EXE.",
    "btn_reload": "Loads this character again from the files on disk. Unsaved edits are lost (it asks first when there are some).",
    "btn_rebuild": "Runs the PC port build (cmake --build ports/build, then cmake --install into ports/build-dist), so edits to src/*.c reach mvc2dc.exe. Data edits already reach it through PLXX_DAT.BIN.",
    "btn_git": "Opens a dialog that groups the changed files into commits, shows the diff and commits the files you tick with your message.",
    "btn_backups": "Opens the list of backups the editor made before each Save, with a button to make one by hand and to restore the original or a snapshot.",
    "btn_center": "Puts the character's origin back at the usual place in the canvas (45% across, 78% down). The right or middle mouse button drags the view.",
    "canvas": "The frame as the game draws it, with its boxes over it. Left button: click a box to select its slot, drag its edges or corners to resize or move it (a shared FrameBox is cloned first when 'Clone shared' is on). Right or middle button: pan the view.",
    "layer_atk": "Show or hide the frame's attack box (atck_box, the first attack hitbox of its FrameBox row).",
    "layer_atk2": "Show or hide atck_box2, the FrameBox row's second attack box. With bit 0x8000 set it is a throw range or proximity box, not a hitbox.",
    "layer_body0": "Show or hide body_box0, the first of the four body (hurt) boxes of the FrameBox row.",
    "layer_body1": "Show or hide body_box1, the second of the four body (hurt) boxes of the FrameBox row.",
    "layer_body2": "Show or hide body_box2, the third of the four body (hurt) boxes of the FrameBox row.",
    "layer_body3": "Show or hide body_box3, the fourth body (hurt) box. Its bits 0x6000 hold a type (see Body3 Type).",
    "layer_catch_box": "Show or hide catch_box, the FrameBox row's box for being thrown.",
    "layer_push_box": "Show or hide the push box, the body's box from the global push box rows 252..255 (stand, crouch, air, down).",
    "hb_add": "Gives the selected slot a new box row in the HIT_BOX table (an attack box x -40, half-w 28, y -55, half-h 22; any other slot 0, 26, -50, 30). A shared FrameBox is cloned first when 'Clone shared' is on. Not for the push box.",
    "hb_remove": "Empties the selected slot of this frame's FrameBox (the slot becomes 0). The box row itself stays in the table. Not for the push box.",
    "hb_clone": "Copies this frame's FrameBox row into a new row and points the frame at the copy, so the boxes of other frames that share the row are not touched.",
    "hb_share_info": "How many animations use this frame's FrameBox row, and how many FrameBox rows use the selected HitBox row (counted from the character's data). A higher count means an edit reaches more frames.",
    "hb_slot_note": "A note on the selected slot: what it is for and, for a throw box, why it is not counted as an attack.",
    "hb_lift_note": "Appears when the game would not read the lift from this frame: it reads it only from the first frame of a held animation (group 16), and through the low 8 bits of that frame's FrameBox row number.",
    "btn_first": "Jump to the first animation frame of the state.",
    "btn_prev_frame": "Go back one animation frame (one CG_FRAME row).",
    "btn_prev_tick": "Go back one tick (one game frame, 1/60 s) inside the animation.",
    "btn_play": "Plays or pauses the animation at the chosen speed.",
    "btn_next_tick": "Go forward one tick (one game frame, 1/60 s).",
    "btn_next_frame": "Go forward one animation frame (one CG_FRAME row).",
    "btn_last": "Jump to the last animation frame of the state.",
    "loop": "When on, Play starts again from the first frame after the last one.",
    "speed": "Playback speed multiplier (1.0 = 60 ticks per second). The buttons, the number and the slider all set it.",
    "frame_status": "Step n/N: the animation frame shown and how many frames the state has. Step tick a/b: the tick inside that frame and its duration (cg_ctr; HOLD marks a frame stored as 255, which counts to 0 and so lasts 255 ticks). Total t/T F: the tick since the state began and the state's length in ticks.",
    "timing_summary": "Startup, active, recovery and total frames of this state, computed from the frames' boxes and ATK/ATE flags (the same rules as the movelist), plus invulnerability when the state has frames without a body box.",
    "fr_flag1_label": "flag1 as an attack number: the same value read as an atck_no (see the flag1 field).",
    "btn_dup_frame": "Inserts a copy of the selected frame right after it, in this state's animation.",
    "btn_del_frame": "Removes the selected frame from the state's animation. The last remaining frame cannot be deleted.",
    "move_timing": "The selected Move's states in order with their summed frame counts (effect states are not counted), and timers started by its code.",
    "move_notes": "Notes the editor found on the selected Move, such as what it is shared with.",
    "state_speed": "Scales the durations (cg_ctr) of the frames of the selected state: -25%, -1F, +1F, +25%. Hold frames (255) are left alone.",
    "live_st": "Startup: ticks before the first active frame, [C] from the data, [M] as measured.",
    "live_act": "Active: how many ticks the attack hits, [C] from the data, [M] as measured.",
    "live_rec": "Recovery: ticks after the last active frame until the character can act, [C] from the data, [M] as measured.",
    "live_hit": "Advantage on hit, in frames (+ means the attacker acts first).",
    "live_blk": "Advantage on block, in frames (+ means the attacker acts first).",
    "live_row_c": "[C]: the move's frame data computed by the editor from the data in memory (your edits included).",
    "live_row_m": "[M]: the frame data the headless harness measured in the game (tools/movelist_measured/char_XX.txt). A column that differs from [C] is highlighted.",
    "live_props": "Properties of the move computed from its data (guard height, launch, projectile, invulnerability ...).",
    "live_measured": "Status of the measured row: OK, not measured, or why it failed; which columns differ from [C].",
    "live_recipe": "The recipe the harness used to measure the move: setup, input and guard.",
    "hd_summary": "A summary of the selected HIT_DATA row as the editor computes it from the row: damage and chip, guard height, the reaction on hit, bounce, blockstun and pushback on block, and the meter on hit and whiff.",
    "hd_chip_info": "Whether and why the attack does chip damage, computed from the row's flags (A_SPECIAL, A_HYPER, class bits, NO_CHIP).",
    "hd_meter_info": "The hyper combo gauge this row gives the attacker and defender on hit, computed from shc, the attack class and the damage.",
    "hd_guard_time_eff": "The blockstun the game will use: the Blockstun number when it is not 0, else the default for the strength (18, 14 or 11 frames).",
    "hd_dm_desc": "What the selected reaction (dm_no) does, as described in the editor's table.",
    "hd_physics_detail": "The launch angle and speed, peak height, hang time and distance of the knock-back, the ground slide and block pushback, all computed by the editor from vector, power and the reaction. They are an estimate of the game's physics, not a reading of the game.",
    "hd_block_gain": "Meter on block: the editor's note about what a blocked hit gives. The row itself only holds the hit gauge (Hyper Gauge field).",
    "whiff_sp_label": "Which pl_gauge_add call the editor matched to this animation, and what its current amount is.",
    "cancel_status": "Which cancels the move's rule in cancel_rules[] (src/pl_com.c) grants: jump, special, hyper.",
    "btn_apply_normals": "Stores the four numbers as atck_gauge_tbl in src/pl_act.c (written on Save, in the game after Rebuild EXE).",
    "btn_apply_whiff": "Stages the number as the pl_gauge_add amount of this move's call in src/s_plXX.c (written on Save, in the game after Rebuild EXE).",
    "btn_apply_preset": "Sets Reaction Type and the knockdown flags (BLACK_COMBO, AERIAL_FINISH, ...) of the chosen preset on this row.",
    "ov_title": "Which move of the movelist page the override fields below belong to.",
    "ov_note": "A note on the selected move's override: what the automatic value would be, or why a field is disabled.",
    "status": "The editor's last message: what was loaded, staged or saved.",
    "sb_char": "The character that is loaded (its ID and name).",
    "sb_dirty": "How many kinds of edit are waiting for Save: animation and hit data, source edits (assists, timers), bounce rules, cancel rules, whiff meter, movelist page. 'No unsaved changes' when none is.",
    "sb_version": "The mod's version (the VERSION file at the root of the repository).",
    "tree_search": "Narrows the move tree. It matches names, inputs (236P), raw names, group and animation numbers (grp04, 4:12) and hit row numbers (12 or 0x0c). Esc clears it.",
    "move_tree": "Every move and animation of this character, grouped in folders. A move lists the animations it plays and the hit rows it uses; click one to show it in the viewer. An item marked with a double arrow is listed by another entry too (a shared animation or hit row). The raw column is the name in the source.",
    "tree_status": "How many tree entries and items match the search.",
    "char_hint": "The Character workspace edits the per-character rows of the shared tables in src/ (chrmove.c, chrdef.c) and the plain numbers in the character's own dash and flight code. Edits are staged like the timers: the unsaved count includes them, Undo / Redo cover them, Save writes src/ after a backup, and Rebuild EXE makes the port use them.",
    "char_jump_summary": "Peak height (game units, and in dots) and frames in the air, worked out from the rise speed and gravity in this row the way the game steps a jump: every frame position += speed, then speed += gravity (a super jump switches to its own gravity once the rise is spent). It follows the fields as you type, before Enter. An air jump is measured from the height it starts at.\nRead by: src/pl_sub.c:pl_jump_move (the stepping), src/pl_sub.c:jump_spd_from (the first speeds).",
    "char_family": "Which take-off code reads this character's air dash row: most characters share the default hop back, and Rogue, Doom, War Machine, Iron Man, Storm, Magneto, Dhalsim and Blackheart read the columns in their own way. Seven characters run a routine of their own.\nRead by: src/pl_fly.c:pl_fly_start.",
    "char_shared_note": "Numbers every character shares: a sped-up character's jump and walk are multiplied by fixed numbers in the code. Changing them would change every character, so they are not offered here.\nRead by: src/pl_sub.c:jump_spd_from (lines 787-790), src/pl_sub.c:pl_walk_spd_set (line 825).",
    "gauge_note": "The whiff meter of normals (atck_gauge_tbl in src/pl_act.c) is one table shared by every character: the same four numbers for all of them.",
    "whiff_L": "Meter the whiff of a Light normal gives: atck_gauge_tbl[0].\nRead by: src/pl_act.c:pl_atck_gauge_add (atck_gauge_tbl[nml_level]).",
    "whiff_M": "Meter the whiff of a Medium normal gives: atck_gauge_tbl[1].\nRead by: src/pl_act.c:pl_atck_gauge_add (atck_gauge_tbl[nml_level]).",
    "whiff_H": "Meter the whiff of a Heavy normal gives: atck_gauge_tbl[2].\nRead by: src/pl_act.c:pl_atck_gauge_add (atck_gauge_tbl[nml_level]).",
    "whiff_Ex": "Meter the whiff of the extra (fourth) normal gives: atck_gauge_tbl[3].\nRead by: src/pl_act.c:pl_atck_gauge_add (atck_gauge_tbl[nml_level]).",
    "assist_move": "The partner's move when this character is called as an assist in this slot (slot 18, pl_sp_assist; the slot is the assist type picked at the select screen), and its strength.\nRead by: src/s_plXX.c:plXX_sp_assist, run for slot 18 of pl_tbl (docs/HOW_THE_GAME_WORKS.md).",
    "assist_move_2": "atck_level of the assist's move: L is 0 and H is 1. Disabled when the source gives no level.\nRead by: src/s_plXX.c:plXX_sp_assist.",
    "assist_type": "The assist type label shown on the select screen (for example Anti-air, Projectile): sel_type_name picked by sel_glow_step_tbl for this character and slot. It is the select screen's label; the move the partner does is set by Assist move.\nRead by: src/sel_light.c (sel_glow_step_tbl), src/sel_label.c (sel_type_name).",
    "assist_offset_label": "Entry offset: dots (signed) added to the assist's x position when it is called in, before it slides in from 640 dots away over 21 frames. The sign is mirrored when it faces the other way, and the offset is skipped when it is against the wall on that side. One value per character and pl_personal (3 per character).\nRead by: src/pl_act.c:pl_assist_in_set (change_in_ofs_tbl in src/chrdef.c).",
    "assist_jump": "Selects the assist's move in the Action / State dropdown, so its frames, boxes and hit data show.",
    "thc_move": "The hyper this partner does in a team hyper combo (both assist buttons together, slot 17, pl_sp_unison), and its strength. Silver Samurai's third slot picks among several by element.\nRead by: src/s_plXX.c:plXX_sp_unison, called from src/pl_com.c:pl_v_combi_ck.",
    "thc_move_2": "atck_level of the team hyper combo move: L is 0 and H is 1. Disabled when the source gives no level.\nRead by: src/s_plXX.c:plXX_sp_unison.",
    "thc_jump": "Selects this team hyper combo move in the Action / State dropdown.",
    "counter_move": "The move this partner does as a variable counter (guard, then back, down-back, down and an assist button; slot 19, pl_sp_zero). Usually the assist's move; when it is not, it has its own fields.\nRead by: src/s_plXX.c:plXX_sp_zero, called through src/pl_com.c:pl_vcounter_ck.",
    "counter_move_2": "atck_level of the variable counter move: L is 0 and H is 1. Disabled when the source gives no level.\nRead by: src/s_plXX.c:plXX_sp_zero.",
    "counter_note": "This slot's variable counter does the assist's move, so editing Assist move changes it too.",
    "assist_props": "Properties of the assist's move as the editor computes them from its data: position, damage, guard height, launch, projectile, invulnerability. A note says when the saved source does not yet match your staged edit.",
    "timer_title": "Moves of this character that start a timed power-up or install with Timer_Gauge_Set (the gauge keeps a pointer to the timer). Each row shows the move, what the timer is, and the source file:line of the call.",
    "timer_row": "A move that starts a timer with Timer_Gauge_Set(pl_w, &timer, no) (include/effect.h): the move, the timer, and the source file:line of the call.",
    "timer_unit": "The timer counts in game frames (60 per second).",
    "timer_unpatchable": "The source does not hold a single number for this timer (it is computed or has several lengths), so the editor cannot change it.",
})

# What reads each Hit Data field. Appended to the field's tooltip as "Read by: ..." when its text has none yet.
READ_BY: Dict[str, str] = {
    "hd_damage": "src/pl_dmg.c:dm_data_set (damage, strong vibration above 13), guard_ef_set (chip); include/pl_data.h HIT_DATA.damage",
    "hd_special": "src/pl_dmg.c:dm_calc, dm_gauge_add, guard_ef_set (A_SPECIAL in atck_kind)",
    "hd_hyper": "src/pl_dmg.c:dm_calc (hyper damage table), dm_gauge_add, guard_ef_set, guard_tbl_get (A_HYPER in atck_kind)",
    "hd_cls40": "src/pl_dmg.c:dm_gauge_add (atck_kind & 0x40)",
    "hd_cls80": "src/pl_dmg.c:guard_ef_set (atck_kind & 0xb0)",
    "hb_lift_on": "src/pl_dm.c:pl_rot_ofs_set (-(Uint8)catch_box2 / 2 to rot_ofs_y); src/hit.c:catch_ck (catch_box2 > 0 is a second catch box)",
    "hb_lift": "src/pl_dm.c:pl_rot_ofs_set (-(Uint8)catch_box2 / 2 to rot_ofs_y); src/hit.c:catch_ck (catch_box2 > 0 is a second catch box)",
    "hd_no_chip": "src/pl_dmg.c:guard_ef_set (hit_flag & NO_CHIP)",
    "hd_no_scale": "src/pl_dmg.c:dm_calc (hit_flag & NO_SCALE)",
    "hd_no_combo": "src/combo.c:combo_hit2 (hit_flag & NO_COMBO)",
    "hd_no_ko": "src/pl_dmg.c:dm_data_set (hit_flag & NO_KO)",
    "hd_shc": "src/pl_dmg.c:dm_gauge_add (shc & 63, and 0x40)",
    "hd_shc_nogauge": "src/pl_dmg.c:dm_gauge_add (shc & 0x40)",
    "hd_guard": "src/pl_dmg.c:guard_ck (atck_kind & A_GUARD_MASK, A_GUARD_NG)",
    "hd_strength": "src/pl_dmg.c:guard_char_set, guard_back_set (damage_kind & K_LV_MASK); dm_data_set copies it to dm_kind",
    "hd_k_low": "src/pl_dmg.c:dm_char_set (dm_kind & K_LOW)",
    "hd_k_back_max": "src/pl_dmg.c:guard_back_set (damage_kind & K_BACK_MAX)",
    "hd_element": "src/pl_dmg.c:dm_elem_set (dm_kind & K_ELEM_MASK)",
    "hd_hit_stop": "src/hit.c:hit_data_set; src/pl_dmg.c:pl_damage",
    "hd_guard_time": "src/pl_dmg.c:guard_char_set (guard_time, else the default by damage_kind)",
    "hd_sandbag": "src/pl_dmg.c:dm_data_set (copied to dm_recover_time)",
    "hd_sleep": "src/pl_dmg.c:dm_data_set (copied to dm_down_time)",
    "hd_catch_ng": "src/pl_dmg.c:dm_data_set (catch_ng_time & CATCH_NG_MASK to catch_ng_timer)",
    "hd_piyo": "src/pl_dmg.c:dm_data_set (stun points less a random amount)",
    "hd_hit_cnt": "src/combo.c:combo_hit2 (hit_cnt, 1 when 0)",
    "hd_dm_no": "src/pl_dmg.c:dm_data_set (damage_type & DM_NO_MASK to dm_no)",
    "hd_black_combo": "src/pl_com.c:pl_sjump_set (the super jump after a launcher), src/pl_dmg.c:dm_hitmark_set (the flash)",
    "hd_aerial_fin": "src/pl_dmg.c:dm_air_combo_ck (hit_flag & AERIAL_FINISH)",
    "hd_fly_screen": "src/pl_dmg.c:dm_buttobi_ng; src/pl_main.c:caught_blow_init (damage_type & FLY_SCREEN)",
    "hd_no_vec": "src/pl_dmg.c:dm_back_set, dm_blow_spd_set (damage_type & NO_VEC)",
    "hd_no_zu": "src/pl_dmg.c:dm_back_move, back_move_wall, dm_blow_move (damage_type & NO_ZU)",
    "hd_no_weight": "src/pl_dmg.c:dm_back_no_get (hit_flag & NO_WEIGHT)",
    "hd_power": "src/pl_dmg.c:dm_data_set (copied to dm_lv), guard_back_set",
    "hd_vector": "src/pl_dmg.c:dm_data_set (copied to dm_dir), dm_hitmark_set (the hit mark's angle)",
    "hd_bounce_prop": "src/pl_bounce.c:bounce_rule_find, pl_bounce_on_damage_post (called from src/pl_dmg.c)",
    "hd_bounce_air": "src/pl_bounce.c:pl_bounce_on_damage_post",
    "hd_bounce_nofly": "src/pl_bounce.c:pl_bounce_on_damage_post (its no_fly_screen argument)",
    "hd_bounce_height": "src/pl_bounce.c:bounce_launch_set",
    "cancel_jump": "src/pl_com.c:pl_sjump_set (custom_jump = cancel_rule_flags & 0x01)",
    "cancel_special": "src/pl_com.c:sp_ok_common_ck (cancel_rule_flags & 0x02)",
    "cancel_hyper": "src/pl_com.c:sp_ok_hyper_ck (cancel_rule_flags & 0x04)",
    "hd_mark": "src/pl_dmg.c:dm_hitmark_set (negative = none, else hitmark_set)",
    "hd_se": "src/sound.c:dm_se_req (hit_se_tbl[hit_se])",
    "hd_cpu_ans": "src/em_cmd.c:em_answer_sel (a record of cpu_answer_adrs)",
    "hd_rbox1": "src/em_ck.c:em_atck_near, atck_dist_ck, em_atck_hit_ck (range_box)",
    "hd_rbox2": "src/em_ck.c:em_atck_near, atck_dist_ck, em_atck_hit_ck (range_box2)",
    "fr_prio": "src/pl_sub.c:pl_prio_set (prio = depth + cg_prio - pl_no + team_no * 5 - prio_ofs)",
    "fr_shadow": "src/shadow.c:shadow_main (0xff none; cg_shadow & 31 the offset in shadow_ofs_tbl, (cg_shadow >> 4) & 14 the size pair in shadow_size_tbl)",
    "whiff_normal": "src/pl_act.c:pl_atck_gauge_add (atck_gauge_tbl[nml_level])",
    "whiff_sp": "src/pl_dmg.c:pl_gauge_add, called from the move's code in src/s_plXX.c",
}

# Fields whose meaning is not in the source; their tooltip says so. The report lists them.
UNKNOWN_FIELDS = ("hd_unk13", "hd_unk15", "hd_unk1a0", "hd_unk1a1", "hd_range", "hd_score")
FIELD_TOOLTIPS["hd_unk13"] = "Meaning not found in the source (include/pl_data.h HIT_DATA.unk_13 has no comment); the only mention is an empty branch, if( hd->unk_13 ){ }, in src/pl_dmg.c:dm_data_set (line 407)."
FIELD_TOOLTIPS["hd_unk15"] = "Meaning not found in the source (include/pl_data.h HIT_DATA.unk_15 has no comment); no routine in src/ reads it."
FIELD_TOOLTIPS["hd_unk1a0"] = "Meaning not found in the source: the first of the padding bytes unk_1a[] at the end of HIT_DATA (include/pl_data.h); no routine in src/ reads it."
FIELD_TOOLTIPS["hd_unk1a1"] = "Meaning not found in the source: the second of the padding bytes unk_1a[] at the end of HIT_DATA (include/pl_data.h); no routine in src/ reads it."
FIELD_TOOLTIPS["hd_range"] = "atck_range: 'the attack's reach across, for the guard; not read' (include/pl_data.h HIT_DATA.atck_range). Meaning not found in the source beyond that comment; no routine in src/ reads it."
FIELD_TOOLTIPS["hd_score"] = "Not read by the game: include/pl_data.h HIT_DATA.score ('its score, SC100 to SC300; not read: the points come from damage'). Meaning not found in the source beyond that comment; no routine in src/ reads it."


def _with_read_by() -> None:
    for key, where in READ_BY.items():
        if not where or key not in FIELD_TOOLTIPS:
            continue
        text = FIELD_TOOLTIPS[key]
        if "Read by:" not in text:
            FIELD_TOOLTIPS[key] = text + "\nRead by: " + where


_with_read_by()

# Label / button text -> key. A tooltip is put on every label, button or checkbutton whose text is here, and on the
# input after a label (see apply_tooltips).
TEXT_TIPS: Dict[str, str] = {
    "Character:": "char", "Palette:": "palette", "Form:": "form", "Category:": "category",
    "Action / State:": "action", "Move:": "move", "Version:": "version", "Move Hit Data (atck_no):": "atck", "Hit row:": "atck", "Find:": "tree_search",
    "+ New Attack": "btn_new_attack", "Save (C + BIN + Backup)": "btn_save", "Save": "btn_save", "Reload": "btn_reload",
    "Rebuild EXE": "btn_rebuild", "Git Commit...": "btn_git", "Backups / Restore...": "btn_backups",
    "Zoom:": "zoom", "Center View": "btn_center",
    "Slot:": "hb_slot", "Add Box": "hb_add", "Remove Box": "hb_remove", "Clone FrameBox": "hb_clone",
    "HitBox ID:": "hb_id", "Throw Box (0x8000)": "hb_throw", "Body3 Type:": "hb_body3",
    "Turned lift": "hb_lift_on", "Lift:": "hb_lift",
    "X:": "hb_x", "Half-W:": "hb_w", "Y:": "hb_y", "Half-H:": "hb_h", "Push Stance:": "hb_push",
    "|<": "btn_first", "< Frame": "btn_prev_frame", "< Tick": "btn_prev_tick", "Play": "btn_play", "Pause": "btn_play",
    "Tick >": "btn_next_tick", "Frame >": "btn_next_frame", ">|": "btn_last", "Loop": "loop", "Speed:": "speed",
    "0.1x": "speed", "0.25x": "speed", "0.5x": "speed", "1.0x": "speed", "2.0x": "speed",
    "Duration (ctr):": "fr_ctr", "Sprite:": "fr_spr", "FrameBox:": "fr_box", "flag1:": "fr_flag1", "se:": "fr_se",
    "zoom:": "fr_zoom", "prio:": "fr_prio", "shadow:": "fr_shadow", "ATK": "fr_atk", "ATE": "fr_ate", "NG": "fr_ng",
    "prm:": "fr_prm", "type:": "fr_type",
    "flag2:": "fr_flag2", "rival:": "fr_rival", "Duplicate Frame": "btn_dup_frame", "Delete Frame": "btn_del_frame",
    "State Speed:": "state_speed",
    "st": "live_st", "act": "live_act", "rec": "live_rec", "hit": "live_hit", "blk": "live_blk",
    "[C]": "live_row_c", "[M]": "live_row_m",
    "Name / Note:": "hd_comment", "L:": "whiff_L", "M:": "whiff_M", "H:": "whiff_H", "Ex:": "whiff_Ex",
    "Apply Normals": "btn_apply_normals", "Update pl_gauge_add": "btn_apply_whiff", "Apply Preset": "btn_apply_preset",
    "Guard:": "hd_guard", "Strength:": "hd_strength", "Element:": "hd_element", "Knockdown Preset:": "hd_kd_preset",
    "Reaction Type:": "hd_dm_no", "Bounce Property:": "hd_bounce_prop", "Bounce Height:": "hd_bounce_height",
    "Assist move:": "assist_move", "Type:": "assist_type", "Entry offset:": "assist_offset_label",
    "THC hyper:": "thc_move", "Counter:": "counter_move", "Jump to Assist Move": "assist_jump",
    "Jump to THC Hyper": "thc_jump", "same move as the assist (changes with it)": "counter_note",
    "(not the assist's move: edited on its own)": "counter_note",
    "Timers & installs (Timer_Gauge_Set)": "timer_title", "frames": "timer_unit",
    "no single number to edit in the source": "timer_unpatchable",
    "Traits:": "ov_traits", "Name:": "ov_name", "Properties:": "ov_properties", "Measure input:": "ov_input",
    "Distance:": "ov_distance", "Setup:": "ov_setup",
}

# Text starting with one of these gets the key (labels whose text is built at run time).
PREFIX_TIPS = (
    ("THC hyper ", "thc_move"), ("Props:", "assist_props"), ("On Block Gain", "hd_block_gain"),
    ("Chip:", "hd_chip_info"), ("Effective:", "hd_guard_time_eff"), ("Normal uses ", "whiff_sp_label"),
)

# Variable attribute (without "var_") -> key, where the two differ. Every other var_X uses the key X.
VAR_ALIASES: Dict[str, str] = {
    "hb_slot_disp": "hb_slot", "show_traj": "traj", "show_range": "ai_range", "sync_action_hit": "sync_toggle",
    "update_ml": "update_ml_on_save", "flag1_text": "fr_flag1_jump", "bounce_prop": "hd_bounce_prop",
    "hd_sandbag_time": "hd_sandbag", "hd_sleep_time": "hd_sleep", "whiff_sp_amt": "whiff_sp",
}

_INPUT_CLASSES = ("TEntry", "TSpinbox", "TCombobox", "TCheckbutton", "TScale", "Entry", "Spinbox", "Checkbutton", "Scale")


def _text_of(w: tk.Widget) -> str:
    try:
        return str(w.cget("text"))
    except tk.TclError:
        return ""


def _var_of(w: tk.Widget) -> str:
    for opt in ("textvariable", "variable"):
        try:
            v = str(w.cget(opt))
        except tk.TclError:
            continue
        if v:
            return v
    return ""


def _tip_for_text(text: str) -> str:
    if text in TEXT_TIPS:
        return TEXT_TIPS[text]
    for prefix, key in PREFIX_TIPS:
        if text.startswith(prefix):
            return key
    return ""


def apply_tooltips(container: tk.Misc, variables: Optional[Dict[str, str]] = None) -> int:
    """Give every widget under `container` that has no tooltip one, by these rules (the first that applies):

    1. a widget bound to a variable named in `variables` (str(var) -> "var_x" attribute name) gets FIELD_TOOLTIPS[x]
       (or FIELD_TOOLTIPS[VAR_ALIASES[x]]);
    2. a label, button or checkbutton whose text is in TEXT_TIPS (or starts with a PREFIX_TIPS prefix) gets that key;
    3. an input (entry, spinbox, combobox, scale) with none of the above gets the tip of the nearest label before it
       in the same row; the second input of a row uses "<key>_2" when that key exists (the strength combobox after
       "Assist move:" is assist_move_2).

    Existing tooltips are never replaced. Returns how many tooltips were added."""
    added = 0
    variables = variables or {}

    def attach(w: tk.Widget, key: str) -> bool:
        text = FIELD_TOOLTIPS.get(key)
        if not text or has_tooltip(w):
            return False
        ToolTip(w, text)
        return True

    def walk(parent: tk.Misc) -> None:
        nonlocal added
        last_key, n_inputs = "", 0
        for w in parent.winfo_children():
            cls = w.winfo_class()
            if w.winfo_children():  # frames, paned windows, scrolled canvases: look inside
                walk(w)
            key = ""
            var = _var_of(w)
            if var and var in variables:
                attr = variables[var]
                name = attr[4:] if attr.startswith("var_") else attr
                key = VAR_ALIASES.get(name, name)
                if key not in FIELD_TOOLTIPS:
                    key = ""
            if not key and cls in ("TLabel", "Label", "TButton", "Button", "TCheckbutton", "Checkbutton"):
                key = _tip_for_text(_text_of(w))
            if not key and cls in _INPUT_CLASSES and last_key:
                two = last_key + "_2"
                key = two if n_inputs and two in FIELD_TOOLTIPS else last_key
            if key and attach(w, key):
                added += 1
            if cls in ("TLabel", "Label"):
                k = _tip_for_text(_text_of(w))
                if k:
                    last_key, n_inputs = k, 0
            elif cls in _INPUT_CLASSES:
                n_inputs += 1

    walk(container)
    return added
