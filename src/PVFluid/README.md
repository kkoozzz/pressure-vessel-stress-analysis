# 流体压力模块（PVFluid）v2.2.0

压力管道应力分析软件（FastCAE 二次开发）——**5 号成员模块：流体工况与压力计算**。

职责：介质物性库、流速与雷诺数、流态判别、沿程/局部损失、逐段压力分布、外部环境压力与净压、汽蚀校核、外压告警，并按接口规范输出逐段 `PressureResult` 与 `pressure_<job>.csv`。

纯 Python 3 标准库实现，无第三方依赖。

## 当前交付边界（对应整改说明第 11 节）

> 注：下表为 V1.0 时点的模块自述。V2.0 已由 2/7 号完成界面—PVFluid—逐段压力映射—CalculiX—报告全链路联调（界面 `PVFluidBridge` + 逐面压力 `*DLOAD`，见 `03_软件测试报告/软件测试报告-V2.0.md` §14~§21），表中“未联调/部分”项以 V2.0 测试报告为准；本模块自身的物性近似值、一维逐段模型等边界仍适用。

| # | 事项 | 当前状态 |
|---|---|---|
| 1 | 正式模块是否已位于 `src/PVFluid` | **是**。`src/PVFluid/` 即本模块正式位置；旧的 `fluid_condition/`、`fluid_pressure/` 顶层目录已从仓库删除。 |
| 2 | 是否已生成标准 `pressure_<job>.csv` | **是**。`PressureResult.save_csv()` / `export_pressure_csv()` 按固定表头输出；真实输出样例见 `tests/PVFluid/pressure_DN500.csv`。 |
| 3 | 是否已与第 4 项 CalculiX 真实联调 | **否**。当前只完成模块单独测试和规范 CSV 输出；尚未由 CalculiX 读取 CSV、生成输入卡、启动求解并产出 FRD/日志，也未完成逐段压力映射联调。正确表述：*流体模块单独测试通过，标准压力结果已生成，尚未完成与 CalculiX 求解器的真实联调。* |
| 4 | 是否已与第 2 项界面联调 | **部分**。2 号界面已通过 `PVFluidBridge.cpp` 调用 `pvfluid_bridge.py`，温度/粗糙度/出口高差 Δz 由界面输入透传；本模块本身不提供界面，FastCAE 工作台内多弯头路径逐段压力映射仍待联调。 |
| 5 | 是否已与第 7 项报告模块联调 | **否**。未对接报告导出模块。 |
| 6 | 是否已运行真实 DN500 基准 | **是**（模块级真实算例，非 FastCAE/CalculiX 全链路）。`benchmark_dn500.py` 可重复执行，实测值与误差见下文。 |
| 7 | 哪些结果来自单元测试 | 物性插值/越界、介质文件缺失、Re/流态边界、层流 64/Re、Blasius、Colebrook、沿程/局部压降、四种压力来源、逐段推进、标高 Δz / z_m 位差项、p_ext 变化、汽蚀通过/告警、外压 PV-E010、`to_rows()`、规范 CSV 导出与读回、非法字段与非有限数拒绝、DN500 基准误差限值。 |
| 8 | 哪些结果来自真实算例 | DN500 基准（水 20 °C、D_i=488 mm、L=50 m、Q=200 m³/h、H=408 m、Σζ=2.1）由 `benchmark_dn500.py` 实际求解并导出 CSV；其余演示为示例算例，不是 FastCAE 求解结果。 |
| 9 | 哪些功能仍未实现 | FastCAE 界面/插件入口与工作台联调；与 CalculiX 的真实联调和逐段压力映射；与报告模块联调；非牛顿流体、压力相关物性；管内多点起伏的任意标高剖面（当前支持线性高差 `elevation_delta_m` 或逐段 `z_m` 分段高程）；三维/二维壁面压力场分布（当前仅沿轴向逐段）。 |

## 目录结构

