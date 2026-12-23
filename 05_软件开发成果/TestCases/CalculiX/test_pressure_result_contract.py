"""Contract tests for the standard fluid-to-structure pressure CSV.

The fixture is synthetic and only checks the shared file contract. It is not
presented as a real result from member 5 or as a CalculiX integration run.
"""

from __future__ import annotations

import csv
import json
import math
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
FIXTURE = HERE / "contract" / "pressure_result_contract.csv"
METADATA = HERE / "contract" / "pressure_result_contract.json"
FIELDS = [
    "seg", "x_m", "z_m", "v_mps", "Re", "lambda",
    "dpf_Pa", "dpm_Pa", "p_abs_MPa", "p_g_MPa", "dp_MPa",
]


class PressureResultContractError(ValueError):
    """Raised when a pressure result violates the shared interface."""


def read_pressure_contract(path: Path, metadata_path: Path) -> list[dict[str, float]]:
    metadata = json.loads(metadata_path.read_text(encoding="utf-8"))
    p_ext = metadata.get("p_ext_MPa")
    if not isinstance(p_ext, (int, float)) or not math.isfinite(float(p_ext)):
        raise PressureResultContractError("p_ext_MPa must be a finite number")

    with path.open("r", encoding="utf-8-sig", newline="") as stream:
        reader = csv.DictReader(stream)
        if reader.fieldnames != FIELDS:
            raise PressureResultContractError(
                f"unexpected header: {reader.fieldnames!r}"
            )
        rows: list[dict[str, float]] = []
        for line_number, raw in enumerate(reader, start=2):
            if None in raw or any(value is None or not value.strip() for value in raw.values()):
                raise PressureResultContractError(f"missing value at line {line_number}")
            try:
                row = {field: float(raw[field]) for field in FIELDS}
            except (TypeError, ValueError) as exc:
                raise PressureResultContractError(
                    f"non-numeric value at line {line_number}"
                ) from exc
            if row["seg"] != int(row["seg"]):
                raise PressureResultContractError(f"segment is not an integer at line {line_number}")
            if not all(math.isfinite(value) for value in row.values()):
                raise PressureResultContractError(f"non-finite value at line {line_number}")
            rows.append(row)

    if not rows:
        raise PressureResultContractError("pressure result must contain rows")
    actual_segments = [int(row["seg"]) for row in rows]
    if actual_segments != list(range(len(rows))):
        raise PressureResultContractError("segments must start at zero and be contiguous")
    positions = [row["x_m"] for row in rows]
    if any(right <= left for left, right in zip(positions, positions[1:])):
        raise PressureResultContractError("x_m must increase strictly")
    for row in rows:
        if abs(row["p_abs_MPa"] - (row["p_g_MPa"] + float(p_ext))) > 1e-9:
            raise PressureResultContractError("absolute pressure does not match p_g + p_ext")
        if abs(row["dp_MPa"] - (row["p_abs_MPa"] - float(p_ext))) > 1e-9:
            raise PressureResultContractError("net pressure does not match p_abs - p_ext")
    return rows


class PressureResultContractTests(unittest.TestCase):
    def test_contract_fixture_has_canonical_header_and_rows(self):
        rows = read_pressure_contract(FIXTURE, METADATA)
        self.assertEqual(len(rows), 3)
        self.assertEqual(rows[0]["seg"], 0)
        self.assertEqual(rows[-1]["x_m"], 50.0)

    def test_pressure_relations_and_metadata_are_explicit(self):
        metadata = json.loads(METADATA.read_text(encoding="utf-8"))
        rows = read_pressure_contract(FIXTURE, METADATA)
        self.assertAlmostEqual(metadata["p_ext_MPa"], 0.101325)
        self.assertTrue(all(row["dp_MPa"] > 0 for row in rows))
        self.assertFalse(metadata["cavitation"])
        self.assertFalse(metadata["external_pressure"])

    def test_missing_column_is_rejected(self):
        text = FIXTURE.read_text(encoding="utf-8").replace(",dp_MPa", "", 1)
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "missing.csv"
            path.write_text(text, encoding="utf-8")
            with self.assertRaises(PressureResultContractError):
                read_pressure_contract(path, METADATA)

    def test_non_numeric_value_is_rejected(self):
        text = FIXTURE.read_text(encoding="utf-8").replace(",0.3,145000", ",abc,145000", 1)
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "invalid.csv"
            path.write_text(text, encoding="utf-8")
            with self.assertRaises(PressureResultContractError):
                read_pressure_contract(path, METADATA)

    def test_non_monotonic_segments_are_rejected(self):
        text = FIXTURE.read_text(encoding="utf-8").replace("1,25.0", "2,25.0", 1)
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "segments.csv"
            path.write_text(text, encoding="utf-8")
            with self.assertRaises(PressureResultContractError):
                read_pressure_contract(path, METADATA)

    def test_non_integer_segment_is_rejected(self):
        text = FIXTURE.read_text(encoding="utf-8").replace("1,25.0", "1.5,25.0", 1)
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "fractional-segment.csv"
            path.write_text(text, encoding="utf-8")
            with self.assertRaises(PressureResultContractError):
                read_pressure_contract(path, METADATA)

    def test_non_monotonic_positions_are_rejected(self):
        text = FIXTURE.read_text(encoding="utf-8").replace("2,50.0", "2,10.0", 1)
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "positions.csv"
            path.write_text(text, encoding="utf-8")
            with self.assertRaises(PressureResultContractError):
                read_pressure_contract(path, METADATA)

    def test_inconsistent_absolute_pressure_is_rejected(self):
        text = FIXTURE.read_text(encoding="utf-8").replace(
            "1.101239,0.999914,0.999914",
            "1.201239,0.999914,0.999914", 1
        )
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "pressure.csv"
            path.write_text(text, encoding="utf-8")
            with self.assertRaises(PressureResultContractError):
                read_pressure_contract(path, METADATA)

    def test_inconsistent_net_pressure_is_rejected(self):
        text = FIXTURE.read_text(encoding="utf-8").replace(
            "1.101239,0.999914,0.999914",
            "1.101239,0.999914,0.888888", 1
        )
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "pressure.csv"
            path.write_text(text, encoding="utf-8")
            with self.assertRaises(PressureResultContractError):
                read_pressure_contract(path, METADATA)
