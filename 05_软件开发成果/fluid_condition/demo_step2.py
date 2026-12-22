"""第 2 步演示：使用者输入工况，程序算出 Re 和流态。

直接运行：python3 demo_step2.py
每项都回车就用方括号里的默认值。
"""

from fluid.liquid import LiquidLibrary
from fluid.reynolds import reynolds_from_flow

library = LiquidLibrary().load_all()

liquid_id = input(f"介质 {library.names()} [water]: ").strip() or "water"
temperature_c = float(input("温度 °C [20]: ").strip() or "20")
diameter_mm = float(input("管内径 mm [50]: ").strip() or "50")
flow_m3h = float(input("体积流量 m³/h [10]: ").strip() or "10")

liquid = library.get(liquid_id)

# 单位换算：°C -> K，mm -> m，m3/h -> m3/s
temperature_k = temperature_c + 273.15
diameter_m = diameter_mm / 1000.0
flow_m3s = flow_m3h / 3600.0

result = reynolds_from_flow(liquid, temperature_k, diameter_m, flow_m3s)

print("\n--- 计算结果 ---")
print(f"介质：{liquid.name} @ {temperature_c:.1f} °C")
print(f"物性：密度 ρ = {result.density:.2f} kg/m³，动力粘度 μ = {result.viscosity * 1e3:.3f} mPa·s")
print(f"流速：v = {result.velocity:.3f} m/s")
print(f"雷诺数：Re = ρvD/μ = {result.re:.0f}")
print(f"流态：{result.regime.value}")
