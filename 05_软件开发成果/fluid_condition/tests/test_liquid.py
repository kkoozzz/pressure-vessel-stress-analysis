import unittest

from fluid.liquid import LiquidLibrary


class TestLiquidLibrary(unittest.TestCase):
    def setUp(self):
        self.library = LiquidLibrary().load_all()
        self.water = self.library.get("water")

    def test_exact_point_20c(self):
        t = 293.15
        self.assertAlmostEqual(self.water.density(t), 998.2)
        self.assertAlmostEqual(self.water.viscosity(t), 1.002e-3)

    def test_interpolated_point_25c(self):
        t = 298.15
        self.assertAlmostEqual(self.water.density(t), (998.2 + 995.7) / 2)
        self.assertAlmostEqual(self.water.viscosity(t), (1.002e-3 + 7.977e-4) / 2)

    def test_arbitrary_temperature_inside_range(self):
        # 285.15 K (12 °C) 不在表格采样点上，但落在 283.15~293.15 之间，应插值出结果
        t = 285.15
        self.assertAlmostEqual(self.water.density(t), 999.7 + 0.2 * (998.2 - 999.7))
        self.assertAlmostEqual(self.water.viscosity(t), 1.307e-3 + 0.2 * (1.002e-3 - 1.307e-3))

    def test_kinematic_viscosity_is_mu_over_rho(self):
        t = 293.15
        self.assertAlmostEqual(
            self.water.kinematic_viscosity(t),
            self.water.viscosity(t) / self.water.density(t),
        )

    def test_temperature_out_of_range_raises(self):
        with self.assertRaises(ValueError):
            self.water.density(20.0)  # 20 K 不是 20 °C，超出范围必须报错

    def test_unknown_liquid_raises(self):
        with self.assertRaises(KeyError):
            self.library.get("oil")


if __name__ == "__main__":
    unittest.main()
