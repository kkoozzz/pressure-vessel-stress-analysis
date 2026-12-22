"""第 3 步演示：使用者输入工况，程序算出沿程、局部、总压降。

直接运行：python3 demo_step3.py
每项都回车就用方括号里的默认值。
"""

import sys

from fluid.liquid import LiquidLibrary
from fluid.pressure_drop import TransitionZoneError, pressure_drop_from_flow

library = LiquidLibrary().load_all()

liquid_id = input(f"介质 {library.names()} [water]: ").strip() or "water"
temperature_c = float(input("温度 °C [20]: ").strip() or "20")
diameter_mm = float(input("管内径 mm [50]: ").strip() or "50")
flow_m3h = float(input("体积流量 m³/h [10]: ").strip() or "10")
length_m = float(input("管长 m [50]: ").strip() or "50")
roughness_mm = float(input("管壁绝对粗糙度 mm [0.045]: ").strip() or "0.045")
local_k = float(input("局部阻力系数合计 K [5]: ").strip() or "5")

liquid = library.get(liquid_id)

# 单位换算：°C -> K，mm -> m，m3/h -> m3/s
temperature_k = temperature_c + 273.15
diameter_m = diameter_mm / 1000.0
flow_m3s = flow_m3h / 3600.0
roughness_m = roughness_mm / 1000.0

try:
    r = pressure_drop_from_flow(
        liquid,
        temperature_k,
        diameter_m,
        length_m,
        flow_m3s,
        roughness=roughness_m,
        local_coefficient=local_k,
    )
except TransitionZoneError as exc:
    print(f"\n无法计算：{exc}")
    sys.exit(1)

print("\n--- 计算结果 ---")
print(f"介质：{liquid.name} @ {temperature_c:.1f} °C")
print(f"密度 ρ = {r.density:.2f} kg/m³，动力粘度 μ = {r.viscosity * 1e3:.3f} mPa·s")
print(f"流速 v = {r.velocity:.3f} m/s，雷诺数 Re = {r.re:.0f}（{r.regime.value}）")
print(f"相对粗糙度 ε/D = {r.roughness / r.diameter:.6f}，沿程阻力系数 f = {r.friction_factor:.4f}")
print(f"动压 q = ½ρv² = {r.dynamic_pressure:.2f} Pa")
print(f"沿程压降 Δp_f = f·(L/D)·q = {r.friction_drop:.2f} Pa")
print(f"局部压降 Δp_K = K·q = {r.local_drop:.2f} Pa")
print(f"总压降   Δp   = {r.total_drop:.2f} Pa = {r.total_drop / 1000:.3f} kPa")
