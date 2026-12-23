# PVPostView —— 后处理、可视化与应力云图模块

对应需求：`docs/需求规格-v1.0.md` **FR-07**（结果展示：环向/轴向/等效应力云图、分量切换、色标可调）、**FR-08**（路径线性化：沿壁厚薄膜/弯曲应力）、**FR-09**（曲线：挠度沿管轴、压降沿程，可导出 CSV）；异常场景沿用 **PV-E007**（结果缺失/损坏）。
对应测试：**T-005**（环向应力云图着色正确、色标范围合理）、**T-013**（环向应力与解析解相对误差 ≤ 5%），模块级执行记录见 [异常与回归测试执行记录](../../TestCases/PVPostView/异常与回归测试执行记录.md)。
负责人：6 号（后处理、可视化及应力云图展示；质量职责：异常测试、回归测试）。
编译验证：MSVC 14.44（VS2022 v143）+ Qt 5.15.2 msvc2019_64 + CMake 4.5.2，**单元测试 87 项全通过**（原始输出见 [unit-test-run.txt](../../TestCases/PVPostView/unit-test-run.txt)）。

## 1. 模块构成

| 文件 | 职责 |
|---|---|
| `PVPostTypes.h/.cpp` | 公共类型：错误码 `PV-E007`、`PostStatus`、`StressComponent`（等效应力 / 环向 / 轴向 / 合位移）、`NodeResult` / `PostResultSet`、分量标签与单位、固定提示文案 |
| `PVFrdReader.h/.cpp` | 读取 CalculiX ASCII `.frd`（`2C` 节点坐标 + `100CL` 的 `DISP` / `STRESS`，取最后一个增量步）与 `result_<job>.csv`；缺失、截断、缺数据集、缺列、非数值一律返回 `PV-E007` |
| `PVPostCalc.h/.cpp` | 与界面无关的后处理计算：分量统计、外壁/内壁展开云图与轴向剖面云图（IDW 插值）、沿壁厚线性化（σ_m / σ_b）、壁厚应力曲线、挠度沿管轴曲线、`pressure_<job>.csv` 读取与压降沿程曲线、色带映射、CSV 导出 |
| `PVContourWidget.h/.cpp` | 云图控件（QPainter 绘制）：色带（彩虹 / 蓝白红 / 灰度）、自动或手动色标范围、色标刻度按量程自适应小数位、`savePng()` 导出 1280×720 |
| `PVCurveWidget.h/.cpp` | 曲线控件：坐标轴、网格、图例、多序列折线、空数据提示 |
| `PVPostWindow.h/.cpp` | 后处理主窗口：左侧“显示设置 + 路径线性化截面 + 导出”，右侧 4 个标签页（应力云图 FR-07 / 挠度沿管轴 FR-09 / 压降沿程 FR-09 / 路径线性化 FR-08） |
| `main.cpp` | 独立演示程序 `PVPostViewDemo`：GUI 模式、`--export-dir` 批量导出、`--shot` 窗口截图（整机唯一入口仍是 PVUI，本程序只用于 6 号自测与导出留证） |
| `tests/main.cpp` | 87 项断言：功能（FRD/CSV/线性化/曲线/云图）、数值、异常（PV-E007）、导出回读、回归 |
| `tests/data/dn500.frd`、`tests/data/result_dn500.csv` | 真实 CalculiX 结果证据：取自 4 号分支 `feature/solve-calculix` 的 `TestCases/CalculiX/evidence/p39945/`（DN500 直管，2112 节点 = 48 周向 × 4 径向层 × 11 个 z 截面） |

## 2. 功能与需求对应

### 2.1 FR-07 结果展示（应力云图）

