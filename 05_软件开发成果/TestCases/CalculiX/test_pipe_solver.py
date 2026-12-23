import json
import unittest
from pathlib import Path
import sys

MODULE = Path(__file__).resolve().parents[2] / "SourceCode" / "OperatorsModel"
sys.path.insert(0, str(MODULE))

from parameter_settings import ParameterSettings
from pipe_solver import PipePressureSolver


CONFIG = MODULE / "analysis_config.json"


class PipePressureSolverTests(unittest.TestCase):
    def setUp(self):
        self.settings = ParameterSettings.from_file(CONFIG)

    def test_lame_boundary_conditions(self):
        result = PipePressureSolver(self.settings, samples=3).solve()
        inner, outer = result.points[0], result.points[-1]
        self.assertAlmostEqual(inner.radial_stress_MPa, -2.0, places=8)
        self.assertAlmostEqual(outer.radial_stress_MPa, 0.0, places=8)

    def test_inner_hoop_stress_is_larger(self):
        result = PipePressureSolver(self.settings, samples=3).solve()
        self.assertGreater(result.points[0].hoop_stress_MPa, result.points[-1].hoop_stress_MPa)

    def test_closed_end_axial_stress(self):
        result = PipePressureSolver(self.settings, samples=3).solve()
        expected = 2.0 * 45.0**2 / (50.0**2 - 45.0**2)
        self.assertAlmostEqual(result.points[0].axial_stress_MPa, expected)

    def test_open_end_axial_stress(self):
        result = PipePressureSolver(self.settings, closed_ends=False, samples=3).solve()
        self.assertEqual(result.points[0].axial_stress_MPa, 0.0)

    def test_open_end_displacement_satisfies_hookes_law(self):
        solver = PipePressureSolver(self.settings,closed_ends=False,samples=2)
        point=solver.solve().points[-1]
        expected=point.radius_mm*(point.hoop_stress_MPa-self.settings.config['material']['poisson_ratio']*point.radial_stress_MPa)/self.settings.config['material']['elastic_modulus_MPa']
        self.assertAlmostEqual(point.displacement_mm,expected,places=12)

    def test_result_has_requested_points(self):
        result = PipePressureSolver(self.settings, samples=11).solve()
        self.assertEqual(len(result.points), 11)

    def test_safety_factor_is_positive(self):
        result = PipePressureSolver(self.settings).solve()
        self.assertGreater(result.safety_factor, 1.0)

    def test_result_can_be_serialized(self):
        result = PipePressureSolver(self.settings, samples=3).solve()
        data = result.to_dict()
        self.assertEqual(data["solver"], "PipePressureSolver-Lame")
        self.assertEqual(len(data["points"]), 3)


if __name__ == "__main__":
    unittest.main()
