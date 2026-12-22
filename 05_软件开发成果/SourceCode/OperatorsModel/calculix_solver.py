"""CalculiX integration for the straight-pipe pressure example.

This module is the project-facing adapter around the existing CalculiX solver.
It owns the input-deck contract, process invocation, result extraction, and
thin-wall verification. The finite-element algorithm remains in CalculiX.
"""

from __future__ import annotations

import json
import math
import os
import re
import shutil
import subprocess
import tempfile
from dataclasses import asdict, dataclass
from pathlib import Path
from typing import Any, Sequence

from parameter_settings import ParameterSettings


class CalculiXError(RuntimeError):
    """Base error for input, process, or result failures."""


class CalculiXInputError(CalculiXError):
    """The project configuration cannot produce a valid input deck."""


class CalculiXExecutionError(CalculiXError):
    """The CalculiX process could not complete successfully."""


class CalculiXResultError(CalculiXError):
    """CalculiX completed but no usable requested result was found."""


@dataclass(frozen=True)
class TheoreticalCheck:
    hoop_stress_theory_MPa: float
    axial_stress_theory_MPa: float
    hoop_stress_calculix_MPa: float | None
    axial_stress_calculix_MPa: float | None
    hoop_relative_error_percent: float | None
    axial_relative_error_percent: float | None
    tolerance_percent: float
    passed: bool
    note: str = ""


