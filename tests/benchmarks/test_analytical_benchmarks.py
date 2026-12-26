"""解析解基准验证（压力管道应力分析 V2.0.1）。

用闭式解析解独立核对程序的两条计算链路：
  1. 结构链路：src/OperatorsModel/calculix_solver.py + CalculiX（ccx）静力线弹性求解
     - MB-1 闭端厚壁圆筒 Lamé 解（DN500 508×10，p=4 MPa）
     - MB-2 开端（平面应力）厚壁圆筒 Lamé 解（σ_z=0）
     - MB-3 平面应变（ε_z=0）厚壁圆筒解（σ_z=2νA）
     - MB-4 薄壁闭端圆筒薄膜解（中径口径，工程近似）
     - MB-5 厚壁圆筒 Lamé 解（D=200、t=30、t/D=0.15，验证薄壁公式失效区仍准确）
     - MB-6 闭端端盖轴向推力平衡（反力合力 = p·π·r_i²，含网格多边形面积修正）
  2. 流体链路：src/PVFluid
     - FB-1 Hagen–Poiseuille 层流解（f=64/Re，Δp=128μLQ/(πD⁴)）
     - FB-2 静压头（Δp = ρgΔz）
     - FB-3 Darcy–Weisbach 局部损失（Δp = ζ·½ρv²）

运行（仓库根目录，推荐用运行包自带 Python）：
  dist\\PV_UI_V1.2\\runtime\\Python\\python.exe tests\\benchmarks\\test_analytical_benchmarks.py

环境变量：
  CCX_EXECUTABLE   CalculiX 可执行文件（默认 dist/PV_UI_V1.2/runtime/CalculiX/ccx.exe）
  PV_BENCH_WORK    求解工作目录（默认系统临时目录）
  PV_BENCH_JSON    结果 JSON 输出路径（可选）
"""

from __future__ import annotations

import copy
import csv
import json
import math
import os
import shutil
import sys
import tempfile
import time
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "src" / "OperatorsModel"))
sys.path.insert(0, str(REPO / "src" / "PVFluid"))

try:
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
except Exception:  # pragma: no cover
    pass

from calculix_mesh import closed_end_reference, read_mesh  # noqa: E402
from calculix_solver import CalculiXAdapter  # noqa: E402
from parameter_settings import ParameterSettings  # noqa: E402
from fluid_pressure import solve as solve_fluid  # noqa: E402

DN500_CONFIG = REPO / "tests" / "CalculiX" / "dn500_closed_end.json"
DN500_MESH = REPO / "models" / "CalculiX" / "pipe_dn500_508x10_L3000.inp"
DN500_D, DN500_T, DN500_L = 508.0, 10.0, 3000.0
E_STEEL, NU_STEEL = 210000.0, 0.3
P_DN500 = 4.0

WATER_RHO = 998.2      # kg/m³，20 ℃ 水（与 PVFluid 物性库一致）
WATER_MU = 1.002e-3    # Pa·s，20 ℃ 水
G = 9.80665            # m/s²


# --------------------------------------------------------------------------
# 解析解（独立实现，不调用被验证模块的公式）
# --------------------------------------------------------------------------

def lame_solution(ri: float, ro: float, p: float, e: float, nu: float, mode: str) -> dict:
    """厚壁圆筒受内压 p、外压 0 的 Lamé 解。

    mode = 'closed'      闭端：σ_z = A，u = [(1-2ν)Ar + (1+ν)B/r]/E
    mode = 'open'        开端平面应力：σ_z = 0，u = [(1-ν)Ar + (1+ν)B/r]/E
    mode = 'plane_strain' 平面应变（ε_z=0）：σ_z = 2νA，u = (1+ν)[(1-2ν)Ar + B/r]/E
    """
    a = p * ri ** 2 / (ro ** 2 - ri ** 2)
    b = a * ro ** 2

    def at(r: float) -> dict:
        radial = a - b / r ** 2
        hoop = a + b / r ** 2
        if mode == "closed":
            axial = a
            disp = ((1 - 2 * nu) * a * r + (1 + nu) * b / r) / e
        elif mode == "open":
            axial = 0.0
            disp = ((1 - nu) * a * r + (1 + nu) * b / r) / e
        elif mode == "plane_strain":
            axial = 2 * nu * a
            disp = (1 + nu) * ((1 - 2 * nu) * a * r + b / r) / e
        else:
            raise ValueError(mode)
        vm = math.sqrt(0.5 * ((hoop - radial) ** 2 + (radial - axial) ** 2 + (axial - hoop) ** 2))
        return dict(radial=radial, hoop=hoop, axial=axial, vm=vm, u=disp)

    return dict(A=a, B=b, inner=at(ri), outer=at(ro), middle=at((ri + ro) / 2))


