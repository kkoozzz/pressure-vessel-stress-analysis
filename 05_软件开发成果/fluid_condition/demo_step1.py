"""第 1 步演示：打开液体库，查水的物性。"""

from fluid.liquid import LiquidLibrary

library = LiquidLibrary().load_all()
print("库里的液体：", library.names())

water = library.get("water")
print(f"名称：{water.name}，来源：{water.source}，版本：{water.version}")

for t_c in (20.0, 25.0):
    t_k = t_c + 273.15
    print(
        f"{t_c:>4.1f} °C | 密度 {water.density(t_k):8.2f} kg/m3"
        f" | 动力粘度 {water.viscosity(t_k) * 1e3:6.3f} mPa·s"
        f" | 运动粘度 {water.kinematic_viscosity(t_k) * 1e6:6.3f} mm2/s"
        f" | 比热 {water.cp(t_k):6.0f} J/(kg·K)"
    )