```
src/PVFluid/
├── data/
│   ├── liquids/                  # 8 种介质物性表（每个介质一个 JSON）
│   └── local_losses.json         # 局部阻力系数 ζ 库默认值
├── fluid_pressure/
│   ├── __init__.py               # 对外导出 solve / PressureCase / PressureResult 等
│   ├── fluid_library.py          # FluidLibrary / FluidProperties：物性插值、饱和蒸气压
│   ├── pressure_solver.py        # PressureSolver / PressureResult / 逐段结果 / CSV 导出
│   └── cavitation_check.py       # CavitationCheck / CavitationResult（FR-14）
├── tests/                        # 81 个单元 / 接口 / 数据 / 基准 / 桥接测试
├── benchmark_dn500.py            # DN500 团队基准可复现脚本（输出 pressure_DN500.csv）
├── demo_fluid_library.py         # 8 种液体物性 + 蒸气压
├── demo_pressure_solver.py       # 交互输入工况 → 压力结果 + 规范 CSV
├── demo_cavitation_check.py      # 汽蚀校核通过/告警
├── .gitignore
└── README.md
```

## 单位与压力口径（与数据字典一致）

| 数据项 | 含义 | 单位 | 约束 / 说明 |
|---|---|---|---|
| `p_ext` | 外部环境压力（绝压） | kPa | 默认 101.325，范围 0~10000 |
| `p_g` | 管内表压（相对外部环境） | MPa | ≥0；>40 MPa 报错越界 |
| `p_abs` | 管内绝压 | MPa | `p_abs = p_g + p_ext/1000` |
| `dp` | 净压（**结构侧唯一可用的压力载荷**） | MPa | `dp = p_abs − p_ext/1000`；`dp ≤ 0` 触发 `PV-E010` |
| `Q` | 体积流量 | m³/h | >0 |
| `v` | 平均流速 | m/s | 0~5，`v = (4Q)/(πD_i²)` |
| `Re` | 雷诺数 | — | 层流 <2300；过渡区 2300~4000；湍流 >4000 |
| `lambda` | 沿程阻力系数 | — | 层流 64/Re；湍流 Blasius 或 Colebrook |
| `zeta` | 局部阻力系数 | — | 0~10，逐件累加，库默认值可改 |
| `pv` | 饱和蒸气压 | kPa | 随温度插值，来自介质库 |
| 温度 | 工况温度 | °C | 须在介质温度范围内 |
| 管径 `D_i`、粗糙度 | 几何参数 | mm | 粗糙度须小于管径 |
| 管长 `L`、扬程 `H`、液位 `h`、标高 `z_m` / `elevation_delta_m` | 几何/工况参数 | m | L/H/h > 0；`elevation_delta_m` 为出口相对入口高差（抬高为正，均匀模式按管长线性分布），`z_m` 为入口标高/分段末端标高，均参与 ρgΔz 位差计算 |
| 密度 / 动力粘度 | 物性 | kg/m³ / Pa·s | 介质库插值 |
| 汽蚀裕量门槛 | FR-14 | kPa | 默认 30 |

**不得把 `p_abs` 当作结构载荷**：结构侧（第 4 项）只能读取 `dp_MPa`。

## 对外接口

```python
from fluid_pressure import PressureCase, solve, export_pressure_csv

case = PressureCase(
    case_id="CASE-001",
    liquid_id="water",
    temperature_c=20.0,
    diameter_mm=50.0,
    length_m=50.0,
    flow_m3_h=10.0,
    roughness_mm=0.045,
    source="pump_head",       # pump_head / tank_head / inlet_pressure / outlet_to_ambient
    pump_head_m=60.0,
    p_ext_kpa=101.325,
    zeta=5.0,
)
result = solve(case)                             # PressureResult
rows = result.to_rows()                          # 内部兼容格式，2 号 setPressureFromFluid(rows)
csv_path = export_pressure_csv(result, "CASE-001", out_dir="output")
# 生成 output/pressure_CASE-001.csv
```

- `solve(case)` 的 `case` 可为 `PressureCase` 或字段相同的 `dict`（未知字段报 `TypeError`，非法/非有限数报 `ValueError`）。
- 四类压力来源：

