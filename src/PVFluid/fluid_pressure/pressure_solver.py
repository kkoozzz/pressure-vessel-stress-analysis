"""PressureSolver：流体压力求解器（5 号模块对外接口）。

对外接口：
    PressureSolver().solve(case) -> PressureResult
    solve(case)                  -> PressureResult      （模块级便捷入口）
    PressureResult.save_csv() / to_csv() / to_contract_rows()
    export_pressure_csv(result, job, out_dir) -> Path   （写出 pressure_<job>.csv）

规范 CSV（供结构侧按位置取 dp_MPa）：
    seg,x_m,z_m,v_mps,Re,lambda,dpf_Pa,dpm_Pa,p_abs_MPa,p_g_MPa,dp_MPa
    第一行 seg=0 为入口节点（dpf_Pa=dpm_Pa=0）；之后每个管段一行，seg=1..N，
    记录该段末端节点位置、流速、Re、沿程阻力系数、本段沿程/局部压降与末端压力。

单位约定（与数据字典一致）：
- 压力：p_g（表压）、p_abs（绝压）、dp（净压 = p_abs - p_ext）用 MPa；
- p_ext（外部环境压力，绝压）、p_v（饱和蒸气压）用 kPa；
- 体积流量 Q 用 m³/h；平均流速 v 用 m/s；
- 管径 D_i、绝对粗糙度用 mm；管长、泵扬程 H、高位槽液位 h 用 m；
- 温度 °C；密度 kg/m³；动力粘度 Pa·s；Re、沿程阻力系数 lam、局部阻力系数 zeta 无量纲。

计算流程：物性插值 -> v -> Re -> 流态 -> 沿程/局部损失 -> 逐段推进压力分布 p(x)
-> 表压/绝压/净压换算 -> 汽蚀校核 -> 外压判定（dp ≤ 0 触发 PV-E010）。
"""

from __future__ import annotations

import csv
import io
import json
import math
from dataclasses import asdict, dataclass, fields
from enum import Enum
from pathlib import Path

from .cavitation_check import CavitationCheck, CavitationResult
from .fluid_library import FluidLibrary

G = 9.80665

# ---- 数据字典中的取值范围 / 判据 ----
DEFAULT_P_EXT_KPA = 101.325
P_EXT_MIN_KPA = 0.0
P_EXT_MAX_KPA = 10000.0
MAX_GAUGE_PRESSURE_MPA = 40.0
MAX_VELOCITY_M_S = 5.0
ZETA_MIN = 0.0
ZETA_MAX = 10.0

RE_LAMINAR_MAX = 2300.0
RE_TURBULENT_MIN = 4000.0

SOURCES = ("pump_head", "tank_head", "inlet_pressure", "outlet_to_ambient")
# 兼容旧调用名（v2.0 曾用 outlet_ambient），对外统一使用 outlet_to_ambient
SOURCE_ALIASES = {"outlet_ambient": "outlet_to_ambient"}
SOURCE_LABELS = {
    "pump_head": "泵扬程 H",
    "tank_head": "高位槽液位 h",
    "inlet_pressure": "系统入口压力 p_in",
    "outlet_to_ambient": "出口接外部环境",
}
ERROR_EXTERNAL_PRESSURE = "PV-E010"

# 对外规范 CSV 列顺序（必须与接口规范完全一致）
CSV_COLUMNS = (
    "seg",
    "x_m",
    "z_m",
    "v_mps",
    "Re",
    "lambda",
    "dpf_Pa",
    "dpm_Pa",
    "p_abs_MPa",
    "p_g_MPa",
    "dp_MPa",
)

LOCAL_LOSS_PATH = Path(__file__).resolve().parent.parent / "data" / "local_losses.json"


class FlowRegime(Enum):
    LAMINAR = "层流"
    TRANSITIONAL = "过渡区"
    TURBULENT = "湍流"


class TransitionZoneError(ValueError):
    """Re 落在过渡区（2300~4000），沿程阻力系数没有唯一可靠值。"""


@dataclass(frozen=True)
class Fitting:
    """一个局部阻力件。type 对应 data/local_losses.json 的键；zeta 给了就用给定值覆盖库默认值。"""

    type: str
    count: int = 1
    zeta: float | None = None


