"""Reader and validator for the fluid-to-structure PressureResult CSV.

The fluid module writes one row per pipe segment.  The structure side consumes
the net pressure ``dp_MPa`` and never guesses a value when the rows contain a
pressure gradient.  Missing or unreadable result files use ``PV-E007``.  A
present file that violates the documented input contract uses ``PV-E005``.
"""

from __future__ import annotations

import csv
import json
import math
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Iterable


PRESSURE_RESULT_FIELDS = (
    "seg", "x_m", "z_m", "v_mps", "Re", "lambda",
    "dpf_Pa", "dpm_Pa", "p_abs_MPa", "p_g_MPa", "dp_MPa",
)


class PressureResultError(RuntimeError):
    """Base class for a pressure result contract failure."""

    code = "PV-E005"

    def __init__(self, message: str):
        self.message = message
        super().__init__(f"{self.code} {message}")


class PressureResultInputError(PressureResultError):
    """A supplied pressure result violates a known input contract rule."""

    code = "PV-E005"


class PressureResultCorruptError(PressureResultError):
    """The result file is missing, unreadable, empty, or structurally damaged."""

    code = "PV-E007"


@dataclass(frozen=True)
class PressureSegment:
    """One validated row from the standard pressure table."""

    seg: int
    x_m: float
    z_m: float
    v_mps: float
    reynolds: float
    friction_factor: float
    dpf_Pa: float
    dpm_Pa: float
    p_abs_MPa: float
    p_g_MPa: float
    dp_MPa: float


@dataclass(frozen=True)
class PressureResult:
    """Validated pressure rows and metadata from the fluid calculation."""

    rows: tuple[PressureSegment, ...]
    p_ext_MPa: float
    cavitation: bool
    external_pressure: bool
    source: Path
    metadata: dict[str, Any]

    @property
    def pressure_status(self) -> str:
        """Return an explicit status suitable for a UI or integration log."""

        return "uniform" if self.is_uniform() else "nonuniform"

    def is_uniform(self, tolerance_MPa: float = 1e-9) -> bool:
        if not math.isfinite(tolerance_MPa) or tolerance_MPa < 0:
            raise ValueError("tolerance_MPa must be finite and non-negative")
        values = [row.dp_MPa for row in self.rows]
        return max(values) - min(values) <= tolerance_MPa

    def uniform_pressure_MPa(self, tolerance_MPa: float = 1e-9) -> float:
        """Return the one supported pressure, rejecting a pressure gradient."""

        if not self.is_uniform(tolerance_MPa):
            raise PressureResultInputError(
                "逐段压力映射尚未实现，当前求解器只支持均匀压力，拒绝静默平均"
            )
        return self.rows[0].dp_MPa


def _finite_number(value: Any, field: str, line_number: int) -> float:
    try:
        number = float(value)
    except (TypeError, ValueError) as exc:
        raise PressureResultInputError(
            f"PressureResult line {line_number} field {field} must be numeric"
        ) from exc
    if not math.isfinite(number):
        raise PressureResultInputError(
            f"PressureResult line {line_number} field {field} must be finite"
        )
    return number


def _metadata_for(path: Path, metadata_path: str | Path | None) -> tuple[dict[str, Any], Path]:
    candidate = Path(metadata_path) if metadata_path is not None else path.with_suffix(".json")
    try:
        metadata = json.loads(candidate.read_text(encoding="utf-8"))
    except FileNotFoundError as exc:
        raise PressureResultInputError(
            f"PressureResult metadata is required for p_ext_MPa: {candidate}"
        ) from exc
    except (OSError, UnicodeError, json.JSONDecodeError) as exc:
        raise PressureResultCorruptError(
            f"PressureResult metadata cannot be read: {candidate}"
        ) from exc
    if not isinstance(metadata, dict):
        raise PressureResultInputError("PressureResult metadata must be a JSON object")
    return metadata, candidate


def _external_pressure(metadata: dict[str, Any]) -> float:
    value = metadata.get("p_ext_MPa")
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        raise PressureResultInputError("PressureResult metadata p_ext_MPa must be numeric in MPa")
    result = float(value)
    if not math.isfinite(result) or result < 0:
        raise PressureResultInputError("PressureResult metadata p_ext_MPa must be finite and non-negative")
    units = metadata.get("units")
    if units is not None:
        if not isinstance(units, dict) or units.get("pressure") != "MPa":
            raise PressureResultInputError("PressureResult metadata pressure unit must be MPa")
    return result


