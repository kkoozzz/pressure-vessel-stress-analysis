"""第 4 步演示：流体算压降 → 生成压力场 → 存 JSON → 结构侧接收器读回校验。

直接运行：python3 demo_step4.py
"""

from pathlib import Path

from fluid.liquid import LiquidLibrary
from fluid.pressure_drop import pressure_drop_from_flow
from fluid.pressure_field import (
    StubStructuralReceiver,
    load_pressure_field,
    pipe_pressure_field,
    save_pressure_field,
)

# --- 1. 流体侧：标准算例 ---
water = LiquidLibrary().load_all().get("water")
drop = pressure_drop_from_flow(
    water,
    temperature=293.15,          # 20 °C
    diameter=0.050,              # DN50
    length=50.0,                 # 50 m
    volumetric_flow=10.0 / 3600.0,  # 10 m³/h
    roughness=0.045e-3,          # 0.045 mm
    local_coefficient=5.0,
)

print(f"[流体侧] 总压降 Δp = {drop.total_drop:.2f} Pa（{drop.regime.value}，Re={drop.re:.0f}）")

# --- 2. 生成压力场：入口 0.6 MPa 表压，沿 50 m 线性降到出口 ---
p_inlet = 6.0e5
field = pipe_pressure_field(
    drop, p_inlet, case_id="CASE-001", region="pipe_inner_wall", n_points=11
)

print("\n[压力场] 沿管轴线分布：")
print("   x (m)      p (kPa, 表压)")
for point, p in zip(field.points_m, field.pressures_pa):
    print(f"  {point[0]:6.2f}     {p / 1000:9.3f}")

# --- 3. 存盘，模拟交给另一个模块 ---
out_path = Path(__file__).resolve().parent / "output" / "pressure_field.json"
save_pressure_field(field, out_path)
print(f"\n[传递] 已写出：{out_path}")

# --- 4. 结构侧：只认 PressureField 契约，读回并汇总 ---
received = load_pressure_field(out_path)
summary = StubStructuralReceiver().receive(received)

print("\n[结构侧] 接收校验通过：")
print(f"  算例 {summary.case_id}，区域 {summary.region}，站点数 {summary.point_count}")
print(
    f"  压力范围 {summary.p_min_pa / 1000:.3f} ~ {summary.p_max_pa / 1000:.3f} kPa"
    f"（{summary.pressure_type}），平均 {summary.p_mean_pa / 1000:.3f} kPa"
)

# 和流体侧手算的期望值对照
expected_outlet = p_inlet - drop.total_drop
assert abs(summary.p_max_pa - p_inlet) < 1e-6
assert abs(summary.p_min_pa - expected_outlet) < 1e-6
print(
    f"\n[对照] 流体侧预期出口压力 = {expected_outlet / 1000:.3f} kPa，"
    f"结构侧读到 = {summary.p_min_pa / 1000:.3f} kPa，一致"
)