def thin_wall_mean(ri: float, ro: float, p: float, e: float, nu: float) -> dict:
    """薄壁闭端圆筒薄膜解（中径口径）：Dm = Do - t。"""
    t = ro - ri
    dm = ri + ro
    return dict(
        hoop=p * dm / (2 * t),
        axial=p * dm / (4 * t),
        outer_u=p * dm ** 2 / (4 * e * t) * (1 - nu / 2),
    )


def thin_wall_outer(ri: float, ro: float, p: float) -> dict:
    """薄壁公式（外径口径，程序内置辅助校核所用）：Do = 2ro。"""
    t = ro - ri
    do = 2 * ro
    return dict(hoop=p * do / (2 * t), axial=p * do / (4 * t))


# --------------------------------------------------------------------------
# 通用工具
# --------------------------------------------------------------------------

def ccx_path() -> str:
    env = os.environ.get("CCX_EXECUTABLE")
    if env and Path(env).is_file():
        return env
    default = REPO / "dist" / "PV_UI_V1.2" / "runtime" / "CalculiX" / "ccx.exe"
    if default.is_file():
        return str(default)
    found = shutil.which("ccx")
    if found:
        return found
    raise SystemExit("找不到 CalculiX 可执行文件：设置 CCX_EXECUTABLE 或确认 dist/PV_UI_V1.2/runtime/CalculiX/ccx.exe 存在")


def make_fragment_with_anchors(source_mesh: Path, supports: list[str], out_path: Path) -> Path:
    """把闭端参考模式的 3 个锚点约束写成显式 NSET，追加到网格片段末尾。"""
    extra: list[str] = []
    for index, support in enumerate(supports):
        target, dof, _dof2, value = [token.strip() for token in support.split(",")]
        if target.isdigit():
            name = f"ANCHOR_{index}"
            extra += [f"*NSET, NSET={name}", target]
    out_path.write_text(source_mesh.read_text(encoding="utf-8") + "\n" + "\n".join(extra) + "\n", encoding="utf-8")
    return out_path


def supports_to_conditions(supports: list[str], *, extra_conditions: list[dict] | None = None) -> list[dict]:
    conditions: list[dict] = []
    for index, support in enumerate(supports):
        target, dof, _dof2, value = [token.strip() for token in support.split(",")]
        if target.isdigit():
            target = f"ANCHOR_{index}"
        bc = dict(bc_id=f"B{index}", target_set=target, type="displacement", ux_mm=None, uy_mm=None, uz_mm=None)
        bc[("ux_mm", "uy_mm", "uz_mm")[int(dof) - 1]] = float(value)
        conditions.append(bc)
    if extra_conditions:
        conditions += extra_conditions
    return conditions


def run_adapter(settings: ParameterSettings, work: Path, job: str, executable: str):
    adapter = CalculiXAdapter(settings, work_directory=work, executable=executable)
    return adapter.run(job)


def load_dn500_config() -> ParameterSettings:
    settings = ParameterSettings.from_file(DN500_CONFIG)
    settings.config["model"]["model_file"] = str(DN500_MESH)
    return settings


def mesh_counts(mesh) -> dict:
    return dict(nodes=len(mesh.nodes), elements=len(mesh.elements))


