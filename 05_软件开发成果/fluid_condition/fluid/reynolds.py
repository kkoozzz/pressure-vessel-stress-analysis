"""第 2 步：算雷诺数 Re，并判断层流 / 过渡区 / 湍流。

公式：
    Re = ρ · v · D / μ
    ρ：密度 kg/m3     v：流速 m/s     D：管内径 m     μ：动力粘度 Pa·s

约定：本文件所有量都用 SI 单位（K、m、m/s、m3/s）。
      界面上常用的 °C、mm、m3/h，在 demo 或界面层换算好再传进来。
"""

from __future__ import annotations

import math
from dataclasses import dataclass
from enum import Enum

from .liquid import LiquidProperty

# 常用判据（圆管）：Re < 2300 层流，2300~4000 过渡区，Re > 4000 湍流
DEFAULT_RE_LAMINAR_MAX = 2300.0
DEFAULT_RE_TURBULENT_MIN = 4000.0


class FlowRegime(Enum):
    LAMINAR = "层流"
    TRANSITIONAL = "过渡区"
    TURBULENT = "湍流"


@dataclass(frozen=True)
class ReynoldsResult:
    """一次 Re 计算的全部结果，中间量也留着，方便核对。"""

    re: float
    regime: FlowRegime
    density: float      # kg/m3
    viscosity: float    # Pa·s
    velocity: float     # m/s
    diameter: float     # m
    temperature: float  # K


def velocity_from_flow(volumetric_flow: float, diameter: float) -> float:
    """由体积流量（m3/s）和管内径（m）算平均流速（m/s）。"""
    if diameter <= 0:
        raise ValueError(f"管内径必须大于 0，当前为 {diameter} m")
    if volumetric_flow <= 0:
        raise ValueError(f"体积流量必须大于 0，当前为 {volumetric_flow} m3/s")
    area = math.pi * diameter * diameter / 4.0
    return volumetric_flow / area


def classify_regime(
    re: float,
    lam_max: float = DEFAULT_RE_LAMINAR_MAX,
    turb_min: float = DEFAULT_RE_TURBULENT_MIN,
) -> FlowRegime:
    """按 Re 判断流态。阈值可改，默认 2300 / 4000。"""
    if re < lam_max:
        return FlowRegime.LAMINAR
    if re > turb_min:
        return FlowRegime.TURBULENT
    return FlowRegime.TRANSITIONAL


def reynolds_number(
    liquid: LiquidProperty,
    temperature: float,
    diameter: float,
    velocity: float,
    *,
    lam_max: float = DEFAULT_RE_LAMINAR_MAX,
    turb_min: float = DEFAULT_RE_TURBULENT_MIN,
) -> ReynoldsResult:
    """给定液体、温度（K）、管内径（m）、流速（m/s），算 Re 并判断流态。"""
    if diameter <= 0:
        raise ValueError(f"管内径必须大于 0，当前为 {diameter} m")
    if velocity <= 0:
        raise ValueError(f"流速必须大于 0，当前为 {velocity} m/s")

    density = liquid.density(temperature)      # 温度超范围会在这里报错
    viscosity = liquid.viscosity(temperature)

    re = density * velocity * diameter / viscosity
    regime = classify_regime(re, lam_max, turb_min)
    return ReynoldsResult(
        re=re,
        regime=regime,
        density=density,
        viscosity=viscosity,
        velocity=velocity,
        diameter=diameter,
        temperature=temperature,
    )


def reynolds_from_flow(
    liquid: LiquidProperty,
    temperature: float,
    diameter: float,
    volumetric_flow: float,
    *,
    lam_max: float = DEFAULT_RE_LAMINAR_MAX,
    turb_min: float = DEFAULT_RE_TURBULENT_MIN,
) -> ReynoldsResult:
    """由体积流量（m3/s）算 Re 的便捷入口。"""
    velocity = velocity_from_flow(volumetric_flow, diameter)
    return reynolds_number(
        liquid, temperature, diameter, velocity, lam_max=lam_max, turb_min=turb_min
    )
