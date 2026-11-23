"""Dhalsim's close and far normals keep distinct animation and measurement identities."""
import unittest
from pathlib import Path

import gen_movelists as gm
from move_editor import c_data, editor_data, move_catalog, state_groups

ROOT = Path(__file__).resolve().parents[2]


class DhalsimVariantsTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.cd = c_data.load_character(ROOT, 0x25)
        cls.cat = move_catalog.build_catalog(ROOT, 0x25)
        cls.page = gm.build_page(ROOT, 0x25, None, editor_data.ref_damage(ROOT), editor_data.bounce_rules(ROOT),
                                 data=editor_data.pl_data_from_char(cls.cd), cat=cls.cat)
        cls.rows = [r for r in cls.page.rows if r.sec == 'NORM']

    def test_all_normals_have_adjacent_range_variants(self):
        inputs = ('5LP 5MP 5HP 5LK 5MK 5HK 2LP 2MP 2HP 2LK 2MK 2HK '
                  'j.LP j.MP j.HP j.LK j.MK j.HK').split()
        self.assertEqual([r.name for r in self.rows],
                         [f'{inp} ({distance})' for inp in inputs for distance in ('near', 'far')])
        ids = [r.move_id for r in self.rows]
        self.assertEqual(len(ids), len(set(ids)))
        near, far = self.rows[:2]
        self.assertEqual((near.states[0][:2], far.states[0][:2]), ((7, 0), (7, 3)))
        self.assertEqual((near.atck_no, far.atck_no), (0, 0x30))
        self.assertIn('range:near', near.setup)
        self.assertIn('range:far', far.setup)
        jobs = gm.render_jobs([self.page])
        self.assertIn('JOB\tnorm_5lp:near\tNORM\t5LP\t', jobs)
        self.assertIn('range:near', jobs)
        self.assertIn('JOB\tnorm_5lp:far\tNORM\t5LP\t', jobs)

    def test_far_crouch_kick_includes_code_driven_followup(self):
        by_id = {r.move_id: r for r in self.rows}
        self.assertIn('norm_2lk:far', by_id)
        row = by_id['norm_2lk:far']
        self.assertEqual([s[:2] for s in row.states], [(10, 3), (10, 6)])
        self.assertEqual((row.rec, row.blk), ('-', '-'))
        self.assertTrue(any('code' in n.lower() for n in row.notes))
        self.assertTrue(any('2LK (far)' in n and 'code' in n.lower() for n in self.page.notes))
        refilled = gm.refill(row, editor_data.pl_data_from_char(self.cd), editor_data.ref_damage(ROOT), editor_data.bounce_rules(ROOT))
        self.assertEqual(refilled.values(), row.values())

    def test_untagged_measurement_does_not_overlay_a_variant(self):
        near, far = self.rows[:2]
        old = gm.Measured(0x25, 'norm_5lp', 'OK', '99', '1', '1', '1', '+0', '+0', '')
        gm.merge_measured([self.page], [old])
        self.assertNotEqual((near.st, far.st), ('99', '99'))
        tagged = gm.Measured(0x25, 'norm_5lp:far', 'OK', '99', '1', '1', '1', '+0', '+0', '')
        gm.merge_measured([self.page], [tagged])
        self.assertEqual(far.st, '99')
        self.assertNotEqual(near.st, '99')

    def test_editor_tree_has_distinct_variants(self):
        tree = state_groups.build_move_tree(ROOT, 0x25, self.cd, self.cat)
        normals = tree.folder('Normals').entries
        entries = [e for e in normals if e.input == '5LP']
        self.assertEqual([e.name for e in entries], ['5LP (near)', '5LP (far)'])
        self.assertNotEqual(entries[0].key, entries[1].key)
        self.assertIn((7, 0), [i.ref for i in entries[0].items if i.kind == 'anim'])
        self.assertIn((7, 3), [i.ref for i in entries[1].items if i.kind == 'anim'])
        self.assertIn((0x30, 0), [i.ref for i in entries[1].items if i.kind == 'hit'])


if __name__ == '__main__':
    unittest.main()
