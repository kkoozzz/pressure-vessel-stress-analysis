import json
import math
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from fluid_pressure import DATA_DIR, FluidLibrary

EXPECTED_IDS = {
    "water",
    "glycol_50",
    "hydraulic_oil_hl46",
    "diesel_0",
    "gasoline_92",
    "heat_transfer_oil",
    "seawater",
    "crude_oil",
}

PROPERTY_COLUMNS = (
    "density_kg_m3",
    "viscosity_Pa_s",
    "cp_J_kg_K",
    "conductivity_W_m_K",
    "vapor_pressure_kPa",
)


class TestLiquidsData(unittest.TestCase):
    """检查 data/liquids 下每个介质文件是否符合 v2.0 格式、单位与数据规律。"""

    def test_all_liquids_load(self):
        library = FluidLibrary().load_all()
        self.assertEqual(set(library.names()), EXPECTED_IDS)

    def test_every_file_is_well_formed(self):
        files = sorted(DATA_DIR.glob("*.json"))
        self.assertEqual({p.stem for p in files}, EXPECTED_IDS)

        for path in files:
            with self.subTest(file=path.name):
                data = json.loads(path.read_text(encoding="utf-8"))
                for key in ("id", "name", "source", "version", "temperature_range_C", "table"):
                    self.assertIn(key, data)
                self.assertEqual(path.stem, data["id"])
                self.assertTrue(data["name"].strip())
                self.assertTrue(data["source"].strip())

                table = data["table"]
                t_values = table["T_C"]
                self.assertGreaterEqual(len(t_values), 2)
                self.assertEqual(t_values, sorted(t_values))
                self.assertEqual(len(t_values), len(set(t_values)))
                self.assertEqual(data["temperature_range_C"], [t_values[0], t_values[-1]])

                for column in PROPERTY_COLUMNS:
                    self.assertIn(column, table)
                    values = table[column]
                    self.assertEqual(len(values), len(t_values), f"{column} 点数与 T_C 不一致")
                    for value in values:
                        self.assertTrue(math.isfinite(value), f"{column} 含非有限值")
                        self.assertGreater(value, 0.0, f"{column} 必须为正")

                # 饱和蒸气压随温度升高而升高
                vapor = table["vapor_pressure_kPa"]
                self.assertTrue(
                    all(b > a for a, b in zip(vapor, vapor[1:])),
                    "vapor_pressure_kPa 应随温度单调升高",
                )

    def test_every_liquid_answers_arbitrary_temperature(self):
        library = FluidLibrary().load_all()
        for liquid_id in sorted(library.names()):
            with self.subTest(liquid=liquid_id):
                liquid = library.get(liquid_id)
                mid = (liquid.t_min_c + liquid.t_max_c) / 2.0
                quarter = liquid.t_min_c * 0.75 + liquid.t_max_c * 0.25  # 非采样点
                for t in (liquid.t_min_c, quarter, mid, liquid.t_max_c):
                    self.assertGreater(liquid.density(t), 0.0)
                    self.assertGreater(liquid.viscosity(t), 0.0)
                    self.assertGreater(liquid.cp(t), 0.0)
                    self.assertGreater(liquid.conductivity(t), 0.0)
                    self.assertGreater(liquid.vapor_pressure(t), 0.0)
                with self.assertRaises(ValueError):
                    liquid.density(liquid.t_max_c + 1.0)

    def test_property_trends_with_temperature(self):
        library = FluidLibrary().load_all()
        for liquid_id in sorted(library.names()):
            with self.subTest(liquid=liquid_id):
                liquid = library.get(liquid_id)
                t0, t1, t2 = (
                    liquid.t_min_c,
                    (liquid.t_min_c + liquid.t_max_c) / 2.0,
                    liquid.t_max_c,
                )
                # 密度、粘度随温度升高而减小；蒸气压随温度升高而增大
                self.assertGreater(liquid.density(t0), liquid.density(t1))
                self.assertGreater(liquid.density(t1), liquid.density(t2))
                self.assertGreater(liquid.viscosity(t0), liquid.viscosity(t1))
                self.assertGreater(liquid.viscosity(t1), liquid.viscosity(t2))
                self.assertLess(liquid.vapor_pressure(t0), liquid.vapor_pressure(t1))
                self.assertLess(liquid.vapor_pressure(t1), liquid.vapor_pressure(t2))


if __name__ == "__main__":
    unittest.main()