| `source` | 含义 | 入口表压 p_g,in |
|---|---|---|
| `pump_head` | 泵扬程 H | ρgH |
| `tank_head` | 高位槽液位 h | ρgh |
| `inlet_pressure` | 系统入口压力 p_in（表压，MPa） | 直接给定 |
| `outlet_to_ambient` | 出口接外部环境（出口表压=0） | 由总压降 + ρgΔz 反推 |

旧名 `outlet_ambient` 仅作兼容别名，会被规范化为 `outlet_to_ambient`；新代码请统一使用 `outlet_to_ambient`。
**没有“直接输入内压”的入口**：压力必须由压力来源、介质、流量和几何计算得到。

### 规范逐段输出 `pressure_<job>.csv`

`result.to_csv()` / `result.save_csv(path)` / `export_pressure_csv(result, job, out_dir)` 生成，表头严格为：

```
seg,x_m,z_m,v_mps,Re,lambda,dpf_Pa,dpm_Pa,p_abs_MPa,p_g_MPa,dp_MPa
```

| 字段 | 含义 | 单位 |
|---|---|---|
| `seg` | 管段编号（0=入口节点，1..N=各段末端节点） | 无量纲 |
| `x_m` | 节点位置（距入口） | m |
| `z_m` | 标高 | m |
| `v_mps` | 平均流速 | m/s |
| `Re` | 雷诺数 | 无量纲 |
| `lambda` | 沿程阻力系数 | 无量纲 |
| `dpf_Pa` | 本段沿程压降（seg=0 为 0） | Pa |
| `dpm_Pa` | 本段局部压降（seg=0 为 0） | Pa |
| `p_abs_MPa` | 该节点绝对压力 | MPa |
| `p_g_MPa` | 该节点表压 | MPa |
| `dp_MPa` | 该节点净压 = `p_abs_MPa − p_ext/1000`；**结构载荷只用此列** | MPa |

行含义：第一行 `seg=0` 为入口（`x=0`，`dpf_Pa=dpm_Pa=0`）；之后每个管段一行，记录该段末端节点位置、流速、Re、lambda、**本段**沿程/局部压降与末端压力。所有 `seg≥1` 行的 `dpf_Pa`、`dpm_Pa` 分别求和等于总沿程压降、总局部压降。结构侧按 `x_m` 取 `dp_MPa`；不能把 `p_abs_MPa` 用作 CalculiX 载荷。

`PressureResult` 同时保留 `p_ext_kpa`、`elevation_delta_m`、`elevation_drop_mpa`、`cavitation`、`external_pressure_nodes`、`error_codes`、`warnings`；`to_dict()` 中保留 `rows`（内部兼容）和 `segment_rows`（规范字段）。

## 快速开始

在本模块目录（`src/PVFluid`）下：

```bash
python3 demo_fluid_library.py       # 8 种液体物性 + 蒸气压
python3 demo_pressure_solver.py     # 交互输入工况，回车用默认值；输出规范 CSV
python3 demo_cavitation_check.py    # 汽蚀校核通过/告警示例
python3 benchmark_dn500.py          # DN500 基准，输出 output/pressure_DN500.csv
python3 -m unittest discover -s tests -v
```

从仓库根目录执行整改说明规定的测试命令（同样可用）：

```bash
python -m unittest discover -s "src/PVFluid/tests" -v
```

原始测试输出保存在 `tests/PVFluid/unit-test-run.txt`（不含个人路径）。

## DN500 团队基准（整改说明第 6 节）

工况：水 20 °C，外径 508 mm、壁厚 10 mm（内径 488 mm），L=50 m，Q=200 m³/h，H=408 m，p_ext=101.325 kPa，局部阻力为两个 90° 长半径弯头（单件 ζ=0.3，逐件覆盖库默认值）、入口 0.5、出口 1.0，Σζ=2.1。

模型口径：需求参考值 λ=0.01622 与光滑管 Blasius 公式一致，因此基准显式采用 `roughness_mm=0.0`、`turbulence_model="blasius"`。若改成工程粗糙度 + Colebrook，λ 会偏离参考值并可能超过 2% 压降验收线，因此不能混用默认参数。实测（运行 `python3 benchmark_dn500.py`）：

