"""Tests for the move grouping of the Action / State dropdown (state_groups.py).

Run from tools/:  python -m unittest move_editor.test_state_groups

The expectations come from the character data and source of the repository itself (Ryu, Mega Man, Sentinel), so
they also pin the linking rules in the module docstring: a state is listed under a move when the move's walk reaches
it (`pl_char_set`), or when only one branch of a `cond ? a : b` number reaches it, and under no move otherwise. A
ternary on the stance (`pl_stance != STANCE_AIR ? a : b`) is decided by the catalog's ground and air walks, so both
of its states arrive by the walk; Sentinel's Rocket Punch (`s_pl34.c:1153`, a ternary on `routine_3`) keeps an
example of the ternary rule.
"""
from __future__ import annotations

import re
import sys
import unittest
from pathlib import Path
from dataclasses import astuple
from typing import Dict, List, Tuple

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from move_editor import c_data, frame_data as fd, move_catalog as mc, state_groups as sg
from move_editor.app import find_repo_root

REPO = find_repo_root()
RYU = 0x00
MEGA_MAN = 0x1C
SENTINEL = 0x34
_cache: Dict[int, tuple] = {}


def rows_for(cid: int):
    """(rows, links, character data) of the whole Action / State list of character `cid`."""
    if cid not in _cache:
        d = c_data.load_character(REPO, cid)
        acts = [(a.group, a.anim_idx, a.seq_name, "") for a in d.actions]
        cat = mc.build_catalog(REPO, cid, acts)
        links = sg.ternary_links(REPO, cid, cat)
        _cache[cid] = (sg.group_actions(d.actions, cat, links), links, d)
    return _cache[cid]


def blocks(rows) -> Dict[str, List["sg.ActionRow"]]:
    """Header text -> the state rows listed under it (up to the next header or the next unlinked state)."""
    out: Dict[str, List[sg.ActionRow]] = {}
    cur = None
    for r in rows:
        if r.is_header:
            cur = out.setdefault(r.text, [])
        elif r.move_key and cur is not None:
            cur.append(r)
        else:
            cur = None
    return out


def refs(block) -> List[Tuple[int, int]]:
    return [(r.action.group, r.action.anim_idx) for r in block]


def block_named(rows, name: str):
    found = [(h, b) for h, b in blocks(rows).items() if name in h]
    assert len(found) == 1, f"{name!r}: {[h for h, _ in found]}"
    return found[0]


class GroupingInvariantTests(unittest.TestCase):
    def test_every_state_is_one_row_and_headers_are_not_selectable(self) -> None:
        for cid in (RYU, MEGA_MAN):
            rows, _links, d = rows_for(cid)
            seen = [(r.action.group, r.action.anim_idx) for r in rows if r.action is not None]
            self.assertEqual(len(seen), len(set(seen)), f"pl{cid:02x}: a state is listed twice")
            self.assertEqual(sorted(seen), sorted((a.group, a.anim_idx) for a in d.actions), f"pl{cid:02x}: states lost")
            for r in rows:
                if r.is_header:
                    self.assertTrue(r.text.startswith("▼ "))
                    self.assertTrue(r.text.rstrip().endswith(")"), r.text)  # names the groups the move uses

    def test_without_a_catalog_the_list_is_the_raw_one(self) -> None:
        d = c_data.load_character(REPO, RYU)
        rows = sg.group_actions(d.actions, None)
        self.assertEqual([r.text for r in rows], [a.display_label for a in d.actions])