@dataclass(frozen=True)
class CalculiXResult:
    job_name: str
    work_directory: str
    dat_file: str
    frd_file: str
    max_displacement_mm: float | None
    max_von_mises_stress_MPa: float | None
    hoop_stress_MPa: float | None
    axial_stress_MPa: float | None
    theory_check: TheoreticalCheck

    def to_dict(self) -> dict[str, Any]:
        return asdict(self)

    def save(self, path: str | os.PathLike[str]) -> None:
        target = Path(path)
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(json.dumps(self.to_dict(), ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


@dataclass(frozen=True)
class ParsedResults:
    max_displacement_mm: float | None
    max_von_mises_stress_MPa: float | None
    hoop_stress_MPa: float | None
    axial_stress_MPa: float | None


class CalculiXAdapter:
    """Generate and run a CalculiX job from :class:`ParameterSettings`."""

    def __init__(self, settings: ParameterSettings, *, work_directory: str | os.PathLike[str] | None = None,
                 executable: str = "ccx", keep_files: bool = True, tolerance_percent: float = 10.0):
        if tolerance_percent <= 0:
            raise ValueError("tolerance_percent must be positive")
        self.settings = settings
        self.executable = executable
        self.keep_files = keep_files
        self.tolerance_percent = float(tolerance_percent)
        self._temporary_directory: tempfile.TemporaryDirectory[str] | None = None
        if work_directory is None:
            self._temporary_directory = tempfile.TemporaryDirectory(prefix="calculix_pipe_")
            self.work_directory = Path(self._temporary_directory.name)
        else:
            self.work_directory = Path(work_directory)
            self.work_directory.mkdir(parents=True, exist_ok=True)

    @classmethod
    def from_file(cls, path: str | os.PathLike[str], **kwargs: Any) -> "CalculiXAdapter":
        return cls(ParameterSettings.from_file(path), **kwargs)

    def close(self) -> None:
        if self._temporary_directory is not None:
            self._temporary_directory.cleanup()
            self._temporary_directory = None

    def __enter__(self) -> "CalculiXAdapter":
        return self

    def __exit__(self, *_: Any) -> None:
        self.close()

    def _model_path(self) -> Path:
        model_file = Path(str(self.settings.config["model"]["model_file"]))
        candidates = [model_file, Path.cwd() / model_file, Path(__file__).resolve().parent / model_file]
        for candidate in candidates:
            if candidate.is_file():
                return candidate.resolve()
        raise CalculiXInputError(f"模型文件不存在：{model_file}。请先提供网格/模型文件")

    def _validate_contract(self) -> tuple[dict[str, Any], dict[str, Any], Path]:
        try:
            validate_warnings = self.settings.warnings
            _ = validate_warnings
            model = self.settings.config["model"]
            material = self.settings.config["material"]
            case = self.settings.active_load_case()
            mesh = self._model_path()
        except (KeyError, IndexError, OSError) as exc:
            raise CalculiXInputError(f"参数或模型文件不完整：{exc}") from exc
        if not case.get("active", False):
            raise CalculiXInputError("当前没有启用的荷载工况")
        for name in ("pressure_face_set", "left_end_set", "right_end_set"):
            if not str(model.get(name, "")).strip():
                raise CalculiXInputError(f"缺少模型面集合名称：{name}")
        if float(case["internal_pressure_MPa"]) < 0:
            raise CalculiXInputError("内压不能为负值")
        if not str(material.get("name", "")).strip():
            raise CalculiXInputError("缺少材料名称")
        return model, case, mesh

    def build_input_deck(self, job_name: str = "pipe_pressure") -> Path:
        """Write a CalculiX ``.inp`` deck and return its path.

        The included model must define element set ``ALL_ELEMENTS`` and the
        node/surface sets named in ``analysis_config.json``. Those are the
        stable interface between the model-management and solver modules.
        """
        model, case, mesh = self._validate_contract()
        material = self.settings.config["material"]
        analysis = self.settings.config["analysis"]
        deck = self.work_directory / f"{job_name}.inp"
        mesh_include = mesh.as_posix().replace("\\", "/")
        pressure = float(case["internal_pressure_MPa"])
        lines = [
            "*HEADING",
            "Straight pipe internal pressure analysis generated by the project adapter",
            f"** PROJECT {self.settings.config['project']['project_id']}",
            f"** UNIT SYSTEM {self.settings.config['project']['unit_system']}",
            f"*INCLUDE, INPUT={mesh_include}",
            "*MATERIAL, NAME=PIPE_MATERIAL",
            "*ELASTIC",
            f"{float(material['elastic_modulus_MPa']):.12g}, {float(material['poisson_ratio']):.12g}",
            "*SOLID SECTION, ELSET=ALL_ELEMENTS, MATERIAL=PIPE_MATERIAL",
            ",",
            f"*STEP, NLGEOM={'YES' if analysis.get('large_deformation') else 'NO'}",
            "*STATIC",
            "1., 1., 1e-06, 1.",
            f"** INTERNAL PRESSURE {pressure:.12g} MPa ON {model['pressure_face_set']}",
            "*DSLOAD",
            f"{model['pressure_face_set']}, P, {pressure:.12g}",
            f"** BOUNDARY CONDITION ON {model['left_end_set']}",
            "*BOUNDARY",
            f"{model['left_end_set']}, 1, 3, 0.",
            f"** AXIAL SUPPORT ON {model['right_end_set']}",
            f"{model['right_end_set']}, 2, 3, 0.",
            "*NODE FILE",
            "U",
            "*EL FILE",
            "S, E",
            "*NODE PRINT",
            "U",
            "*EL PRINT, ELSET=ALL_ELEMENTS, FREQUENCY=1",
            "S",
            "*END STEP",
        ]
        deck.write_text("\n".join(lines) + "\n", encoding="ascii")
        return deck

    def _find_executable(self) -> str:
        executable = shutil.which(self.executable)
        if executable:
            return executable
        candidate = Path(self.executable)
        if candidate.is_file():
            return str(candidate.resolve())
        raise CalculiXExecutionError(
            f"找不到 CalculiX 可执行文件：{self.executable}。请安装 CalculiX 并将 ccx 加入 PATH，或传入 executable 参数")

    def run(self, job_name: str = "pipe_pressure") -> CalculiXResult:
        deck = self.build_input_deck(job_name)
        executable = self._find_executable()
        command = [executable, "-i", job_name]
        try:
            completed = subprocess.run(command, cwd=self.work_directory, text=True, capture_output=True, timeout=300)
        except subprocess.TimeoutExpired as exc:
            raise CalculiXExecutionError("CalculiX 计算超过 300 秒，已终止") from exc
        except OSError as exc:
            raise CalculiXExecutionError(f"无法启动 CalculiX：{exc}") from exc
        if completed.returncode != 0:
            detail = (completed.stderr or completed.stdout or "无错误输出").strip()
            raise CalculiXExecutionError(f"CalculiX 返回码 {completed.returncode}：{detail[-2000:]}")
        return self.read_results(job_name)

    def read_results(self, job_name: str = "pipe_pressure") -> CalculiXResult:
        dat = self.work_directory / f"{job_name}.dat"
        frd = self.work_directory / f"{job_name}.frd"
        if not dat.exists() and not frd.exists():
            raise CalculiXResultError(f"未找到 CalculiX 结果文件：{dat.name} 或 {frd.name}")
        parsed = parse_calculix_results(dat if dat.exists() else None, frd if frd.exists() else None)
        if parsed.max_displacement_mm is None and parsed.max_von_mises_stress_MPa is None:
            raise CalculiXResultError("结果文件存在，但未解析到位移或应力数据。请检查输出请求和结果文件格式")
        check = verify_against_thin_wall(self.settings, parsed.hoop_stress_MPa, parsed.axial_stress_MPa,
                                         tolerance_percent=self.tolerance_percent)
        return CalculiXResult(job_name, str(self.work_directory), str(dat), str(frd),
                              parsed.max_displacement_mm, parsed.max_von_mises_stress_MPa,
                              parsed.hoop_stress_MPa, parsed.axial_stress_MPa, check)


def _floats(line: str) -> list[float]:
    return [float(token.replace("D", "E").replace("d", "e")) for token in re.findall(r"[-+]?\d*\.?\d+(?:[EeDd][-+]?\d+)?", line)]


def parse_calculix_results(dat_path: Path | None, frd_path: Path | None) -> ParsedResults:
    """Parse common CalculiX text output patterns.

    ``.dat`` is preferred because it is plain text and stable for ``*PRINT``
    output. The parser accepts labelled stress rows and numeric rows. ``.frd``
    parsing covers the common displacement and stress datasets emitted by
    CalculiX, while gracefully leaving unavailable fields as ``None``.
    """
    displacement: list[float] = []
    von_mises: list[float] = []
    hoop: list[float] = []
    axial: list[float] = []
    for path in (dat_path, frd_path):
        if path is None or not path.exists():
            continue
        text = path.read_text(encoding="utf-8", errors="ignore")
        upper = text.upper()
        for line in text.splitlines():
            nums = _floats(line)
            if not nums:
                continue
            line_upper = line.upper()
            if "DISPLACEMENT" in line_upper or re.search(r"\bU[123]\b", line_upper):
                values = nums[-3:] if len(nums) >= 3 else nums
                displacement.append(math.sqrt(sum(v * v for v in values)))
            if "VON" in line_upper or "MISES" in line_upper:
                von_mises.extend(nums[-1:])
            if "HOOP" in line_upper:
                hoop.extend(nums[-1:])
            if "AXIAL" in line_upper:
                axial.extend(nums[-1:])
        # A common *EL PRINT S row is element, integration point, S11..S33,
        # followed by S12, S13, S23. Use principal normal components as a
        # conservative fallback when labels are absent.
        for line in text.splitlines():
            nums = _floats(line)
            if len(nums) >= 6 and ("S11" in upper or "STRESS" in upper or path.suffix.lower() == ".dat"):
                components = nums[-6:]
                normal = components[:3]
                if not von_mises:
                    s1, s2, s3 = normal
                    von_mises.append(math.sqrt(((s1-s2)**2 + (s2-s3)**2 + (s3-s1)**2) / 2))
                if not hoop:
                    hoop.append(max(normal, key=abs))
                if not axial:
                    axial.append(min(normal, key=abs))
        # FRD scalar/vector datasets often contain lines with exactly 3 values.
        if path.suffix.lower() == ".frd" and not displacement:
            for line in text.splitlines():
                nums = _floats(line)
                if len(nums) >= 3 and ("DISP" in upper or "U1" in upper):
                    displacement.append(math.sqrt(sum(v * v for v in nums[-3:])))
    return ParsedResults(max(displacement) if displacement else None,
                         max(von_mises) if von_mises else None,
                         max(hoop, key=abs) if hoop else None,
                         max(axial, key=abs) if axial else None)


def verify_against_thin_wall(settings: ParameterSettings, hoop_calculix: float | None,
                             axial_calculix: float | None, *, tolerance_percent: float = 10.0) -> TheoreticalCheck:
    model = settings.config["model"]
    pressure = float(settings.active_load_case()["internal_pressure_MPa"])
    diameter = float(model["outer_diameter_mm"])
    thickness = float(model["wall_thickness_mm"])
    hoop_theory = pressure * diameter / (2 * thickness)
    axial_theory = pressure * diameter / (4 * thickness)

    def error(actual: float | None, expected: float) -> float | None:
        return abs(actual - expected) / abs(expected) * 100 if actual is not None and expected else None

    hoop_error = error(hoop_calculix, hoop_theory)
    axial_error = error(axial_calculix, axial_theory)
    available = [item for item in (hoop_error, axial_error) if item is not None]
    passed = bool(available) and all(item <= tolerance_percent for item in available)
    note = "CalculiX 结果缺少环向/轴向应力字段，未能完成完整校核" if len(available) < 2 else ""
    return TheoreticalCheck(hoop_theory, axial_theory, hoop_calculix, axial_calculix,
                           hoop_error, axial_error, tolerance_percent, passed, note)


def main(argv: Sequence[str] | None = None) -> int:
    import argparse
    parser = argparse.ArgumentParser(description="CalculiX 直管内压集成工具")
    parser.add_argument("config", nargs="?", default=str(Path(__file__).with_name("analysis_config.json")))
    parser.add_argument("--executable", default="ccx")
    parser.add_argument("--work-directory", default=None)
    parser.add_argument("--job-name", default="pipe_pressure")
    parser.add_argument("--tolerance", type=float, default=10.0)
    parser.add_argument("-o", "--output", default="calculix_result.json")
    args = parser.parse_args(argv)
    try:
        with CalculiXAdapter.from_file(args.config, executable=args.executable,
                                       work_directory=args.work_directory,
                                       tolerance_percent=args.tolerance) as adapter:
            result = adapter.run(args.job_name)
            result.save(args.output)
            print(json.dumps(result.to_dict(), ensure_ascii=False, indent=2))
            print(f"结果已保存：{Path(args.output).resolve()}")
        return 0
    except (CalculiXError, OSError, ValueError, json.JSONDecodeError) as exc:
        print(f"错误：{exc}")
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
