import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from fluid_pressure import FluidLibrary


class TestFluidLibrary(unittest.TestCase):
    def setUp(self):
        self.library = FluidLibrary().load_all()
        self.water = self.library.get("water")

    def test_names(self):
        self.assertEqual(
            self.library.names(),
            [
            "crude_oil",
            "diesel_0",
            "gasoline_92",
            "glycol_50",
            "heat_transfer_oil",
            "hydraulic_oil_hl46",
            "seawater",
            "water",
        ],
        )

    def test_exact_point_20c(self):
        self.assertAlmostEqual(self.water.density(20.0), 998.2)
        self.assertAlmostEqual(self.water.viscosity(20.0), 1.002e-3)
        self.assertAlmostEqual(self.water.vapor_pressure(20.0), 2.339)

    def test_interpolated_point_25c(self):
        self.assertAlmostEqual(self.water.density(25.0), (998.2 + 995.7) / 2)
        self.assertAlmostEqual(self.water.viscosity(25.0), (1.002e-3 + 7.977e-4) / 2)
        self.assertAlmostEqual(self.water.vapor_pressure(25.0), (2.339 + 4.247) / 2)

    def test_arbitrary_temperature_12c(self):
        # 12 °C 不在表格采样点上，落在 10~20 °C 之间，按 20% 比例插值
        self.assertAlmostEqual(self.water.density(12.0), 999.7 + 0.2 * (998.2 - 999.7))
        self.assertAlmostEqual(self.water.viscosity(12.0), 1.307e-3 + 0.2 * (1.002e-3 - 1.307e-3))
        self.assertAlmostEqual(self.water.vapor_pressure(12.0), 1.228 + 0.2 * (2.339 - 1.228))

    def test_kinematic_viscosity_is_mu_over_rho(self):
        self.assertAlmostEqual(
            self.water.kinematic_viscosity(20.0),
            self.water.viscosity(20.0) / self.water.density(20.0),
        )

    def test_out_of_range_raises(self):
        for method in ("density", "viscosity", "cp", "conductivity", "vapor_pressure"):
            with self.subTest(method=method):
                with self.assertRaises(ValueError):
                    getattr(self.water, method)(61.0)
                with self.assertRaises(ValueError):
                    getattr(self.water, method)(5.0)

    def test_unknown_liquid_raises(self):
        with self.assertRaises(KeyError):
            self.library.get("oil")

    def test_non_finite_temperature_raises(self):
        with self.assertRaises(ValueError):
            self.water.density(float("nan"))

    def test_missing_liquid_data_directory_or_file(self):
        with tempfile.TemporaryDirectory() as tmp:
            self.assertEqual(FluidLibrary(data_dir=tmp).load_all().names(), [])
        with tempfile.TemporaryDirectory() as tmp:
            missing = Path(tmp) / "not_exist"
            self.assertEqual(FluidLibrary(data_dir=missing).load_all().names(), [])
            with self.assertRaises(KeyError):
                FluidLibrary(data_dir=missing).load_all().get("water")


if __name__ == "__main__":
    unittest.main()
