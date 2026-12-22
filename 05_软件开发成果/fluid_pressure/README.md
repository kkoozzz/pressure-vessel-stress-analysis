# 流体压力模块（fluid_pressure）v2.0.0

压力管道应力分析软件（FastCAE 二次开发）——**5 号成员模块：流体压力**。

职责：物性插值、Re 判别、沿程/局部损失、逐段推进压力分布、汽蚀校核、外压判定。
对外接口：`solve(case) -> PressureResult`，输出的 `rows` 交给结构/工况侧 `setPressureFromFluid(rows)` 使用。

纯 Python 3 标准库实现，无第三方依赖。

## 目录结构

```
fluid_pressure/
├── data/
│   ├── liquids/                 # 6 种介质物性表（每个介质一个 JSON）
│   └── local_losses.json        # 局部阻力系数 ζ 库默认值（可修改）
├── fluid_pressure/
│   ├── fluid_library.py         # FluidLibrary / FluidProperties：物性插值、蒸气压
│   ├── pressure_solver.py       # PressureSolver / PressureCase / PressureResult / solve
│   └── cavitation_check.py      # CavitationCheck / CavitationResult：汽蚀校核（FR-14）
├── tests/                       # 52 个单元 / 集成 / 数据测试
├── demo_fluid_library.py        # 演示：查 6 种液体物性
├── demo_pressure_solver.py      # 演示：交互输入工况 → 压力结果
├── demo_cavitation_check.py     # 演示：汽蚀校核通过/告警
├── .gitignore
└── README.md
```

## 单位约定（与数据字典一致）

| 数据项 | 含义 | 单位 | 约束 / 说明 |
|---|---|---|---|
| `p_ext` | 外部环境压力（绝压） | kPa | 默认 101.325，范围 0~10000，用户输入 |
| `p_g` | 管内表压（相对外部环境） | MPa | ≥0；>40 MPa 报错越界 |
| `p_abs` | 管内绝压 | MPa | = p_g + p_ext |
| `dp` | 净压（结构加载荷） | MPa | = p_abs − p_ext；≤0 触发 `PV-E010` |
| `Q` | 体积流量 | m³/h | >0，用户输入 |
| `v` | 平均流速 | m/s | 0~5，`v = (4Q)/(πD_i²)` |
| `Re` | 雷诺数 | — | 层流 <2300；过渡区 2300~4000；湍流 >4000 |
| `lam` | 沿程阻力系数 | — | 层流 64/Re；湍流 Blasius 或 Colebrook（典型 0.02~0.05） |
| `zeta` | 局部阻力系数 | — | 0~10，逐件累加，库默认值可改 |
| `pv` | 饱和蒸气压 | kPa | 随温度插值，来自介质库 |
| 温度 | 工况温度 | °C | 用户输入，须在介质温度范围内 |
| 管径 `D_i`、粗糙度 | 几何参数 | mm | 粗糙度须小于管径 |
| 管长 `L`、扬程 `H`、液位 `h` | 几何/工况参数 | m | >0 |
| 密度 / 动力粘度 | 物性 | kg/m³ / Pa·s | 介质库插值 |
| 汽蚀裕量门槛 | FR-14 | kPa | 默认 30 |

内部计算统一换算成 SI（Pa、m、m³/s），对外只按上表单位收发。

## 对外接口

```python
from fluid_pressure import PressureCase, solve

case = PressureCase(
    case_id="CASE-001",
    liquid_id="water",
    temperature_c=20.0,
    diameter_mm=50.0,
    length_m=50.0,
    flow_m3_h=10.0,
    roughness_mm=0.045,
    source="pump_head",       # pump_head / tank_head / inlet_pressure / outlet_ambient
    pump_head_m=60.0,
    p_ext_kpa=101.325,
    zeta=5.0,                 # 或 fittings=(Fitting("elbow_90", 2), ...)
)
result = solve(case)          # 等价于 PressureSolver().solve(case)
rows = result.to_rows()       # 交给 2 号：setPressureFromFluid(rows)
```

- `solve(case)` 的 `case` 既可以是 `PressureCase`，也可以是字段相同的 `dict`（多余/未知字段会报 `TypeError`）。
- 也可用 `PressureSolver(library=...).solve(case)` 复用同一求解器实例。
- 四类压力来源：