def gen_pipe_fragment(path: Path, d: float, t: float, length: float, nt: int, nr: int, nz: int) -> Path:
    """生成直管结构化 C3D8 网格片段（与 PVModelBuilder 导出格式一致）。

    节点编号：node = 1 + ((iz*(nr+1) + ir)*nt + it)，径向由内向外、轴向由 0 到 L。
    单元：inner-wall 为 C3D8 S6 面，端面集合为 left_end / right_end。
    """
    ri, ro = d / 2 - t, d / 2

    def nid(iz: int, ir: int, it: int) -> int:
        return 1 + ((iz * (nr + 1) + ir) * nt + (it % nt))

    lines = ["*NODE"]
    for iz in range(nz + 1):
        for ir in range(nr + 1):
            r = ri + (ro - ri) * ir / nr
            for it in range(nt):
                theta = 2 * math.pi * it / nt
                lines.append(f"{nid(iz, ir, it)}, {r * math.cos(theta):.9f}, {r * math.sin(theta):.9f}, {length * iz / nz:.9f}")
    lines.append("*ELEMENT, TYPE=C3D8, ELSET=ALL_ELEMENTS")
    element = 1
    for iz in range(nz):
        for ir in range(nr):
            for it in range(nt):
                nodes = (
                    nid(iz, ir, it), nid(iz, ir + 1, it), nid(iz, ir + 1, it + 1), nid(iz, ir, it + 1),
                    nid(iz + 1, ir, it), nid(iz + 1, ir + 1, it), nid(iz + 1, ir + 1, it + 1), nid(iz + 1, ir, it + 1),
                )
                lines.append(f"{element}, " + ", ".join(map(str, nodes)))
                element += 1

    def add_set(name: str, ids: list[int]) -> None:
        lines.append(f"*NSET, NSET={name}")
        for start in range(0, len(ids), 16):
            lines.append(", ".join(map(str, ids[start:start + 16])))

    add_set("left_end", [nid(0, ir, it) for ir in range(nr + 1) for it in range(nt)])
    add_set("right_end", [nid(nz, ir, it) for ir in range(nr + 1) for it in range(nt)])
    lines.append("*SURFACE, TYPE=ELEMENT, NAME=inner_wall")
    element = 1
    for iz in range(nz):
        for ir in range(nr):
            for it in range(nt):
                if ir == 0:
                    lines.append(f"{element}, S6")
                element += 1
    path.write_text("\n".join(lines) + "\n", encoding="ascii")
    return path


# --------------------------------------------------------------------------
# 结果容器
# --------------------------------------------------------------------------

class Benchmark:
    def __init__(self, ident: str, title: str, basis: str):
        self.ident, self.title, self.basis = ident, title, basis
        self.rows: list[dict] = []
        self.notes: list[str] = []

    def add(self, metric: str, analytic: float, numeric: float, unit: str,
            tolerance: float, *, kind: str = "relative", note: str = "") -> None:
        if kind == "relative":
            error = abs(numeric - analytic) / abs(analytic) * 100.0 if analytic != 0 else (0.0 if numeric == 0 else math.inf)
            passed = error <= tolerance
            row = dict(metric=metric, analytic=analytic, numeric=numeric, unit=unit,
                       error_percent=round(error, 4), tolerance_percent=tolerance, passed=passed, note=note)
        else:  # absolute tolerance in the metric's unit (used for analytic == 0 residuals)
            error = abs(numeric - analytic)
            passed = error <= tolerance
            row = dict(metric=metric, analytic=analytic, numeric=numeric, unit=unit,
                       abs_error=round(error, 6), tolerance_abs=tolerance, passed=passed, note=note)
        self.rows.append(row)

    @property
    def passed(self) -> bool:
        return all(row["passed"] for row in self.rows)

    def to_dict(self) -> dict:
        return dict(id=self.ident, title=self.title, basis=self.basis, rows=self.rows,
                    notes=self.notes, passed=self.passed)


def print_benchmark(bench: Benchmark) -> None:
    print(f"\n[{bench.ident}] {bench.title}")
    print(f"  依据: {bench.basis}")
    print(f"  {'指标':<30} {'解析解':>14} {'数值解':>14} {'相对误差':>10} {'容差':>8}  结论")
    for row in bench.rows:
        if "error_percent" in row:
            err = f"{row['error_percent']:.3f}%"
            tol = f"{row['tolerance_percent']:.1f}%"
        else:
            err = f"{row['abs_error']:.4g} {row['unit']}"
            tol = f"{row['tolerance_abs']:g} {row['unit']}"
        verdict = "PASS" if row["passed"] else "FAIL"
        print(f"  {row['metric']:<30} {row['analytic']:>14.6g} {row['numeric']:>14.6g} {err:>10} {tol:>8}  {verdict}")
        if row["note"]:
            print(f"    - {row['note']}")
    for note in bench.notes:
        print(f"  * {note}")


# --------------------------------------------------------------------------
# 力学基准
# --------------------------------------------------------------------------

