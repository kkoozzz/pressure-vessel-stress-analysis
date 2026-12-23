import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from fluid_pressure import CavitationCheck, PressureCase, solve


class TestCavitationCheck(unittest.TestCase):
    def setUp(self):
        self.checker = CavitationCheck()

    def test_pass_case(self):
        r = self.checker.check([0.0, 25.0, 50.0], [0.3, 0.25, 0.2], 2.339)
        self.assertTrue(r.passed)
        self.assertAlmostEqual(r.p_abs_min_kpa, 200.0)
        self.assertAlmostEqual(r.threshold_kpa, 32.339)
        self.assertAlmostEqual(r.margin_kpa, 200.0 - 2.339)
        self.assertEqual(r.node_index, 2)
        self.assertEqual(r.location_x_m, 50.0)
        self.assertEqual(r.suggestions, ())
        self.assertIn("通过", r.message)

    def test_fail_case_gives_location_and_suggestions(self):
        r = self.checker.check([0.0, 25.0, 50.0], [0.3, 0.05, 0.02], 2.339)
        self.assertFalse(r.passed)
        self.assertAlmostEqual(r.p_abs_min_kpa, 20.0)
        self.assertAlmostEqual(r.margin_kpa, 20.0 - 2.339)
        self.assertEqual(r.node_index, 2)
        self.assertEqual(r.location_x_m, 50.0)
        self.assertGreaterEqual(len(r.suggestions), 3)
        self.assertTrue(any("提高压力来源" in s for s in r.suggestions))
        self.assertTrue(any("x=50.00 m" in s for s in r.suggestions))
        self.assertIn("告警", r.message)

    def test_boundary_exactly_pv_plus_30_passes(self):
        pv = 2.339
        target_kpa = pv + 30.0
        r = self.checker.check([0.0, 10.0], [0.2, target_kpa / 1000.0], pv)
        self.assertTrue(r.passed)
        self.assertAlmostEqual(r.margin_kpa, 30.0, places=6)

    def test_just_below_boundary_fails(self):
        pv = 2.339
        target_kpa = pv + 30.0 - 0.05
        r = self.checker.check([0.0, 10.0], [0.2, target_kpa / 1000.0], pv)
        self.assertFalse(r.passed)

    def test_custom_required_margin(self):
        r = self.checker.check([0.0], [0.06], vapor_pressure_kpa=20.0, required_margin_kpa=50.0)
        # 60 kPa < 20 + 50 = 70 kPa
        self.assertFalse(r.passed)
        self.assertAlmostEqual(r.threshold_kpa, 70.0)
        with self.assertRaises(ValueError):
            CavitationCheck(required_margin_kpa=-1.0)

    def test_invalid_inputs_raise(self):
        with self.assertRaises(ValueError):
            self.checker.check([], [], 2.339)
        with self.assertRaises(ValueError):
            self.checker.check([0.0, 1.0], [0.2], 2.339)
        with self.assertRaises(ValueError):
            self.checker.check([0.0], [float("nan")], 2.339)
        with self.assertRaises(ValueError):
            self.checker.check([0.0], [0.2], -1.0)

    def test_solver_integration_pass(self):
        result = solve(PressureCase(zeta=5.0))
        self.assertTrue(result.cavitation.passed)
        self.assertAlmostEqual(result.cavitation.p_v_kpa, 2.339)
        self.assertFalse(any("汽蚀" in w for w in result.warnings))

    def test_solver_integration_fail_hot_water_low_p_ext(self):
        # 60 °C 水、出口接外部环境、p_ext=20 kPa：出口绝压 20 kPa < p_v(19.946)+30
        result = solve(
            PressureCase(
                liquid_id="water",
                temperature_c=60.0,
                zeta=5.0,
                source="outlet_to_ambient",
                p_ext_kpa=20.0,
            )
        )
        self.assertFalse(result.cavitation.passed)
        self.assertAlmostEqual(result.cavitation.p_abs_min_kpa, 20.0, places=6)
        self.assertAlmostEqual(result.cavitation.threshold_kpa, 49.946, places=6)
        self.assertAlmostEqual(result.cavitation.location_x_m, 50.0)
        self.assertTrue(any("汽蚀告警" in w for w in result.warnings))


if __name__ == "__main__":
    unittest.main()
