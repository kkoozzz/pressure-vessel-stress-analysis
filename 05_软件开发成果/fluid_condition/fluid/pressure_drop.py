"""第 3 步：圆管压降 = 沿程压降 + 局部压降（不可压、牛顿流体、稳态）。

公式：
    动压        q  = 0.5 · ρ · v²
    沿程压降    Δp_f = f · (L / D) · q
    局部压降    Δp_K = K · q                （K 为局部阻力系数合计）
    总压降      Δp   = Δp_f + Δp_K

沿程阻力系数 f（Darcy 形式）：
    层流        f = 64 / Re
    湍流        Colebrook 方程：1/√f = -2·lg( ε/(3.7D) + 2.51/(Re·√f) )，迭代求解
    过渡区      没有单一可靠公式，默认报错，由调用者决定按层流还是湍流处理

约定：所有量用 SI（K、m、m/s、m3/s、Pa）。
"""

from __future__ import annotations

import math
from dataclasses import dataclass

from .liquid import LiquidProperty
from .reynolds import (
    DEFAULT_RE_LAMINAR_MAX,
    DEFAULT_RE_TURBULENT_MIN,
    FlowRegime,
    reynolds_number,
    velocity_from_flow,
)


class TransitionZoneError(ValueError):
    """Re 落在过渡区（2300~4000），沿程阻力系数没有可靠取值。"""


@dataclass(frozen=True)
class PressureDropResult:
    """一次压降计算的全部结果，中间量都保留，便于核对和写报告。"""

    re: float
    regime: FlowRegime
    friction_factor: float      # 沿程阻力系数 f（无量纲）
    velocity: float             # m/s
    density: float              # kg/m3
    viscosity: float            # Pa·s
    dynamic_pressure: float     # 动压 q，Pa
    friction_drop: float        # 沿程压降，Pa
    local_drop: float           # 局部压降，Pa
    total_drop: float           # 总压降，Pa
    length: float               # 管长 m
    diameter: float             # 管内径 m
    roughness: float            # 绝对粗糙度 m
    local_coefficient: float    # 局部阻力系数合计 K
    temperature: float          # K


def colebrook_friction_factor(re: float, relative_roughness: float) -> float:
    """迭代求解 Colebrook 方程，返回 f。relative_roughness = ε / D。"""
    if re <= 0:
        raise ValueError(f"雷诺数必须大于 0，当前为 {re}")
    if relative_roughness < 0:
        raise ValueError(f"相对粗糙度不能为负，当前为 {relative_roughness}")

    # 初值：Swamee-Jain 近似式；迭代 x = 1/sqrt(f)
    x = -2.0 * math.log10(relative_roughness / 3.7 + 5.74 / (re ** 0.9))
    for _ in range(100):
        x_new = -2.0 * math.log10(relative_roughness / 3.7 + 2.51 * x / re)
        if abs(x_new - x) < 1e-12:
            return 1.0 / (x_new * x_new)
        x = x_new
    raise RuntimeError(
        f"Colebrook 迭代未收敛（Re={re}, ε/D={relative_roughness}）"
    )


def friction_factor(
    re: float,
    relative_roughness: float,
    regime: FlowRegime,
    transition_policy: str = "error",
) -> float:
    """按流态算沿程阻力系数。

    transition_policy 只在过渡区生效：
      "error"     -> 抛 TransitionZoneError（默认）
      "laminar"   -> 按 64/Re 处理
      "turbulent" -> 按 Colebrook 处理
    """
    if transition_policy not in ("error", "laminar", "turbulent"):
        raise ValueError(
            f"未知的 transition_policy={transition_policy!r}，可选 'error' / 'laminar' / 'turbulent'"
        )
    if regime is FlowRegime.LAMINAR:
        if re <= 0:
            raise ValueError(f"雷诺数必须大于 0，当前为 {re}")
        return 64.0 / re
    if regime is FlowRegime.TURBULENT:
        return colebrook_friction_factor(re, relative_roughness)

    # 过渡区
    if transition_policy == "error":
        raise TransitionZoneError(
            f"Re = {re:.0f} 落在过渡区（{DEFAULT_RE_LAMINAR_MAX:.0f}~"
            f"{DEFAULT_RE_TURBULENT_MIN:.0f}），沿程阻力系数没有唯一可靠值；"
            f"可显式指定 transition_policy='laminar' 或 'turbulent'"
        )
    if transition_policy == "laminar":
        return 64.0 / re
    if transition_policy == "turbulent":
        return colebrook_friction_factor(re, relative_roughness)
    raise ValueError(
        f"未知的 transition_policy={transition_policy!r}，可选 'error' / 'laminar' / 'turbulent'"
    )


