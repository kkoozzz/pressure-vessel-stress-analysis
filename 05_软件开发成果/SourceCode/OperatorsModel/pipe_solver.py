"""Self-contained analytical solver for the project's straight pipe example.

This is an engineering calculation solver for a thick-walled, axisymmetric
pipe under internal pressure. It uses the Lamé solution and evaluates stress
and displacement through the wall. It is useful for demonstrations, automated
checks, and comparison with CalculiX. It is intentionally limited to this
project's pipe case and is not a general finite-element solver.
"""

from __future__ import annotations

import argparse
import json
import math
from dataclasses import asdict, dataclass
from pathlib import Path
from typing import Any

from parameter_settings import ParameterSettings


@dataclass(frozen=True)
class StressPoint:
    radius_mm: float
    radial_stress_MPa: float
    hoop_stress_MPa: float
    axial_stress_MPa: float
    displacement_mm: float
    von_mises_stress_MPa: float


@dataclass(frozen=True)
class PipeAnalysisResult:
    solver: str
    project_id: str
    pressure_MPa: float
    inner_radius_mm: float
    outer_radius_mm: float
    closed_ends: bool
    points: tuple[StressPoint, ...]
    max_von_mises_stress_MPa: float
    max_displacement_mm: float
    allowable_stress_MPa: float
    safety_factor: float

    def to_dict(self) -> dict[str, Any]:
        result = asdict(self)
        result["points"] = [asdict(point) for point in self.points]
        return result

    def save(self, path: str | Path) -> None:
        target = Path(path)
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(json.dumps(self.to_dict(), ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


class PipePressureSolver:
    """Lamé thick-wall solver for a pipe with zero external pressure."""

    def __init__(self, settings: ParameterSettings, *, closed_ends: bool = True, samples: int = 21):
        if samples < 2:
            raise ValueError("samples must be at least 2")
        self.settings = settings
        self.closed_ends = closed_ends
        self.samples = samples
        model = settings.config["model"]
        self.outer_radius = float(model["outer_diameter_mm"]) / 2.0
        self.wall_thickness = float(model["wall_thickness_mm"])
        self.inner_radius = self.outer_radius - self.wall_thickness
        self.pressure = float(settings.active_load_case()["internal_pressure_MPa"])
        material = settings.config["material"]
        self.elastic_modulus = float(material["elastic_modulus_MPa"])
        self.poisson_ratio = float(material["poisson_ratio"])
        self.allowable_stress = float(material["allowable_stress_MPa"])
        if self.inner_radius <= 0:
            raise ValueError("wall thickness must be less than the outer radius")

        denominator = self.outer_radius**2 - self.inner_radius**2
        self.lame_A = self.pressure * self.inner_radius**2 / denominator
        self.lame_B = self.pressure * self.inner_radius**2 * self.outer_radius**2 / denominator

    @classmethod
    def from_file(cls, path: str | Path, **kwargs: Any) -> "PipePressureSolver":
        return cls(ParameterSettings.from_file(path), **kwargs)

    @staticmethod
    def _von_mises(radial: float, hoop: float, axial: float) -> float:
        return math.sqrt(((hoop - radial) ** 2 + (radial - axial) ** 2 + (axial - hoop) ** 2) / 2.0)

    def _point(self, radius: float) -> StressPoint:
        radial = self.lame_A - self.lame_B / radius**2
        hoop = self.lame_A + self.lame_B / radius**2
        axial = self.lame_A if self.closed_ends else 0.0

        # The displacement expression follows 3D Hooke's law. For a closed
        # pipe, the pressure end load gives the constant axial stress A.
        # For an open-ended pipe, the plane-stress form is used.
        if self.closed_ends:
            displacement = ((1 - 2 * self.poisson_ratio) * self.lame_A * radius
                            + (1 + self.poisson_ratio) * self.lame_B / radius) / self.elastic_modulus
        else:
            displacement = ((1 + self.poisson_ratio)
                            * (self.lame_A * radius + (1 - 2 * self.poisson_ratio) * self.lame_B / radius)
                            / self.elastic_modulus)
        return StressPoint(radius, radial, hoop, axial, displacement,
                           self._von_mises(radial, hoop, axial))

    def solve(self) -> PipeAnalysisResult:
        step = (self.outer_radius - self.inner_radius) / (self.samples - 1)
        points = tuple(self._point(self.inner_radius + index * step) for index in range(self.samples))
        max_vm_point = max(points, key=lambda point: point.von_mises_stress_MPa)
        max_u_point = max(points, key=lambda point: point.displacement_mm)
        return PipeAnalysisResult(
            solver="PipePressureSolver-Lame",
            project_id=self.settings.config["project"]["project_id"],
            pressure_MPa=self.pressure,
            inner_radius_mm=self.inner_radius,
            outer_radius_mm=self.outer_radius,
            closed_ends=self.closed_ends,
            points=points,
            max_von_mises_stress_MPa=max_vm_point.von_mises_stress_MPa,
            max_displacement_mm=max_u_point.displacement_mm,
            allowable_stress_MPa=self.allowable_stress,
            safety_factor=self.allowable_stress / max_vm_point.von_mises_stress_MPa if max_vm_point.von_mises_stress_MPa else math.inf,
        )


def _print_result(result: PipeAnalysisResult) -> None:
    print(f"求解器：{result.solver}")
    print(f"项目：{result.project_id}")
    print(f"内压：{result.pressure_MPa:.6g} MPa")
    print(f"内半径：{result.inner_radius_mm:.6g} mm，外半径：{result.outer_radius_mm:.6g} mm")
    print(f"最大等效应力：{result.max_von_mises_stress_MPa:.6f} MPa")
    print(f"最大径向位移：{result.max_displacement_mm:.9f} mm")
    print(f"安全系数：{result.safety_factor:.6f}")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="直管内压 Lamé 简化求解器")
    parser.add_argument("config", nargs="?", default=str(Path(__file__).with_name("analysis_config.json")))
    parser.add_argument("-o", "--output", default="pipe_solver_result.json")
    parser.add_argument("--open-ends", action="store_true", help="按开口管计算轴向应力")
    parser.add_argument("--samples", type=int, default=21)
    args = parser.parse_args(argv)
    try:
        solver = PipePressureSolver.from_file(args.config, closed_ends=not args.open_ends, samples=args.samples)
        result = solver.solve()
        result.save(args.output)
        _print_result(result)
        print(f"结果已保存：{Path(args.output).resolve()}")
        return 0
    except (OSError, ValueError, json.JSONDecodeError) as exc:
        print(f"错误：{exc}")
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