@dataclass(frozen=True)
class Segment:
    """管段：长度 length_m、局部阻力系数 zeta 和该段末端标高 z_m（m，入口记为 0）。

    v2.2 起 z_m 参与位差项计算：本段位差 = ρg(z_m − 上一段 z_m)。
    """

    name: str
    length_m: float
    zeta: float = 0.0
    z_m: float = 0.0


@dataclass(frozen=True)
class PressureCase:
    """一次流体压力计算的输入工况（单位见模块说明）。"""

    case_id: str = "CASE-001"
    liquid_id: str = "water"
    temperature_c: float = 20.0
    diameter_mm: float = 50.0
    length_m: float = 50.0
    flow_m3_h: float = 10.0
    roughness_mm: float = 0.045
    source: str = "pump_head"                 # pump_head / tank_head / inlet_pressure / outlet_to_ambient
    pump_head_m: float | None = 60.0          # 泵扬程 H，m
    tank_head_m: float | None = None          # 高位槽液位 h，m
    inlet_pressure_mpa: float | None = None   # 系统入口压力 p_in（表压），MPa
    p_ext_kpa: float = DEFAULT_P_EXT_KPA      # 外部环境压力（绝压），kPa
    fittings: tuple[Fitting, ...] = ()        # 局部阻力件（库默认值可逐件覆盖）
    zeta: float = 0.0                         # 额外局部阻力系数（与 fittings 累加）
    segments: tuple[Segment, ...] = ()        # 逐段推进用；给了 segments 就不再使用 length_m/n_points
    z_m: float = 0.0                          # 均匀分段模式的入口标高（m）；标高沿管长线性变化
    elevation_delta_m: float = 0.0            # 出口相对入口标高差 Δz（m，抬高为正；参与静压头计算）
    n_points: int = 11                        # 单段直管模式下的压力分布点数
    transition_policy: str = "error"          # 过渡区处理：error / laminar / turbulent
    turbulence_model: str = "auto"            # 湍流模型：auto / blasius / colebrook


@dataclass(frozen=True)
class PressureRow:
    """压力分布上的一个节点。

    seg=0 为入口节点（dpf_pa=dpm_pa=0）；seg=i (i≥1) 为第 i 段末端节点，
    dpf_pa/dpm_pa 是该段自身的沿程/局部压降。dp_mpa 即传给结构侧的净压载荷。
    """

    node: int
    seg: int
    name: str
    x_m: float
    z_m: float
    v_mps: float
    reynolds: float
    friction_factor: float
    dpf_pa: float
    dpm_pa: float
    p_g_mpa: float
    p_abs_mpa: float
    dp_mpa: float