| 功能 | 实现 |
|---|---|
| 可切换分量 | 等效应力 σ_eq、环向应力 σ_θ、轴向应力 σ_z、合位移 \|u\|（`StressComponent`，界面下拉框切换） |
| 云图类型 | 外壁展开（横轴 z / 纵轴 θ，96×80 网格）、内壁展开（同左）、轴向剖面（横轴 z / 纵轴 r，120×48 网格，r = 244~254 mm） |
| 云图插值 | 柱坐标展开 + 径向/轴向反距离加权（IDW，最多 8 邻点）；剖面按半径层线性、沿 z 插值 |
| 色带 | 彩虹（蓝→青→绿→黄→红）、蓝–白–红、灰度；`t` 自动钳制到 [0,1] |
| 色标可调 | “自动色标”按数据极值取范围；取消勾选后可用“色标下限 / 色标上限”手动设范围（4 位小数，步长按量程 1/20 自适应） |
| 色标刻度 | 按量程自适应小数位（近均匀场不再出现多个刻度同一数值），右侧标注单位 MPa / mm |
| 导出 | 界面按钮“导出当前云图 PNG”或 `savePng()` 输出 1280×720 PNG |
| 异常 | 无可显示结果时控件显示“无数据：请先加载结果文件（.frd 或 result_<job>.csv）” |

着色规则（`contourColor(t, palette)`）：`t = (v − v_min)/(v_max − v_min)`；彩虹 `t=0` 蓝、`t=1` 红；蓝白红 `t=0` 蓝、`t=0.5` 白、`t=1` 红；灰度 `t=0.5` → 128 灰。

> 说明：云图按当前数据的 min/max 自动着色。DN500 外壁环向应力极差仅 0.0048 MPa（94.9506~94.9554 MPa），自动量程下微小差异会被放大成明显色带，属于数据本身的分布；需要观察整体水平时手动设置色标范围即可。

### 2.2 FR-08 路径线性化（沿壁厚薄膜 / 弯曲应力）

- `linearize(s_mm, sigma_MPa)`：沿壁厚路径 `s`（内壁 0 起，任意间距）对 `σ(s)` 做线性分布最小二乘拟合，输出薄膜应力 `σ_m`、弯曲应力 `σ_b`，并给出内壁 `σ_m − σ_b`、外壁 `σ_m + σ_b`、峰值 `max|σ|`。
- `thicknessStressCurve(nodes, component, z)`：按 FRD 坐标半径容差聚类（消除 6 位有效数字抖动），得到 4 个半径层的内壁→外壁路径（s = 0 ~ 10 mm）及各层平均应力；以该截面内壁聚类均值归零。
- `linearizeSection(nodes, component, z)`：取最接近 `z` 的截面（11 个 z 截面可选，默认 z = 1500 mm）完成线性化；界面顶部同步显示 `t / σ_m / σ_b / 内壁 σ_m−σ_b / 外壁 σ_m+σ_b`，曲线页显示 `σ(s)` 节点值。
- 实算（`dn500.frd`，z = 1500 mm，环向应力）：`t = 10.00 mm`，`σ_m = 97.391 MPa`，`σ_b = −2.382 MPa`（负号表示内壁高、外壁低），内壁 `99.772 MPa`、外壁 `95.009 MPa`。

### 2.3 FR-09 曲线与 CSV 导出

| 曲线 | 数据来源 | 输出 |
|---|---|---|
| 挠度沿管轴 | 每个 z 截面取最大合位移 \|u\| → `(z_mm, |u|_max_mm)`，11 点；DN500 从 0.100 mm（z=0）单调增至 0.2907 mm（z=3000） | 界面“导出挠度曲线 CSV” → `z_mm,deflection_mm` |
| 压降沿程 | `pressure_<job>.csv` → `(x_m, dp_MPa)`（同时提供 `p_abs_MPa` 序列） | 界面“导出压降曲线 CSV” → `x_m,dp_MPa` |
| 线性化 | 壁厚曲线 `(s_mm, σ(s))` + `σ_m / σ_b` | 界面“导出线性化 CSV” → `s_mm,sigma_MPa,sigma_m_MPa,sigma_b_MPa` |
| 结果随时间 XY | —— | 静力分析无时间步结果，**未实现**（见 §7） |

所有 CSV 均为 UTF-8 带 BOM、LF 换行，可直接用 Excel / pandas 打开。

### 2.4 异常处理（6 号质量职责 · 模块级）

