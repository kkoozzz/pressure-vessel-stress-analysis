"""第 4 步：流体 → 结构 的压力传递契约。

流体侧产出 PressureField（中性数据对象），结构侧只认这个对象，
不依赖流体模块内部的类。接口约定：

- 压力单位 Pa，坐标单位 m；
- pressure_type: "gauge"（表压，相对大气）或 "absolute"（绝压）；
- 压力为正表示“压向壁面”的压缩载荷，作用方向为所关联表面的内法向；
- version 写进数据里，字段一变就要升版本，接收侧校验版本。

本文件同时提供一个“假的结构侧接收器” StubStructuralReceiver，
用于在真结构模块接进来之前跑通接口集成测试。
"""

from __future__ import annotations

import json
import math
from dataclasses import dataclass
from pathlib import Path

from .pressure_drop import PressureDropResult

PRESSURE_FIELD_VERSION = "1.0"
SCHEMA_NAME = "fluid.pressure_field"
SUPPORTED_PRESSURE_TYPES = ("gauge", "absolute")


class PressureContractError(ValueError):
    """压力传递契约被破坏：版本、单位、字段长度、数值不合法等。"""


@dataclass(frozen=True)
class PressureField:
    """沿某个表面/区域的压力分布，由流体侧生成，结构侧读取。"""

    case_id: str
    region: str
    points_m: tuple[tuple[float, float, float], ...]
    pressures_pa: tuple[float, ...]
    pressure_type: str = "gauge"
    load_step: str = "static"
    source_module: str = "fluid"
    version: str = PRESSURE_FIELD_VERSION

    def validate(self) -> None:
        if self.version != PRESSURE_FIELD_VERSION:
            raise PressureContractError(
                f"不支持的压力场版本 {self.version!r}，本侧只认 {PRESSURE_FIELD_VERSION!r}"
            )
        if self.source_module != "fluid":
            raise PressureContractError(
                f"source_module 应为 'fluid'，当前为 {self.source_module!r}"
            )
        if not self.case_id.strip():
            raise PressureContractError("case_id 不能为空")
        if not self.region.strip():
            raise PressureContractError("region 不能为空")
        if self.pressure_type not in SUPPORTED_PRESSURE_TYPES:
            raise PressureContractError(
                f"pressure_type 只能是 {SUPPORTED_PRESSURE_TYPES}，当前为 {self.pressure_type!r}"
            )
        if not self.points_m or not self.pressures_pa:
            raise PressureContractError("压力场不能为空")
        if len(self.points_m) != len(self.pressures_pa):
            raise PressureContractError(
                f"坐标点数 {len(self.points_m)} 与压力值个数 {len(self.pressures_pa)} 不一致"
            )
        for point in self.points_m:
            if len(point) != 3 or not all(math.isfinite(v) for v in point):
                raise PressureContractError(f"坐标点不合法：{point!r}")
        for value in self.pressures_pa:
            if not math.isfinite(value):
                raise PressureContractError(f"压力值不合法：{value!r}")


def pipe_pressure_field(
    drop: PressureDropResult,
    inlet_pressure: float,
    case_id: str,
    region: str = "pipe_inner_wall",
    n_points: int = 11,
    pressure_type: str = "gauge",
    load_step: str = "static",
) -> PressureField:
    """按直管结果生成沿管轴线的压力分布（第一版简化）。

    - 入口 x=0 压力为 inlet_pressure，出口 x=L 压力为 inlet_pressure - 总压降；
    - 沿程和局部损失一起按长度线性摊开，取 n_points 个等间距站点，坐标在 x 轴上；
    - 以后接入三维壁面压力结果时，按同样的 PressureField 契约填点即可。
    """
    if n_points < 2:
        raise ValueError(f"站点数至少为 2，当前为 {n_points}")
    if not math.isfinite(inlet_pressure):
        raise ValueError(f"入口压力不合法：{inlet_pressure!r}")

    n_intervals = n_points - 1
    points = []
    pressures = []
    for i in range(n_points):
        ratio = i / n_intervals
        points.append((ratio * drop.length, 0.0, 0.0))
        pressures.append(inlet_pressure - ratio * drop.total_drop)

    field = PressureField(
        case_id=case_id,
        region=region,
        points_m=tuple(points),
        pressures_pa=tuple(pressures),
        pressure_type=pressure_type,
        load_step=load_step,
    )
    field.validate()
    return field


def pressure_field_to_dict(field: PressureField) -> dict:
    field.validate()
    return {
        "schema": SCHEMA_NAME,
        "version": field.version,
        "case_id": field.case_id,
        "source_module": field.source_module,
        "region": field.region,
        "pressure_type": field.pressure_type,
        "load_step": field.load_step,
        "unit": "Pa",
        "coordinate_unit": "m",
        "points": [list(p) for p in field.points_m],
        "pressures": list(field.pressures_pa),
    }


def pressure_field_from_dict(data: dict) -> PressureField:
    if data.get("schema") != SCHEMA_NAME:
        raise PressureContractError(
            f"schema 应为 {SCHEMA_NAME!r}，当前为 {data.get('schema')!r}"
        )
    if data.get("unit") != "Pa" or data.get("coordinate_unit") != "m":
        raise PressureContractError(
            f"单位必须是 Pa 和 m，当前为 {data.get('unit')!r} 和 {data.get('coordinate_unit')!r}"
        )
    try:
        field = PressureField(
            case_id=str(data["case_id"]),
            region=str(data["region"]),
            source_module=str(data["source_module"]),
            pressure_type=str(data["pressure_type"]),
            load_step=str(data["load_step"]),
            version=str(data["version"]),
            points_m=tuple(tuple(float(v) for v in p) for p in data["points"]),
            pressures_pa=tuple(float(v) for v in data["pressures"]),
        )
    except (KeyError, TypeError, ValueError) as exc:
        raise PressureContractError(f"压力场数据格式不对：{exc}") from exc
    field.validate()
    return field


def save_pressure_field(field: PressureField, path: Path | str) -> Path:
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("w", encoding="utf-8") as f:
        json.dump(pressure_field_to_dict(field), f, ensure_ascii=False, indent=2)
    return path


def load_pressure_field(path: Path | str) -> PressureField:
    try:
        with Path(path).open(encoding="utf-8") as f:
            data = json.load(f)
    except json.JSONDecodeError as exc:
        raise PressureContractError(f"不是合法的 JSON：{exc}") from exc
    if not isinstance(data, dict):
        raise PressureContractError("压力场文件顶层必须是 JSON 对象")
    return pressure_field_from_dict(data)


@dataclass(frozen=True)
class PressureSummary:
    """结构侧读完压力场后的摘要，用于接口测试比对。"""

    case_id: str
    region: str
    point_count: int
    p_min_pa: float
    p_max_pa: float
    p_mean_pa: float
    pressure_type: str


class StubStructuralReceiver:
    """结构侧的“假接收器”。

    只做两件事：按契约校验 PressureField、汇总压力值。
    接口测试拿它验证“流体算出来的压力，结构侧能正确读走”。
    真的结构模块到位后，用它替换这个类。
    """

    def receive(self, field: PressureField) -> PressureSummary:
        field.validate()
        values = field.pressures_pa
        return PressureSummary(
            case_id=field.case_id,
            region=field.region,
            point_count=len(values),
            p_min_pa=min(values),
            p_max_pa=max(values),
            p_mean_pa=sum(values) / len(values),
            pressure_type=field.pressure_type,
        )
