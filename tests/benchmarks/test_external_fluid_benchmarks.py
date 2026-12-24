"""PVFluid 外部流体软件基准对照测试。

基准 1：Pipe Flow Expert / Pipe Flow Wizard 非压缩液体结果校核算例
  - 20℃ 水，内径 15.25 in，管长 1000 ft，Q=3000 US gpm，Steel Sch40 粗糙度 0.002 in
  - 软件公布值：Re=619659，λ=0.014442，沿程压降 2.121780 psi（0.014629 MPa）
  - 来源：https://www.pipeflow.com/public/documents/wizard/PipeFlowWizardNonCompressibleResultsVerification.pdf

基准 2：AFT xStream / Crane TP-410 90° 长半径弯头局部阻力模型
  - 光滑法兰弯头 r/D=1.5：K = 14 f_T；DN500（18"-24"）f_T=0.012 → K=0.168
  - 来源：https://docs.aft.com/xstream3metric/BendLossModel.html
  - 工况：DN500 内径 488 mm、L=5 m、Q=3000 m³/h、水 20℃、ε=0.045 mm
  - 系统口径：1 个 90° 弯头 + 入口 0.5 + 出口 1.0（Σζ=1.668），出口接外部环境
  - 校验：PVFluid 默认工况总压降应等于 AFT/Crane 公式值，且 Q 200→400 m³/h 压降按平方关系增大

运行：python test_external_fluid_benchmarks.py
"""

from __future__ import annotations

import math
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "src" / "PVFluid"))

from fluid_pressure import PressureCase, solve  # noqa: E402

PSI_TO_MPA = 0.006894757293168


def _friction_colebrook(re: float, rel_rough: float, guess: float = 0.02) -> float:
    """独立求解 Colebrook-White 沿程阻力系数，用于对照 PVFluid。"""
    f = guess
    for _ in range(50):
        f = (-2.0 * math.log10(rel_rough / 3.7 + 2.51 / (re * math.sqrt(f)))) ** -2
    return f


def main() -> int:
    failures: list[str] = []

    # ---------- 基准 1：Pipe Flow Expert 直管沿程压降 ----------
    q_m3_h = 3000.0 * 0.003785411784 * 60.0  # 3000 US gpm -> m³/h
    d_mm = 15.25 * 25.4
    l_m = 1000.0 * 0.3048
    rho = 998.2
    mu = 1.002e-3
    v = q_m3_h / 3600.0 / (math.pi * (d_mm / 1000.0) ** 2 / 4.0)
    re_ref = rho * v * (d_mm / 1000.0) / mu
    f_ref = _friction_colebrook(re_ref, 0.002 * 25.4 / d_mm)
    dp_ref_mpa = f_ref * (l_m / (d_mm / 1000.0)) * 0.5 * rho * v * v / 1e6
    r1 = solve(
        PressureCase(
            case_id="PFE-STRAIGHT",
            liquid_id="water",
            temperature_c=20.0,
            diameter_mm=d_mm,
            length_m=l_m,
            flow_m3_h=q_m3_h,
            roughness_mm=0.002 * 25.4,
            source="outlet_to_ambient",
            zeta=0.0,
            elevation_delta_m=0.0,
        )
    )
    print("[基准1] Pipe Flow Expert 直管")
    print(f"  公布值/参考: Re={re_ref:.0f}, lambda={f_ref:.6f}, dp={2.121780:.6f} psi = {2.121780 * PSI_TO_MPA:.6f} MPa")
    print(f"  PVFluid    : Re={r1.reynolds:.0f}, lambda={r1.friction_factor:.6f}, dp={r1.total_drop_mpa:.6f} MPa")
    err1 = abs(r1.total_drop_mpa - 2.121780 * PSI_TO_MPA) / (2.121780 * PSI_TO_MPA) * 100.0
    print(f"  压降相对误差: {err1:.3f}%")
    if err1 > 1.0:
        failures.append(f"Pipe Flow Expert 直管压降相对误差 {err1:.3f}% > 1%")

    # ---------- 基准 2：AFT xStream / Crane 90° 长半径弯头 ----------
    d_bend = 488.0
    l_bend = 5.0
    q_bend = 3000.0
    k_elbow_aft = 14.0 * 0.012  # r/D=1.5, DN500 f_T=0.012
    k_other = 1.5  # 入口 0.5 + 出口 1.0
    base = solve(
        PressureCase(
            case_id="AFT-BEND-BASE",
            liquid_id="water",
            temperature_c=20.0,
            diameter_mm=d_bend,
            length_m=l_bend,
            flow_m3_h=q_bend,
            roughness_mm=0.045,
            source="outlet_to_ambient",
            zeta=k_elbow_aft + k_other,
            elevation_delta_m=0.0,
        )
    )
    v_b = base.velocity_m_s
    q_dyn_mpa = 0.5 * base.density_kg_m3 * v_b * v_b / 1e6
    f_b = _friction_colebrook(base.reynolds, 0.045 / d_bend)
    expected = q_dyn_mpa * (f_b * l_bend / (d_bend / 1000.0) + k_elbow_aft + k_other)
    print("\n[基准2] AFT xStream / Crane 90° 长半径弯头 + 入口/出口")
    print(f"  AFT/Crane: K90=14*f_T=14*0.012={k_elbow_aft:.3f}, Σζ={k_elbow_aft + k_other:.3f}, 理论压降={expected * 1000:.3f} kPa")
    print(f"  PVFluid  : Σζ={base.local_coefficient:.3f}, 沿程={base.friction_drop_mpa * 1000:.3f} kPa, 局部={base.local_drop_mpa * 1000:.3f} kPa, 总压降={base.total_drop_mpa * 1000:.3f} kPa")
    err2 = abs(base.total_drop_mpa - expected) / expected * 100.0
    print(f"  压降相对误差: {err2:.3f}%")
    if err2 > 1.0:
        failures.append(f"AFT/Crane 弯头压降相对误差 {err2:.3f}% > 1%")

    # ---------- 基准 3：流量平方响应 ----------
    r_low = solve(
        PressureCase(
            case_id="AFT-Q200", liquid_id="water", temperature_c=20.0,
            diameter_mm=d_bend, length_m=l_bend, flow_m3_h=200.0, roughness_mm=0.045,
            source="outlet_to_ambient", zeta=k_elbow_aft + k_other, elevation_delta_m=0.0,
        )
    )
    r_high = solve(
        PressureCase(
            case_id="AFT-Q400", liquid_id="water", temperature_c=20.0,
            diameter_mm=d_bend, length_m=l_bend, flow_m3_h=400.0, roughness_mm=0.045,
            source="outlet_to_ambient", zeta=k_elbow_aft + k_other, elevation_delta_m=0.0,
        )
    )
    ratio = r_high.total_drop_mpa / r_low.total_drop_mpa
    print("\n[基准3] 流量响应（出口接外部环境）")
    print(f"  Q=200 m³/h: Δp={r_low.total_drop_mpa * 1000:.4f} kPa")
    print(f"  Q=400 m³/h: Δp={r_high.total_drop_mpa * 1000:.4f} kPa")
    print(f"  Δp 比值: {ratio:.3f}（理论约 4，因 λ 随 Re 略降）")
    if not (3.5 <= ratio <= 4.1):
        failures.append(f"流量平方响应比值 {ratio:.3f} 超出 3.5~4.1")

    if failures:
        print("\nFAIL:")
        for f in failures:
            print("  -", f)
        return 1
    print("\nPASS: 外部流体软件基准全部在 1% 误差限内，流量响应符合平方律。")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())