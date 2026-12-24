import csv
import io
import math
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from fluid_pressure import (
    CSV_COLUMNS,
    G,
    PressureCase,
    Segment,
    csv_filename,
    export_pressure_csv,
    solve,
)

EXPECTED_HEADER = (
    "seg,x_m,z_m,v_mps,Re,lambda,dpf_Pa,dpm_Pa,p_abs_MPa,p_g_MPa,dp_MPa"
)


class StubStructuralCsvReader:
    """模拟第 4 项结构侧：只读取 dp_MPa 作为压力载荷。"""

    def load(self, path: Path):
        with path.open(encoding="utf-8", newline="") as f:
            reader = csv.DictReader(f)
            self.header = ",".join(reader.fieldnames)
            self.rows = [
                {
                    "seg": int(row["seg"]),
                    "x_m": float(row["x_m"]),
                    "z_m": float(row["z_m"]),
                    "dp_MPa": float(row["dp_MPa"]),
                }
                for row in reader
            ]
        return self


class TestContractCsv(unittest.TestCase):
    def setUp(self):
        self.result = solve(PressureCase(case_id="CASE-001", zeta=5.0))

    def test_csv_columns_constant_and_header_exact(self):
        self.assertEqual(",".join(CSV_COLUMNS), EXPECTED_HEADER)
        text = self.result.to_csv()
        first_line = text.splitlines()[0]
        self.assertEqual(first_line, EXPECTED_HEADER)

    def test_contract_rows_match_header_and_units(self):
        rows = self.result.to_contract_rows()
        self.assertEqual(len(rows), 11)
        for i, row in enumerate(rows):
            self.assertEqual(tuple(row.keys()), CSV_COLUMNS)
            self.assertEqual(row["seg"], i)
            self.assertAlmostEqual(row["v_mps"], self.result.velocity_m_s)
            self.assertAlmostEqual(row["Re"], self.result.reynolds)
            self.assertAlmostEqual(row["lambda"], self.result.friction_factor)
            for value in row.values():
                self.assertTrue(math.isfinite(value))
        self.assertEqual(rows[0]["dpf_Pa"], 0.0)
        self.assertEqual(rows[0]["dpm_Pa"], 0.0)
        self.assertAlmostEqual(sum(r["dpf_Pa"] for r in rows), self.result.friction_drop_mpa * 1e6, places=6)
        self.assertAlmostEqual(sum(r["dpm_Pa"] for r in rows), self.result.local_drop_mpa * 1e6, places=6)

    def test_csv_round_trip_and_structural_side_reads_dp_only(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = export_pressure_csv(self.result, job="CASE-001", out_dir=tmp)
            self.assertEqual(path.name, "pressure_CASE-001.csv")
            self.assertTrue(path.exists())

            stub = StubStructuralCsvReader().load(path)
            self.assertEqual(stub.header, EXPECTED_HEADER)
            self.assertEqual([row["seg"] for row in stub.rows], list(range(11)))
            self.assertAlmostEqual(stub.rows[0]["x_m"], 0.0)
            self.assertAlmostEqual(stub.rows[-1]["x_m"], 50.0)
            # 结构载荷来自 dp_MPa，不是 p_abs_MPa
            p_ext_mpa = self.result.p_ext_kpa / 1000.0
            for row, parsed in zip(self.result.to_contract_rows(), stub.rows):
                self.assertAlmostEqual(parsed["dp_MPa"], row["dp_MPa"])
                self.assertAlmostEqual(parsed["dp_MPa"], row["p_abs_MPa"] - p_ext_mpa)
                self.assertNotAlmostEqual(parsed["dp_MPa"], row["p_abs_MPa"])

    def test_default_job_name_uses_case_id(self):
        r = solve(PressureCase(case_id="job-42", zeta=5.0))
        with tempfile.TemporaryDirectory() as tmp:
            path = export_pressure_csv(r, out_dir=tmp)
            self.assertEqual(path.name, "pressure_job-42.csv")

    def test_invalid_job_name_rejected(self):
        for job in ("", "  ", "a/b", "..", "x\\y"):
            with self.subTest(job=job):
                with self.assertRaises(ValueError):
                    csv_filename(job)

    def test_p_ext_change_keeps_load_column_and_shifts_abs_pressure(self):
        base = solve(PressureCase(zeta=5.0))
        changed = solve(PressureCase(zeta=5.0, p_ext_kpa=90.0))
        shift_mpa = (101.325 - 90.0) / 1000.0
        for a, b in zip(base.to_contract_rows(), changed.to_contract_rows()):
            self.assertAlmostEqual(a["dp_MPa"], b["dp_MPa"], places=12)
            self.assertAlmostEqual(a["p_g_MPa"], b["p_g_MPa"], places=12)
            self.assertAlmostEqual(a["p_abs_MPa"] - b["p_abs_MPa"], shift_mpa, places=9)

    def test_segment_rows_carry_per_segment_losses_and_elevation(self):
        r = solve(
            PressureCase(
                zeta=0.0,
                segments=(
                    Segment("直管段", 20.0, zeta=0.5, z_m=1.5),
                    Segment("弯头阀段", 30.0, zeta=1.5, z_m=3.0),
                ),
            )
        )
        rows = r.to_contract_rows()
        self.assertEqual([row["seg"] for row in rows], [0, 1, 2])
        self.assertEqual([row["x_m"] for row in rows], [0.0, 20.0, 50.0])
        self.assertEqual([row["z_m"] for row in rows], [0.0, 1.5, 3.0])
        self.assertGreater(rows[1]["dpf_Pa"], 0.0)
        self.assertGreater(rows[1]["dpm_Pa"], 0.0)
        # v2.2 起 z_m 参与压力计算：相邻节点压力差 = 本段沿程+局部压降 + ρgΔz
        lift_pa = r.density_kg_m3 * G * 1.5
        self.assertAlmostEqual(
            rows[1]["dpf_Pa"] + rows[1]["dpm_Pa"],
            (r.rows[0].p_g_mpa - r.rows[1].p_g_mpa) * 1e6 - lift_pa,
            places=3,
        )
        self.assertAlmostEqual(
            rows[2]["dpf_Pa"] + rows[2]["dpm_Pa"],
            (r.rows[1].p_g_mpa - r.rows[2].p_g_mpa) * 1e6 - lift_pa,
            places=3,
        )

    def test_csv_text_has_no_bom_and_ends_with_newline(self):
        text = self.result.to_csv()
        self.assertFalse(text.startswith("\ufeff"))
        self.assertTrue(text.endswith("\n"))
        parsed = list(csv.DictReader(io.StringIO(text)))
        self.assertEqual(len(parsed), 11)


if __name__ == "__main__":
    unittest.main()