@dataclass(frozen=True)
class PressureResult:
    """流体压力求解结果（solve(case) 的返回值）。"""

    case_id: str
    liquid_id: str
    liquid_name: str
    temperature_c: float
    diameter_mm: float
    length_m: float
    roughness_mm: float
    flow_m3_h: float
    velocity_m_s: float
    reynolds: float
    regime: FlowRegime
    friction_factor: float
    friction_model: str
    local_coefficient: float
    density_kg_m3: float
    viscosity_pa_s: float
    vapor_pressure_kpa: float
    dynamic_pressure_mpa: float
    friction_drop_mpa: float
    local_drop_mpa: float
    total_drop_mpa: float
    source: str
    p_ext_kpa: float
    inlet_p_g_mpa: float
    outlet_p_g_mpa: float
    inlet_p_abs_mpa: float
    outlet_p_abs_mpa: float
    inlet_dp_mpa: float
    outlet_dp_mpa: float
    rows: tuple[PressureRow, ...]
    cavitation: CavitationResult
    external_pressure_nodes: tuple[int, ...]
    error_codes: tuple[str, ...]
    warnings: tuple[str, ...]
    elevation_delta_m: float = 0.0
    elevation_drop_mpa: float = 0.0
    version: str = "2.2.0"

    def to_rows(self) -> list[dict]:
        """内部兼容格式（node/name/...），供 2 号 setPressureFromFluid(rows) 使用。"""
        return [
            {
                "node": r.node,
                "name": r.name,
                "x_m": r.x_m,
                "p_g_mpa": r.p_g_mpa,
                "p_abs_mpa": r.p_abs_mpa,
                "dp_mpa": r.dp_mpa,
            }
            for r in self.rows
        ]

    def to_contract_rows(self) -> list[dict]:
        """规范逐段接口行，键与 pressure_<job>.csv 表头一一对应。"""
        return [
            {
                "seg": r.seg,
                "x_m": r.x_m,
                "z_m": r.z_m,
                "v_mps": r.v_mps,
                "Re": r.reynolds,
                "lambda": r.friction_factor,
                "dpf_Pa": r.dpf_pa,
                "dpm_Pa": r.dpm_pa,
                "p_abs_MPa": r.p_abs_mpa,
                "p_g_MPa": r.p_g_mpa,
                "dp_MPa": r.dp_mpa,
            }
            for r in self.rows
        ]

    def to_csv(self) -> str:
        """返回规范 CSV 文本，表头固定为 CSV_COLUMNS。"""
        buffer = io.StringIO()
        writer = csv.writer(buffer, lineterminator="\n")
        writer.writerow(CSV_COLUMNS)
        for row in self.to_contract_rows():
            writer.writerow([row[col] for col in CSV_COLUMNS])
        return buffer.getvalue()

    def save_csv(self, path: Path | str) -> Path:
        """写出规范 CSV（UTF-8，无 BOM；表头严格为 CSV_COLUMNS）。"""
        path = Path(path)
        path.parent.mkdir(parents=True, exist_ok=True)
        with path.open("w", encoding="utf-8", newline="") as f:
            f.write(self.to_csv())
        return path

    def to_dict(self) -> dict:
        data = {
            "schema": "fluid_pressure.result",
            "version": self.version,
            "case_id": self.case_id,
            "liquid_id": self.liquid_id,
            "liquid_name": self.liquid_name,
            "temperature_c": self.temperature_c,
            "diameter_mm": self.diameter_mm,
            "length_m": self.length_m,
            "roughness_mm": self.roughness_mm,
            "flow_m3_h": self.flow_m3_h,
            "velocity_m_s": self.velocity_m_s,
            "reynolds": self.reynolds,
            "regime": self.regime.value,
            "friction_factor": self.friction_factor,
            "friction_model": self.friction_model,
            "local_coefficient": self.local_coefficient,
            "density_kg_m3": self.density_kg_m3,
            "viscosity_pa_s": self.viscosity_pa_s,
            "vapor_pressure_kpa": self.vapor_pressure_kpa,
            "dynamic_pressure_mpa": self.dynamic_pressure_mpa,
            "friction_drop_mpa": self.friction_drop_mpa,
            "local_drop_mpa": self.local_drop_mpa,
            "total_drop_mpa": self.total_drop_mpa,
            "elevation_delta_m": self.elevation_delta_m,
            "elevation_drop_mpa": self.elevation_drop_mpa,
            "source": self.source,
            "p_ext_kpa": self.p_ext_kpa,
            "inlet_p_g_mpa": self.inlet_p_g_mpa,
            "outlet_p_g_mpa": self.outlet_p_g_mpa,
            "inlet_p_abs_mpa": self.inlet_p_abs_mpa,
            "outlet_p_abs_mpa": self.outlet_p_abs_mpa,
            "inlet_dp_mpa": self.inlet_dp_mpa,
            "outlet_dp_mpa": self.outlet_dp_mpa,
            "rows": self.to_rows(),
            "segment_rows": self.to_contract_rows(),
            "cavitation": asdict(self.cavitation),
            "external_pressure_nodes": list(self.external_pressure_nodes),
            "error_codes": list(self.error_codes),
            "warnings": list(self.warnings),
        }
        return data

    def save_json(self, path: Path | str) -> Path:
        path = Path(path)
        path.parent.mkdir(parents=True, exist_ok=True)
        with path.open("w", encoding="utf-8") as f:
            json.dump(self.to_dict(), f, ensure_ascii=False, indent=2)
        return path


def csv_filename(job: str) -> str:
    """规范压力文件名：pressure_<job>.csv（job 不允许含路径分隔符）。"""
    job = str(job).strip()
    if not job or job in (".", "..") or any(ch in job for ch in "/\\"):
        raise ValueError(f"job 名不合法：{job!r}（不能为空，也不能含路径分隔符）")
    return f"pressure_{job}.csv"