class RyuTests(unittest.TestCase):
    def test_shinkuu_hadouken_is_one_block(self) -> None:
        rows, _links, _d = rows_for(RYU)
        head, block = block_named(rows, "Shinkuu Hadouken")
        self.assertIn("Char_Super", head)
        self.assertIn("Char_Effect", head)
        self.assertEqual(
            sorted(refs(block)), [(22, 4), (22, 5), (22, 6), (22, 7), (23, 0), (23, 2)],
            "start-up, beam and the effect states of the Shinkuu Hadouken",
        )
        # the fighter's own states come first, the effect (shot) states last
        groups = [g for g, _n in refs(block)]
        self.assertEqual(groups, sorted(groups))

    def test_the_beams_stance_ternary_is_decided_by_the_walk(self) -> None:
        # s_pl00.c:1583 picks the beam with `pl_stance != STANCE_AIR ? 5 : 7`; the ground walk reaches 5 and the
        # air walk 7 (36ca704), so neither is left to the ternary rule
        rows, links, _d = rows_for(RYU)
        self.assertFalse({(22, 5), (22, 7)} & set(links))
        _head, block = block_named(rows, "Shinkuu Hadouken")
        by_ref = {(r.action.group, r.action.anim_idx): r for r in block}
        for ref in ((22, 5), (22, 7)):
            self.assertEqual(by_ref[ref].via, "walk")
            self.assertIn("via shinkuu_beam", by_ref[ref].text)
            self.assertNotIn("?:", by_ref[ref].text)
        for ref in ((22, 4), (22, 6)):
            self.assertEqual(by_ref[ref].via, "walk")
            self.assertIn("via shinkuu_init", by_ref[ref].text)
            self.assertNotIn("?:", by_ref[ref].text)

    def test_effect_states_are_named_by_the_move_that_spawns_them(self) -> None:
        rows, _links, _d = rows_for(RYU)
        _head, block = block_named(rows, "Shinkuu Hadouken")
        fx = [r for r in block if r.action.group == 23]
        self.assertEqual(len(fx), 2)
        for r in fx:
            self.assertIn("[projectile/effect]", r.text)
            self.assertIn("Shinkuu Hadouken", r.text)
            self.assertIn("via pls00_01_init", r.text)

    def test_hadouken_shot_belongs_to_the_ground_hadouken_only(self) -> None:
        rows, _links, _d = rows_for(RYU)
        ground = refs(block_named(rows, "Hadouken  [236+P]")[1])
        air = refs(block_named(rows, "Air Hadouken")[1])
        self.assertIn((21, 13), ground)  # the shot both moves spawn: listed once, under the first move
        self.assertNotIn((21, 13), air)
        self.assertEqual(sorted(air), [(21, 14), (21, 15)])

    def test_unlinked_states_keep_their_raw_name(self) -> None:
        rows, _links, _d = rows_for(RYU)
        grp25 = [r for r in rows if r.action is not None and r.action.group == 25]
        self.assertTrue(grp25, "Ryu has group 25 states")
        for r in grp25:
            self.assertEqual(r.move_key, "")
            self.assertEqual(r.via, "")
            self.assertTrue(r.text.startswith(f"[25:{r.action.anim_idx:02d}]"), r.text)

    def test_common_states_the_code_names_are_labelled_in_words(self) -> None:
        rows, _links, _d = rows_for(RYU)
        text = {(r.action.group, r.action.anim_idx): r.text for r in rows if r.action is not None}
        self.assertTrue(text[(0, 2)].startswith("[00:02] Walk forward"), text[(0, 2)])
        self.assertIn("pl00_stand_02", text[(0, 2)])  # the raw name stays beside it
        self.assertNotIn("Walk", text[(0, 4)])  # (0,4) is not named by the code: raw label only

    def test_shared_common_states_are_not_copied_into_a_move(self) -> None:
        rows, _links, _d = rows_for(RYU)
        for r in rows:
            if r.action is not None and r.action.group < sg.SHARED_BELOW:
                self.assertEqual(r.move_key, "", f"{r.text}: a common state belongs to no move")


class MegaManTests(unittest.TestCase):
    """Mega Man's Hyper Mega Man is an install: a start-up, a main phase, an end, a wait pair only a ?: reaches, and
    the missile and flame effects it spawns, which live in two different groups."""

    def test_hyper_mega_man_lists_all_its_parts_together(self) -> None:
        rows, links, _d = rows_for(MEGA_MAN)
        head, block = block_named(rows, "Hyper Mega Man")
        got = set(refs(block))
        self.assertTrue({(22, 0), (22, 3), (22, 4), (22, 5), (22, 6)} <= got, "start-up, main and end phases")
        self.assertTrue({(22, 1), (22, 2)} <= got, "the wait states of the ground and the air walk")
        self.assertTrue({(23, 11), (27, 43)} <= got, "the missile and the flame it spawns")
        self.assertFalse({(22, 1), (22, 2)} & set(links), "a stance ternary is the walk's, not a ternary link")
        for syms in ("Char_Super", "Char_Effect", "Group 27"):
            self.assertIn(syms, head)

    def test_phases_are_named_and_walk_order_is_kept(self) -> None:
        rows, _links, _d = rows_for(MEGA_MAN)
        _head, block = block_named(rows, "Hyper Mega Man")
        text = {(r.action.group, r.action.anim_idx): r.text for r in block}
        self.assertIn("start-up", text[(22, 0)])
        self.assertIn("main start-up", text[(22, 3)])
        self.assertIn("main", text[(22, 4)])
        self.assertIn("end start-up", text[(22, 5)])
        order = refs(block)
        self.assertLess(order.index((22, 0)), order.index((22, 3)))
        self.assertLess(order.index((22, 3)), order.index((22, 4)))
        self.assertLess(order.index((22, 6)), order.index((23, 11)), "fighter states before the effect states")

    def test_wait_states_are_linked_by_the_stance_walks(self) -> None:
        # s_pl1c.c:3824 picks the wait with `pl_stance != STANCE_AIR ? 1 : 2`: the ground walk reaches 1, the air
        # walk 2 (36ca704), and the stance each one belongs to is kept
        rows, _links, d = rows_for(MEGA_MAN)
        _head, block = block_named(rows, "Hyper Mega Man")
        for r in block:
            ref = (r.action.group, r.action.anim_idx)
            self.assertEqual(r.via, "walk", ref)
            if ref in ((22, 1), (22, 2)):
                self.assertIn("via hyper_rock_wait", r.text)
                self.assertNotIn("?:", r.text)
        acts = [(a.group, a.anim_idx, a.seq_name, "") for a in d.actions]
        move = next(m for m in mc.build_catalog(REPO, MEGA_MAN, acts).moves if m.name == "Hyper Mega Man")
        stance = {s.ref: s.stance for s in move.states}
        self.assertEqual((stance[(22, 1)], stance[(22, 2)]), ("ground", "air"))