def run_straight_pipe_cases(work: Path, executable: str):
    """在 DN500 直管网格上跑闭端 / 开端 / 平面应变三种边界，返回 FEM 结果与网格规模。"""
    mesh = read_mesh(DN500_MESH)
    counts = mesh_counts(mesh)
    base = load_dn500_config()
    supports, _ends = closed_end_reference(mesh, base.config["model"])

    # --- 闭端参考模式（程序内置模式：内壁压力 + 两端等效端盖拉力）---
    closed_frag = work / "dn500_closed.inp"
    closed_frag.write_text(DN500_MESH.read_text(encoding="utf-8"), encoding="utf-8")
    s_closed = copy.deepcopy(base)
    s_closed.config["model"]["model_file"] = str(closed_frag)
    closed = run_adapter(s_closed, work / "closed", "closed", executable)

    # --- 开端（平面应力）：同样的约束锚点，去掉端盖拉力 ---
    open_frag = make_fragment_with_anchors(DN500_MESH, supports, work / "dn500_open.inp")
    s_open = copy.deepcopy(base)
    s_open.config["model"]["model_file"] = str(open_frag)
    lc = s_open.active_load_case()
    lc.update(boundary_mode="configured", boundary_conditions=supports_to_conditions(supports),
              pressure_faces=["inner_wall"])
    for key in ("pressure_end_faces", "pressure_end_sections", "pressure_profile"):
        lc.pop(key, None)
    opened = run_adapter(s_open, work / "open", "open", executable)

    # --- 平面应变（εz=0）：两端端面轴向固定，内壁压力；锚点保留 ---
    ps_frag = make_fragment_with_anchors(DN500_MESH, supports, work / "dn500_plane_strain.inp")
    s_ps = copy.deepcopy(base)
    s_ps.config["model"]["model_file"] = str(ps_frag)
    lc = s_ps.active_load_case()
    extra = [
        dict(bc_id="BL", target_set="LEFT_END", type="displacement", ux_mm=None, uy_mm=None, uz_mm=0.0),
        dict(bc_id="BR", target_set="RIGHT_END", type="displacement", ux_mm=None, uy_mm=None, uz_mm=0.0),
    ]
    lc.update(boundary_mode="configured", boundary_conditions=supports_to_conditions(supports, extra_conditions=extra),
              pressure_faces=["inner_wall"])
    for key in ("pressure_end_faces", "pressure_end_sections", "pressure_profile"):
        lc.pop(key, None)
    plane_strain = run_adapter(s_ps, work / "plane_strain", "ps", executable)
    return counts, mesh, closed, opened, plane_strain


def benchmark_closed(counts, closed, executable: str) -> Benchmark:
    ri, ro = DN500_D / 2 - DN500_T, DN500_D / 2
    lam = lame_solution(ri, ro, P_DN500, E_STEEL, NU_STEEL, "closed")
    bench = Benchmark(
        "MB-1", "闭端厚壁圆筒 Lamé 解（DN500 508×10，p=4 MPa，E=210 GPa，ν=0.3）",
        "σr=A-B/r²，σθ=A+B/r²，σz=A，u=[(1-2ν)Ar+(1+ν)B/r]/E；"
        "A=p·ri²/(ro²-ri²)=47.8201 MPa。DN500 网格 48×3×10（径向 3 层 C3D8）。",
    )
    sec = closed.section
    bench.add("内壁环向应力 σθ(ri)", lam["inner"]["hoop"], sec["inner_hoop_MPa"], "MPa", 1.5)
    bench.add("外壁环向应力 σθ(ro)", lam["outer"]["hoop"], sec["outer_hoop_MPa"], "MPa", 1.5)
    bench.add("轴向应力 σz", lam["inner"]["axial"], sec["axial_MPa"], "MPa", 1.0)
    bench.add("外壁径向位移 u(ro)", lam["outer"]["u"], sec["outer_radial_displacement_mm"], "mm", 1.0)
    bench.add("内壁 von Mises", lam["inner"]["vm"], sec["inner_von_mises_MPa"], "MPa", 1.5)
    bench.notes.append(
        f"网格 {counts['nodes']} 节点 / {counts['elements']} 单元；程序内置 Lamé 复核 reference_check.passed={closed.reference_check['passed']}"
        f"（5 项指标最大相对误差 {max(m['relative_error_percent'] for m in closed.reference_check['metrics']):.3f}% ≤ 5%）"
    )
    return bench


