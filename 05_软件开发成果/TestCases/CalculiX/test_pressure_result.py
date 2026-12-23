"""Tests for the structure-side PressureResult CSV integration."""

from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path


MODULE = Path(__file__).resolve().parents[2] / "SourceCode" / "OperatorsModel"
sys.path.insert(0, str(MODULE))

from calculix_solver import CalculiXAdapter, CalculiXInputError  # noqa: E402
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


if __name__ == "__main__":
    unittest.main()
