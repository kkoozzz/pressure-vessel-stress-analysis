"""FastCAE-style parameter settings for the pipe internal-pressure example.

The module deliberately keeps the on-disk format JSON so it can be consumed by
FastCAE scripts or by the other project modules without a Python dependency.
It provides validation, derived engineering values, atomic persistence, and a
small Tkinter editor for demonstrations.
"""

from __future__ import annotations

import argparse
import copy
import json
import math
import os
import tempfile
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Iterable


class ParameterValidationError(ValueError):
    """Raised when a configuration cannot be used for a calculation."""

    def __init__(self, issues: Iterable[str]):
        self.issues = list(issues)
        super().__init__("; ".join(self.issues))


@dataclass(frozen=True)
class ParameterWarning:
    code: str
    message: str


def _number(value: Any, path: str, *, minimum: float | None = None,
            maximum: float | None = None, allow_zero: bool = False) -> float:
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        raise ValueError(f"{path} must be a number")
    result = float(value)
    if not math.isfinite(result):
        raise ValueError(f"{path} must be finite")
    if minimum is not None and (result < minimum or (not allow_zero and result == minimum)):
        op = ">=" if allow_zero else ">"
        raise ValueError(f"{path} must be {op} {minimum}")
    if maximum is not None and result > maximum:
        raise ValueError(f"{path} must be <= {maximum}")
    return result