任何结果读取失败都返回 `PostError::ResultCorrupt`（`PV-E007`），固定提示文案为 `结果文件不完整，无法显示云图，请重新求解（<具体原因>）`，覆盖：文件不存在 / 空路径 / 非 FRD 或 CSV 后缀 / 空文件 / 截断文件 / 非法内容 / 缺少 `STRESS` 数据集 / CSV 缺 `sigma_eq_MPa` 等必需列 / CSV 含非数值 / CSV 只有表头 / 压力 CSV 缺列；线性化点不足（0 或 1 个点）或壁厚 ≤ 0 拒绝；空节点集返回无效云图并清空显示；无效导出路径返回失败。

## 3. 数据约定（与 `docs/接口规范.md` 对齐）

| 文件 | 关键列 / 结构 |
|---|---|
| `*.frd` | CalculiX ASCII 长格式：`2C` 节点坐标块；`100CL` 的 `DISP`（`DISP` 4 分量）与 `STRESS`（6 分量）块，取文件中最后一个增量步；节点应力张量按节点坐标 `(x, y)` 换算柱坐标 σ_θ、σ_z 并计算 von Mises |
| `result_<job>.csv` | `node_id,x_mm,y_mm,z_mm,ux_mm,uy_mm,uz_mm,sigma_theta_MPa,sigma_z_MPa,sigma_eq_MPa`（兼容扩展列 `sxx..szx`），UTF-8 BOM |
| `pressure_<job>.csv` | `seg,x_m,z_m,v_mps,Re,lambda,dpf_Pa,dpm_Pa,p_abs_MPa,p_g_MPa,dp_MPa`，UTF-8 BOM |
| 导出曲线 CSV | `z_mm,deflection_mm`；`s_mm,sigma_MPa,sigma_m_MPa,sigma_b_MPa`；`x_m,dp_MPa` |
| 导出云图 | `dn500_contour_<分量>_<outer|inner|section>.png`（1280×720） |

`dn500.frd` 读入结果（与 `result_dn500.csv` 两条通路一致）：节点 2112，`max σ_eq = 88.892 MPa`（内壁 r=244，z=2700），`min σ_eq = 83.132 MPa`，`max σ_θ = 99.941 MPa`，`max σ_z = 48.273 MPa`，`max |u| = 0.29071 mm`。

## 4. 界面与导出样例

主界面（轴向剖面 · 环向应力 σ_θ，色标 94.9506~99.9411 MPa）：

![主界面 轴向剖面 环向应力云图](../../TestCases/PVPostView/screenshots/ui_contour_sigma_theta_section.png)

| 外壁展开 σ_eq | 外壁展开 σ_z（蓝–白–红） |
|---|---|
| ![外壁展开等效应力](../../TestCases/PVPostView/screenshots/ui_contour_sigma_eq_outer.png) | ![外壁展开轴向应力 蓝白红](../../TestCases/PVPostView/screenshots/ui_contour_sigma_z_bwr.png) |

| 挠度沿管轴（FR-09） | 路径线性化（FR-08） |
|---|---|
| ![挠度沿管轴曲线](../../TestCases/PVPostView/screenshots/ui_deflection.png) | ![路径线性化](../../TestCases/PVPostView/screenshots/ui_linearization.png) |

更多纯导出图（不经界面）与 CSV 见 [TestCases/PVPostView/exports/](../../TestCases/PVPostView/exports/)：