def benchmark_open(counts, opened) -> Benchmark:
    ri, ro = DN500_D / 2 - DN500_T, DN500_D / 2
    lam = lame_solution(ri, ro, P_DN500, E_STEEL, NU_STEEL, "open")
    bench = Benchmark(
        "MB-2", "开端（平面应力）厚壁圆筒 Lamé 解（DN500，p=4 MPa）",
        "去掉端盖推力、两端轴向自由：σz=0；σθ、σr 同闭端；u=[(1-ν)Ar+(1+ν)B/r]/E。",
    )
    sec = opened.section
    bench.add("内壁环向应力 σθ(ri)", lam["inner"]["hoop"], sec["inner_hoop_MPa"], "MPa", 1.5)
    bench.add("外壁环向应力 σθ(ro)", lam["outer"]["hoop"], sec["outer_hoop_MPa"], "MPa", 1.5)
    mid = [float(row["sigma_z_MPa"]) for row in csv.DictReader(open(opened.nodal_file, encoding="utf-8-sig", newline=""))
           if abs(float(row["z_mm"]) - 1500.0) < 1e-6]
    z_range = f"{min(mid):+.2f}~{max(mid):+.2f} MPa" if mid else "n/a"
    bench.add("轴向应力残余 |σz|", 0.0, sec["axial_MPa"], "MPa", 0.5, kind="absolute",
              note=f"解析为 0；表中为跨截面节点均值，中截面节点逐点范围约 {z_range}（≤0.52% σθ）")
    bench.add("外壁径向位移 u(ro)", lam["outer"]["u"], sec["outer_radial_displacement_mm"], "mm", 1.0)
    bench.add("内壁 von Mises", lam["inner"]["vm"], sec["inner_von_mises_MPa"], "MPa", 1.5)
    bench.notes.append("程序内置 Lamé 复核按闭端假定仅适用于 closed_end_reference，本工况 reference_check.applicable=False 属预期。")
    return bench


def benchmark_plane_strain(counts, ps) -> Benchmark:
    ri, ro = DN500_D / 2 - DN500_T, DN500_D / 2
    lam = lame_solution(ri, ro, P_DN500, E_STEEL, NU_STEEL, "plane_strain")
    bench = Benchmark(
        "MB-3", "平面应变厚壁圆筒解（DN500 两端轴向固定，εz=0，p=4 MPa）",
        "σz=ν(σr+σθ)=2νA=28.692 MPa；u=(1+ν)[(1-2ν)Ar+B/r]/E；u(ri)=0.10718 mm。",
    )
    sec = ps.section
    bench.add("内壁环向应力 σθ(ri)", lam["inner"]["hoop"], sec["inner_hoop_MPa"], "MPa", 1.5)
    bench.add("外壁环向应力 σθ(ro)", lam["outer"]["hoop"], sec["outer_hoop_MPa"], "MPa", 1.5)
    bench.add("轴向应力 σz=2νA", lam["inner"]["axial"], sec["axial_MPa"], "MPa", 1.0)
    bench.add("外壁径向位移 u(ro)", lam["outer"]["u"], sec["outer_radial_displacement_mm"], "mm", 1.0)
    bench.add("内壁 von Mises", lam["inner"]["vm"], sec["inner_von_mises_MPa"], "MPa", 1.5)
    bench.add("最大位移（内壁径向）", lam["inner"]["u"], ps.max_displacement_mm, "mm", 1.0)
    return bench


def benchmark_thin_wall(closed) -> Benchmark:
    ri, ro = DN500_D / 2 - DN500_T, DN500_D / 2
    thin = thin_wall_mean(ri, ro, P_DN500, E_STEEL, NU_STEEL)
    outer_formula = thin_wall_outer(ri, ro, P_DN500)
    sec = closed.section
    bench = Benchmark(
        "MB-4", "薄壁闭端圆筒薄膜解（中径口径 Dm=498 mm，工程近似，同一 DN500 闭端结果）",
        "σθ=p·Dm/(2t)=99.60 MPa，σz=p·Dm/(4t)=49.80 MPa，u(ro)≈p·Dm²/(4Et)(1-ν/2)=0.10038 mm；"
        "薄壁解本身忽略径向应力与厚度方向梯度，允许 5% 偏差。",
    )
    bench.add("环向应力 σθ", thin["hoop"], sec["inner_hoop_MPa"], "MPa", 5.0)
    bench.add("轴向应力 σz", thin["axial"], sec["axial_MPa"], "MPa", 5.0)
    bench.add("外壁径向位移 u(ro)", thin["outer_u"], sec["outer_radial_displacement_mm"], "mm", 5.0,
              note="薄壁解用中径；与精确 Lamé 外壁位移 0.09833 mm 相差 2.1%")
    bench.notes.append(
        f"程序内置薄壁辅助公式采用外径口径 Do=508 mm：σθ={outer_formula['hoop']:.2f} MPa、σz={outer_formula['axial']:.2f} MPa，"
        f"数值解相对公式值偏差 {abs(sec['inner_hoop_MPa']-outer_formula['hoop'])/outer_formula['hoop']*100:.2f}% / "
        f"{abs(sec['axial_MPa']-outer_formula['axial'])/outer_formula['axial']*100:.2f}%（轴向超过 5% 容差，属外径口径保守偏差；精确基线应取 Lamé）"
    )
    return bench


