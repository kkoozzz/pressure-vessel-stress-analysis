"""Tests for the structure-side PressureResult CSV integration."""

from __future__ import annotations

import json
import os
import sys
import tempfile
import unittest
from pathlib import Path


MODULE = Path(__file__).resolve().parents[2] / "src" / "OperatorsModel"
sys.path.insert(0, str(MODULE))

from calculix_solver import CalculiXAdapter, CalculiXInputError, _read_applied_pressure  # noqa: E402
from calculix_results import CalculiXResultError  # noqa: E402
from parameter_settings import ParameterSettings  # noqa: E402
from pressure_result import (  # noqa: E402
    PRESSURE_RESULT_FIELDS,
    PressureResultCorruptError,
    PressureResultInputError,
    read_pressure_result,
)


CONFIG = MODULE / "analysis_config.json"
CONTRACT = Path(__file__).with_name("contract")


def write_pressure_result(directory: Path, *, pressures: tuple[float, ...] = (2.0, 2.0)) -> tuple[Path, Path]:
    csv_path = directory / "pressure_job.csv"
    metadata_path = directory / "pressure_job.json"
    p_ext = 0.101325
    header = ",".join(PRESSURE_RESULT_FIELDS)
    rows = [header]
    for seg, dp in enumerate(pressures):
        p_g = dp
        p_abs = dp + p_ext
        rows.append(
            f"{seg},{seg * 10.0},0.0,0.3,145000,0.01622,73.2,92.4,"
            f"{p_abs:.9f},{p_g:.9f},{dp:.9f}"
        )
    csv_path.write_text("\n".join(rows) + "\n", encoding="utf-8")
    metadata_path.write_text(
        json.dumps({"p_ext_MPa": p_ext, "cavitation": False, "external_pressure": False}),
        encoding="utf-8",
    )
    return csv_path, metadata_path


class PressureResultReaderTests(unittest.TestCase):
    def test_valid_uniform_result_is_read_with_units_and_status(self):
        with tempfile.TemporaryDirectory() as directory:
            csv_path, metadata_path = write_pressure_result(Path(directory), pressures=(2.0, 2.0))
            result = read_pressure_result(csv_path, metadata_path=metadata_path)
            self.assertEqual(result.pressure_status, "uniform")
            self.assertEqual(result.uniform_pressure_MPa(), 2.0)
            self.assertEqual(len(result.rows), 2)

    def test_nonuniform_result_has_explicit_status_and_is_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            csv_path, metadata_path = write_pressure_result(Path(directory), pressures=(2.0, 1.8))
            result = read_pressure_result(csv_path, metadata_path=metadata_path)
            self.assertEqual(result.pressure_status, "nonuniform")
            with self.assertRaisesRegex(PressureResultInputError, "逐段压力映射尚未实现"):
                result.uniform_pressure_MPa()

    def test_wrong_header_is_pv_e005(self):
        with tempfile.TemporaryDirectory() as directory:
            csv_path, metadata_path = write_pressure_result(Path(directory))
            csv_path.write_text(csv_path.read_text().replace("seg,", "segment,", 1), encoding="utf-8")
            with self.assertRaisesRegex(PressureResultInputError, "PV-E005"):
                read_pressure_result(csv_path, metadata_path=metadata_path)

    def test_missing_result_is_pv_e007(self):
        with tempfile.TemporaryDirectory() as directory:
            metadata = Path(directory) / "pressure_job.json"
            metadata.write_text('{"p_ext_MPa": 0.101325}', encoding="utf-8")
            with self.assertRaisesRegex(PressureResultCorruptError, "PV-E007"):
                read_pressure_result(Path(directory) / "missing.csv", metadata_path=metadata)

    def test_missing_external_pressure_is_input_error(self):
        with tempfile.TemporaryDirectory() as directory:
            csv_path, metadata_path = write_pressure_result(Path(directory))
            metadata_path.unlink()
            with self.assertRaisesRegex(PressureResultInputError, "PV-E005"):
                read_pressure_result(csv_path)

    def test_pressure_relation_error_is_pv_e005(self):
        with tempfile.TemporaryDirectory() as directory:
            csv_path, metadata_path = write_pressure_result(Path(directory))
            text = csv_path.read_text(encoding="utf-8").replace(",2.000000000,", ",2.100000000,", 1)
            csv_path.write_text(text, encoding="utf-8")
            with self.assertRaisesRegex(PressureResultInputError, "PV-E005"):
                read_pressure_result(csv_path, metadata_path=metadata_path)