| 样例 | 内容 | 数值 |
|---|---|---|
| `dn500_contour_sigma_theta_section.png` | 轴向剖面 σ_θ | 内壁红 99.94 → 外壁蓝 94.95 MPa（Lamé 分布，内壁高） |
| `dn500_contour_sigma_eq_section.png` | 轴向剖面 σ_eq | 内壁红 88.89 → 外壁蓝 83.13 MPa |
| `dn500_contour_sigma_theta_inner.png` | 内壁展开 σ_θ（灰度色带） | 99.936~99.941 MPa |
| `dn500_contour_sigma_eq_inner.png` | 内壁展开 σ_eq | 88.887~88.892 MPa（全场最大区） |
| `dn500_contour_sigma_theta_outer.png` | 外壁展开 σ_θ | 94.951~94.955 MPa |
| `dn500_contour_sigma_eq_outer.png` | 外壁展开 σ_eq | 83.132~83.136 MPa |
| `dn500_contour_sigma_z_outer.png` | 外壁展开 σ_z（蓝–白–红） | 47.2743~47.2754 MPa |
| `dn500_contour_displacement_outer.png` | 外壁展开合位移 \|u\| | 0.10 → 0.29 mm（沿 z 线性增大） |
| `dn500_deflection.csv` | 挠度曲线 | 11 个截面：0.100244 → 0.290711 mm |
| `dn500_linearization_*.csv` | 4 个分量的中截面线性化 | 例：σ_θ `σ_m=97.391, σ_b=−2.382`；σ_eq `σ_m=85.973, σ_b=−3.005` |

## 5. 构建与自测

```powershell
# 1) 单独构建本模块（独立 build 目录，不污染仓库）
cmake -S "05_软件开发成果/SourceCode/PVPostView" -B D:/build_pvpostview `
      -G "Visual Studio 17 2022" -A x64 -DCMAKE_PREFIX_PATH=D:/Qt/5.15.2/msvc2019_64
cmake --build D:/build_pvpostview --config Release --parallel 16

# 2) 运行单元测试（需 Qt5Core.dll 在 PATH；参数为测试数据目录，可省略用编译期默认）
$env:Path = "D:\Qt\5.15.2\msvc2019_64\bin;" + $env:Path
D:\build_pvpostview\Release\PVPostViewTests.exe
# 期望输出末行：PASS: 87 FAIL: 0 total: 87

# 3) 打开图形界面演示
D:\build_pvpostview\Release\PVPostViewDemo.exe "05_软件开发成果/SourceCode/PVPostView/tests/data/dn500.frd"

# 4) 批量导出云图 PNG / 曲线 CSV（不需要手动点界面）
D:\build_pvpostview\Release\PVPostViewDemo.exe "…\dn500.frd" --export-dir D:/pvpost_out `
    --component sigma_theta --surface section --palette rainbow

# 5) 抓取界面截图（文档留证）
D:\build_pvpostview\Release\PVPostViewDemo.exe "…\dn500.frd" --component sigma_theta --surface section `
    --shot-tab 0 --shot D:/pvpost_out/ui.png