def validate_config(config: dict[str, Any], *, strict: bool = True) -> list[ParameterWarning]:
    """Validate the complete project configuration.

    Errors raise :class:`ParameterValidationError`. Warnings are returned so
    the GUI and command line can show engineering checks without blocking a
    deliberately unusual analysis setup.
    """
    errors: list[str] = []
    warnings: list[ParameterWarning] = []

    def required_dict(path: str) -> dict[str, Any] | None:
        value: Any = config
        for part in path.split("."):
            if not isinstance(value, dict) or part not in value:
                errors.append(f"missing required field: {path}")
                return None
            value = value[part]
        if not isinstance(value, dict):
            errors.append(f"{path} must be an object")
            return None
        return value

    project = required_dict("project")
    model = required_dict("model")
    material = required_dict("material")
    analysis = required_dict("analysis")
    validation = required_dict("validation")

    if project:
        for key in ("project_id", "project_name", "unit_system"):
            if not isinstance(project.get(key), str) or not project[key].strip():
                errors.append(f"project.{key} must be a non-empty string")
        if project.get("unit_system") != "N-mm-MPa":
            warnings.append(ParameterWarning("UNIT_SYSTEM", "当前示例按 N-mm-MPa 进行计算"))

    if model:
        if not isinstance(model.get("model_file"), str) or not model["model_file"].strip():
            errors.append("model.model_file must be a non-empty string")
        if not isinstance(model.get("model_type"), str) or not model["model_type"].strip():
            errors.append("model.model_type must be a non-empty string")
        try:
            outer = _number(model.get("outer_diameter_mm"), "model.outer_diameter_mm", minimum=0)
            thickness = _number(model.get("wall_thickness_mm"), "model.wall_thickness_mm", minimum=0)
            _number(model.get("length_mm"), "model.length_mm", minimum=0)
            if thickness >= outer / 2:
                errors.append("model.wall_thickness_mm must be less than outer_diameter_mm / 2")
            elif thickness / outer > 0.1:
                warnings.append(ParameterWarning("THICK_WALL", "壁厚与外径比值大于 0.1，薄壁理论检查仅供参考"))
        except (TypeError, ValueError) as exc:
            errors.append(str(exc))
        for key in ("pressure_face_set", "left_end_set", "right_end_set"):
            if not isinstance(model.get(key), str) or not model[key].strip():
                errors.append(f"model.{key} must be a non-empty string")

    if material:
        try:
            _number(material.get("elastic_modulus_MPa"), "material.elastic_modulus_MPa", minimum=0)
            nu = _number(material.get("poisson_ratio"), "material.poisson_ratio", minimum=-1, maximum=0.5, allow_zero=True)
            if nu >= 0.5:
                errors.append("material.poisson_ratio must be less than 0.5")
            yield_strength = _number(material.get("yield_strength_MPa"), "material.yield_strength_MPa", minimum=0)
            allowable = _number(material.get("allowable_stress_MPa"), "material.allowable_stress_MPa", minimum=0)
            if allowable > yield_strength:
                warnings.append(ParameterWarning("ALLOWABLE_GT_YIELD", "许用应力高于屈服强度，请确认材料数据"))
        except (TypeError, ValueError) as exc:
            errors.append(str(exc))
        for key in ("material_id", "name"):
            if not isinstance(material.get(key), str) or not material[key].strip():
                errors.append(f"material.{key} must be a non-empty string")

    load_cases = config.get("load_cases")
    if not isinstance(load_cases, list) or not load_cases:
        errors.append("load_cases must contain at least one load case")
    else:
        active_count = 0
        for index, case in enumerate(load_cases):
            prefix = f"load_cases[{index}]"
            if not isinstance(case, dict):
                errors.append(f"{prefix} must be an object")
                continue
            if case.get("active") is True:
                active_count += 1
            for key in ("case_id", "case_name"):
                if not isinstance(case.get(key), str) or not case[key].strip():
                    errors.append(f"{prefix}.{key} must be a non-empty string")
            try:
                _number(case.get("internal_pressure_MPa"), f"{prefix}.internal_pressure_MPa", minimum=0, allow_zero=True)
            except (TypeError, ValueError) as exc:
                errors.append(str(exc))
            if not isinstance(case.get("pressure_faces"), list) or not case["pressure_faces"]:
                errors.append(f"{prefix}.pressure_faces must contain at least one face set")
            pressure_end_faces = case.get("pressure_end_faces")
            if pressure_end_faces is not None:
                if not isinstance(pressure_end_faces, list) or not pressure_end_faces:
                    errors.append(f"{prefix}.pressure_end_faces must contain at least one face set when provided")
                elif any(not isinstance(face, str) or not face.strip() for face in pressure_end_faces):
                    errors.append(f"{prefix}.pressure_end_faces entries must be non-empty strings")
            bcs = case.get("boundary_conditions")
            if not isinstance(bcs, list) or (not bcs and case.get('boundary_mode') != 'closed_end_reference'):
                errors.append(f"{prefix}.boundary_conditions must contain at least one condition")
            else:
                for bc_index, bc in enumerate(bcs):
                    bcp = f"{prefix}.boundary_conditions[{bc_index}]"
                    if not isinstance(bc, dict):
                        errors.append(f"{bcp} must be an object")
                        continue
                    for key in ("bc_id", "target_set", "type"):
                        if not isinstance(bc.get(key), str) or not bc[key].strip():
                            errors.append(f"{bcp}.{key} must be a non-empty string")
                    if bc.get("type") == "displacement":
                        for direction in ("ux_mm", "uy_mm", "uz_mm"):
                            value = bc.get(direction)
                            if value is not None:
                                try:
                                    _number(value, f"{bcp}.{direction}", allow_zero=True)
                                except (TypeError, ValueError) as exc:
                                    errors.append(str(exc))
        if active_count == 0:
            warnings.append(ParameterWarning("NO_ACTIVE_CASE", "没有启用的荷载工况，求解前需要至少启用一个工况"))

    if analysis:
        if analysis.get("analysis_type") not in {"static_linear"}:
            warnings.append(ParameterWarning("ANALYSIS_TYPE", "当前参数模块按静力线性分析准备求解参数"))
        if not isinstance(analysis.get("solver_name"), str) or not analysis["solver_name"].strip():
            errors.append("analysis.solver_name must be a non-empty string")
        if not isinstance(analysis.get("requested_outputs"), list) or not analysis["requested_outputs"]:
            errors.append("analysis.requested_outputs must contain at least one output")
        for key in ("large_deformation", "nonlinear"):
            if not isinstance(analysis.get(key), bool):
                errors.append(f"analysis.{key} must be boolean")

    if validation:
        for key in ("enable_input_check", "warn_if_pressure_exceeds_allowable", "enable_thin_wall_theory_check"):
            if not isinstance(validation.get(key), bool):
                errors.append(f"validation.{key} must be boolean")

    if errors and strict:
        raise ParameterValidationError(errors)
    return warnings