| `source` | 含义 | 入口表压 p_g,in |
|---|---|---|
| `pump_head` | 泵扬程 H | ρgH |
| `tank_head` | 高位槽液位 h | ρgh |
| `inlet_pressure` | 系统入口压力 p_in（表压，MPa） | 直接给定 |
| `outlet_ambient` | 出口接外部环境 | 由总压降反推（出口表压 = 0） |

**没有“直接输入内压”的入口**（FR-13 约束）：结构内压只能通过压力来源经求解得到。

### `PressureResult` 主要字段

- 流动：`velocity_m_s`、`reynolds`、`regime`（层流/过渡区/湍流）、`friction_factor`（lam）、`friction_model`、`local_coefficient`（ζ 合计）
- 压降分解：`dynamic_pressure_mpa`、`friction_drop_mpa`、`local_drop_mpa`、`total_drop_mpa`
- 压力：`p_ext_kpa`、`inlet_p_g_mpa`、`outlet_p_g_mpa`、`inlet_p_abs_mpa`、`outlet_p_abs_mpa`、`inlet_dp_mpa`、`outlet_dp_mpa`
- 分布：`rows`（`PressureRow`：节点、名称、`x_m`、`p_g_mpa`、`p_abs_mpa`、`dp_mpa`）
- 判定：`cavitation`（`CavitationResult`）、`external_pressure_nodes`、`error_codes`、`warnings`
- 导出：`to_rows()`、`to_dict()`、`save_json(path)`

`rows` 每行字段固定为：`node`、`name`、`x_m`、`p_g_mpa`、`p_abs_mpa`、`dp_mpa`；结构侧加载荷取 `dp_mpa`。

## 快速开始

```bash
# 在 fluid_pressure 目录下
python3 demo_fluid_library.py       # 6 种液体物性 + 蒸气压
python3 demo_pressure_solver.py     # 交互输入工况，回车用默认值
python3 demo_cavitation_check.py    # 汽蚀校核通过/告警示例
python3 -m unittest discover -s tests -v   # 52 个测试
```

## 标准算例

水 20 °C，DN50（D_i=50 mm），Q=10 m³/h，L=50 m，粗糙度 0.045 mm，ζ=5，泵扬程 H=60 m，p_ext=101.325 kPa：

| 项目 | 结果 |
|---|---|
| 物性 | ρ=998.20 kg/m³，μ=1.002 mPa·s，p_v=2.339 kPa |
| 平均流速 / Re / 流态 | 1.415 m/s / 70467 / 湍流 |
| 沿程阻力系数 lam | 0.0227（Colebrook） |
| 沿程压降 / 局部压降 / 总压降 | 0.022669 / 0.004995 / **0.027664 MPa** |
| 入口表压 / 绝压 / 净压 | 0.5873 / 0.6887 / 0.5873 MPa（与 ρgH 相对误差 0） |
| 出口表压 / 绝压 / 净压 | 0.5597 / 0.6610 / 0.5597 MPa |
| 汽蚀校核 | 通过（最小绝压 661.001 kPa ≥ 2.339+30 kPa） |
| 外压判定 | 无 dp≤0 节点，不触发 PV-E010 |

## 关键规则

### 1. 物性库 `FluidLibrary`
- 数据在 `data/liquids/*.json`，字段：`id`、`name`、`source`、`version`、`temperature_range_C`、`table`（`T_C`、`density_kg_m3`、`viscosity_Pa_s`、`cp_J_kg_K`、`conductivity_W_m_K`、`vapor_pressure_kPa`）。
- 任意温度线性插值；超出范围抛 `ValueError`，不外推。
- 当前 6 种：水、乙二醇水溶液（50%）、L-HL46 抗磨液压油、0# 柴油、92# 汽油、L-QC320 导热油。除水外数据及所有蒸气压均为开发用近似值，交付前需按正式手册核对。

### 2. 沿程阻力 `friction_factor`
- 层流：`64/Re`；过渡区默认抛 `TransitionZoneError`，可用 `transition_policy="laminar" | "turbulent"` 显式指定。
- 湍流：`turbulence_model="auto"` 时光滑管且 Re≤1e5 用 Blasius（`0.3164/Re^0.25`），否则 Colebrook 迭代；也可显式 `"blasius"` / `"colebrook"`。
- 沿程压降 `Δp_f = f·(L/D)·(½ρv²)`；局部压降 `Δp_K = ζ·(½ρv²)`。

