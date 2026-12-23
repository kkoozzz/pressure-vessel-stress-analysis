import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from benchmark_dn500 import REFERENCE, TOLERANCES, build_case, compare, evaluate
from fluid_pressure import FlowRegime, solve


class TestDN500Benchmark(unittest.TestCase):
    """整改说明第 6 节 DN500 团队基准：实际值、相对误差、验收限值。"""

    def setUp(self):
        self.case = build_case()
        self.result, self.comparisons = evaluate()

    def test_case_matches_team_definition(self):
        c = self.case
        self.assertEqual(c.liquid_id, "water")
        self.assertEqual(c.temperature_c, 20.0)
        self.assertEqual(c.diameter_mm, 488.0)
        self.assertEqual(c.length_m, 50.0)
        self.assertEqual(c.flow_m3_h, 200.0)
        self.assertEqual(c.pump_head_m, 408.0)
        self.assertAlmostEqual(c.p_ext_kpa, 101.325)
        self.assertEqual(c.roughness_mm, 0.0)
        self.assertEqual(c.turbulence_model, "blasius")
        self.assertAlmostEqual(self.result.local_coefficient, 1.5, places=12)

    def test_flow_regime_and_friction_model(self):
        r = self.result
        self.assertIs(r.regime, FlowRegime.TURBULENT)
        self.assertEqual(r.friction_model, "Blasius")
        self.assertAlmostEqual(r.friction_factor, REFERENCE["friction_factor"], delta=5e-5)

    def test_all_metrics_within_tolerance(self):
        self.assertEqual(set(REFERENCE), set(TOLERANCES))
        for row in self.comparisons:
            with self.subTest(item=row["item"]):
                self.assertTrue(row["passed"], f"{row}")
                self.assertLessEqual(row["rel_error"], row["limit"])

    def test_drop_breakdown_consistency(self):
        r = self.result
        self.assertAlmostEqual(
            r.total_drop_mpa,
            r.friction_drop_mpa + r.local_drop_mpa,
            places=14,
        )
        self.assertAlmostEqual(
            r.inlet_p_g_mpa - r.outlet_p_g_mpa,
            r.total_drop_mpa,
            places=12,
        )
        self.assertAlmostEqual(
            r.outlet_p_abs_mpa,
            r.outlet_p_g_mpa + r.p_ext_kpa / 1000.0,
            places=12,
        )
        self.assertTrue(r.cavitation.passed)
        self.assertEqual(r.error_codes, ())

    def test_reproducible_via_plain_solve(self):
        again = solve(self.case)
        self.assertAlmostEqual(again.total_drop_mpa, self.result.total_drop_mpa, places=14)
        self.assertAlmostEqual(again.inlet_p_g_mpa, self.result.inlet_p_g_mpa, places=14)


if __name__ == "__main__":
    unittest.main()