def _read_rows(path: Path) -> list[PressureSegment]:
    try:
        stream = path.open("r", encoding="utf-8-sig", newline="")
    except FileNotFoundError as exc:
        raise PressureResultCorruptError(f"PressureResult file is missing: {path}") from exc
    except (OSError, UnicodeError) as exc:
        raise PressureResultCorruptError(f"PressureResult file cannot be read: {path}") from exc

    try:
        with stream:
            reader = csv.DictReader(stream)
            if reader.fieldnames != list(PRESSURE_RESULT_FIELDS):
                raise PressureResultInputError(
                    f"PressureResult must contain exactly 11 fields: {list(PRESSURE_RESULT_FIELDS)}"
                )
            rows: list[PressureSegment] = []
            for line_number, raw in enumerate(reader, start=2):
                if None in raw or any(value is None or not value.strip() for value in raw.values()):
                    raise PressureResultInputError(
                        f"PressureResult line {line_number} has missing fields"
                    )
                values = {
                    field: _finite_number(raw[field], field, line_number)
                    for field in PRESSURE_RESULT_FIELDS
                }
                segment = values["seg"]
                if segment != int(segment) or segment < 0:
                    raise PressureResultInputError(
                        f"PressureResult line {line_number} seg must be a non-negative integer"
                    )
                if values["v_mps"] < 0 or values["Re"] < 0:
                    raise PressureResultInputError(
                        f"PressureResult line {line_number} velocity and Re must be non-negative"
                    )
                if values["lambda"] < 0 or values["dpf_Pa"] < 0 or values["dpm_Pa"] < 0:
                    raise PressureResultInputError(
                        f"PressureResult line {line_number} loss fields must be non-negative"
                    )
                rows.append(PressureSegment(
                    int(segment), values["x_m"], values["z_m"], values["v_mps"],
                    values["Re"], values["lambda"], values["dpf_Pa"], values["dpm_Pa"],
                    values["p_abs_MPa"], values["p_g_MPa"], values["dp_MPa"],
                ))
    except csv.Error as exc:
        raise PressureResultCorruptError(f"PressureResult CSV is malformed: {path}") from exc

    if not rows:
        raise PressureResultCorruptError(f"PressureResult contains no data rows: {path}")
    segments = [row.seg for row in rows]
    if segments != list(range(len(rows))):
        raise PressureResultInputError("PressureResult seg values must start at zero and be contiguous")
    positions = [row.x_m for row in rows]
    if any(right <= left for left, right in zip(positions, positions[1:])):
        raise PressureResultInputError("PressureResult x_m values must increase strictly")
    return rows


def read_pressure_result(
    path: str | Path,
    *,
    metadata_path: str | Path | None = None,
    tolerance_MPa: float = 1e-9,
) -> PressureResult:
    """Read and validate the standard 11-column PressureResult CSV.

    ``metadata_path`` defaults to a JSON sidecar with the same stem.  The
    sidecar supplies ``p_ext_MPa`` and the two warning flags.  Pressure
    relations are checked before the result is exposed to the solver.
    """

    csv_path = Path(path)
    if not math.isfinite(tolerance_MPa) or tolerance_MPa < 0:
        raise ValueError("tolerance_MPa must be finite and non-negative")
    metadata, _ = _metadata_for(csv_path, metadata_path)
    p_ext = _external_pressure(metadata)
    rows = _read_rows(csv_path)
    for row in rows:
        if abs(row.p_abs_MPa - (row.p_g_MPa + p_ext)) > tolerance_MPa:
            raise PressureResultInputError(
                f"PressureResult segment {row.seg} violates p_abs_MPa = p_g_MPa + p_ext_MPa"
            )
        if abs(row.dp_MPa - (row.p_abs_MPa - p_ext)) > tolerance_MPa:
            raise PressureResultInputError(
                f"PressureResult segment {row.seg} violates dp_MPa = p_abs_MPa - p_ext_MPa"
            )
        if row.dp_MPa < 0:
            raise PressureResultInputError(
                f"PressureResult segment {row.seg} has negative net pressure"
            )
    return PressureResult(
        rows=tuple(rows),
        p_ext_MPa=p_ext,
        cavitation=bool(metadata.get("cavitation", False)),
        external_pressure=bool(metadata.get("external_pressure", False)),
        source=csv_path,
        metadata=metadata,
    )


__all__ = [
    "PRESSURE_RESULT_FIELDS", "PressureResult", "PressureSegment",
    "PressureResultError", "PressureResultInputError", "PressureResultCorruptError",
    "read_pressure_result",
]
