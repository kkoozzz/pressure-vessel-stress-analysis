"""演示：CavitationCheck 汽蚀校核（通过 / 告警两种情况）。"""

from fluid_pressure import CavitationCheck, PressureCase, solve

checker = CavitationCheck()

print("== 情况 1：单点校核（通过）==")
r1 = checker.check([0.0, 25.0, 50.0], [0.3, 0.25, 0.2], vapor_pressure_kpa=2.339)
print(r1.message)

print("\n== 情况 2：单点校核（告警）==")
r2 = checker.check([0.0, 25.0, 50.0], [0.3, 0.05, 0.02], vapor_pressure_kpa=2.339)
print(r2.message)
print(f"最小压力点：节点 {r2.node_index}，位置 x = {r2.location_x_m:.2f} m")
for item in r2.suggestions:
    print("  建议：", item)

print("\n== 情况 3：接入 PressureSolver（60 °C 水、出口接外部环境、p_ext=20 kPa）==")
result = solve(
    PressureCase(
        liquid_id="water",
        temperature_c=60.0,
        zeta=5.0,
        source="outlet_ambient",
        p_ext_kpa=20.0,
    )
)
print(result.cavitation.message)
print("error_codes:", list(result.error_codes), "warnings:", len(result.warnings))