def export_pressure_csv(
    result: PressureResult,
    job: str | None = None,
    out_dir: Path | str = "output",
) -> Path:
    """把 PressureResult 写成 <out_dir>/pressure_<job>.csv，返回文件路径。

    job 默认取 result.case_id；结构侧只应读取 dp_MPa 作为压力载荷。
    """
    path = Path(out_dir) / csv_filename(job if job is not None else result.case_id)
    return result.save_csv(path)


# --------------------------------------------------------------------------
# 基础计算函数
# --------------------------------------------------------------------------

def velocity_from_flow(flow_m3_h: float, diameter_mm: float) -> float:
    """平均流速 v = (4Q) / (π D_i²)，Q 用 m³/h、D_i 用 mm，返回 m/s。"""
    if not math.isfinite(flow_m3_h) or flow_m3_h <= 0:
        raise ValueError(f"体积流量 Q 必须大于 0，当前为 {flow_m3_h} m³/h")
    if not math.isfinite(diameter_mm) or diameter_mm <= 0:
        raise ValueError(f"管内径 D_i 必须大于 0，当前为 {diameter_mm} mm")
    q_m3s = flow_m3_h / 3600.0
    d_m = diameter_mm / 1000.0
    return (4.0 * q_m3s) / (math.pi * d_m * d_m)


def classify_regime(
    re: float,
    lam_max: float = RE_LAMINAR_MAX,
    turb_min: float = RE_TURBULENT_MIN,
) -> FlowRegime:
    """Re < 2300 层流；2300~4000 过渡区；Re > 4000 湍流。"""
    if re < lam_max:
        return FlowRegime.LAMINAR
    if re > turb_min:
        return FlowRegime.TURBULENT
    return FlowRegime.TRANSITIONAL


def blasius_friction_factor(re: float) -> float:
    """Blasius 公式（光滑管）：f = 0.3164 / Re^0.25。"""
    if re <= 0:
        raise ValueError(f"雷诺数必须大于 0，当前为 {re}")
    return 0.3164 / (re ** 0.25)


def colebrook_friction_factor(re: float, relative_roughness: float) -> float:
    """Colebrook 方程迭代求解：1/√f = -2·lg(ε/(3.7D) + 2.51/(Re·√f))。"""
    if re <= 0:
        raise ValueError(f"雷诺数必须大于 0，当前为 {re}")
    if relative_roughness < 0:
        raise ValueError(f"相对粗糙度不能为负，当前为 {relative_roughness}")
    x = -2.0 * math.log10(relative_roughness / 3.7 + 5.74 / (re ** 0.9))
    for _ in range(100):
        x_new = -2.0 * math.log10(relative_roughness / 3.7 + 2.51 * x / re)
        if abs(x_new - x) < 1e-12:
            return 1.0 / (x_new * x_new)
        x = x_new
    raise RuntimeError(f"Colebrook 迭代未收敛（Re={re}, ε/D={relative_roughness}）")


def friction_factor(
    re: float,
    relative_roughness: float,
    regime: FlowRegime,
    *,
    turbulence_model: str = "auto",
    transition_policy: str = "error",
) -> tuple[float, str]:
    """返回 (沿程阻力系数 f, 使用的模型名称)。

    层流：64/Re；
    湍流：Blasius 或 Colebrook，auto 时光滑管且 Re ≤ 1e5 用 Blasius，否则 Colebrook；
    过渡区：transition_policy = error（默认，抛 TransitionZoneError）/ laminar / turbulent。
    """
    if turbulence_model not in ("auto", "blasius", "colebrook"):
        raise ValueError(
            f"未知的 turbulence_model={turbulence_model!r}，可选 'auto' / 'blasius' / 'colebrook'"
        )
    if transition_policy not in ("error", "laminar", "turbulent"):
        raise ValueError(
            f"未知的 transition_policy={transition_policy!r}，可选 'error' / 'laminar' / 'turbulent'"
        )
    if re <= 0:
        raise ValueError(f"雷诺数必须大于 0，当前为 {re}")

    if regime is FlowRegime.LAMINAR:
        return 64.0 / re, "层流 64/Re"

    if regime is FlowRegime.TRANSITIONAL:
        if transition_policy == "error":
            raise TransitionZoneError(
                f"Re = {re:.0f} 落在过渡区（{RE_LAMINAR_MAX:.0f}~{RE_TURBULENT_MIN:.0f}），"
                f"沿程阻力系数没有唯一可靠值；可设置 transition_policy='laminar' 或 'turbulent'"
            )
        if transition_policy == "laminar":
            return 64.0 / re, "过渡区按层流 64/Re"

    # 湍流，或过渡区按湍流处理
    if turbulence_model == "auto":
        if relative_roughness == 0.0 and re <= 1.0e5:
            return blasius_friction_factor(re), "Blasius"
        return colebrook_friction_factor(re, relative_roughness), "Colebrook"
    if turbulence_model == "blasius":
        return blasius_friction_factor(re), "Blasius"
    return colebrook_friction_factor(re, relative_roughness), "Colebrook"


