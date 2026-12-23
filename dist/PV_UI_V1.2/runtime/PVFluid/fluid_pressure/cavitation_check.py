"""CavitationCheck：汽蚀校核（FR-14）。

判据：
    p_abs,min >= p_v + 30 kPa   -> 通过
    p_abs,min <  p_v + 30 kPa   -> 告警，并给出最小压力点位置与改进建议

单位：压力长度用 m，绝压用 MPa，饱和蒸气压用 kPa。内部统一换算成 kPa 比较。
"""

from __future__ import annotations

import math
from dataclasses import dataclass

DEFAULT_REQUIRED_MARGIN_KPA = 30.0


@dataclass(frozen=True)
class CavitationResult:
    """汽蚀校核结果。"""

    passed: bool
    p_abs_min_kpa: float          # 全线最小绝压
    p_v_kpa: float                # 介质饱和蒸气压
    threshold_kpa: float          # 门槛 = p_v + required_margin
    required_margin_kpa: float    # 要求裕量，默认 30 kPa
    margin_kpa: float             # 实际裕量 = p_abs_min - p_v
    node_index: int               # 最小绝压所在节点序号
    location_x_m: float           # 最小绝压所在位置（沿管长 m）
    suggestions: tuple[str, ...]  # 不通过时的改进建议
    message: str


class CavitationCheck:
    """汽蚀校核器。"""

    def __init__(self, required_margin_kpa: float = DEFAULT_REQUIRED_MARGIN_KPA):
        if not math.isfinite(required_margin_kpa) or required_margin_kpa < 0:
            raise ValueError(f"required_margin_kpa 必须是非负数，当前为 {required_margin_kpa}")
        self.required_margin_kpa = float(required_margin_kpa)

    def check(
        self,
        x_m: list[float] | tuple[float, ...],
        p_abs_mpa: list[float] | tuple[float, ...],
        vapor_pressure_kpa: float,
        required_margin_kpa: float | None = None,
    ) -> CavitationResult:
        """沿线做汽蚀校核。

        x_m：各节点位置 m
        p_abs_mpa：各节点绝压 MPa
        vapor_pressure_kpa：该温度下介质饱和蒸气压 kPa
        """
        xs = [float(v) for v in x_m]
        ps_mpa = [float(v) for v in p_abs_mpa]
        if len(xs) == 0 or len(xs) != len(ps_mpa):
            raise ValueError(
                f"位置点数（{len(xs)}）与压力点数（{len(ps_mpa)}）不一致或为空"
            )
        if any(not math.isfinite(v) for v in xs) or any(not math.isfinite(v) for v in ps_mpa):
            raise ValueError("位置或压力值含非法数值（NaN/inf）")
        if not math.isfinite(vapor_pressure_kpa) or vapor_pressure_kpa < 0:
            raise ValueError(f"饱和蒸气压必须是非负数，当前为 {vapor_pressure_kpa} kPa")

        margin_required = self.required_margin_kpa if required_margin_kpa is None else float(required_margin_kpa)
        if not math.isfinite(margin_required) or margin_required < 0:
            raise ValueError(f"required_margin_kpa 必须是非负数，当前为 {required_margin_kpa}")

        p_abs_kpa = [p * 1000.0 for p in ps_mpa]
        min_value = min(p_abs_kpa)
        node_index = p_abs_kpa.index(min_value)
        p_v = float(vapor_pressure_kpa)
        threshold = p_v + margin_required
        margin = min_value - p_v
        passed = min_value + 1e-9 >= threshold
        location_x = xs[node_index]

        if passed:
            suggestions: tuple[str, ...] = ()
            message = (
                f"汽蚀校核通过：最小绝压 {min_value:.3f} kPa（位置 x={location_x:.2f} m）"
                f" ≥ 判据 {threshold:.3f} kPa（p_v={p_v:.3f} kPa + {margin_required:.1f} kPa），"
                f"裕量 {margin:.3f} kPa"
            )
        else:
            suggestions = (
                "提高压力来源：增大泵扬程 H、高位槽液位 h 或系统入口压力 p_in",
                "减小流动损失：增大管内径 D_i、降低体积流量 Q、缩短管长或减少弯头/阀门等局部阻力",
                "降低介质温度，从而降低饱和蒸气压 p_v",
                "调整出口边界或适当提高外部环境压力 p_ext（若工况允许）",
                f"重点关注最小压力点位置 x={location_x:.2f} m，避免该处出现汽蚀",
            )
            message = (
                f"汽蚀告警：最小绝压 {min_value:.3f} kPa（位置 x={location_x:.2f} m）"
                f" < 判据 {threshold:.3f} kPa（p_v={p_v:.3f} kPa + {margin_required:.1f} kPa），"
                f"裕量仅 {margin:.3f} kPa"
            )

        return CavitationResult(
            passed=passed,
            p_abs_min_kpa=min_value,
            p_v_kpa=p_v,
            threshold_kpa=threshold,
            required_margin_kpa=margin_required,
            margin_kpa=margin,
            node_index=node_index,
            location_x_m=location_x,
            suggestions=suggestions,
            message=message,
        )