class SentinelTests(unittest.TestCase):
    """Rocket Punch's wait state comes from `routine_3 == 0 ? 1 : 15` (s_pl34.c:1153), a ternary no walk decides."""

    def test_ternary_targets_are_marked_and_say_how_they_were_linked(self) -> None:
        rows, links, _d = rows_for(SENTINEL)
        self.assertEqual({r: links[r] for r in ((21, 1), (21, 15))},
                         {(21, 1): ("sp_rocket", "rocket_wait"), (21, 15): ("sp_rocket", "rocket_wait")})
        _head, block = block_named(rows, "Special: Rocket Punch")
        by_ref = {(r.action.group, r.action.anim_idx): r for r in block}
        for ref in ((21, 1), (21, 15)):
            self.assertEqual(by_ref[ref].via, "ternary")
            self.assertIn("via rocket_wait (either branch of a ?:)", by_ref[ref].text)
        for ref in ((21, 0), (21, 14)):
            self.assertEqual(by_ref[ref].via, "walk")
            self.assertIn("via rocket_init", by_ref[ref].text)
            self.assertNotIn("?:", by_ref[ref].text)

    def test_the_neighbouring_move_is_not_mixed_in(self) -> None:
        rows, _links, _d = rows_for(MEGA_MAN)
        _h, mm = block_named(rows, "Hyper Mega Man")
        _h, drill = block_named(rows, "Rush Drill")
        self.assertFalse(set(refs(mm)) & set(refs(drill)))
        self.assertIn((22, 7), refs(drill))


# ---------------------------------------------------------------------------------------------------------------------
# The move tree (build_move_tree): every animation and hit row of a character
# ---------------------------------------------------------------------------------------------------------------------
_trees: Dict[int, "sg.MoveTree"] = {}


def tree_for(cid: int) -> "sg.MoveTree":
    if cid not in _trees:
        _trees[cid] = sg.build_move_tree(REPO, cid)
    return _trees[cid]


def c_function_body(text: str, name: str) -> str:
    """The text of the C function `name` (any return type, static or not), comments removed, whitespace normalised."""
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    text = re.sub(r"//[^\n]*", " ", text)
    pat = r"^[ \t]*(?:static[ \t]+)?[A-Za-z_][\w \t\*]*?\b" + re.escape(name) + r"[ \t]*\([^;{}]*\)[ \t]*\n?[ \t]*\{"
    m = re.search(pat, text, flags=re.M)
    assert m, f"{name}: no definition"
    depth, i = 1, m.end()
    while depth:
        c = text[i]
        depth += (c == "{") - (c == "}")
        i += 1
    return " ".join(text[m.end() - 1:i].split())