# --------------------------------------------------------------------------
# 局部阻力库与 case 规范化
# --------------------------------------------------------------------------

def load_local_losses(path: Path | str = LOCAL_LOSS_PATH) -> dict[str, dict]:
    """读取局部阻力系数库默认值。"""
    with Path(path).open(encoding="utf-8") as f:
        data = json.load(f)
    return data["items"]


def _as_case(case: PressureCase | dict) -> PressureCase:
    if isinstance(case, PressureCase):
        return case
    if not isinstance(case, dict):
        raise TypeError(f"case 必须是 PressureCase 或 dict，当前为 {type(case).__name__}")

    data = dict(case)
    known = {f.name for f in fields(PressureCase)}
    unknown = sorted(set(data) - known)
    if unknown:
        raise TypeError(f"case 含未知字段：{unknown}")

    raw_fittings = data.pop("fittings", ()) or ()
    raw_segments = data.pop("segments", ()) or ()
    fittings = tuple(
        item if isinstance(item, Fitting) else Fitting(**item) for item in raw_fittings
    )
    segments = tuple(
        item if isinstance(item, Segment) else Segment(**item) for item in raw_segments
    )
    return PressureCase(**data, fittings=fittings, segments=segments)


def _finite(value: float, label: str) -> float:
    value = float(value)
    if not math.isfinite(value):
        raise ValueError(f"{label} 不是有限数：{value!r}")
    return value


# --------------------------------------------------------------------------
# 求解器
# --------------------------------------------------------------------------

