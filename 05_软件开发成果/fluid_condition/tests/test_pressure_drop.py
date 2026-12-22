import math
import unittest

from fluid.liquid import LiquidLibrary
from fluid.pressure_drop import (
    TransitionZoneError,
    colebrook_friction_factor,
    friction_factor,
    pressure_drop,
    pressure_drop_from_flow,
)
from fluid.reynolds import FlowRegime, velocity_from_flow


class TestPressureDrop(unittest.TestCase):
    def setUp(self):
        self.water = LiquidLibrary().load_all().get("water")

    def test_laminar_hand_calculation(self):
        # 水 20°C，D=10 mm，v=0.05 m/s，L=1 m，光滑管，K=0
        # Re = 998.2*0.05*0.01/1.002e-3 = 498.1 < 2300 -> 层流
        d, v, length = 0.01, 0.05, 1.0
        rho, mu = 998.2, 1.002e-3
        re = rho * v * d / mu
        f = 64.0 / re
        q = 0.5 * rho * v * v
        expected_friction = f * (length / d) * q

        r = pressure_drop(self.water, 293.15, d, length, v)
        self.assertIs(r.regime, FlowRegime.LAMINAR)
        self.assertAlmostEqual(r.re, re, places=6)
        self.assertAlmostEqual(r.friction_factor, f, places=10)
        self.assertAlmostEqual(r.dynamic_pressure, q, places=10)
        self.assertAlmostEqual(r.friction_drop, expected_friction, places=8)
        self.assertEqual(r.local_drop, 0.0)
        self.assertAlmostEqual(r.total_drop, expected_friction, places=8)

    def test_colebrook_residual_is_zero(self):
        # 解出来的 f 必须满足 Colebrook 方程本身
        re, rel = 1.0e5, 0.001
        f = colebrook_friction_factor(re, rel)
        residual = 1.0 / math.sqrt(f) + 2.0 * math.log10(
            rel / 3.7 + 2.51 / (re * math.sqrt(f))
        )
        self.assertLess(abs(residual), 1e-9)

    def test_turbulent_swamee_jain_agreement(self):
        # Colebrook 解与 Swamee-Jain 显式近似应在 1.5% 以内
        re, rel = 1.0e5, 0.001
        f = colebrook_friction_factor(re, rel)
        f_sj = 0.25 / math.log10(rel / 3.7 + 5.74 / re ** 0.9) ** 2
        self.assertLess(abs(f - f_sj) / f, 0.015)

    def test_total_is_friction_plus_local_and_scales(self):
        kw = dict(temperature=293.15, diameter=0.05, length=50.0, velocity=1.4147)
        base = pressure_drop(self.water, roughness=0.045e-3, local_coefficient=0.0, **kw)
        with_local = pressure_drop(self.water, roughness=0.045e-3, local_coefficient=5.0, **kw)
        longer = pressure_drop(self.water, roughness=0.045e-3, local_coefficient=0.0, **{**kw, "length": 100.0})

        self.assertAlmostEqual(with_local.total_drop, with_local.friction_drop + with_local.local_drop)
        self.assertAlmostEqual(with_local.local_drop, 5.0 * with_local.dynamic_pressure)
        self.assertAlmostEqual(longer.friction_drop, 2.0 * base.friction_drop)

    def test_transition_zone_policy(self):
        # 选一个 Re 恰好在过渡区的流速
        rho, mu = self.water.density(293.15), self.water.viscosity(293.15)
        v = 3000.0 * mu / (rho * 0.05)  # Re = 3000
        with self.assertRaises(TransitionZoneError):
            pressure_drop(self.water, 293.15, 0.05, 1.0, v)
        r_lam = pressure_drop(self.water, 293.15, 0.05, 1.0, v, transition_policy="laminar")
        r_turb = pressure_drop(self.water, 293.15, 0.05, 1.0, v, transition_policy="turbulent")
        self.assertIs(r_lam.regime, FlowRegime.TRANSITIONAL)
        self.assertAlmostEqual(r_lam.friction_factor, 64.0 / 3000.0)
        self.assertAlmostEqual(
            r_turb.friction_factor, colebrook_friction_factor(r_turb.re, 0.0)
        )

    def test_invalid_inputs_raise(self):
        bad = [
            dict(temperature=293.15, diameter=0.05, length=-1.0, velocity=1.0),
            dict(temperature=293.15, diameter=0.05, length=1.0, velocity=1.0, roughness=-1e-4),
            dict(temperature=293.15, diameter=0.05, length=1.0, velocity=1.0, local_coefficient=-1.0),
            dict(temperature=293.15, diameter=0.05, length=1.0, velocity=1.0, roughness=0.06),
            dict(temperature=293.15, diameter=0.05, length=1.0, velocity=1.0, transition_policy="whatever"),
        ]
        for kwargs in bad:
            with self.subTest(kwargs=kwargs):
                with self.assertRaises(ValueError):
                    pressure_drop(self.water, **kwargs)

    def test_from_flow_matches_velocity_version(self):
        q = 10.0 / 3600.0
        d = 0.05
        v = velocity_from_flow(q, d)
        a = pressure_drop_from_flow(
            self.water, 293.15, d, 50.0, q, roughness=0.045e-3, local_coefficient=5.0
        )
        b = pressure_drop(
            self.water, 293.15, d, 50.0, v, roughness=0.045e-3, local_coefficient=5.0
        )
        self.assertAlmostEqual(a.total_drop, b.total_drop)


if __name__ == "__main__":
    unittest.main()