| 项目 | 实际值 | 参考值 | 相对误差 | 限值 |
|---|---:|---:|---:|---:|
| 流速 v (m/s) | 0.297028 | 0.297 | 0.010% | 1% |
| Re | 144400.15 | 1.447×10⁵ | 0.207% | 1% |
| 沿程阻力系数 lambda | 0.016231 | 0.01622 | 0.068% | 1% |
| 沿程压降 (Pa) | 73.2282 | 73.2 | 0.039% | 2% |
| 局部压降 (Pa) | 92.4704 | 92.4 | 0.076% | 2% |
| 总压降 (Pa) | 165.6986 | 165.6 | 0.060% | 2% |
| 入口表压 (MPa) | 3.993911 | 3.9945 | 0.015% | 1% |
| 出口表压 (MPa) | 3.993745 | 3.9943 | 0.014% | 1% |
| 入口绝压 (MPa) | 4.095236 | 4.0958 | 0.014% | 1% |
| 出口绝压 (MPa) | 4.095070 | 4.0956 | 0.013% | 1% |

全部指标在误差限值内。实际 CSV 见 `tests/PVFluid/pressure_DN500.csv`。

## 标准算例（DN50 自检）

水 20 °C，D_i=50 mm，Q=10 m³/h，L=50 m，粗糙度 0.045 mm，ζ=5，H=60 m，p_ext=101.325 kPa：

- v=1.415 m/s，Re=70467，湍流，Colebrook λ=0.022694；
- 沿程 0.022669 MPa + 局部 0.004995 MPa = 总压降 0.027664 MPa；
- 入口表压/绝压/净压 = 0.5873/0.6887/0.5873 MPa；出口 = 0.5597/0.6610/0.5597 MPa；
- 汽蚀通过；无 PV-E010。

## 介质数据说明

- 当前 8 种介质：`water`、`glycol_50`、`hydraulic_oil_hl46`、`diesel_0`、`gasoline_92`、`heat_transfer_oil`、`seawater`（标准海水 S=35 g/kg，0~60 ℃）、`crude_oil`（轻质原油代表值，10~80 ℃）；每个 JSON 保留 `source`、`version`、`temperature_range_C`。
- `seawater` 物性取自 Sharqawy et al. (2010) / MIT Seawater Properties 表（饱和蒸气压按纯水 ×0.98 修正）；`crude_oil` 为典型轻质原油代表值（20 ℃ 密度 860 kg/m³、粘度 10 mPa·s，与界面示例物性表一致，10 ℃ 点按典型粘温曲线外推）；原油实际物性随产地差异极大，正式设计须按实测油品数据表替换。
- **数据说明：除水的部分物性外，其余介质物性及所有介质的饱和蒸气压均为开发用近似值，正式交付前需要按正式物性手册复核。**
- 任意温度线性插值，超出范围抛 `ValueError`，不外推；介质文件缺失或 id 不存在抛 `KeyError`。

## 关键规则

1. **沿程阻力**：层流 `64/Re`；过渡区默认抛 `TransitionZoneError`，可用 `transition_policy="laminar"|"turbulent"`；湍流 `auto` 时光滑管且 Re≤1e5 用 Blasius，否则 Colebrook；也可显式 `blasius` / `colebrook`。
2. **逐段推进**：均匀模式给 `length_m`、`n_points`（默认 11），局部阻力均摊到各小段；精确布点给 `segments=(Segment("直管段", 20, zeta=0.5, z_m=1.5), ...)`，每段用自身长度、ζ 和末端标高推进，不能再同时给 `fittings`/`zeta`。
3. **标高与位差**（v2.2）：均匀模式给 `elevation_delta_m`（出口相对入口高差，抬高为正），标高与压力沿管长线性分布（`z_m` 为入口标高）；`segments` 模式由各段 `z_m` 给出非均匀高程（入口记为 0），两者不能同时给。每段压降 = 沿程 + 局部 + ρgΔz，`elevation_drop_mpa = ρg(z_out − z_in)`；`outlet_to_ambient` 时入口表压 = 总压降 + ρgΔz；抬高过多导致出口表压 ≤0 同样按 `PV-E010` 与外压/汽蚀告警处理。DN50 标准算例与 DN500 基准均为水平管（Δz=0），结果不变。
4. **局部阻力库**：`data/local_losses.json`；`Fitting("elbow_90", count=2, zeta=0.3)` 可逐件覆盖默认值；合计 0~10。
5. **汽蚀校核**：`p_abs,min ≥ p_v + 30 kPa` 通过，否则告警并给出最小压力点位置与改进建议。
6. **外压判定**：任一节点 `dp ≤ 0` → `error_codes` 含 `PV-E010`，`external_pressure_nodes` 列出节点。
7. **输入校验**：所有数值输入拒绝 NaN/inf 与越界（Q≤0、v>5、p_g>40、p_ext 超 0~10000、ζ 超 0~10 等），不产生结果。