class PressureSolver:
    """流体压力求解器。"""

    def __init__(self, library: FluidLibrary | None = None, local_losses: dict | None = None):
        self.library = library or FluidLibrary().load_all()
        self.local_losses = local_losses if local_losses is not None else load_local_losses()
        self.cavitation_check = CavitationCheck()

    def solve(self, case: PressureCase | dict) -> PressureResult:
        c = _as_case(case)
        source = SOURCE_ALIASES.get(c.source, c.source)
        if source not in SOURCES:
            raise ValueError(f"未知压力来源 {c.source!r}，可选：{SOURCES}")
        default_z = _finite(c.z_m, "管道标高 z_m")

        # ---- 1. 输入校验 + 物性插值 ----
        liquid = self.library.get(c.liquid_id)
        temperature = _finite(c.temperature_c, "温度")
        density = liquid.density(temperature)          # kg/m³
        viscosity = liquid.viscosity(temperature)      # Pa·s
        vapor_pressure = liquid.vapor_pressure(temperature)  # kPa

        diameter_mm = _finite(c.diameter_mm, "管内径 D_i")
        if diameter_mm <= 0:
            raise ValueError(f"管内径 D_i 必须大于 0，当前为 {diameter_mm} mm")
        roughness_mm = _finite(c.roughness_mm, "绝对粗糙度")
        if roughness_mm < 0:
            raise ValueError(f"绝对粗糙度不能为负，当前为 {roughness_mm} mm")
        if roughness_mm >= diameter_mm:
            raise ValueError(
                f"绝对粗糙度 {roughness_mm} mm 必须小于管内径 {diameter_mm} mm"
            )

        flow = _finite(c.flow_m3_h, "体积流量 Q")
        velocity = velocity_from_flow(flow, diameter_mm)
        if velocity > MAX_VELOCITY_M_S:
            raise ValueError(
                f"平均流速 v={velocity:.4f} m/s 超出 0~{MAX_VELOCITY_M_S} m/s 允许范围"
            )

        p_ext = _finite(c.p_ext_kpa, "外部环境压力 p_ext")
        if p_ext < P_EXT_MIN_KPA or p_ext > P_EXT_MAX_KPA:
            raise ValueError(
                f"外部环境压力 p_ext 必须在 {P_EXT_MIN_KPA}~{P_EXT_MAX_KPA} kPa 范围内，当前为 {p_ext}"
            )
        p_ext_mpa = p_ext / 1000.0

        elevation_in = _finite(c.elevation_delta_m, "出口相对入口高差 Δz")
        if abs(elevation_in) > 1000.0:
            raise ValueError(f"出口相对入口高差 Δz 必须在 -1000~1000 m 范围内，当前为 {elevation_in}")
        if c.segments and elevation_in != 0.0:
            raise ValueError("使用 segments 时标高由各段 z_m 给出，不能再给 elevation_delta_m")

        # ---- 2. v、Re、流态、沿程阻力系数 ----
        diameter_m = diameter_mm / 1000.0
        reynolds = density * velocity * diameter_m / viscosity
        regime = classify_regime(reynolds)
        relative_roughness = roughness_mm / diameter_mm
        lam, friction_model = friction_factor(
            reynolds,
            relative_roughness,
            regime,
            turbulence_model=c.turbulence_model,
            transition_policy=c.transition_policy,
        )

        # ---- 3. 局部阻力系数合计（0~10，逐件累加，库默认值可改） ----
        steps, total_length, total_zeta, node_names = self._prepare_steps(c, default_z)

        # ---- 3b. 位差项 ρgΔz：segments 用各段 z_m 高差，均匀模式按 Δz 沿管长线性分摊 ----
        if c.segments:
            lift_terms_pa: list[float] = []
            z_prev = 0.0
            for _name, _length, _zeta, seg_z in steps:
                lift_terms_pa.append(density * G * (seg_z - z_prev))
                z_prev = seg_z
            elevation_m = z_prev
        else:
            elevation_m = elevation_in
            lift_terms_pa = [
                density * G * elevation_m * (length / total_length)
                for _name, length, _zeta, _seg_z in steps
            ]
        if abs(elevation_m) > 1000.0:
            raise ValueError(f"出口相对入口高差 Δz 必须在 -1000~1000 m 范围内，当前为 {elevation_m}")
        lift_pa = sum(lift_terms_pa)

        # ---- 4. 动压、沿程/局部/总压降 ----
        q_pa = 0.5 * density * velocity * velocity
        friction_drop_pa = lam * (total_length / diameter_m) * q_pa
        local_drop_pa = total_zeta * q_pa
        total_drop_pa = friction_drop_pa + local_drop_pa
        total_drop_mpa = total_drop_pa / 1.0e6

        # ---- 5. 压力来源 -> 入口表压 ----
        inlet_g_pa = self._inlet_gauge_pa(source, c, density, total_drop_pa)
        if source == "outlet_to_ambient":
            inlet_g_pa = total_drop_pa + lift_pa
        inlet_g_mpa = inlet_g_pa / 1.0e6
        if inlet_g_mpa > MAX_GAUGE_PRESSURE_MPA:
            raise ValueError(
                f"管内表压 {inlet_g_mpa:.3f} MPa 超出 0~{MAX_GAUGE_PRESSURE_MPA} MPa 范围"
            )
        outlet_g_mpa = inlet_g_mpa - total_drop_mpa - lift_pa / 1.0e6

        # ---- 6. 逐段推进压力分布 p(x) ----
        rows: list[PressureRow] = []

        def make_row(
            index: int,
            seg: int,
            name: str,
            x: float,
            z: float,
            dpf_pa: float,
            dpm_pa: float,
            p_g_mpa: float,
        ) -> PressureRow:
            p_abs = p_g_mpa + p_ext_mpa
            return PressureRow(
                node=index,
                seg=seg,
                name=name,
                x_m=x,
                z_m=z,
                v_mps=velocity,
                reynolds=reynolds,
                friction_factor=lam,
                dpf_pa=dpf_pa,
                dpm_pa=dpm_pa,
                p_g_mpa=p_g_mpa,
                p_abs_mpa=p_abs,
                dp_mpa=p_abs - p_ext_mpa,
            )

        inlet_z = 0.0 if c.segments else default_z
        rows.append(make_row(0, 0, "入口", 0.0, inlet_z, 0.0, 0.0, inlet_g_mpa))
        x = 0.0
        p_cur_pa = inlet_g_pa
        last = len(steps) - 1
        for i, (seg_name, seg_length, seg_zeta, seg_z) in enumerate(steps):
            x += seg_length
            dpf_pa = lam * (seg_length / diameter_m) * q_pa
            dpm_pa = seg_zeta * q_pa
            p_cur_pa -= dpf_pa + dpm_pa + lift_terms_pa[i]
            if i == last:
                p_g_mpa = outlet_g_mpa  # 保证端点与总压降严格自洽
            else:
                p_g_mpa = p_cur_pa / 1.0e6
            z_row = seg_z if c.segments else default_z + elevation_m * (x / total_length)
            rows.append(
                make_row(i + 1, i + 1, node_names[i + 1], x, z_row, dpf_pa, dpm_pa, p_g_mpa)
            )

        # ---- 7. 汽蚀校核与外压判定 ----
        cavitation = self.cavitation_check.check(
            [r.x_m for r in rows],
            [r.p_abs_mpa for r in rows],
            vapor_pressure,
        )

        external_nodes = tuple(r.node for r in rows if r.dp_mpa <= 0.0)
        error_codes: list[str] = []
        warnings: list[str] = []
        if external_nodes:
            error_codes.append(ERROR_EXTERNAL_PRESSURE)
            positions = ", ".join(f"x={rows[i].x_m:.2f} m" for i in external_nodes)
            warnings.append(
                f"净压 dp ≤ 0（外压工况）出现在节点 {list(external_nodes)}（{positions}），"
                f"触发 {ERROR_EXTERNAL_PRESSURE}；请提高压力来源后重新计算"
            )
        if not cavitation.passed:
            warnings.append(cavitation.message)

        return PressureResult(
            case_id=str(c.case_id),
            liquid_id=liquid.id,
            liquid_name=liquid.name,
            temperature_c=temperature,
            diameter_mm=diameter_mm,
            length_m=total_length,
            roughness_mm=roughness_mm,
            flow_m3_h=flow,
            velocity_m_s=velocity,
            reynolds=reynolds,
            regime=regime,
            friction_factor=lam,
            friction_model=friction_model,
            local_coefficient=total_zeta,
            density_kg_m3=density,
            viscosity_pa_s=viscosity,
            vapor_pressure_kpa=vapor_pressure,
            dynamic_pressure_mpa=q_pa / 1.0e6,
            friction_drop_mpa=friction_drop_pa / 1.0e6,
            local_drop_mpa=local_drop_pa / 1.0e6,
            total_drop_mpa=total_drop_mpa,
            source=source,
            p_ext_kpa=p_ext,
            inlet_p_g_mpa=inlet_g_mpa,
            outlet_p_g_mpa=outlet_g_mpa,
            inlet_p_abs_mpa=inlet_g_mpa + p_ext_mpa,
            outlet_p_abs_mpa=outlet_g_mpa + p_ext_mpa,
            inlet_dp_mpa=inlet_g_mpa,
            outlet_dp_mpa=outlet_g_mpa,
            rows=tuple(rows),
            cavitation=cavitation,
            external_pressure_nodes=external_nodes,
            error_codes=tuple(error_codes),
            warnings=tuple(warnings),
            elevation_delta_m=elevation_m,
            elevation_drop_mpa=lift_pa / 1.0e6,
        )

    # ---- 内部辅助 ----

    def _prepare_steps(
        self, c: PressureCase, default_z: float
    ) -> tuple[list[tuple[str, float, float, float]], float, float, list[str]]:
        """返回 (各步 (名称, 长度 m, 局部阻力系数, 末端标高 m), 总管长 m, 局部阻力合计, 节点名称列表)。"""
        if c.segments:
            if c.fittings or c.zeta != 0.0:
                raise ValueError("使用 segments 时，局部阻力系数请写在各段 zeta 中，不要再给 fittings 或 zeta")
            steps: list[tuple[str, float, float, float]] = []
            names = ["入口"]
            total_length = 0.0
            total_zeta = 0.0
            for i, seg in enumerate(c.segments):
                length = _finite(seg.length_m, f"第 {i + 1} 段长度")
                if length <= 0:
                    raise ValueError(f"第 {i + 1} 段长度必须大于 0，当前为 {length} m")
                zeta = _finite(seg.zeta, f"第 {i + 1} 段局部阻力系数")
                self._check_zeta(zeta, f"第 {i + 1} 段 zeta")
                seg_z = _finite(seg.z_m, f"第 {i + 1} 段标高 z_m")
                total_length += length
                total_zeta += zeta
                seg_name = seg.name or f"段{i + 1}"
                steps.append((seg_name, length, zeta, seg_z))
                names.append(seg_name)
            self._check_zeta(total_zeta, "各段 zeta 合计")
            return steps, total_length, total_zeta, names

        length = _finite(c.length_m, "管长")
        if length <= 0:
            raise ValueError(f"管长必须大于 0，当前为 {length} m")
        n_points = c.n_points
        if not isinstance(n_points, int) or isinstance(n_points, bool) or n_points < 2:
            raise ValueError(f"压力分布点数 n_points 必须是 ≥2 的整数，当前为 {n_points!r}")
        total_zeta = self._resolve_zeta(c)
        n_steps = n_points - 1
        steps = [
            ("", length / n_steps, total_zeta / n_steps, default_z) for _ in range(n_steps)
        ]
        names = ["入口"] + [f"测点 {i}" for i in range(1, n_steps)] + ["出口"]
        return steps, length, total_zeta, names

    def _resolve_zeta(self, c: PressureCase) -> float:
        extra = _finite(c.zeta, "额外局部阻力系数 zeta")
        self._check_zeta(extra, "额外局部阻力系数 zeta")
        total = extra
        for i, fit in enumerate(c.fittings):
            if not isinstance(fit.count, int) or isinstance(fit.count, bool) or fit.count < 1:
                raise ValueError(f"第 {i + 1} 个局部阻力件的 count 必须是 ≥1 的整数")
            if fit.zeta is None:
                if fit.type not in self.local_losses:
                    keys = "、".join(sorted(self.local_losses))
                    raise ValueError(f"局部阻力库中没有 {fit.type!r}，可选：{keys}")
                piece = float(self.local_losses[fit.type]["zeta"])
            else:
                piece = _finite(fit.zeta, f"局部阻力件 {fit.type} 的 zeta")
            self._check_zeta(piece, f"局部阻力件 {fit.type} 的单件 zeta")
            total += piece * fit.count
        self._check_zeta(total, "局部阻力系数合计 zeta")
        return total

    @staticmethod
    def _check_zeta(value: float, label: str) -> None:
        if value < ZETA_MIN or value > ZETA_MAX:
            raise ValueError(
                f"{label} 必须在 {ZETA_MIN:.0f}~{ZETA_MAX:.0f} 范围内，当前为 {value}"
            )

    @staticmethod
    def _inlet_gauge_pa(source: str, c: PressureCase, density: float, total_drop_pa: float) -> float:
        if source == "pump_head":
            if c.pump_head_m is None:
                raise ValueError("压力来源为泵扬程时必须提供 pump_head_m（H）")
            head = _finite(c.pump_head_m, "泵扬程 H")
            if head <= 0:
                raise ValueError(f"泵扬程 H 必须大于 0，当前为 {head} m")
            return density * G * head
        if source == "tank_head":
            if c.tank_head_m is None:
                raise ValueError("压力来源为高位槽液位时必须提供 tank_head_m（h）")
            head = _finite(c.tank_head_m, "高位槽液位 h")
            if head <= 0:
                raise ValueError(f"高位槽液位 h 必须大于 0，当前为 {head} m")
            return density * G * head
        if source == "inlet_pressure":
            if c.inlet_pressure_mpa is None:
                raise ValueError("压力来源为系统入口压力时必须提供 inlet_pressure_mpa（p_in）")
            p_in = _finite(c.inlet_pressure_mpa, "系统入口压力 p_in")
            if p_in < 0:
                raise ValueError(f"系统入口压力 p_in（表压）不能为负，当前为 {p_in} MPa")
            return p_in * 1.0e6
        # outlet_to_ambient：出口表压为 0，入口压力由总压降反推
        return total_drop_pa


def solve(case: PressureCase | dict, library: FluidLibrary | None = None) -> PressureResult:
    """模块级便捷入口：solve(case) -> PressureResult。"""
    return PressureSolver(library=library).solve(case)
