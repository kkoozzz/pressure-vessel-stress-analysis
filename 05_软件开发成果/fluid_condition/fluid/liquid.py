"""液体物性库：从 JSON 读取介质数据，按温度查询物性。

约定：
- 所有物理量一律使用国际单位制（SI）：温度 K、密度 kg/m3、粘度 Pa·s。
- 超出 JSON 中给出的温度范围时直接报错，不做外推。
"""

from __future__ import annotations

import json
from pathlib import Path

DATA_DIR = Path(__file__).resolve().parent.parent / "data" / "liquids"


class LiquidProperty:
    """一种液体的物性，数据来自 JSON 文件。"""

    def __init__(self, data: dict):
        self.id = data["id"]
        self.name = data["name"]
        self.source = data["source"]
        self.version = data["version"]
        self.t_min, self.t_max = data["temperature_range_K"]

        table = data["table"]
        self._T = table["T_K"]
        self._density = table["density_kg_m3"]
        self._viscosity = table["viscosity_Pa_s"]
        self._cp = table["cp_J_kg_K"]
        self._conductivity = table["conductivity_W_m_K"]

    def _interp(self, values: list, temperature: float) -> float:
        if temperature < self.t_min or temperature > self.t_max:
            raise ValueError(
                f"温度 {temperature} K 超出 {self.id} 的范围 "
                f"[{self.t_min}, {self.t_max}] K"
            )
        for i in range(len(self._T) - 1):
            t0, t1 = self._T[i], self._T[i + 1]
            if t0 <= temperature <= t1:
                if temperature == t1:
                    return float(values[i + 1])
                ratio = (temperature - t0) / (t1 - t0)
                return values[i] + ratio * (values[i + 1] - values[i])
        return float(values[-1])

    def density(self, temperature: float) -> float:
        """密度，kg/m3。temperature 单位 K。"""
        return self._interp(self._density, temperature)

    def viscosity(self, temperature: float) -> float:
        """动力粘度 μ，Pa·s。temperature 单位 K。"""
        return self._interp(self._viscosity, temperature)

    def kinematic_viscosity(self, temperature: float) -> float:
        """运动粘度 ν = μ/ρ，m2/s。"""
        return self.viscosity(temperature) / self.density(temperature)

    def cp(self, temperature: float) -> float:
        """定压比热容，J/(kg·K)。"""
        return self._interp(self._cp, temperature)

    def conductivity(self, temperature: float) -> float:
        """导热系数，W/(m·K)。"""
        return self._interp(self._conductivity, temperature)


class LiquidLibrary:
    """液体库：扫描 data/liquids 目录下的全部 JSON 文件。"""

    def __init__(self, data_dir: Path = DATA_DIR):
        self.data_dir = Path(data_dir)
        self._liquids: dict[str, LiquidProperty] = {}

    def load_all(self) -> "LiquidLibrary":
        for path in sorted(self.data_dir.glob("*.json")):
            with path.open(encoding="utf-8") as f:
                liquid = LiquidProperty(json.load(f))
            if liquid.id in self._liquids:
                raise ValueError(f"液体 id 重复：{liquid.id}")
            self._liquids[liquid.id] = liquid
        return self

    def get(self, liquid_id: str) -> LiquidProperty:
        if liquid_id not in self._liquids:
            names = "、".join(sorted(self._liquids)) or "（空）"
            raise KeyError(f"液体库中没有 {liquid_id!r}，可选：{names}")
        return self._liquids[liquid_id]

    def names(self) -> list[str]:
        return sorted(self._liquids)