class ParameterSettings:
    """Editable settings and FastCAE payload adapter."""

    def __init__(self, config: dict[str, Any]):
        self.config = copy.deepcopy(config)
        self.warnings = validate_config(self.config)

    @classmethod
    def from_file(cls, path: str | os.PathLike[str]) -> "ParameterSettings":
        with open(path, "r", encoding="utf-8") as stream:
            data = json.load(stream)
        if not isinstance(data, dict):
            raise ParameterValidationError(["configuration root must be an object"])
        settings = cls(data)
        settings.source_directory = Path(path).resolve().parent
        return settings

    def save(self, path: str | os.PathLike[str]) -> None:
        validate_config(self.config)
        target = Path(path)
        target.parent.mkdir(parents=True, exist_ok=True)
        fd, temp_name = tempfile.mkstemp(prefix=f".{target.name}.", suffix=".tmp", dir=target.parent)
        try:
            with os.fdopen(fd, "w", encoding="utf-8") as stream:
                json.dump(self.config, stream, ensure_ascii=False, indent=2)
                stream.write("\n")
                stream.flush()
                os.fsync(stream.fileno())
            os.replace(temp_name, target)
        finally:
            if os.path.exists(temp_name):
                os.unlink(temp_name)

    def set_model(self, *, outer_diameter_mm: float, wall_thickness_mm: float, length_mm: float) -> None:
        model = self.config["model"]
        model.update({"outer_diameter_mm": outer_diameter_mm, "wall_thickness_mm": wall_thickness_mm, "length_mm": length_mm})
        self.warnings = validate_config(self.config)

    def set_material(self, *, name: str, elastic_modulus_MPa: float, poisson_ratio: float,
                     yield_strength_MPa: float, allowable_stress_MPa: float) -> None:
        material = self.config["material"]
        material.update({"name": name, "elastic_modulus_MPa": elastic_modulus_MPa,
                         "poisson_ratio": poisson_ratio, "yield_strength_MPa": yield_strength_MPa,
                         "allowable_stress_MPa": allowable_stress_MPa})
        self.warnings = validate_config(self.config)

    def set_analysis(self, *, analysis_type: str, large_deformation: bool,
                     nonlinear: bool, solver_name: str, requested_outputs: list[str]) -> None:
        self.config["analysis"].update({"analysis_type": analysis_type,
                                        "large_deformation": large_deformation,
                                        "nonlinear": nonlinear, "solver_name": solver_name,
                                        "requested_outputs": list(requested_outputs)})
        self.warnings = validate_config(self.config)

    def active_load_case(self) -> dict[str, Any]:
        for case in self.config["load_cases"]:
            if case.get("active"):
                return case
        return self.config["load_cases"][0]

    def derived_values(self) -> dict[str, float]:
        model = self.config["model"]
        case = self.active_load_case()
        outer = float(model["outer_diameter_mm"])
        thickness = float(model["wall_thickness_mm"])
        inner = outer - 2 * thickness
        pressure = float(case["internal_pressure_MPa"])
        hoop = pressure * outer / (2 * thickness)
        longitudinal = pressure * outer / (4 * thickness)
        allowable = float(self.config["material"]["allowable_stress_MPa"])
        return {"inner_diameter_mm": inner, "cross_section_area_mm2": math.pi * (outer**2 - inner**2) / 4,
                "thin_wall_ratio": thickness / outer, "hoop_stress_MPa": hoop,
                "longitudinal_stress_MPa": longitudinal, "safety_factor": allowable / hoop if hoop else math.inf}

    def fastcae_payload(self) -> dict[str, Any]:
        """Return a solver-facing payload with explicit FastCAE concepts."""
        c = self.config
        derived = self.derived_values()
        return {"format": "FastCAE-parameter-payload", "schema_version": c.get("schema_version", "1.0"),
                "project_id": c["project"]["project_id"], "unit_system": c["project"]["unit_system"],
                "model": {"file": c["model"]["model_file"], "type": c["model"]["model_type"],
                          "sets": {"pressure": c["model"]["pressure_face_set"],
                                   "left_end": c["model"]["left_end_set"], "right_end": c["model"]["right_end_set"]},
                          "dimensions": {"outer_diameter_mm": c["model"]["outer_diameter_mm"],
                                         "wall_thickness_mm": c["model"]["wall_thickness_mm"],
                                         "length_mm": c["model"]["length_mm"]}},
                "material": copy.deepcopy(c["material"]), "load_case": copy.deepcopy(self.active_load_case()),
                "analysis": copy.deepcopy(c["analysis"]), "derived": derived}

    def summary(self) -> str:
        d = self.derived_values()
        material = self.config["material"]
        return (f"项目：{self.config['project']['project_name']}\n"
                f"材料：{material['name']}，E={material['elastic_modulus_MPa']} MPa，ν={material['poisson_ratio']}\n"
                f"截面：外径 {self.config['model']['outer_diameter_mm']} mm，壁厚 {self.config['model']['wall_thickness_mm']} mm，"
                f"内径 {d['inner_diameter_mm']:.3f} mm\n"
                f"工况：内压 {self.active_load_case()['internal_pressure_MPa']} MPa\n"
                f"理论校核：环向应力 {d['hoop_stress_MPa']:.3f} MPa，安全系数 {d['safety_factor']:.3f}")


