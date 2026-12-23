"""演示：输入工况 -> PressureSolver.solve(case) -> PressureResult。

直接运行：python3 demo_pressure_solver.py
每项都回车就用方括号里的默认值。
"""

import sys

from fluid_pressure import (
    DEFAULT_P_EXT_KPA,
    ERROR_EXTERNAL_PRESSURE,
    SOURCES,
    SOURCE_LABELS,
    FluidLibrary,
    PressureCase,
    TransitionZoneError,
    export_pressure_csv,
    solve,
)

library = FluidLibrary().load_all()

# 中文输入法下容易误打出全角数字/句点（如 ．５０、。５０），先统一转成半角再解析
_FULLWIDTH = str.maketrans("０１２３４５６７８９．。－＋", "0123456789..+-")


def _normalize(text: str) -> str:
    return text.translate(_FULLWIDTH).strip()


def ask_float(prompt: str, default: str) -> float:
    while True:
        raw = _normalize(input(f"{prompt} [{default}]: ")) or default
        try:
            return float(raw)
        except ValueError:
            print(f"  输入无效：{raw!r}，请输入数字，小数用英文半角句点（如 {default}）")


liquid_id = _normalize(input(f"介质 {library.names()} [water]: ")) or "water"
temperature_c = ask_float("温度 °C", "20")
diameter_mm = ask_float("管内径 D_i mm", "50")
length_m = ask_float("管长 L m", "50")
flow_m3_h = ask_float("体积流量 Q m³/h", "10")
roughness_mm = ask_float("绝对粗糙度 mm", "0.045")
zeta = ask_float("局部阻力系数合计 ζ", "5")

print("\n压力来源：1=泵扬程 H(m)  2=高位槽液位 h(m)  3=系统入口压力 p_in(MPa 表压)  4=出口接外部环境")
source_choice = _normalize(input("选择 [1]: ")) or "1"
source = {"1": "pump_head", "2": "tank_head", "3": "inlet_pressure", "4": "outlet_to_ambient"}.get(
    source_choice
)
if source is None:
    print("压力来源只能输入 1~4")
    sys.exit(1)

kwargs = dict(
    liquid_id=liquid_id,
    temperature_c=temperature_c,
    diameter_mm=diameter_mm,
    length_m=length_m,
    flow_m3_h=flow_m3_h,
    roughness_mm=roughness_mm,
    zeta=zeta,
    source=source,
    p_ext_kpa=DEFAULT_P_EXT_KPA,
    pump_head_m=None,
    tank_head_m=None,
    inlet_pressure_mpa=None,
)
if source == "pump_head":
    kwargs["pump_head_m"] = ask_float("泵扬程 H m", "60")
elif source == "tank_head":
    kwargs["tank_head_m"] = ask_float("高位槽液位 h m", "30")
elif source == "inlet_pressure":
    kwargs["inlet_pressure_mpa"] = ask_float("系统入口压力 p_in MPa（表压）", "0.6")
kwargs["p_ext_kpa"] = ask_float("外部环境压力 p_ext kPa", "101.325")

try:
    r = solve(PressureCase(**kwargs))
except (ValueError, KeyError) as exc:
    print(f"\n无法计算：{exc}")
    sys.exit(1)

print("\n--- 计算结果 ---")
print(f"介质：{r.liquid_name} @ {r.temperature_c:.1f} °C，ρ={r.density_kg_m3:.2f} kg/m³，μ={r.viscosity_pa_s * 1e3:.3f} mPa·s，p_v={r.vapor_pressure_kpa:.3f} kPa")
print(f"平均流速 v = {r.velocity_m_s:.3f} m/s；Re = {r.reynolds:.0f}（{r.regime.value}）")
print(f"沿程阻力系数 lam = {r.friction_factor:.4f}（{r.friction_model}）；局部阻力系数 ζ = {r.local_coefficient:.2f}")
print(f"压力来源：{SOURCE_LABELS[r.source]}；外部环境压力 p_ext = {r.p_ext_kpa:.3f} kPa")
print(f"压降分解：沿程 {r.friction_drop_mpa:.6f} MPa + 局部 {r.local_drop_mpa:.6f} MPa = 总压降 {r.total_drop_mpa:.6f} MPa")
print(f"入口：表压 {r.inlet_p_g_mpa:.4f} MPa，绝压 {r.inlet_p_abs_mpa:.4f} MPa，净压 {r.inlet_dp_mpa:.4f} MPa")
print(f"出口：表压 {r.outlet_p_g_mpa:.4f} MPa，绝压 {r.outlet_p_abs_mpa:.4f} MPa，净压 {r.outlet_dp_mpa:.4f} MPa")

print("\n沿程压力分布 p(x)：")
print(f"  {'节点':<4}{'位置 x/m':>10}{'表压 MPa':>12}{'绝压 MPa':>12}{'净压 MPa':>12}  名称")
for row in r.rows:
    print(f"  {row.node:<4}{row.x_m:>10.2f}{row.p_g_mpa:>12.4f}{row.p_abs_mpa:>12.4f}{row.dp_mpa:>12.4f}  {row.name}")

print("\n汽蚀校核（FR-14）：" + ("通过" if r.cavitation.passed else "告警"))
print(" ", r.cavitation.message)
if r.cavitation.suggestions:
    print("  改进建议：")
    for item in r.cavitation.suggestions:
        print("   -", item)

if ERROR_EXTERNAL_PRESSURE in r.error_codes:
    print("\n外压判定：存在净压 dp ≤ 0 的节点，触发", ERROR_EXTERNAL_PRESSURE)
    for w in r.warnings:
        print("  -", w)

csv_path = export_pressure_csv(r, job=r.case_id)
print(f"\n标准压力 CSV 已写出：{csv_path}（结构侧只读取 dp_MPa 列作为压力载荷）")
