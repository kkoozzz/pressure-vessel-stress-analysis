"""PVUI ↔ 5 号 PVFluid 的 JSON 桥（V1.0 集成版界面联调用）。

用法：
    python pvfluid_bridge.py < input.json
stdin 为 UTF-8 JSON，stdout 为 UTF-8 JSON：
    成功：{"ok": true, "result": {与 PressureResult.to_dict() 一致}}
    失败：{"ok": false, "error": "错误说明"}

输入字段（与 2 号 FluidCaseInput 对应）：
    liquid_id / diameter_mm / length_m / flow_m3_h / source /
    pump_head_m / tank_head_m / inlet_pressure_mpa / p_ext_kpa /
    zeta（总局部阻力） / roughness_mm / temperature_c / case_id /
    delta_z_m（可选，出口相对入口高差 m，旧名 elevation_delta_m 亦可）

source 取值：pump_head / tank_head / inlet_pressure / outlet_ambient；
规范名 outlet_to_ambient 与旧名 outlet_ambient 等价，未知来源明确报错。
"""

from __future__ import annotations

import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from fluid_pressure import solve  # noqa: E402

SOURCE_MAP = {
    "pump_head": "pump_head",
    "tank_head": "tank_head",
    "inlet_pressure": "inlet_pressure",
    "outlet_ambient": "outlet_ambient",
    # 数据字典规范名（v2.1+）；界面桥接仍发送旧别名 outlet_ambient，两者等价
    "outlet_to_ambient": "outlet_to_ambient",
}


def _build_case(payload: dict) -> dict:
    raw_source = str(payload.get("source", "pump_head"))
    source = SOURCE_MAP.get(raw_source)
    if source is None:
        raise ValueError(
            f"未知压力来源 {raw_source!r}，可选：{', '.join(sorted(SOURCE_MAP))}"
        )
    case = {
        "case_id": str(payload.get("case_id", "UI-CASE")),
        "liquid_id": str(payload["liquid_id"]),
        "temperature_c": float(payload.get("temperature_c", 20.0)),
        "diameter_mm": float(payload["diameter_mm"]),
        "length_m": float(payload["length_m"]),
        "flow_m3_h": float(payload["flow_m3_h"]),
        "roughness_mm": float(payload.get("roughness_mm", 0.045)),
        "elevation_delta_m": float(payload.get("delta_z_m", payload.get("elevation_delta_m", 0.0))),
        "source": source,
        "p_ext_kpa": float(payload.get("p_ext_kpa", 101.325)),
        "zeta": float(payload.get("zeta", 0.0)),
    }
    if source == "pump_head":
        case["pump_head_m"] = float(payload.get("pump_head_m"))
    elif source == "tank_head":
        case["tank_head_m"] = float(payload.get("tank_head_m"))
    elif source == "inlet_pressure":
        case["inlet_pressure_mpa"] = float(payload.get("inlet_pressure_mpa"))
    return case


def main() -> int:
    try:
        raw = sys.stdin.read()
        if not raw.strip():
            raise ValueError("stdin 为空，需要 JSON 输入")
        payload = json.loads(raw)
        case = _build_case(payload)
        result = solve(case)
        out = {"ok": True, "result": result.to_dict()}
        print(json.dumps(out, ensure_ascii=False))
        return 0
    except Exception as exc:  # noqa: BLE001 - 桥接层把异常文本回传界面
        print(json.dumps({"ok": False, "error": f"{type(exc).__name__}: {exc}"}, ensure_ascii=False))
        return 1


if __name__ == "__main__":
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    if hasattr(sys.stdin, "reconfigure"):
        sys.stdin.reconfigure(encoding="utf-8")
    raise SystemExit(main())
