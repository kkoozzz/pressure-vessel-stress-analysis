"""演示：FluidLibrary 介质库——8 种液体在 20 °C 的物性。"""

from fluid_pressure import FluidLibrary

library = FluidLibrary().load_all()
print("库里的液体：", library.names())

t_c = 20.0
print(f"\n各液体在 {t_c:.1f} °C 的物性（密度 kg/m³，动力粘度 mPa·s，运动粘度 mm²/s，饱和蒸气压 kPa）：")
print(f"{'id':<20}{'名称':<18}{'密度':>10}{'动力粘度':>12}{'运动粘度':>12}{'比热 kJ/(kg·K)':>16}{'蒸气压':>12}")
for liquid_id in library.names():
    fluid = library.get(liquid_id)
    print(
        f"{fluid.id:<20}{fluid.name:<16}"
        f"{fluid.density(t_c):>10.2f}"
        f"{fluid.viscosity(t_c) * 1e3:>12.3f}"
        f"{fluid.kinematic_viscosity(t_c) * 1e6:>12.3f}"
        f"{fluid.cp(t_c) / 1000:>16.2f}"
        f"{fluid.vapor_pressure(t_c):>12.3f}"
    )
