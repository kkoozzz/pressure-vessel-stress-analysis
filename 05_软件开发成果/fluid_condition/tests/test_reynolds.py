import math
import unittest

from fluid.liquid import LiquidLibrary
from fluid.reynolds import (
    FlowRegime,
    classify_regime,
    reynolds_from_flow,
    reynolds_number,
    velocity_from_flow,
)


class TestReynolds(unittest.TestCase):
    def setUp(self):
        self.water = LiquidLibrary().load_all().get("water")

    def test_velocity_from_flow(self):
        # 10 m3/h 通过 DN50 圆管
        q = 10.0 / 3600.0
        d = 0.05
        expected = q / (math.pi * d * d / 4)
        self.assertAlmostEqual(velocity_from_flow(q, d), expected)

    def test_reynolds_known_case_20c(self):
        # 水 20°C，DN50，流速 1 m/s：Re = 998.2 * 1 * 0.05 / 1.002e-3
        r = reynolds_number(self.water, 293.15, 0.05, 1.0)
        self.assertAlmostEqual(r.re, 998.2 * 1.0 * 0.05 / 1.002e-3)
        self.assertIs(r.regime, FlowRegime.TURBULENT)

    def test_arbitrary_temperature_also_works(self):
        r = reynolds_number(self.water, 285.15, 0.05, 1.0)
        rho = 999.7 + 0.2 * (998.2 - 999.7)
        mu = 1.307e-3 + 0.2 * (1.002e-3 - 1.307e-3)
        self.assertAlmostEqual(r.re, rho * 1.0 * 0.05 / mu)

    def test_classify_boundaries(self):
        self.assertIs(classify_regime(2299.9), FlowRegime.LAMINAR)
        self.assertIs(classify_regime(2300.0), FlowRegime.TRANSITIONAL)
        self.assertIs(classify_regime(3000.0), FlowRegime.TRANSITIONAL)
        self.assertIs(classify_regime(4000.0), FlowRegime.TRANSITIONAL)
        self.assertIs(classify_regime(4000.1), FlowRegime.TURBULENT)

    def test_reynolds_from_flow_matches_velocity_version(self):
        q = 10.0 / 3600.0
        d = 0.05
        a = reynolds_from_flow(self.water, 293.15, d, q)
        v = velocity_from_flow(q, d)
        b = reynolds_number(self.water, 293.15, d, v)
        self.assertAlmostEqual(a.re, b.re)

    def test_invalid_inputs_raise(self):
        with self.assertRaises(ValueError):
            reynolds_number(self.water, 293.15, 0.0, 1.0)
        with self.assertRaises(ValueError):
            reynolds_number(self.water, 293.15, 0.05, 0.0)
        with self.assertRaises(ValueError):
            velocity_from_flow(-1.0, 0.05)

    def test_temperature_out_of_range_raises(self):
        with self.assertRaises(ValueError):
            reynolds_number(self.water, 500.0, 0.05, 1.0)


if __name__ == "__main__":
    unittest.main()