def benchmark_thick(work: Path, executable: str) -> tuple[Benchmark, dict]:
    d, t, length, p = 200.0, 30.0, 600.0, 10.0
    nt, nr, nz = 64, 20, 8
    mesh_file = gen_pipe_fragment(work / "thick_200x30_mesh.inp", d, t, length, nt, nr, nz)
    mesh = read_mesh(mesh_file)
    ri, ro = d / 2 - t, d / 2
    lam = lame_solution(ri, ro, p, E_STEEL, NU_STEEL, "closed")
    settings = ParameterSettings.from_file(DN500_CONFIG)
    settings.config["model"].update(
        model_file=str(mesh_file), outer_diameter_mm=d, wall_thickness_mm=t, length_mm=length,
    )
    settings.active_load_case()["internal_pressure_MPa"] = p
    result = run_adapter(settings, work / "thick", "thick", executable)
    sec = result.section
    bench = Benchmark(
        "MB-5", "厚壁圆筒 Lamé 解（D=200、t=30、t/D=0.15、L=600，p=10 MPa）",
        f"厚壁比 t/D=0.15 超出薄壁公式适用范围；专用网格 {nt}×{nr}×{nz}"
        f"（{len(mesh.nodes)} 节点 / {len(mesh.elements)} 单元）验证 Lamé 解在厚壁区仍成立。",
    )
    bench.add("内壁环向应力 σθ(ri)", lam["inner"]["hoop"], sec["inner_hoop_MPa"], "MPa", 2.0)
    bench.add("外壁环向应力 σθ(ro)", lam["outer"]["hoop"], sec["outer_hoop_MPa"], "MPa", 2.0)
    bench.add("轴向应力 σz", lam["inner"]["axial"], sec["axial_MPa"], "MPa", 1.0)
    dm = ri + ro
    thin_u = p * dm ** 2 / (4 * E_STEEL * t) * (1 - NU_STEEL / 2)
    bench.add("外壁径向位移 u(ro)", lam["outer"]["u"], sec["outer_radial_displacement_mm"], "mm", 1.0,
              note=f"薄壁中径薄膜公式 u≈{thin_u:.4f} mm，较 Lamé {lam['outer']['u']:.5f} mm 偏大 {(thin_u/lam['outer']['u']-1)*100:.1f}%")
    bench.add("内壁 von Mises", lam["inner"]["vm"], sec["inner_von_mises_MPa"], "MPa", 2.0)
    bench.notes.append(
        f"对照：若误用薄壁外径公式，σθ=pDo/(2t)={p*2*ro/(2*t):.3f} MPa（较 Lamé {lam['inner']['hoop']:.3f} 偏大 "
        f"{abs((p*2*ro/(2*t))/lam['inner']['hoop']-1)*100:.1f}%）；σz=pDo/(4t)={p*2*ro/(4*t):.3f} MPa（偏大 "
        f"{abs((p*2*ro/(4*t))/lam['inner']['axial']-1)*100:.1f}%）。程序内置薄壁检查 applicable="
        f"{result.theory_check.applicable}（t/D>0.1 自动判不适用），Lamé 复核 reference_check.passed={result.reference_check['passed']}。"
    )
    info = dict(mesh_nodes=len(mesh.nodes), mesh_elements=len(mesh.elements),
                theory_applicable=result.theory_check.applicable,
                reference_passed=result.reference_check['passed'])
    return bench, info