```

`PVPostViewDemo.exe` 参数：

| 参数 | 取值 | 说明 |
|---|---|---|
| `<result>` 或 `--result/--frd/--csv <path>` | `.frd` 或 `result_<job>.csv` | 结果文件 |
| `--pressure <path>` | `pressure_<job>.csv` | 压力结果（可选） |
| `--component` | `sigma_eq`（默认）\| `sigma_theta` \| `sigma_z` \| `displacement` | 云图分量 |
| `--surface` | `outer`（默认）\| `inner` \| `section` | 外壁展开 / 内壁展开 / 轴向剖面 |
| `--palette` | `rainbow`（默认）\| `bwr` \| `gray` | 色带 |
| `--export-dir <dir>` | 目录 | 导出 `dn500_contour_*.png`、`dn500_deflection.csv`、`dn500_linearization_*.csv`（有压力文件时含 `dn500_pressure_drop.csv`）后退出 |
| `--shot <png>` / `--shot-tab <0-3>` | 文件路径 / 标签页序号 | 打开界面加载结果后抓取窗口画面并退出（用于文档截图） |

> 注意：源码为 UTF-8 无 BOM，MSVC 需 `/utf-8`（已在 `CMakeLists.txt` 配置）。导出/截图使用 Windows 平台插件以获取系统字体，因此需要本机有桌面会话；若强制 `QT_QPA_PLATFORM=offscreen`，请自备可用的平台字体目录，否则图中文字会缺失。

## 6. 集成到 FastCAE 基座 / PVUI 的挂接点

1. **PVUI 链接本模块**：`target_link_libraries(PVUI PRIVATE PVPostView)`，并把 `PVPostView` 目录加入 include 路径（静态库 target 已 `PUBLIC` 导出头文件与 `Qt5::Core Qt5::Widgets`）。
2. **求解完成后展示**：PVUI 拿到 4 号输出的 `.frd`（或 `result_<job>.csv`）与 5 号输出的 `pressure_<job>.csv` 后：
   `window->loadResultFile(resultPath); window->loadPressureFile(pressurePath);`
   `PVPostWindow` 是普通 `QWidget`，可作为 PVUI 的主工作区页面或独立弹窗（`setParent` / `QDialog` 亦可）。可选 API：`setCurrentTab(0..3)`、`setDisplay(componentIndex, surfaceIndex, paletteIndex)`、`exportContourPng(path)`、`exportDeflectionCsv(path)`、`exportPressureCsv(path)`、`exportLinearizationCsv(path)`。
3. **7 号报告导出**：`PVReportWriter` 目前的“云图 PNG 由后处理模块（6 号 PVPostView）导出”占位说明，可直接改为调用 `PVPostWindow::exportContourPng()` 或 `PVContourWidget::savePng()`（加载结果后可无界面导出，不依赖窗口显示）。
4. **顶层总装**：`SourceCode/CMakeLists.txt` 的 `PV_MODULES` 已包含 `PVPostView`，`add_subdirectory(PVPostView)` 在 `develop` 合入后自动纳入；本模块 `CMakeLists.txt` 自带 `project()` 与 `find_package(Qt5 5.12 … Core Widgets)`，产出静态库 `PVPostView` 及两个验证用可执行文件 `PVPostViewDemo`、`PVPostViewTests`。

## 7. 已知限制

- **FR-09 结果随时间 XY 曲线未实现**：CalculiX 静力分析无时间步输出，`.frd` 只取最后一个增量；如后续引入瞬态/多增量结果再补。
- **三维 VTK 视图未做**：云图以 2D 展开图（θ–z）与轴向剖面图（r–z）呈现（QPainter 自绘控件），未嵌入 FastCAE 的 VTK 渲染窗口；2D 云图已满足 T-005“着色正确、色标范围合理”的模块级验证。
- **PVUI 界面集成**：V1.0 集成版起已接入 2 号工作台——第 5 页“应力云图”按钮打开 `PVPostWindow` 并加载求解得到的 `result_<job>.csv`（见 §6）；`PVPostViewDemo` 仍可独立演示。
- **压降曲线缺真实流体算例**：单元测试用构造的 `pressure_<job>.csv`（3 段）验证读取与曲线，尚无 5 号 PVFluid 对 DN500 / 50 m 算例输出的真实 CSV；待 5 号 CSV 到位后做 T-016 联调。
- **多增量 / 多工况 `.frd`**：只取最后一个增量步；若 4 号输出多步结果需要切换步号，再扩展读取接口。
- **直管几何**：V1.0 仅等直管，展开与剖面按轴对称直管（柱坐标）处理；弯头/三通几何与弯头内外拱取值不在 V1.0 范围（V2.0 再评估）。
- **顶层总装 configure 依赖本机 HDF5 路径**：在 6 号本机执行 `cmake -S SourceCode` 时被 `PVProject` 的 `HDF5_ROOT_DIR`（`D:/FastCAETools/Win64/hdf5`）检查拦截，未能复测总装；模块级独立构建与 87 项测试全部通过。

## 8. 交付证据

- 交付记录：[成员6-后处理与可视化提交记录](../../DevelopmentRecord/成员6-后处理与可视化提交记录.md)
- 异常测试 / 回归测试执行记录：[异常与回归测试执行记录](../../TestCases/PVPostView/异常与回归测试执行记录.md)
- 单元测试原始输出：[unit-test-run.txt](../../TestCases/PVPostView/unit-test-run.txt)（`PASS: 87 FAIL: 0 total: 87`）
- 截图：[screenshots/](../../TestCases/PVPostView/screenshots/)；导出样例：[exports/](../../TestCases/PVPostView/exports/)