## 接口联调现状与后续

- 本模块与第 4 项之间目前只完成**数据契约**：`pressure_<job>.csv` 的固定列、`dp_MPa` 单位和 `x_m` 位置。没有真实 CalculiX 读取、输入卡、求解日志、FRD，不可宣称已完成联合调试。
- 接入 FastCAE 界面/插件（压力来源、H/h/p_in、p_ext、Q 等输入；不提供直接内压输入）尚未开始；FastCAE 本体为 C++，2.0 自带 Python 接口，具体接入方式待与第 2 项界面联调时确定。
- 2 号界面已通过 `PVFluidBridge.cpp` 调用 `pvfluid_bridge.py`：温度、粗糙度、出口高差 `delta_z_m` 均由界面输入透传；介质映射表覆盖 8 种库内介质（界面下拉 5 种：水/海水/柴油/原油/乙二醇；库内另有液压油/汽油/导热油），并兼容直接传 `liquid_id`。
- 桥接 `source` 同时接受规范名 `outlet_to_ambient` 与界面沿用的旧名 `outlet_ambient`（两者等价）；未知来源返回 `ok=false` 并给出可选值，不再静默按泵扬程计算（2026-12-25 修正）。

## 版本记录

- **v2.2.0**（本版）：标高参与水力计算——`PressureCase` 增加 `elevation_delta_m`（出口相对入口高差），`Segment.z_m` 由“仅记录”改为参与位差项 ρgΔz；`PressureResult` 增加 `elevation_delta_m`、`elevation_drop_mpa`，版本号 2.2.0；`pvfluid_bridge.py` 透传 `delta_z_m`/`elevation_delta_m`；补 `seawater`、`crude_oil` 有出处物性数据（B-009 数据侧）；桥接层介质映射表扩至 8 种并兼容 `liquid_id`；新增标高/介质/桥接测试 8 个，测试总数 77 个。
- v2.2.0 修正（2026-12-25）：`pvfluid_bridge.py` 的 `source` 映射补规范名 `outlet_to_ambient` 并拒绝未知来源（原先缺该键会回退泵扬程并报 `TypeError`）；新增默认单弯管 Q=3000/2000 桥接契约与未知来源测试 4 个，测试总数 81 个；同步至 `dist/PV_UI_V1.2/runtime/PVFluid`，运行包 81/81 通过。
- v2.1.0：按整改说明对齐接口——新增规范 `pressure_<job>.csv` 导出与 `to_contract_rows()`；`PressureRow` 增加 `seg`、`z_m`、`v_mps`、`Re`、`lambda`、`dpf_Pa`、`dpm_Pa`；`Segment` 增加 `z_m`；压力来源规范名为 `outlet_to_ambient`（保留 `outlet_ambient` 兼容别名）；新增 DN500 基准脚本、CSV 接口测试、非有限数/介质缺失测试；测试总数 69 个。
- v2.0.0：按 5 号数据字典和模块划分重构，统一单位，新增蒸气压、Blasius、四种压力来源、p_ext、逐段推进、汽蚀校核、PV-E010、局部阻力库。
- v1.1.0：扩充至 6 种液体并补数据校验。
- v1.0.0：液体库、Re、压降、压力传递原型。