class MoveTreeStructureTests(unittest.TestCase):
    def test_folders_come_in_the_order_of_the_spec(self) -> None:
        for cid in (RYU, MEGA_MAN):
            names = [f.name for f in tree_for(cid).folders]
            self.assertEqual(names, [n for n in sg.FOLDER_NAMES if n in names], f"pl{cid:02x}: folder order")
            self.assertEqual(names[0], "Movement")
            self.assertEqual(names[-1], "Unlinked")

    def test_no_folder_is_empty(self) -> None:
        for f in tree_for(RYU).folders:
            self.assertTrue(f.entries, f.name)

    def test_items_have_a_display_name_a_raw_name_and_a_shared_flag(self) -> None:
        for cid in (RYU, MEGA_MAN):
            for i in tree_for(cid).items():
                self.assertTrue(i.name and i.raw, i)
                self.assertEqual(bool(i.shared_with), i.shared, i)
                if i.kind == "anim":
                    self.assertRegex(i.raw, r"^.+ #\d+")
                elif i.kind == "ver":
                    self.assertRegex(i.raw, r"^version .+")
                else:
                    self.assertTrue(i.raw.startswith("hit row 0x"), i.raw)

    def test_shared_means_another_entry_lists_the_same_item(self) -> None:
        t = tree_for(RYU)
        users: Dict[tuple, int] = {}
        for f in t.folders:
            for e in f.entries:
                for i in e.items:
                    users[(i.kind, i.ref)] = users.get((i.kind, i.ref), 0) + 1
        for i in t.items():
            if i.kind == "ver":  # a version belongs to its own move and is never shared
                self.assertFalse(i.shared, i)
                continue
            self.assertEqual(i.shared, users[(i.kind, i.ref)] > 1, i)

    def test_an_item_is_listed_once_in_an_entry(self) -> None:
        for cid in (RYU, MEGA_MAN):
            for f in tree_for(cid).folders:
                for e in f.entries:
                    keys = [(i.kind, i.ref) for i in e.items]
                    self.assertEqual(len(keys), len(set(keys)), f"{f.name} / {e.name}")


class MoveTreeRyuTests(unittest.TestCase):
    def test_common_states_have_word_names_the_code_backs(self) -> None:
        names = {i.ref: i.name for i in tree_for(RYU).items("anim")}
        self.assertEqual(names[(0, 2)], "Walk forward")
        self.assertEqual(names[(0, 3)], "Walk back")
        self.assertEqual(names[(1, 7)], "Super jump, forward")
        self.assertEqual(names[(5, 7)], "Block hit, crouching")

    def test_states_the_code_does_not_name_keep_their_raw_name(self) -> None:
        for i in tree_for(RYU).items("anim"):
            if i.ref in ((0, 4), (2, 2), (19, 3), (25, 0), (11, 3)):
                self.assertEqual(i.name, i.raw, i.ref)

    def test_the_taunt_is_under_presentation(self) -> None:
        t = tree_for(RYU)
        taunt = next(e for e in t.folder("Presentation").entries if e.name.startswith("The taunt"))
        self.assertEqual([i.ref for i in taunt.anims], [(20, 6)])
        self.assertFalse([e for e in t.folder("Specials").entries if "taunt" in e.name])

    def test_a_command_jump_kick_is_not_shared_with_the_normal_that_plays_another_animation(self) -> None:
        # Ryu's plain j.MK plays (20, 4), so (12, 1) is the j.8MK's alone (the catalog used to give it to both)
        t = tree_for(RYU)
        cmd = t.folder("Command normals")
        e = next(e for e in cmd.entries if e.input == "j.8MK")
        it = next(i for i in e.anims if i.ref == (12, 1))
        self.assertFalse(it.shared)
        jmk = next(e for e in t.folder("Normals").entries if e.input == "j.MK")
        self.assertIn((20, 4), [i.ref for i in jmk.anims])
        self.assertNotIn((12, 1), [i.ref for i in jmk.anims])

    def test_an_assist_shares_the_states_of_its_special(self) -> None:
        t = tree_for(RYU)
        assist = next(e for e in t.folder("Assists & tag").entries if e.name.startswith("Assist alpha"))
        shoryu = next(e for e in t.folder("Specials").entries if e.name == "Shoryuken")
        self.assertTrue(assist.anims)
        for i in assist.anims:
            self.assertTrue(i.shared)
            self.assertIn(shoryu.name, i.shared_with)

    def test_a_move_listed_under_a_home_group_is_marked_shared_there_too(self) -> None:
        t = tree_for(RYU)
        home = next(e for e in t.folder("Movement").entries if e.name.startswith("Jump"))
        landing = next(i for i in home.items if i.ref == (1, 3))
        self.assertTrue(landing.shared)
        self.assertIn("Air Tatsumaki Senpuukyaku", landing.shared_with)

    def test_unlinked_is_by_group_with_raw_names(self) -> None:
        by_name = {e.name: e for e in tree_for(RYU).folder("Unlinked").entries}
        self.assertIn("Char_Grp25 (group 25)", by_name)
        for i in by_name["Char_Grp25 (group 25)"].items:
            self.assertEqual(i.via, "unlinked")
            self.assertEqual(i.name, i.raw)

    def test_hits_are_linked_only_where_the_catalog_the_movelist_or_a_throw_says(self) -> None:
        for i in tree_for(RYU).items("hit"):
            self.assertIn(i.via, ("catalog", "movelist", "throw", "unlinked"))

    def test_the_hypers_keep_the_links_of_the_dropdown(self) -> None:
        e = next(e for e in tree_for(RYU).folder("Hypers").entries if e.name == "Shinkuu Hadouken")
        by_ref = {i.ref: i for i in e.anims}
        self.assertEqual(by_ref[(22, 5)].via, "walk")  # the stance walks decide the beam's ternary (36ca704)
        self.assertEqual(by_ref[(22, 5)].funcs, ("shinkuu_beam",))
        self.assertEqual(by_ref[(22, 4)].via, "walk")
        self.assertTrue(by_ref[(23, 0)].effect)
        order = [i.ref for i in e.anims]
        self.assertLess(order.index((22, 7)), order.index((23, 0)), "fighter states before the effect states")