def benchmark_thrust(mesh, closed) -> Benchmark:
    _ri, _ro = DN500_D / 2 - DN500_T, DN500_D / 2
    ri, ro = _ri, _ro
    nt = 48  # DN500 网格环向分段数
    rows = list(csv.DictReader(open(closed.nodal_file, encoding="utf-8-sig", newline="")))
    for row in rows:
        row["z"] = float(row["z_mm"])
    left_end = [row for row in rows if abs(row["z"]) < 1e-6]
    fz_reaction = -sum(float(row["RF_z_N"]) for row in left_end)
    net_fx = sum(float(row["RF_x_N"]) for row in rows)
    net_fy = sum(float(row["RF_y_N"]) for row in rows)
    thrust_exact = P_DN500 * math.pi * ri ** 2
    # 等效端盖拉力 p·ri²/(ro²-ri²) 作用在 48 段多边形端环面积上 -> p·ri²·(Nt/2·sin(2π/Nt))
    faceted_area = 0.5 * nt * math.sin(2 * math.pi / nt) * (ro ** 2 - ri ** 2)
    end_traction = P_DN500 * ri ** 2 / (ro ** 2 - ri ** 2)
    thrust_facet = end_traction * faceted_area
    bench = Benchmark(
        "MB-6", "闭端端盖轴向推力平衡（DN500 闭端，p=4 MPa）",
        "端盖等效拉力 p·ri²/(ro²-ri²) 作用于两端端环；FE 端面为 48 段多边形，"
        "合力应等于 p·ri²·(Nt/2·sin(2π/Nt))；连续体理论值 F=p·π·ri²。",
    )
    bench.add("端盖轴向合力（对照多边形面积）", thrust_facet, fz_reaction, "N", 0.1)
    bench.add("端盖轴向合力（对照 π 精确面积）", thrust_exact, fz_reaction, "N", 0.5,
              note=f"48 边形内表面面积比 π 小 {(1-math.sin(2*math.pi/nt)/(2*math.pi/nt))*100:.3f}%，属网格离散而非求解误差")
    bench.add("净径向反力 √(ΣFx²+ΣFy²)", 0.0, math.hypot(net_fx, net_fy), "N", 0.01, kind="absolute",
              note="轴对称载荷下净径向合力应为 0")
    return bench


# --------------------------------------------------------------------------
# 流体基准
# --------------------------------------------------------------------------

def benchmark_fluid() -> list[Benchmark]:
    results: list[Benchmark] = []

    # --- FB-1 Hagen–Poiseuille 层流 ---
    d_mm, length_m, flow_m3h = 50.0, 100.0, 0.25
    base = dict(case_id="FB-LAM", liquid_id="water", temperature_c=20.0, diameter_mm=d_mm,
                length_m=length_m, flow_m3_h=flow_m3h, roughness_mm=0.045,
                source="outlet_to_ambient", zeta=0.0, elevation_delta_m=0.0)
    r = solve_fluid(base)
    d_m = d_mm / 1000.0
    q = flow_m3h / 3600.0
    area = math.pi * d_m ** 2 / 4.0
    v_exact = q / area
    re_exact = WATER_RHO * v_exact * d_m / WATER_MU
    f_exact = 64.0 / re_exact
    dp_exact_pa = 128.0 * WATER_MU * length_m * q / (math.pi * d_m ** 4)
    b = Benchmark(
        "FB-1", "Hagen–Poiseuille 层流解（水 20 ℃，DN50，L=100 m，Q=0.25 m³/h）",
        "v=Q/A；Re=ρvD/μ；λ=64/Re；Δp=128μLQ/(πD⁴)（Pa）。Re≈1762 处于层流区。",
    )
    b.add("平均流速 v (m/s)", v_exact, r.velocity_m_s, "m/s", 0.1)
    b.add("雷诺数 Re", re_exact, r.reynolds, "-", 0.1)
    b.add("沿程阻力系数 λ=64/Re", f_exact, r.friction_factor, "-", 0.1)
    b.add("沿程压降 Δp (MPa)", dp_exact_pa / 1e6, r.total_drop_mpa, "MPa", 0.1,
          note=f"等价于 {dp_exact_pa:.3f} Pa")
    b.notes.append(f"求解器流态判定 regime={getattr(r.regime, 'value', r.regime)}；局部损失 ζ=0 时为 {r.local_drop_mpa:.3g} MPa。")
    results.append(b)

    # --- FB-2 静压头 ---
    dz = 10.0
    r0 = solve_fluid(dict(base, elevation_delta_m=0.0))
    r1 = solve_fluid(dict(base, elevation_delta_m=dz))
    head_exact = WATER_RHO * G * dz / 1e6
    b = Benchmark(
        "FB-2", "静压头（出口较入口抬高 Δz=10 m，同一流量）",
        "Δp_elev = ρgΔz；泵/入口净压 = 沿程损失 + 静压头。",
    )
    b.add("静压头 ρgΔz (MPa)", head_exact, r1.elevation_drop_mpa, "MPa", 0.1)
    b.add("入口净压（=沿程+静压头，MPa）", head_exact + r0.total_drop_mpa, r1.inlet_p_g_mpa, "MPa", 0.1,
          note=f"出口压力 {r1.outlet_p_g_mpa:.3g} MPa（接外部环境为 0）")
    b.add("总压降（沿程+局部）不受标高影响 (MPa)", r0.total_drop_mpa, r1.total_drop_mpa, "MPa", 0.1)
    results.append(b)

    # --- FB-3 Darcy–Weisbach 局部损失 ---
    flow_turb = 10.0
    zeta = 5.0
    case_turb = dict(base, flow_m3_h=flow_turb, zeta=zeta)
    rt = solve_fluid(case_turb)
    v_t = rt.velocity_m_s
    rho_t = rt.density_kg_m3
    local_exact = zeta * 0.5 * rho_t * v_t ** 2 / 1e6
    friction_exact = rt.friction_factor * (length_m / d_m) * 0.5 * rho_t * v_t ** 2 / 1e6
    b = Benchmark(
        "FB-3", "Darcy–Weisbach 局部损失与沿程损失（水 20 ℃，DN50，L=100 m，Q=10 m³/h，ζ=5）",
        "Δp_local = ζ·½ρv²；Δp_friction = λ·(L/D)·½ρv²；Δp_total = Δp_friction + Δp_local。",
    )
    b.add("局部损失 Δp_local (MPa)", local_exact, rt.local_drop_mpa, "MPa", 0.1)
    b.add("沿程损失 Δp_friction (MPa)", friction_exact, rt.friction_drop_mpa, "MPa", 0.1)
    b.add("总压降 Δp_total (MPa)", friction_exact + local_exact, rt.total_drop_mpa, "MPa", 0.1)
    b.notes.append(f"Re={rt.reynolds:.0f}（湍流），λ={rt.friction_factor:.6f}；局部损失占比 {rt.local_drop_mpa/rt.total_drop_mpa*100:.1f}%。")
    results.append(b)
    return results