### 3. 逐段推进
- 简化模式：给 `length_m` 和 `n_points`（默认 11），把总损失均匀分摊到各小段，输出沿程线性压力分布，便于看单调性和端点。
- 精确布点：给 `segments=(Segment("直管段", 20, zeta=0.5), ...)`，每段用自身长度和 ζ 推进，节点输出在段端点（此时不再使用 `length_m` / `n_points`，也不能同时给 `fittings`/`zeta`）。
- ζ 库在 `data/local_losses.json`（90°弯头 0.9、闸阀 0.2 等），`Fitting("elbow_90", count=2)` 按件累加；`Fitting(..., zeta=值)` 可单件覆盖；合计须在 0~10 内。

### 4. 汽蚀校核 `CavitationCheck`（FR-14）
- 判据：`p_abs,min ≥ p_v + 30 kPa` 通过；否则告警。
- 返回：`passed`、`p_abs_min_kpa`、`p_v_kpa`、`threshold_kpa`、`margin_kpa`、`node_index`、`location_x_m`、`suggestions`（改进建议）、`message`。
- 不通过时 `PressureResult.warnings` 会附带告警信息；改进建议覆盖提高压力来源、增大管径/降低流量、减少局部阻力、降低温度等。

### 5. 外压判定 / 错误码
- 任一节点 `dp ≤ 0`（表压为负或零，即外压/真空工况）→ `error_codes` 含 `PV-E010`，`external_pressure_nodes` 列出节点。
- 输入越界（Q≤0、v>5 m/s、p_g>40 MPa、p_ext 超出 0~10000 kPa、ζ 超出 0~10 等）直接抛 `ValueError`，不产生结果。

## 数据文件与测试

- 6 种介质 JSON：`data/liquids/*.json`；局部阻力库：`data/local_losses.json`。
- 测试按验收点组织：物性插值与数据格式、Re/流态边界、Colebrook 残差与 Blasius、手算压降误差 ≤2%、边界压力与 ρgH/ρgh 误差 ≤1%、压力分布单调与端点自洽、p_ext 默认值及变化后绝压/净压平移误差 ≤0.1%、四种压力来源、逐段推进、ζ 库与越界、汽蚀通过/告警/边界、外压 PV-E010、`to_rows()` 接口契约（模拟 `setPressureFromFluid(rows)`）与 JSON 导出。

## 代码结构与 5 号分工对应

| 5 号要求 | 本仓库对应 |
|---|---|
| `FluidLibrary` | `fluid_pressure/fluid_library.py` |
| `PressureSolver`、`PressureResult` | `fluid_pressure/pressure_solver.py` |
| `CavitationCheck` | `fluid_pressure/cavitation_check.py` |
| 外部接口 `solve(case) -> PressureResult` | `fluid_pressure/__init__.py` 导出 `solve` |
| 物性插值、Re、损失、逐段推进、汽蚀/外压判定 | 上述三个文件内实现 |

## 版本记录

- **v2.0.0**（本版）：按 5 号数据字典与模块划分重构。文件夹/文件名改为 `fluid_pressure`、`fluid_library.py`、`pressure_solver.py`、`cavitation_check.py`；统一对外单位；介质库增加饱和蒸气压；新增 Blasius；新增四种压力来源、p_ext、逐段推进、汽蚀校核、外压判定 PV-E010、局部阻力库、结构侧 rows 接口；共 52 个测试。
- v1.1.0：新增 5 种液体（共 6 种）及数据校验。
- v1.0.0：液体库、Re 判别、压降计算、压力传递契约雛形。

## 后续（接 FastCAE 阶段）

- 由 FastCAE 2.0 的 Python 接口调用 `solve(case)`，界面只暴露压力来源、H/h/p_in、p_ext、Q 等输入，不提供“直接输入内压”入口。
- 本模块的 `rows` 与 2 号的 `setPressureFromFluid(rows)`、3 号的几何 `build(D,t,L,bends)` 对接时，保持本 README 的单位与字段不变；字段变更需升 `version`。