class MoveTreeSentinelTests(unittest.TestCase):
    def test_the_ternary_link_of_the_dropdown_reaches_the_tree(self) -> None:
        e = next(e for e in tree_for(SENTINEL).folder("Specials").entries if e.name == "Rocket Punch")
        by_ref = {i.ref: i for i in e.anims}
        for ref in ((21, 1), (21, 15)):
            self.assertEqual(by_ref[ref].via, "ternary")
            self.assertEqual(by_ref[ref].funcs, ("rocket_wait",))
        self.assertEqual(by_ref[(21, 0)].via, "walk")


class MoveTreeMegaManTests(unittest.TestCase):
    def test_hyper_mega_man_is_one_entry_with_its_effects(self) -> None:
        e = next(e for e in tree_for(MEGA_MAN).folder("Hypers").entries if "Hyper Mega Man" in e.name)
        got = {i.ref for i in e.anims}
        self.assertTrue({(22, 0), (22, 1), (22, 2), (22, 3), (22, 4), (22, 5), (22, 6), (23, 11), (27, 43)} <= got)


class AliasGroupTests(unittest.TestCase):
    def test_alias_and_extra_groups_are_not_animations_of_their_own(self) -> None:
        cd = c_data.load_character(REPO, 0x12)
        kept = {(a.group, a.anim_idx) for a in sg.model_actions(cd)}
        self.assertFalse([k for k in kept if k[0] >= sg.ANIM_GROUPS])
        self.assertLess(len(kept), len(cd.actions) + 1)

    def test_group_26_that_points_at_a_lower_table_goes_to_unlinked_with_a_note(self) -> None:
        t = tree_for(0x12)
        if not [i for i in t.items("anim") if i.ref[0] == 26]:
            self.skipTest("character 12 has no group 26 animation")
        self.assertFalse([e for e in t.folder("Movement").entries if "Flight" in e.name])
        entry = next(e for e in t.folder("Unlinked").entries if e.name.endswith("(group 26)"))
        self.assertIn("the same table as group", entry.raw)
        self.assertTrue(all(i.note for i in entry.items))


class NameTableTests(unittest.TestCase):
    """Every word name cites the function and the lines of C that say it; if that text changes, the name is stale."""

    def test_every_name_cites_its_code(self) -> None:
        cache: Dict[str, str] = {}
        for ref, n in sg.STATE_NAMES.items():
            self.assertTrue(n.snippets, ref)
            text = cache.setdefault(n.src, (REPO / n.src).read_text(encoding="utf-8", errors="replace"))
            body = c_function_body(text, n.func)
            for sn in n.snippets:
                self.assertIn(sn, body, f"{ref} {n.name!r}: {n.src}:{n.func} no longer contains {sn!r}")

    def test_names_are_unique(self) -> None:
        seen: Dict[str, Tuple[int, int]] = {}
        for ref, n in sg.STATE_NAMES.items():
            self.assertNotIn(n.name, seen, f"{ref} and {seen.get(n.name)} share the name {n.name!r}")
            seen[n.name] = ref