# --------------------------------------------------------------------------
# 主流程
# --------------------------------------------------------------------------

def main(argv: list[str] | None = None) -> int:
    started = time.time()
    executable = ccx_path()
    base_work = os.environ.get("PV_BENCH_WORK")
    if base_work:
        work = Path(base_work)
        if work.exists():
            shutil.rmtree(work)
        work.mkdir(parents=True)
    else:
        work = Path(tempfile.mkdtemp(prefix="pv_analytical_bench_"))

    benchmarks: list[Benchmark] = []
    print(f"仓库: {REPO}")
    print(f"CalculiX: {executable}")
    print(f"工作目录: {work}")

    # --- 结构链路：同一网格三组边界共 3 次求解 ---
    counts, mesh, closed, opened, plane_strain = run_straight_pipe_cases(work, executable)
    benchmarks.append(benchmark_closed(counts, closed, executable))
    benchmarks.append(benchmark_open(counts, opened))
    benchmarks.append(benchmark_plane_strain(counts, plane_strain))
    benchmarks.append(benchmark_thin_wall(closed))

    thick, thick_info = benchmark_thick(work, executable)
    benchmarks.append(thick)
    benchmarks.append(benchmark_thrust(mesh, closed))

    # --- 流体链路 ---
    benchmarks += benchmark_fluid()

    for bench in benchmarks:
        print_benchmark(bench)

    total_rows = sum(len(b.rows) for b in benchmarks)
    passed_rows = sum(1 for b in benchmarks for row in b.rows if row["passed"])
    failed_cases = [b.ident for b in benchmarks if not b.passed]
    print("\n===== 汇总 =====")
    for b in benchmarks:
        print(f"  {b.ident:<5} {len(b.rows)} 项  最大误差/容差  "
              f"{max((r.get('error_percent', 0.0) for r in b.rows), default=0.0):.3f}%  "
              f"{'PASS' if b.passed else 'FAIL'}  {b.title}")
    print(f"合计 {total_rows} 项指标，{passed_rows} 项通过，{total_rows - passed_rows} 项未通过；"
          f"耗时 {time.time() - started:.1f} s")

    payload = dict(
        generated_at=time.strftime("%Y-%m-%d %H:%M:%S"),
        repository=str(REPO),
        calculix=str(executable),
        work_directory=str(work),
        dn500_mesh=dict(path=str(DN500_MESH.relative_to(REPO)).replace("\\", "/"), **counts),
        thick_mesh=thick_info,
        summary=dict(metrics=total_rows, passed=passed_rows, failed=total_rows - passed_rows, all_passed=not failed_cases),
        benchmarks=[b.to_dict() for b in benchmarks],
    )
    json_path = os.environ.get("PV_BENCH_JSON")
    if json_path:
        path = Path(json_path)
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps(payload, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        print(f"结果 JSON: {path}")
    if not base_work:
        print(f"（临时工作目录未清理：{work}）")
    if failed_cases:
        print("FAILED:", ", ".join(failed_cases))
        return 1
    print("PASS: 全部解析解基准在容差内。")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
