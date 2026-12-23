"""FluidLibrary：液体物性库（5 号模块）。

公开单位（与数据字典一致）：
- 温度 °C
- 密度 kg/m³
- 动力粘度 Pa·s
- 运动粘度 m²/s
- 比热容 J/(kg·K)
- 导热系数 W/(m·K)
- 饱和蒸气压 kPa

JSON 数据文件位于 data/liquids/，每个介质一个文件；查询任意温度时线性插值，
超出介质温度范围直接报错，不做外推。
"""

from __future__ import annotations

import json
import math
from pathlib import Path

DATA_DIR = Path(__file__).resolve().parent.parent / "data" / "liquids"

_REQUIRED_COLUMNS = (
    "T_C",
    "density_kg_m3",
    "viscosity_Pa_s",
    "cp_J_kg_K",
    "conductivity_W_m_K",
    "vapor_pressure_kPa",
)


class FluidProperties:
    """一种液体介质的物性表。"""

    def __init__(self, data: dict):
        self.id = data["id"]
        self.name = data["name"]
        self.source = data["source"]
        self.version = data["version"]
        self.t_min_c, self.t_max_c = data["temperature_range_C"]

        table = data["table"]
        missing = [key for key in _REQUIRED_COLUMNS if key not in table]
        if missing:
            raise ValueError(f"{self.id} 缺少物性列：{missing}")

        self._t = [float(v) for v in table["T_C"]]
        if len(self._t) < 2:
            raise ValueError(f"{self.id} 至少需要 2 个温度采样点")
        if any(b <= a for a, b in zip(self._t, self._t[1:])):
            raise ValueError(f"{self.id} 的 T_C 必须严格递增")
        for key in _REQUIRED_COLUMNS[1:]:
            values = table[key]
            if len(values) != len(self._t):
                raise ValueError(f"{self.id} 的 {key} 点数与 T_C 不一致")
            if any(not math.isfinite(v) or v <= 0 for v in values):
                raise ValueError(f"{self.id} 的 {key} 必须全部为正的有限数")

        self._density = [float(v) for v in table["density_kg_m3"]]
        self._viscosity = [float(v) for v in table["viscosity_Pa_s"]]
        self._cp = [float(v) for v in table["cp_J_kg_K"]]
        self._conductivity = [float(v) for v in table["conductivity_W_m_K"]]
        self._vapor = [float(v) for v in table["vapor_pressure_kPa"]]

    def _interp(self, values: list[float], temperature_c: float, label: str) -> float:
        if not math.isfinite(temperature_c):
            raise ValueError(f"温度不合法：{temperature_c!r}")
        if temperature_c < self.t_min_c or temperature_c > self.t_max_c:
            raise ValueError(
                f"温度 {temperature_c} °C 超出 {self.id} 的范围 "
                f"[{self.t_min_c}, {self.t_max_c}] °C"
            )
        for i in range(len(self._t) - 1):
            t0, t1 = self._t[i], self._t[i + 1]
            if t0 <= temperature_c <= t1:
                if temperature_c == t1:
                    return values[i + 1]
                ratio = (temperature_c - t0) / (t1 - t0)
                return values[i] + ratio * (values[i + 1] - values[i])
        raise ValueError(f"温度 {temperature_c} °C 不在 {self.id} 的 {label} 表格内")

    def density(self, temperature_c: float) -> float:
        """密度，kg/m³。"""
        return self._interp(self._density, temperature_c, "密度")

    def viscosity(self, temperature_c: float) -> float:
        """动力粘度 μ，Pa·s。"""
        return self._interp(self._viscosity, temperature_c, "粘度")

    def kinematic_viscosity(self, temperature_c: float) -> float:
        """运动粘度 ν = μ/ρ，m²/s。"""
        return self.viscosity(temperature_c) / self.density(temperature_c)

    def cp(self, temperature_c: float) -> float:
        """比热容，J/(kg·K)。"""
        return self._interp(self._cp, temperature_c, "比热")

    def conductivity(self, temperature_c: float) -> float:
        """导热系数，W/(m·K)。"""
        return self._interp(self._conductivity, temperature_c, "导热系数")

    def vapor_pressure(self, temperature_c: float) -> float:
        """饱和蒸气压 p_v，kPa。"""
        return self._interp(self._vapor, temperature_c, "饱和蒸气压")


class FluidLibrary:
    """介质库：扫描 data/liquids/*.json 并加载全部液体。"""

    def __init__(self, data_dir: Path | str = DATA_DIR):
        self.data_dir = Path(data_dir)
        self._fluids: dict[str, FluidProperties] = {}

    def load_all(self) -> "FluidLibrary":
        for path in sorted(self.data_dir.glob("*.json")):
            with path.open(encoding="utf-8") as f:
                fluid = FluidProperties(json.load(f))
            if fluid.id in self._fluids:
                raise ValueError(f"介质 id 重复：{fluid.id}")
            self._fluids[fluid.id] = fluid
        return self

    def get(self, liquid_id: str) -> FluidProperties:
        if liquid_id not in self._fluids:
            names = "、".join(sorted(self._fluids)) or "（空）"
            raise KeyError(f"介质库中没有 {liquid_id!r}，可选：{names}")
        return self._fluids[liquid_id]

    def names(self) -> list[str]:
        return sorted(self._fluids)