class CommandNormalChainTests(unittest.TestCase):
    """A command normal's move routine chains states after the one its start function picks (Strider's slide)."""

    @staticmethod
    def entry(cid: int, folder: str, name_part: str) -> "sg.Entry":
        e = tree_for(cid).entry(folder, name_part)
        assert e is not None, f"no {name_part!r} entry in {folder}"
        return e

    def test_striders_slide_has_all_of_its_states(self) -> None:
        e = self.entry(0x05, "Command normals", "Slide")
        self.assertEqual({i.ref for i in e.anims}, {(10, 3), (10, 4)})
        self.assertEqual({i.via for i in e.anims if i.ref == (10, 4)}, {"chain"})

    def test_striders_slide_chain_is_not_left_unlinked(self) -> None:
        unlinked = tree_for(0x05).folder("Unlinked")
        left = {i.ref for e in unlinked.entries for i in e.anims}
        self.assertNotIn((10, 4), left)

    def test_striders_only_slide_is_on_3_plus_a_kick(self) -> None:
        """The user wrote 3+HP: the game has no such normal (3+HK is the slide, the HP button is the Gram special)."""
        t = tree_for(0x05)
        inputs = [e.input for f in t.folders for e in f.entries if e.input.startswith("3+")]
        self.assertEqual(inputs, ["3+HK"])

    def test_chain_states_stay_in_the_normals_group_and_come_after_its_start(self) -> None:
        e = self.entry(0x00, "Command normals", "6+HK")
        self.assertEqual([(i.ref, i.via) for i in e.anims], [((20, 1), "movelist"), ((20, 10), "chain")])
        e = self.entry(0x08, "Command normals", "4+HK")
        self.assertEqual([i.ref for i in e.anims], [(8, 5), (8, 3), (8, 6)])