class PressureResultAdapterTests(unittest.TestCase):
    def test_adapter_uses_uniform_pressure_from_csv(self):
        settings = ParameterSettings.from_file(CONFIG)
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            csv_path, metadata_path = write_pressure_result(root, pressures=(2.0, 2.0))
            adapter = CalculiXAdapter(
                settings,
                work_directory=root / "runs",
                pressure_result_csv=csv_path,
                pressure_result_metadata=metadata_path,
            )
            self.assertEqual(adapter._pressure_MPa(), 2.0)

    def test_adapter_rejects_nonuniform_pressure_without_averaging(self):
        settings = ParameterSettings.from_file(CONFIG)
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            csv_path, metadata_path = write_pressure_result(root, pressures=(2.0, 1.8))
            adapter = CalculiXAdapter(
                settings,
                work_directory=root / "runs",
                pressure_result_csv=csv_path,
                pressure_result_metadata=metadata_path,
            )
            with self.assertRaisesRegex(CalculiXInputError, "逐段压力映射尚未实现"):
                adapter._pressure_MPa()

    def test_adapter_propagates_missing_pressure_result_as_pv_e007(self):
        settings = ParameterSettings.from_file(CONFIG)
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            metadata = root / "pressure_job.json"
            metadata.write_text('{"p_ext_MPa": 0.101325}', encoding="utf-8")
            adapter = CalculiXAdapter(
                settings,
                work_directory=root / "runs",
                pressure_result_csv=root / "missing.csv",
                pressure_result_metadata=metadata,
            )
            with self.assertRaisesRegex(CalculiXResultError, "PV-E007"):
                adapter._pressure_MPa()


class AppliedPressureTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.adapter = CalculiXAdapter.from_file(
            Path(__file__).with_name("dn500_closed_end.json"), work_directory=self.root,
            executable=os.environ.get("CCX_EXECUTABLE", "ccx"))
        self.case = self.adapter.settings.active_load_case()

    def profile(self, a, b):
        self.case["pressure_profile"] = {"points": [
            {"s_m": 0., "p_g_MPa": a}, {"s_m": 3., "p_g_MPa": b}]}

    def test_invalid_profile_cannot_fall_back_to_config(self):
        self.case["pressure_profile"] = {"points": []}
        with self.assertRaisesRegex(CalculiXInputError, "pressure_profile"):
            self.adapter.build_input_deck()

    def test_deck_pressure_record_distinguishes_legacy_and_corrupt_data(self):
        deck = self.adapter.build_input_deck()
        self.assertEqual(_read_applied_pressure(deck)["uniform_MPa"], 4.)
        deck.write_text("*HEADING", encoding="ascii")
        self.assertIsNone(_read_applied_pressure(deck)["uniform_MPa"])
        deck.write_text("** PV_PRESSURE_MPa pressure_result nan 2", encoding="ascii")
        with self.assertRaisesRegex(CalculiXResultError, "PV-E007"):
            _read_applied_pressure(deck)

    def test_conflicting_pressure_sources_are_rejected(self):
        self.profile(4., 2.)
        self.adapter.pressure_result_csv, self.adapter.pressure_result_metadata = write_pressure_result(self.root)
        with self.assertRaisesRegex(CalculiXInputError, "pressure_profile"):
            self.adapter.build_input_deck()

    @unittest.skipUnless(os.environ.get("CCX_EXECUTABLE"), "requires CalculiX")
    def test_REAL08_csv_overrides_config_in_both_checks_and_reread(self):
        self.adapter.pressure_result_csv, self.adapter.pressure_result_metadata = write_pressure_result(self.root)
        result = self.adapter.run()
        self.assertAlmostEqual(result.theory_check.hoop_stress_theory_MPa, 50.8)
        self.assertTrue(result.theory_check.applicable)
        self.assertTrue(result.reference_check["passed"])
        hoop = result.reference_check["metrics"][0]
        self.assertAlmostEqual(hoop["actual"], 50.038451, places=4)
        self.assertAlmostEqual(hoop["reference"], 49.820080, places=5)
        self.assertAlmostEqual(hoop["relative_error_percent"], .4383, places=4)
        self.assertEqual(result.applied_pressure["source"], "pressure_result")
        self.assertEqual(result.applied_pressure["uniform_MPa"], 2.)
        self.assertEqual(self.case["internal_pressure_MPa"], 4.)
        write_pressure_result(self.root, pressures=(3., 3.))
        reread = self.adapter.read_results(directory=Path(result.work_directory))
        self.assertEqual(reread.reference_check, result.reference_check)

    @unittest.skipUnless(os.environ.get("CCX_EXECUTABLE"), "requires CalculiX")
    def test_REAL09_variable_profile_disables_uniform_checks_only(self):
        self.profile(4., 2.)
        result = self.adapter.run()
        self.assertFalse(result.reference_check["applicable"])
        self.assertFalse(result.reference_check["passed"])
        self.assertEqual(result.reference_check["metrics"], [])
        self.assertFalse(result.theory_check.applicable)
        self.assertIsNone(result.theory_check.hoop_relative_error_percent)
        self.assertIsNone(result.theory_check.axial_stress_theory_MPa)
        self.assertIsNone(result.applied_pressure["uniform_MPa"])
        self.assertGreater(result.code_check["working_stress_MPa"], 0.)
        self.assertGreater(result.max_displacement_mm, 0.)

    @unittest.skipUnless(os.environ.get("CCX_EXECUTABLE"), "requires CalculiX")
    def test_REAL10_constant_profiles_including_zero_are_uniform(self):
        for p in (2., 0.):
            with self.subTest(pressure=p):
                self.profile(p, p)
                result = self.adapter.run()
                self.assertEqual(result.applied_pressure["source"], "pressure_profile")
                self.assertEqual(result.applied_pressure["uniform_MPa"], p)
                self.assertTrue(result.reference_check["passed"])
                self.assertAlmostEqual(result.theory_check.axial_stress_theory_MPa, 12.7 * p)
                self.assertEqual(self.case["internal_pressure_MPa"], 4.)


if __name__ == "__main__":
    unittest.main()