def pressure_drop(
    liquid: LiquidProperty,
    temperature: float,
    diameter: float,
    length: float,
    velocity: float,
    roughness: float = 0.0,
    local_coefficient: float = 0.0,
    *,
    lam_max: float = DEFAULT_RE_LAMINAR_MAX,
    turb_min: float = DEFAULT_RE_TURBULENT_MIN,
    transition_policy: str = "error",
) -> PressureDropResult:
    """给定液体、温度、管径、管长、流速，算总压降。

    roughness：管壁绝对粗糙度 ε，m
    local_coefficient：全部局部阻力系数之和 K（弯头、阀门等）
    """
    if length < 0:
        raise ValueError(f"管长不能为负，当前为 {length} m")
    if roughness < 0:
        raise ValueError(f"绝对粗糙度不能为负，当前为 {roughness} m")
    if local_coefficient < 0:
        raise ValueError(f"局部阻力系数合计不能为负，当前为 {local_coefficient}")
    if diameter <= 0:
        raise ValueError(f"管内径必须大于 0，当前为 {diameter} m")
    if roughness >= diameter:
        raise ValueError(f"绝对粗糙度 {roughness} m 不能大于等于管内径 {diameter} m")

    reynolds = reynolds_number(
        liquid, temperature, diameter, velocity, lam_max=lam_max, turb_min=turb_min
    )
    relative_roughness = roughness / diameter

    f = friction_factor(
        reynolds.re, relative_roughness, reynolds.regime, transition_policy
    )

    dynamic_pressure = 0.5 * reynolds.density * reynolds.velocity ** 2
    friction_drop = f * (length / diameter) * dynamic_pressure
    local_drop = local_coefficient * dynamic_pressure
    total_drop = friction_drop + local_drop

    return PressureDropResult(
        re=reynolds.re,
        regime=reynolds.regime,
        friction_factor=f,
        velocity=reynolds.velocity,
        density=reynolds.density,
        viscosity=reynolds.viscosity,
        dynamic_pressure=dynamic_pressure,
        friction_drop=friction_drop,
        local_drop=local_drop,
        total_drop=total_drop,
        length=length,
        diameter=diameter,
        roughness=roughness,
        local_coefficient=local_coefficient,
        temperature=temperature,
    )


def pressure_drop_from_flow(
    liquid: LiquidProperty,
    temperature: float,
    diameter: float,
    length: float,
    volumetric_flow: float,
    roughness: float = 0.0,
    local_coefficient: float = 0.0,
    *,
    lam_max: float = DEFAULT_RE_LAMINAR_MAX,
    turb_min: float = DEFAULT_RE_TURBULENT_MIN,
    transition_policy: str = "error",
) -> PressureDropResult:
    """由体积流量（m3/s）算总压降的便捷入口。"""
    velocity = velocity_from_flow(volumetric_flow, diameter)
    return pressure_drop(
        liquid,
        temperature,
        diameter,
        length,
        velocity,
        roughness,
        local_coefficient,
        lam_max=lam_max,
        turb_min=turb_min,
        transition_policy=transition_policy,
    )