class ThrowsFolderTests(unittest.TestCase):
    """A throw is one named entry with every state the game plays for it (the code chains them in plXX_catch),
    and nothing a throw plays is left in "Other throw animations"."""

    @staticmethod
    def throw_entries(cid: int) -> Dict[frozenset, "sg.Entry"]:
        f = tree_for(cid).folder("Throws")
        return {frozenset(i.ref for i in e.anims): e for e in f.entries if e.kind == "move"}

    @staticmethod
    def leftovers(cid: int) -> set:
        f = tree_for(cid).folder("Throws")
        rest = next((e for e in f.entries if e.kind == "rest"), None)
        return {i.ref for i in rest.anims} if rest else set()

    def test_ryu_has_one_entry_per_throw(self) -> None:
        got = self.throw_entries(0x00)
        for state, button in (((15, 0), "HK"), ((15, 1), "HP"), ((15, 2), "HK")):
            e = got.get(frozenset([state]))
            self.assertIsNotNone(e, f"no throw entry holds exactly {state}: {sorted(map(sorted, got))}")
            self.assertIn("Throw", e.name)
            self.assertTrue(e.input.endswith(button), (e.name, e.input))
        self.assertEqual(got[frozenset([(15, 2)])].input, "j.4/6+HK")
        self.assertEqual(self.leftovers(0x00), set())

    def test_a_leftover_that_is_another_states_sequence_says_so(self) -> None:
        f = tree_for(0x1F).folder("Throws")
        rest = next(e for e in f.entries if e.kind == "rest")
        notes = {i.ref: i.note for i in rest.anims}
        self.assertIn("Beautiful Memory", notes[(15, 3)])
        self.assertTrue(notes[(15, 3)].startswith("same animation as "), notes[(15, 3)])
        # a leftover nothing else shares says nothing (1 Zangief: the dash grab's neighbours are real states)
        rest = next(e for e in tree_for(0x01).folder("Throws").entries if e.kind == "rest")
        self.assertTrue(all(not i.note for i in rest.anims), [(i.ref, i.note) for i in rest.anims])

    def test_leftovers_of_a_character_without_throw_code_are_called_unused(self) -> None:
        for cid in (0x04, 0x18, 0x19, 0x1A, 0x34):
            f = tree_for(cid).folder("Throws")
            rest = [e for e in f.entries if e.kind == "rest"]
            self.assertEqual([e.name for e in rest], ["Unused throw animations"], hex(cid))
            self.assertTrue(rest[0].anims, hex(cid))

    @staticmethod
    def states_of(cid: int, key_start: str) -> set:
        """The group 15 states of the one entry whose key starts with `key_start`, wherever the entry sits."""
        found = [e for f in tree_for(cid).folders for e in f.entries if e.key.startswith(key_start)]
        assert len(found) == 1, (key_start, [e.key for e in found])
        return {i.ref[1] for i in found[0].anims if i.ref[0] == 15}

    @staticmethod
    def leftover_states(cid: int) -> set:
        return {r[1] for r in ThrowsFolderTests.leftovers(cid)}

    def test_a_throw_that_picks_its_animation_by_a_work_field_gets_every_one(self) -> None:
        # Cyclops: the beam throw picks (15, 3), (15, 4) or (15, 5) from `timer0` (read as `pl_w->timer0`)
        self.assertEqual(self.states_of(0x06, "em:throw_63214_p"), {3, 4, 5})
        self.assertEqual(self.leftover_states(0x06) & {3, 4, 5}, set())
        # Hulk: Gamma Tornado starts one of two throws by the strength of its button (atck_level is 0 or 1)
        self.assertEqual(self.states_of(0x0D, "sp_tornado@"), {2, 3})
        self.assertEqual(self.leftover_states(0x0D) & {2, 3}, set())
        # Spiral: the stick picks the air throw's animation; Six-hand Grapple runs the same code
        self.assertEqual(self.states_of(0x31, "em:throw_j_4_6_hp_hk"), {0, 1, 2, 3})
        self.assertEqual(self.states_of(0x31, "sp_grapple@"), {1, 2, 3, 6})

    def test_a_throw_numbered_by_a_table_holds_the_animations_that_table_gives(self) -> None:
        # Magneto: `catch_tbl2[stick]` gives the HK throw 4, 5 and 7 (on the ground and in the air); the HP throw's are 2 and 7 only
        for kind in ("ground", "air"):
            self.assertEqual(self.states_of(0x2C, f"throw:1:{kind}"), {2, 4, 5, 7}, kind)
        self.assertEqual(self.leftover_states(0x2C), {1, 3, 6, 8})
        hits = {i.ref[0] for f in tree_for(0x2C).folders for e in f.entries if e.key.startswith("throw:1:ground") for i in e.items if i.kind == "hit"}
        self.assertTrue({34, 35, 36} <= hits, hits)  # `catch_tbl1[stick]` is the hit row of the second throw

    def test_a_grab_the_code_chains_into_another_animation_takes_that_animation_too(self) -> None:
        # Shuma-Gorath: the powered-up attack grabs with (15, stance + 3), and each of them carries on into (15, 6)
        self.assertTrue({3, 4, 5, 6} <= self.states_of(0x2D, "sp_chaos@"))
        self.assertEqual(self.leftover_states(0x2D), {8, 9})

    def test_a_grab_that_hands_the_fighter_to_a_special_is_that_specials(self) -> None:
        # power_catch (src/s_pl2d.c) runs from a strong attack while Chaos Dimension's power-up lasts and sets
        # `pl_sp_type = pl2d_sp_chaos` and routine_2 = 3, the step of sp_chaos that is its catch: a part of Chaos Dimension
        self.assertEqual(self.states_of(0x2D, "sp_chaos@"), {3, 4, 5, 6, 7})
        throws = tree_for(0x2D).folder("Throws")
        self.assertFalse([e.name for e in throws.entries if e.key.endswith(":setter")], "a setter entry is left in Throws")

    def test_one_input_with_a_random_pick_is_one_entry(self) -> None:
        # Captain Commando: HP on the ground is one of three throws picked by Rnd(), numbered 0, 4 and 5 by the code
        f = tree_for(0x38).folder("Throws")
        moves = [e for e in f.entries if e.kind == "move"]
        names = [e.name for e in moves]
        self.assertEqual(len(names), len(set(names)), names)
        self.assertEqual(self.states_of(0x38, "throw:0:ground"), {0, 8, 9})
        self.assertEqual(self.leftover_states(0x38), {1, 5, 6, 7})

    def test_animations_no_code_sets_stay_in_the_leftovers(self) -> None:
        self.assertTrue({5, 6, 7, 8, 9, 10} <= self.leftover_states(0x0C), self.leftover_states(0x0C))  # Spider-Man
        self.assertEqual(self.leftover_states(0x36), {2})  # Thanos
        self.assertIn(5, self.leftover_states(0x32))  # Colossus
        # Sakura's Shun Goku Satsu: its grab's number (0xc3) is past the end of the throw tables, so it takes none of their entries
        self.assertEqual(self.states_of(0x22, "sp_shungoku@dark"), {1, 4, 6, 7})
        # a character whose throw code is live keeps the plain name for what no code reaches
        rest = next(e for e in tree_for(0x01).folder("Throws").entries if e.kind == "rest")
        self.assertEqual(rest.name, "Other throw animations")

    def test_zangiefs_dash_throw_has_a_readable_name(self) -> None:
        got = self.throw_entries(0x01)
        dash = next((e for e in got.values() if (15, 5) in {i.ref for i in e.anims} and e.key.endswith(":setter")), None)
        self.assertIsNotNone(dash, sorted(map(sorted, got)))
        self.assertEqual(dash.name, "Dash Throw")

    def test_no_throw_entry_is_named_after_a_function(self) -> None:
        for cid in range(0x3B):
            for e in tree_for(cid).folder("Throws").entries:
                self.assertNotIn("Throw from", e.name, (cid, e.name))
                self.assertNotRegex(e.name, r"[a-z]+_[a-z]+", (cid, e.name))

    def test_a_state_a_throw_routine_sets_after_a_branch_is_not_lost(self) -> None:
        # 22: nml_p_catch sets (15, 1) inside `if( throw_ok )` after `throw_ok = 0` and an undecidable branch
        self.assertNotIn((15, 1), self.leftovers(0x22))
        self.assertTrue(any((15, 1) in k for k in self.throw_entries(0x22)))

    def test_a_grab_whose_special_sets_catch_no_in_a_chained_assignment_keeps_its_state(self) -> None:
        # 17: psycharge_hit does `pl_w->catch_no = pl_w->target_w->catch_no = 0xc2`, and psycharge_set plays (15, 1)
        self.assertNotIn((15, 1), self.leftovers(0x17))
        owner = [e.name for f in tree_for(0x17).folders for e in f.entries if f.name != "Throws" and any(i.ref == (15, 1) for i in e.anims)]
        self.assertEqual(owner, ["Psy-Charge"], "the special that grabs owns the state")

    def test_a_value_chosen_by_an_undecidable_branch_gives_every_hit_row_it_may_hold(self) -> None:
        # 2d: k_catch_move does `atck = 37; if( not in the air ){ atck = 33; }  em->atck_no = atck`
        kick = next(e for k, e in self.throw_entries(0x2D).items() if (15, 2) in k)
        self.assertTrue({(33, 0), (37, 0)} <= {i.ref for i in kick.items if i.kind == "hit"}, [i.ref for i in kick.items])

    def test_a_grab_shared_by_a_hyper_and_a_loose_setter_keeps_its_own_entry(self) -> None:
        # 0a: Power Drain's drain_hold and Goodnight Sugah's routine both set catch_no 3; only the hyper is a catalog move
        names = [e.name for e in tree_for(0x0A).folder("Throws").entries]
        self.assertIn("Power Drain Throw", names)

    def test_strider_throws_hold_all_their_states(self) -> None:
        got = self.throw_entries(0x05)
        self.assertIn(frozenset([(15, 0), (15, 1), (15, 2)]), got, "the ground kick throw")
        self.assertIn(frozenset([(15, 3), (15, 4)]), got, "the air throw")
        # (15, 5) is also played by a hyper: the punch throw lists it anyway, and it is marked shared
        punch = got.get(frozenset([(15, 5), (15, 6), (15, 7), (15, 8)]))
        self.assertIsNotNone(punch, "the ground punch throw")
        self.assertTrue(next(i for i in punch.anims if i.ref == (15, 5)).shared)
        self.assertTrue(got[frozenset([(15, 3), (15, 4)])].input.startswith("j."))
        self.assertEqual(self.leftovers(0x05), set())

    def test_zangief_throws_hold_all_their_states(self) -> None:
        got = self.throw_entries(0x01)
        by = {e.input: e for e in got.values()}
        self.assertEqual({i.ref for i in by["214+LP"].anims}, {(15, 4)}, "the command throw")
        crouch = next(e for e in got.values() if e.input == "3+HK")
        self.assertEqual({i.ref for i in crouch.anims}, {(15, 2), (15, 51)})
        self.assertIn(frozenset([(15, 0)]), got, "the ground punch throw")
        self.assertIn(frozenset([(15, 1), (15, 50)]), got, "the ground kick throw")
        self.assertIn(frozenset([(15, 3)]), got, "the air throw")
        left = self.leftovers(0x01)
        self.assertFalse(left & {(15, n) for n in (0, 1, 2, 3, 4, 50, 51)}, left)

    def test_a_throw_is_one_entry_not_one_per_state(self) -> None:
        for cid in (0x00, 0x01, 0x05):
            f = tree_for(cid).folder("Throws")
            names = [e.name for e in f.entries if e.kind == "move"]
            self.assertEqual(len(names), len(set(names)), names)


class AllCharactersTests(unittest.TestCase):
    """The tree's animations and hit rows are those of PLXX_DAT.BIN, for every character."""

    def test_every_character_matches_its_bin(self) -> None:
        checked = 0
        for cid in range(0x3B):
            if not fd.pl_dat_path(cid, fd.default_disc_dir(REPO)).exists():
                continue
            with self.subTest(char=f"{cid:02X}"):
                b = fd.load_char_binary(REPO, cid)
                self.assertEqual(b.source, "binary")
                last = max((i + 1 for i, h in enumerate(b.hit_data) if any(astuple(h))), default=0)
                t = tree_for(cid)
                self.assertEqual(sorted(t.anims()), sorted(b.anims), "animations")
                self.assertEqual(sorted(t.hit_rows()), list(range(last)), "hit rows")
                checked += 1
        self.assertGreaterEqual(checked, 1, "no PLXX_DAT.BIN found in ports/build-dist/disc")


if __name__ == "__main__":
    unittest.main()