def _build_gui(path: Path) -> None:
    import tkinter as tk
    from tkinter import messagebox, ttk

    settings = ParameterSettings.from_file(path)
    root = tk.Tk()
    root.title("FastCAE 直管内压分析 - 参数设置")
    root.geometry("760x580")
    root.minsize(680, 500)
    vars_: dict[str, tk.StringVar] = {}
    status = tk.StringVar(value="已加载配置，可编辑后保存")

    notebook = ttk.Notebook(root)
    notebook.pack(fill="both", expand=True, padx=12, pady=(12, 4))

    def add_tab(title: str, fields: list[tuple[str, str, str]]) -> None:
        frame = ttk.Frame(notebook, padding=14)
        notebook.add(frame, text=title)
        for row, (key, label, unit) in enumerate(fields):
            ttk.Label(frame, text=label, width=22).grid(row=row, column=0, sticky="w", pady=6)
            var = tk.StringVar()
            vars_[key] = var
            ttk.Entry(frame, textvariable=var, width=34).grid(row=row, column=1, sticky="w", pady=6)
            ttk.Label(frame, text=unit, foreground="#666").grid(row=row, column=2, sticky="w", padx=8)

    model = settings.config["model"]
    material = settings.config["material"]
    analysis = settings.config["analysis"]
    add_tab("模型与截面", [("outer_diameter_mm", "外径", "mm"), ("wall_thickness_mm", "壁厚", "mm"),
                            ("length_mm", "长度", "mm"), ("pressure_face_set", "内压面集合", "集合名"),
                            ("left_end_set", "左端约束集合", "集合名"), ("right_end_set", "右端约束集合", "集合名")])
    add_tab("材料属性", [("name", "材料名称", ""), ("elastic_modulus_MPa", "弹性模量", "MPa"),
                          ("poisson_ratio", "泊松比", ""), ("yield_strength_MPa", "屈服强度", "MPa"),
                          ("allowable_stress_MPa", "许用应力", "MPa")])
    add_tab("分析参数", [("analysis_type", "分析类型", ""), ("solver_name", "求解器", ""),
                          ("requested_outputs", "输出结果（逗号分隔）", ""), ("large_deformation", "大变形", "true/false"),
                          ("nonlinear", "非线性", "true/false")])

    def fill() -> None:
        for key, value in {**{k: model.get(k, "") for k in vars_}, **{k: material.get(k, "") for k in vars_}, **{k: analysis.get(k, "") for k in vars_}}.items():
            if key in vars_:
                if isinstance(value, list):
                    value = ",".join(map(str, value))
                vars_[key].set(str(value))
    fill()

    def parse() -> None:
        def num(key: str) -> float:
            try:
                return float(vars_[key].get())
            except ValueError as exc:
                raise ValueError(f"{key} 必须是数字") from exc
        settings.set_model(outer_diameter_mm=num("outer_diameter_mm"), wall_thickness_mm=num("wall_thickness_mm"), length_mm=num("length_mm"))
        settings.config["model"].update({k: vars_[k].get().strip() for k in ("pressure_face_set", "left_end_set", "right_end_set")})
        settings.set_material(name=vars_["name"].get().strip(), elastic_modulus_MPa=num("elastic_modulus_MPa"), poisson_ratio=num("poisson_ratio"), yield_strength_MPa=num("yield_strength_MPa"), allowable_stress_MPa=num("allowable_stress_MPa"))
        settings.set_analysis(analysis_type=vars_["analysis_type"].get().strip(), solver_name=vars_["solver_name"].get().strip(), requested_outputs=[x.strip() for x in vars_["requested_outputs"].get().split(",") if x.strip()], large_deformation=vars_["large_deformation"].get().lower() == "true", nonlinear=vars_["nonlinear"].get().lower() == "true")

    def save() -> None:
        try:
            parse()
            settings.save(path)
            status.set("参数已保存并通过输入检查")
            messagebox.showinfo("保存成功", settings.summary())
        except (ValueError, ParameterValidationError) as exc:
            status.set("保存失败，请修正输入")
            messagebox.showerror("参数检查失败", str(exc))

    def export() -> None:
        try:
            parse()
            output = path.with_name("fastcae_parameter_payload.json")
            output.write_text(json.dumps(settings.fastcae_payload(), ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
            status.set(f"FastCAE 参数已导出：{output.name}")
            messagebox.showinfo("导出成功", str(output))
        except (ValueError, ParameterValidationError) as exc:
            messagebox.showerror("参数检查失败", str(exc))

    buttons = ttk.Frame(root)
    buttons.pack(fill="x", padx=12, pady=8)
    ttk.Button(buttons, text="保存配置", command=save).pack(side="left", padx=4)
    ttk.Button(buttons, text="导出 FastCAE 参数", command=export).pack(side="left", padx=4)
    ttk.Button(buttons, text="理论校核", command=lambda: messagebox.showinfo("理论校核", settings.summary())).pack(side="left", padx=4)
    ttk.Label(buttons, textvariable=status, foreground="#245").pack(side="right", padx=4)
    root.mainloop()


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="直管内压分析参数设置工具")
    parser.add_argument("config", nargs="?", default=str(Path(__file__).with_name("analysis_config.json")))
    sub = parser.add_subparsers(dest="command")
    sub.add_parser("validate", help="验证配置并输出理论校核")
    sub.add_parser("summary", help="输出参数摘要")
    export = sub.add_parser("export", help="导出 FastCAE 求解器参数")
    export.add_argument("-o", "--output", default="fastcae_parameter_payload.json")
    sub.add_parser("gui", help="打开参数设置界面")
    args = parser.parse_args(argv)
    try:
        settings = ParameterSettings.from_file(args.config)
        command = args.command or "summary"
        if command == "validate":
            print("配置验证通过")
            for warning in settings.warnings:
                print(f"警告 [{warning.code}] {warning.message}")
            print(settings.summary())
        elif command == "summary":
            print(settings.summary())
        elif command == "export":
            output = Path(args.output)
            output.write_text(json.dumps(settings.fastcae_payload(), ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
            print(f"已导出：{output.resolve()}")
        elif command == "gui":
            _build_gui(Path(args.config))
        return 0
    except (OSError, json.JSONDecodeError, ParameterValidationError) as exc:
        print(f"错误：{exc}")
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
