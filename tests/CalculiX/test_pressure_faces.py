"""Pressure sampling and closed-end load regressions for the UI solver path."""
import math
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'src' / 'OperatorsModel'))
from calculix_mesh import Mesh
from calculix_solver import CalculiXAdapter, _build_pressure_profile, _profile_points, _station_m

CONFIG = Path(__file__).with_name('dn500_closed_end.json')


def profile(start, end):
    return {'points': [{'s_m': 0., 'p_g_MPa': start}, {'s_m': 3., 'p_g_MPa': end}]}


class PressureFaceTests(unittest.TestCase):
    def test_hex_ends_and_wall_have_distinct_pressures(self):
        for kind in ('C3D8', 'C3D8R'):
            with self.subTest(kind=kind):
                mesh = Mesh(nodes={i: (0., 0., 0. if i < 5 else 3000.) for i in range(1, 9)},
                            elements={1: (kind, tuple(range(1, 9)))})
                load = _build_pressure_profile(_profile_points({'pressure_profile': profile(4., 0.)}), {}, mesh)
                self.assertEqual([load(1, f) for f in range(1, 7)], [4., 0., 2., 2., 2., 2.])

    def test_tetra_face_numbers_and_quadratic_midpoints(self):
        # At a quadratic triangular face centre, corner weights are -1/9
        # and edge-node weights are 4/9. Perturb only edge 1-2 (S1 and S2).
        for kind, heights in [('C3D4', [0, 300, 600, 900]),
                              ('C3D10', [0, 300, 600, 900, 240, 450, 300, 450, 600, 750])]:
            with self.subTest(kind=kind):
                nodes = {i: (0., 0., h) for i, h in enumerate(heights, 1)}
                mesh = Mesh(nodes=nodes, elements={1: (kind, tuple(nodes))})
                load = _build_pressure_profile(_profile_points({'pressure_profile': profile(0., 3.)}), {}, mesh)
                offset = .04 if kind == 'C3D10' else 0.
                for f, expected in enumerate([.3+offset, .4+offset, .6, .5], 1):
                    self.assertAlmostEqual(load(1, f), expected)

    def test_reference_deck_uses_exact_end_stations(self):
        with tempfile.TemporaryDirectory() as directory:
            adapter = CalculiXAdapter.from_file(CONFIG, work_directory=directory)
            adapter.settings.active_load_case()['pressure_profile'] = profile(4., 0.)
            deck = adapter.build_input_deck().read_text()
            ends = deck.split('outward at both annuli\n')[1].split('*NODE FILE')[0]
            by_face = {'P1': [], 'P2': []}
            for line in ends.splitlines():
                _, face, value = line.split(', ')
                by_face[face].append(float(value))
            self.assertEqual([len(v) for v in by_face.values()], [144, 144])
            for value in by_face['P1']:
                self.assertAlmostEqual(value, -4 * 488**2 / (508**2 - 488**2))
            self.assertEqual(set(by_face['P2']), {0.})

    def test_elbow_and_return_leg_use_centerline_length(self):
        model = dict(model_type='elbow', bend_angle_deg=90., bend_radius_mm=500.,
                     straight_length_mm=1000., bend_count=1)
        self.assertAlmostEqual(_station_m(model, 1500., 0., 1500.), 2. + math.pi / 4)
        model.update(bend_count=2, bend_spacing_mm=400.)
        self.assertAlmostEqual(_station_m(model, 1400., 0., 0.), 2.4 + math.pi / 2)
        self.assertAlmostEqual(_station_m(model, 700., 0., 1500.), 1.2 + math.pi / 4)
