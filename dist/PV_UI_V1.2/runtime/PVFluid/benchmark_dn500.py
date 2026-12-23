"""DN500 团队基准算例（需求文档 / 整改说明第 6 节）的可复现执行脚本。

工况：水 20 °C，外径 508 mm、壁厚 10 mm（内径 488 mm），管长 50 m，
流量 200 m³/h，泵扬程 408 m，p_ext = 101.325 kPa，
局部阻力：两个 90° 长半径弯头（单件 ζ=0.3）、入口（0.5）、出口（1.0），Σζ=2.1。

模型口径：参考值 lambda=0.01622 与光滑管 Blasius 公式一致，因此本基准显式使用
roughness_mm=0.0 + turbulence_model="blasius"；若改用工程粗糙度 + Colebrook，
lambda 会偏大约 3%，超出 2% 验收线（见 README 说明）。

用法：
    python3 benchmark_dn500.py [--out-dir output]
输出：pressure_DN500.csv + 实际值/参考值/相对误差对照表。
"""

from __future__ import annotations

import argparse
import math
from pathlib import Path

from fluid_pressure import Fitting, PressureCase, export_pressure_csv, solve

REFERENCE = {
    "velocity_m_s": 0.297,
    "reynolds": 1.447e5,
    "friction_factor": 0.01622,
    "friction_drop_pa": 73.2,
    "local_drop_pa": 92.4,
    "total_drop_pa": 165.6,
    "inlet_p_g_mpa": 3.9945,
    "outlet_p_g_mpa": 3.9943,
    "inlet_p_abs_mpa": 4.0958,
    "outlet_p_abs_mpa": 4.0956,
}

# 压力边界误差 ≤1%，压降误差 ≤2%（整改说明第 6 节）
TOLERANCES = {
    "velocity_m_s": 0.01,
    "reynolds": 0.01,
    "friction_factor": 0.01,
    "friction_drop_pa": 0.02,
    "local_drop_pa": 0.02,
    "total_drop_pa": 0.02,
    "inlet_p_g_mpa": 0.01,
    "outlet_p_g_mpa": 0.01,
    "inlet_p_abs_mpa": 0.01,
    "outlet_p_abs_mpa": 0.01,
}


def build_case() -> PressureCase:
    """返回 DN500 基准算例（两个长半径弯头用逐件覆盖 ζ=0.3 表达）。"""
    return PressureCase(
        case_id="DN500",
        liquid_id="water",
        temperature_c=20.0,
        diameter_mm=488.0,
        length_m=50.0,
        flow_m3_h=200.0,
        roughness_mm=0.0,
        source="pump_head",
        pump_head_m=408.0,
        p_ext_kpa=101.325,
        fittings=(
            Fitting("elbow_90", count=2, zeta=0.3),  # 90° 长半径弯头
            Fitting("entrance", count=1),
            Fitting("exit", count=1),
        ),
        turbulence_model="blasius",
    )


def actual_values(result) -> dict[str, float]:
    return {
        "velocity_m_s": result.velocity_m_s,
        "reynolds": result.reynolds,
        "friction_factor": result.friction_factor,
        "friction_drop_pa": result.friction_drop_mpa * 1e6,
        "local_drop_pa": result.local_drop_mpa * 1e6,
        "total_drop_pa": result.total_drop_mpa * 1e6,
        "inlet_p_g_mpa": result.inlet_p_g_mpa,
        "outlet_p_g_mpa": result.outlet_p_g_mpa,
        "inlet_p_abs_mpa": result.inlet_p_abs_mpa,
        "outlet_p_abs_mpa": result.outlet_p_abs_mpa,
    }


def compare(actual: dict[str, float]) -> list[dict]:
    rows = []
    for key, ref in REFERENCE.items():
        value = actual[key]
        rel_error = abs(value - ref) / abs(ref)
        limit = TOLERANCES[key]
        rows.append(
            {
                "item": key,
                "actual": value,
                "reference": ref,
                "rel_error": rel_error,
                "limit": limit,
                "passed": math.isfinite(rel_error) and rel_error <= limit,
            }
        )
    return rows


def evaluate() -> tuple[object, list[dict]]:
    result = solve(build_case())
    return result, compare(actual_values(result))


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="运行 DN500 团队基准算例并导出 pressure_DN500.csv")
    parser.add_argument("--out-dir", default="output", help="CSV 输出目录（默认 output）")
    parser.add_argument("--job", default="DN500", help="文件名 job 部分（默认 DN500）")
    args = parser.parse_args(argv)

    result, comparisons = evaluate()
    csv_path = export_pressure_csv(result, job=args.job, out_dir=args.out_dir)

    print("DN500 基准算例：水 20 °C，D_i=488 mm，L=50 m，Q=200 m³/h，H=408 m，Σζ=2.1")
    print(f"阻力模型：{result.friction_model}，lambda={result.friction_factor:.6f}，Σζ={result.local_coefficient}")
    print(f"{'项目':<20}{'实际值':>14}{'参考值':>14}{'相对误差':>12}{'限值':>8}  结论")
    for row in comparisons:
        print(
            f"{row['item']:<20}{row['actual']:>14.6f}{row['reference']:>14.6f}"
            f"{row['rel_error'] * 100:>11.3f}%{row['limit'] * 100:>7.0f}%  "
            f"{'PASS' if row['passed'] else 'FAIL'}"
        )
    print(f"CSV 已写出：{csv_path}")
    passed = all(row["passed"] for row in comparisons)
    print("结论：全部在误差限值内" if passed else "结论：存在超出误差限值的项目")
    return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
