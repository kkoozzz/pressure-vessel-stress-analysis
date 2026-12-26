# PVPostView —— 后处理、可视化与应力云图模块（FastCAE VTK 版）

对应需求：`01_软件需求与设计说明书/需求规格-v1.0.md` **FR-07**（结果展示：环向/轴向/等效应力云图、分量切换、色标可调）、**FR-08**（路径线性化：沿壁厚薄膜/弯曲应力）、**FR-09**（曲线：挠度沿管轴、压降沿程，可导出 CSV）；异常场景沿用 **PV-E007**（结果缺失/损坏）。
对应测试：**T-005**（环向应力云图着色正确、色标范围合理）、**T-013**（环向应力与解析解相对误差 ≤ 5%），模块级执行记录见 [异常与回归测试执行记录](../../tests/PVPostView/异常与回归测试执行记录.md)。
负责人：6 号（后处理、可视化及应力云图展示；质量职责：异常测试、回归测试）。

> **v0.2（2026-12-23）VTK 三维云图改造**：按分工表“6 号后处理大改——FastCAE 后处理用 VTK 渲染窗口，结果读取、云图、色标、显示都要重新接”“给四面体网格增加通用三维表面云图渲染，不能再套直管展开逻辑”，本模块将原 `PVStress3DView` 的 QPainter 自绘云图替换为 **FastCAE 随附 VTK 9.4 渲染窗口**（`QVTKOpenGLNativeWidget` + `vtkUnstructuredGrid → vtkDataSetSurfaceFilter → vtkPolyDataMapper`），支持通用 `.msh` / `.inp` 四面体/六面体网格的三维表面云图、VTK 色标与视角切换；旧版二维展开/剖面云图保留在 `PVContourWidget`（仅作兼容与历史证据，主窗口不再使用）。
>
> **v2 / B-022（2026-12-25，V2-P1-04）**：6 号分工“变形放大、剖切、探针、任意路径线性化、云图 CSV 导出；读取新 CSV 字段并在后处理显示”。新增变形放大（warp by displacement）、轴向剖切、鼠标/节点号探针、任意起止点三维路径线性化（膜/弯/峰应力）、云图节点值 CSV 导出；结果读取兼容新 CSV 字段（主应力、支座反力、σ_θ 适用标记），详见 §2.5。

编译验证：MSVC 14.44（VS2022 v143）+ Qt 5.15.2 msvc2019_64 + CMake 4.5.2 + **VTK 9.4（FastCAE `FITK_Apps/APPGeomOCC/Tools/Win64/VTK942`）**，**单元测试 120 项全通过**（v0.2 基线 100 项 + B-022 新增 J01~J20；原始输出见 [unit-test-run.txt](../../tests/PVPostView/unit-test-run.txt)）。

## 1. 模块构成

| 文件 | 职责 |
|---|---|
| `PVPostTypes.h/.cpp` | 公共类型：错误码 `PV-E007`、`PostStatus`、`StressComponent`（等效应力 / 环向 / 轴向 / 合位移 + **B-022 新增主应力 σ1/σ2/σ3、位移分量 ux/uy/uz、支座反力 RFx/RFy/RFz**）、`NodeResult` / `PostResultSet`、分量标签与单位、固定提示文案；`principalStressesFromTensor()` 用对称 3×3 Jacobi 特征值计算主应力（降序） |
| `PVFrdReader.h/.cpp` | 读取 CalculiX ASCII `.frd`（`2C` 节点坐标 + `100CL` 的 `DISP` / `STRESS`，取最后一个增量步；**由应力张量自动计算主应力**）与 `result_<job>.csv`；**B-022 起兼容新字段** `sigma_1/2/3_MPa`、`RF_x/y/z_N`、`sigma_theta_applicable`（大小写/别名不敏感；无显式主应力列但存在完整 `sxx..szx_MPa` 时自动算主应力；旧 10 列 CSV 仍可读）；缺失、截断、缺数据集、缺列、非数值一律返回 `PV-E007` |
| `PVPostCalc.h/.cpp` | 与界面无关的后处理计算：分量统计、沿壁厚线性化（σ_m / σ_b）、壁厚应力曲线、挠度沿管轴曲线、`pressure_<job>.csv` 读取与压降沿程曲线、色带映射、曲线 CSV 导出；**B-022 新增 `linearizeAlongPath()`（任意起止点三维线段等距采样 + 最近 6 节点反距离加权，输出 σ_m/σ_b/σ_peak 与采样曲线）、`writePathLinearizationCsv()`、`writeContourCsv()`（节点值云图 CSV）**；旧版展开/剖面插值与 `contourColor` 保留兼容 |
| `PVMesh.h/.cpp` | **新增**：网格读取与自动网格生成。`PostMeshData/PostMeshNode/PostMeshCell`（Tet4 / Tet10 / Hex8 / Hex20）；`readMeshFile` 支持 Gmsh `.msh`（ASCII v2.2、v4.1，元素 type 4/11/5/17）与 CalculiX `.inp`（`*NODE` + `*ELEMENT, TYPE=C3D4/C3D10/C3D8/C3D20…`）；`buildAutoPipeMesh` 将结构化直管节点云按 6 个四面体/六面体剖分为全四面体网格（无网格文件时的回退路径）；失败统一 `PV-E007` 文案 |
| `PVVtkScene.h/.cpp` | **新增**：VTK 9.4 PIMPL 场景。`vtkPoints/vtkUnstructuredGrid → vtkDataSetSurfaceFilter → vtkPolyDataMapper`（标量着色 + `vtkLookupTable` 256 色，彩虹/蓝白红/灰度）；`vtkActor`（Phong、可切换边线）、`vtkScalarBarActor`（标题如 `sigma_eq [MPa]`、`%.4g` 6 标签）、`vtkOutlineFilter` 包围盒；结果节点与网格节点按 `node_id` 匹配（失败回退最近坐标）；`resetCamera(preset)` 支持等轴测/轴向俯视/径向侧视；`saveRenderWindowPng()` 离屏导出 1280×720 PNG；**B-022 新增** `setWarp()`（显示坐标叠加 `scale*ux/uy/uz`，数值/色标不变）、`setSlicePlane()`（`vtkClipPolyData` + `vtkPlane` 轴向剖切）、`bounds()`、`probeNearest()` / `probeByNodeId()` |
| `PVVtkWidget.h/.cpp` | **新增**：`QVTKOpenGLNativeWidget` 封装，持有 `PVVtkScene`，提供 `setScene/clearScene/resetCamera/savePng` 等接口；**B-022 新增** `setWarp/setSlicePlane/setProbeMode/setProbeCallback/probeByNodeId`，探针通过 `vtkCallbackCommand` 监听左键点击并用 `vtkCellPicker` 拾取表面最近节点 |
| `PVContourWidget.h/.cpp` | 旧版二维 QPainter 云图控件（展开/剖面），主窗口已不再使用，仅保留接口与历史对照 |
| `PVCurveWidget.h/.cpp` | 曲线控件（QPainter）：坐标轴、网格、图例、多序列折线、空数据提示 |
| `PVPostWindow.h/.cpp` | 后处理主窗口：左侧“显示设置（VTK 三维表面云图）+ 路径线性化截面 + 导出”，右侧 4 个标签页（**三维云图 FR-07 / VTK**、挠度沿管轴 FR-09、压降沿程 FR-09、路径线性化 FR-08）；新增“打开网格文件 (.msh / .inp 四面体)”、视角下拉、网格边线复选框；加载结果后自动查找同目录网格或回退自动四面体网格；**B-022 新增**“变形放大（默认 100×）”“剖切平面（X/Y/Z 向 + 百分比）”“探针点选（左键，显示节点号/分量值/原始坐标，可设为路径起点/终点）”“任意起止点路径（6 个坐标输入 + 采样点数，默认 21）”“导出云图节点值 CSV”；分量下拉按结果实际字段动态列出 σ1/2/3、ux/uy/uz、RFx/y/z，`sigma_theta_applicable=0` 时禁用 σ_θ |
| `main.cpp` | 独立演示程序 `PVPostViewDemo`：GUI 模式、`--mesh/--view`、`--export-dir` 离屏 VTK 导出、`--shot` 窗口截图；**B-022 新增** `--warp <倍数>`、`--slice <x\|y\|z>:<百分比>`、`--probe-node <id>`、`--path "x0,y0,z0,x1,y1,z1"`，导出模式自动输出 `<job>_contour_<分量>.csv`，带 `--path` 时输出 `<job>_path_<分量>.csv` |
| `tests/main.cpp` | 120 项断言：功能（FRD/CSV/线性化/曲线/网格/自动四面体/VTK 场景）、数值、异常（PV-E007）、导出回读、回归；**B-022 新增 J01~J20**（新 CSV 字段/旧格式兼容/主应力/任意路径/路径 CSV/云图 CSV/warp/slice/探针/新分量云图） |
| `tests/data/dn500.frd`、`result_dn500.csv` | 真实 CalculiX 结果证据：取自 4 号分支 `feature/solve-calculix` 的 `tests/CalculiX/evidence/p39945/`（DN500 直管，2112 节点 = 48 周向 × 4 径向层 × 11 个 z 截面） |
| `tests/data/dn500_tet.msh` | **新增**：由同一 2112 节点生成的 Gmsh v2.2 四面体网格（8640 个 4 节点四面体，320 KB），用于验证通用 `.msh` 读取与三维表面云图 |

## 2. 功能与需求对应

### 2.1 FR-07 结果展示（VTK 三维表面云图）

| 功能 | 实现 |
|---|---|
| 通用网格三维云图 | 读取 `.msh`（Gmsh v2.2/v4.1）或 `.inp`（CalculiX C3D4/C3D10/C3D8/C3D20 等）体网格，提取外表面三角形/四边形并按节点标量着色；不再假设直管展开坐标 |
| 自动网格回退 | 结果同目录无网格文件时，按结果节点自动识别规则直管节点云（nr×nz×nθ），将每个六面体剖分为 6 个四面体（DN500：8640 tets），保证直管算例开箱即用 |
| 可切换分量 | 等效应力 σ_eq、环向应力 σ_θ、轴向应力 σ_z、合位移 \|u\|（`StressComponent`，界面下拉框切换） |
| 色带与色标 | 彩虹（蓝→青→绿→黄→红）、蓝–白–红、灰度；VTK 色标标题 `sigma_eq [MPa]` / `sigma_theta [MPa]` / `sigma_z [MPa]` / `\|u\| [mm]`，自动或手动上下限（手动后回填 spin 范围） |
| 视角与显示 | 等轴测 / 轴向俯视 / 径向侧视；可切换“显示网格边线”；包围盒辅助定位；鼠标可旋转/缩放 |
| 导出 | “导出当前三维云图 PNG”（`vtkWindowToImageFilter` + `vtkPNGWriter`，1280×720），或命令行 `--export-dir` 离屏导出 |
| 异常 | 网格/结果读取失败返回 `PV-E007` 固定文案；空结果/无效场景拒绝构建并返回原因，不崩溃 |

DN500 真实结果（`dn500.frd` + `dn500_tet.msh`，VTK 离屏导出实测）：表面节点 **1248**、表面三角形 **2496**；σ_eq 色标 83.132~88.892 MPa（外壁近蓝、端面内壁红，与 Lamé 解内壁高一致）；σ_θ 色标 94.9506~99.9411 MPa；\|u\| 色标 0.09808~0.2907 mm（沿 z 由蓝到红单调增大）。

### 2.2 FR-08 路径线性化（沿壁厚薄膜 / 弯曲应力）

- `linearize(s_mm, sigma_MPa)`：沿壁厚路径 `s`（内壁 0 起，任意间距）对 `σ(s)` 做线性分布最小二乘拟合，输出薄膜应力 `σ_m`、弯曲应力 `σ_b`，并给出内壁 `σ_m − σ_b`、外壁 `σ_m + σ_b`、峰值 `max|σ|`。
- `thicknessStressCurve(nodes, component, z)`：按 FRD 坐标半径容差聚类（消除 6 位有效数字抖动），得到 4 个半径层的内壁→外壁路径（s = 0 ~ 10 mm）及各层平均应力；以该截面内壁聚类均值归零。
- `linearizeSection(nodes, component, z)`：取最接近 `z` 的截面（11 个 z 截面可选，默认 z = 1500 mm）完成线性化；界面顶部同步显示 `t / σ_m / σ_b / 内壁 σ_m−σ_b / 外壁 σ_m+σ_b`，曲线页显示 `σ(s)` 节点值。
- 实算（`dn500.frd`，z = 1500 mm，环向应力）：`t = 10.00 mm`，`σ_m = 97.391 MPa`，`σ_b = −2.382 MPa`，内壁 `99.772 MPa`、外壁 `95.009 MPa`。

### 2.3 FR-09 曲线与 CSV 导出

| 曲线 | 数据来源 | 输出 |
|---|---|---|
| 挠度沿管轴 | 每个 z 截面取最大合位移 \|u\| → `(z_mm, |u|_max_mm)`，11 点；DN500 从 0.100 mm（z=0）单调增至 0.2907 mm（z=3000） | 界面“导出挠度曲线 CSV” → `z_mm,deflection_mm` |
| 压降沿程 | `pressure_<job>.csv` → `(x_m, dp_MPa)`（同时提供 `p_abs_MPa` 序列） | 界面“导出压降曲线 CSV” → `x_m,dp_MPa` |
| 线性化 | 壁厚曲线 `(s_mm, σ(s))` + `σ_m / σ_b` | 界面“导出线性化 CSV” → `s_mm,sigma_MPa,sigma_m_MPa,sigma_b_MPa` |
| 结果随时间 XY | —— | 静力分析无时间步结果，**未实现**（见 §7） |

所有 CSV 均为 UTF-8 带 BOM、LF 换行，可直接用 Excel / pandas 打开。

### 2.4 异常处理（6 号质量职责 · 模块级）

任何结果读取失败都返回 `PostError::ResultCorrupt`（`PV-E007`），固定提示文案为 `结果文件不完整，无法显示云图，请重新求解（<具体原因>）`，覆盖：文件不存在 / 空路径 / 非 FRD 或 CSV 后缀 / 空文件 / 截断文件 / 非法内容 / 缺少 `STRESS` 数据集 / CSV 缺 `sigma_eq_MPa` 等必需列 / CSV 含非数值 / CSV 只有表头 / 压力 CSV 缺列；网格读取失败（文件不存在 / 非 Gmsh/INP / 缺少 `$MeshFormat` / 缺少 `*NODE`/`*ELEMENT` / 不支持的网格后缀 / 自动直管网格无法识别）同样返回 `PV-E007`；VTK 场景遇到空结果或非法网格拒绝构建并返回原因；空节点集返回无效并清空显示；无效导出路径返回失败。

### 2.5 B-022（V2-P1-04）：变形放大、剖切、探针、任意路径线性化、云图 CSV 导出、新 CSV 字段

> 分工口径：`6 号 B-022：变形放大、剖切、探针、任意路径线性化、云图 CSV 导出；读取新 CSV 字段并在后处理显示`。

| 能力 | 实现与实测 |
|---|---|
| 变形放大（warp） | 显示坐标 = 原始坐标 + `scale × (ux, uy, uz)`（默认 100×，可调）；仅改变三维显示几何，不改节点原始坐标、数值与色标。DN500 `--warp 100`：显示包围盒 z 上限由 3000 变为 **3027.29 mm**（`+100×0.2907×0.94`），色标仍为 94.9506~99.9411 MPa（J15/J16） |
| 剖切（slice） | 按 X/Y/Z 轴与位置百分比（0~100%，夹紧）用 `vtkClipPolyData + vtkPlane` 剖开模型，关闭即恢复原始表面；不影响原始表面节点/单元统计。DN500 `--slice z:50` 显示上半段内部表面，剖切面处可看到内壁高应力红色（J17） |
| 探针（probe） | GUI 勾选“探针点选（左键）”后左键点击模型表面，`vtkCellPicker` 取点并由 `PVVtkScene::probeNearest` 定位最近结果节点，显示 **节点号 / 当前分量 / 原始坐标 / 值**，可一键设为任意路径起点或终点；也支持 `probeByNodeId()` / `--probe-node <id>`。DN500 节点 1：`σ_θ=99.9393 MPa, σ_eq=88.8900 MPa, σ_1=99.9393 MPa, 坐标 (244,0,0) mm`（J18/J19） |
| 任意路径线性化 | 输入起点/终点三维坐标与采样点数（默认 21，范围 2~501），沿三维线段等距采样；每个采样点取最近 6 个结果节点做反距离加权得到 σ(s)，再按最小二乘拟合输出 **薄膜 σ_m、弯曲 σ_b、峰值 σ_peak=max\|σ\|**、两端拟合值与采样曲线。DN500 中截面内外壁路径 `(211.31,-122,1500)→(219.97,-127,1500)`：`L=10.000 mm, σ_m=97.393 MPa, σ_b=-2.334 MPa, σ_peak=99.939 MPa`，与截面线性化（σ_m=97.391, σ_b=-2.382 MPa）一致（J08~J12） |
| 云图 CSV 导出 | “导出云图节点值 CSV” / `--export-dir` 输出全部结果节点 `node_id,x_mm,y_mm,z_mm,<valueColumn>`（如 `sigma_eq_MPa`、`sigma_theta_MPa`、`displacement_mm`、`sigma_1_MPa`、`ux_mm`、`RF_x_N`），UTF-8 BOM + LF；DN500 导出 2112 行，节点 1 数值与探针一致（J13/J14/J19） |
| 任意路径 CSV | 导出 `s_mm,sigma_MPa,sigma_m_MPa,sigma_b_MPa`（21 行采样曲线，首尾与拟合参数一致；J12） |
| 新 CSV 字段读取与显示 | 显式列 `sigma_1/2/3_MPa`（或别名 `sigma_1`/`sigma1`）、`RF_x/y/z_N`（或 `rf_x`）、`sigma_theta_applicable`（0/1 或 false/true）优先；**无显式主应力列但存在完整六列 `sxx..szx_MPa` 时自动计算主应力**（Jacobi 特征值，σ1≥σ2≥σ3）；显式列只出现一部分返回 `PV-E007`；旧 10 列 CSV 仍可读取且新字段标记为不可用；`sigma_theta_applicable=0` 时汇总/下拉框标记 σ_θ 不适用；FRD 自动由张量算主应力。界面分量下拉框动态增加 σ1/σ2/σ3、ux/uy/uz、RFx/RFy/RFz，顶部汇总追加 σ1/σ2/σ3 最大值与最大支座反力（J01~J07、J20） |

实测命令与原始输出见 [exports/b022_cli_run.txt](../../tests/PVPostView/exports/b022_cli_run.txt)，界面见 [screenshots/ui_v2_warp_slice.png](../../tests/PVPostView/screenshots/ui_v2_warp_slice.png)（warp 100× + Z 50% 剖切 + 节点 1 探针）与 [screenshots/ui_v2_sigma1_probe.png](../../tests/PVPostView/screenshots/ui_v2_sigma1_probe.png)（主应力 σ1 云图 + 探针）。

## 3. 数据约定（与 `docs/接口规范.md` 对齐）

| 文件 | 关键列 / 结构 |
|---|---|
| `*.frd` | CalculiX ASCII 长格式：`2C` 节点坐标块；`100CL` 的 `DISP`（`DISP` 4 分量）与 `STRESS`（6 分量）块，取文件中最后一个增量步；节点应力张量按节点坐标 `(x, y)` 换算柱坐标 σ_θ、σ_z 并计算 von Mises |
| `result_<job>.csv` | 基础 10 列 `node_id,x_mm,y_mm,z_mm,ux_mm,uy_mm,uz_mm,sigma_theta_MPa,sigma_z_MPa,sigma_eq_MPa`；兼容扩展列 `sxx..szx_MPa`；**B-022 读取的新字段（可选）**：`sigma_1_MPa,sigma_2_MPa,sigma_3_MPa`、`RF_x_N,RF_y_N,RF_z_N`、`sigma_theta_applicable`（0/1），UTF-8 BOM |
| `pressure_<job>.csv` | `seg,x_m,z_m,v_mps,Re,lambda,dpf_Pa,dpm_Pa,p_abs_MPa,p_g_MPa,dp_MPa`，UTF-8 BOM |
| 网格 `<job>_tet.msh` / `<job>.msh` / `mesh_<job>.msh` / `<job>_tet.inp` / `<job>.inp` / `mesh_<job>.inp` | 与结果同目录时自动查找；Gmsh ASCII v2.2 / v4.1（体单元 4/5/11/17 节点）或 CalculiX `*NODE` + `*ELEMENT` |
| 导出曲线 CSV | `z_mm,deflection_mm`；`s_mm,sigma_MPa,sigma_m_MPa,sigma_b_MPa`；`x_m,dp_MPa` |
| 导出云图 | `dn500_contour3d_<分量>.png`（1280×720，VTK 离屏渲染） |
| 导出云图节点值 CSV（B-022） | `<job>_contour_<分量>.csv` → `node_id,x_mm,y_mm,z_mm,<valueColumn>`（如 `sigma_eq_MPa`、`sigma_theta_MPa`、`displacement_mm`、`sigma_1_MPa`、`ux_mm`、`RF_x_N`） |
| 导出任意路径 CSV（B-022） | `<job>_path_<分量>.csv` → `s_mm,sigma_MPa,sigma_m_MPa,sigma_b_MPa` |

`dn500.frd` 读入结果（与 `result_dn500.csv` 两条通路一致）：节点 2112，`max σ_eq = 88.892 MPa`（内壁 r=244，z=2700），`min σ_eq = 83.132 MPa`，`max σ_θ = 99.941 MPa`，`max σ_z = 48.273 MPa`，`max |u| = 0.29071 mm`。

## 4. 界面与导出样例

主界面（VTK 三维表面云图 · 合位移 \|u\| · 等轴测）：

![主界面 VTK 三维云图](../../tests/PVPostView/screenshots/ui_vtk_displacement_iso.png)

| 轴向俯视 σ_θ（蓝–白–红） | 径向侧视 σ_eq（灰度） |
|---|---|
| ![轴向俯视环向应力](../../tests/PVPostView/screenshots/ui_vtk_sigma_theta_axial.png) | ![径向侧视等效应力](../../tests/PVPostView/screenshots/ui_vtk_sigma_eq_radial.png) |

| 挠度沿管轴（FR-09） | 路径线性化（FR-08） |
|---|---|
| ![挠度沿管轴曲线](../../tests/PVPostView/screenshots/ui_deflection.png) | ![路径线性化](../../tests/PVPostView/screenshots/ui_linearization.png) |

VTK 离屏导出（不经界面）与 CSV 见 [tests/PVPostView/exports/](../../tests/PVPostView/exports)：

| 样例 | 内容 | 数值 |
|---|---|---|
| `dn500_contour3d_sigma_eq.png` | 三维表面 σ_eq | 色标 83.132~88.892 MPa（端面内壁红） |
| `dn500_contour3d_sigma_theta.png` | 三维表面 σ_θ | 色标 94.9506~99.9411 MPa |
| `dn500_contour3d_sigma_z.png` | 三维表面 σ_z | 色标 40.65~48.27 MPa |
| `dn500_contour3d_displacement.png` | 三维表面 \|u\| | 0.09808 → 0.2907 mm 沿 z 由蓝到红 |
| `dn500_deflection.csv` | 挠度曲线 | 11 个截面：0.100244 → 0.290711 mm |
| `dn500_linearization_sigma_theta.csv` | 中截面 σ_θ 线性化 | `σ_m=97.391, σ_b=−2.382` MPa |
| `dn500_contour_sigma_theta.csv` | **B-022** 云图节点值 CSV（σ_θ，2112 行） | 节点 1 = 99.9393 MPa，与探针/FRD 一致 |
| `dn500_path_sigma_theta.csv` | **B-022** 任意路径线性化 CSV（21 行） | `σ_m=97.393, σ_b=−2.334, σ_peak=99.939` MPa |
| `dn500_contour3d_sigma_1.png` | **B-022** 三维表面主应力 σ1 | 色标 94.9506~99.9411 MPa |
| `ui_v2_warp_slice.png` / `ui_v2_sigma1_probe.png` | **B-022** 界面截图（screenshots） | warp 100× + Z 50% 剖切 + 节点 1 探针；σ1 云图 + 探针 |
| `b022_cli_run.txt` | **B-022** CLI 实测输出 | probe / path / warp+slice / 云图 CSV 导出原始日志 |

旧版 QPainter 二维展开/剖面云图的截图与导出已归档到 [archive_qpainter_v1/](../../tests/PVPostView/archive_qpainter_v1/)，仅供对照，不再是当前交付口径。

## 5. 构建与自测

```powershell
# 1) 单独构建本模块（独立 build 目录，不污染仓库）
#    需要 FastCAE 随附 VTK 9.4 目录（含 include/vtk-9.4、lib/cmake/vtk-9.4、bin）
cmake -S "src/PVPostView" -B D:/build_pvpostview_vtk `
      -G "Visual Studio 17 2022" -A x64 `
      -DCMAKE_PREFIX_PATH=D:/Qt/5.15.2/msvc2019_64 `
      -DPVPOST_VTK_DIR="C:/Users/20626/Desktop/123/FastCAECodeBase/FITK_Apps/APPGeomOCC/Tools/Win64/VTK942"
cmake --build D:/build_pvpostview_vtk --config Release --parallel 16

# 2) 运行单元测试（需 Qt5Core.dll 与 VTK DLL 在 PATH；参数为测试数据目录）
$env:Path = "D:\Qt\5.15.2\msvc2019_64\bin;C:\Users\20626\Desktop\123\FastCAECodeBase\FITK_Apps\APPGeomOCC\Tools\Win64\VTK942\bin;" + $env:Path
D:\build_pvpostview_vtk\Release\PVPostViewTests.exe "src\PVPostView\tests\data"
# 期望输出末行：PASS: 120 FAIL: 0 total: 120

# 3) 打开图形界面演示（自动查找同目录 dn500_tet.msh，否则自动生成直管四面体网格）
D:\build_pvpostview_vtk\Release\PVPostViewDemo.exe "src\PVPostView\tests\data\dn500.frd"

# 4) 批量导出 VTK 三维云图 PNG / 曲线 CSV（不需要手动点界面）
D:\build_pvpostview_vtk\Release\PVPostViewDemo.exe "…\dn500.frd" --export-dir D:/pvpost_vtk_out `
    --component sigma_theta --palette rainbow

# 5) 抓取界面截图（文档留证）
D:\build_pvpostview_vtk\Release\PVPostViewDemo.exe "…\dn500.frd" --component displacement --view iso `
    --shot D:/pvpost_vtk_out/ui.png
```

`PVPostViewDemo.exe` 参数：

| 参数 | 取值 | 说明 |
|---|---|---|
| `<result>` 或 `--result/--frd/--csv <path>` | `.frd` 或 `result_<job>.csv` | 结果文件 |
| `--mesh <path>` | `.msh` / `.inp` | 体网格（可选；缺省按结果自动查找，找不到则回退自动直管四面体网格） |
| `--pressure <path>` | `pressure_<job>.csv` | 压力结果（可选） |
| `--component` | `sigma_eq`（默认）\| `sigma_theta` \| `sigma_z` \| `displacement` \| **`sigma_1/2/3` \| `u_x/u_y/u_z` \| `rf_x/rf_y/rf_z`**（按结果字段可用性） | 云图分量 |
| `--view` | `iso`（默认）\| `axial` \| `radial` | 等轴测 / 轴向俯视 / 径向侧视（兼容旧 `--surface outer/inner/section` 映射） |
| `--palette` | `rainbow`（默认）\| `bwr` \| `gray` | 色带 |
| `--warp <倍数>` | 浮点数，如 `100` | **B-022** 变形放大显示倍数（仅影响显示坐标） |
| `--slice <轴>:<百分比>` | 如 `z:50` | **B-022** 轴向剖切（轴 x/y/z，位置 0~100%） |
| `--probe-node <节点号>` | 如 `1` | **B-022** 按节点号探针读数并显示在界面/日志 |
| `--path "x0,y0,z0,x1,y1,z1"` | 6 个浮点数 | **B-022** 任意起止点路径线性化，导出 `<job>_path_<分量>.csv` |
| `--export-dir <dir>` | 目录 | 离屏导出 `dn500_contour3d_<分量>.png`、**`dn500_contour_<分量>.csv`**、`dn500_deflection.csv`、`dn500_linearization_<分量>.csv`（带 `--path` 时含 `dn500_path_<分量>.csv`；有压力文件时含 `dn500_pressure_drop.csv`）后退出 |
| `--shot <png>` / `--shot-tab <0-3>` | 文件路径 / 标签页序号 | 打开界面加载结果后抓取窗口画面并退出（用于文档截图） |

> 注意：
> 1. 源码为 UTF-8 无 BOM + LF，MSVC 需 `/utf-8`（已在 `CMakeLists.txt` 配置）。
> 2. 本机无 MS-MPI SDK，而 FastCAE 的 VTK 9.4 导入目标引用了 `MPI::MPI_C`；`CMakeLists.txt` 在 `find_package(VTK)` 前 `find_package(MPI QUIET COMPONENTS C)`，若仍缺失则补一个空 `INTERFACE IMPORTED` 目标使 configure 通过；运行时只需系统自带 `msmpi.dll`。
> 3. 可执行文件双击运行前需把 `Qt5*.dll`（`windeployqt`）、`platforms/qwindows.dll` 与 VTK942 `bin/*.dll` 放到 exe 同目录（已验证脱离 PATH 可运行）。

## 6. 集成到 FastCAE 基座 / PVUI 的挂接点

1. **PVUI 链接本模块**：`target_link_libraries(PVUI PRIVATE PVPostView)`，并把 `PVPostView` 目录加入 include 路径（静态库 target 已 `PUBLIC` 导出头文件、`Qt5::Core Qt5::Widgets` 与 `VTK::*` 链接依赖）。
2. **求解完成后展示**：PVUI 拿到 4 号输出的 `.frd`（或 `result_<job>.csv`）、3 号输出的四面体网格（`.msh`/`.inp`）与 5 号输出的 `pressure_<job>.csv` 后：
   `window->loadResultFile(resultPath); window->loadMeshFile(meshPath); window->loadPressureFile(pressurePath);`
   `PVPostWindow` 是普通 `QWidget`，可作为 PVUI 的主工作区页面或独立弹窗（`setParent` / `QDialog` 亦可）。为兼容 PVCase/PVUI 工作台内嵌，保留 `setEmbeddedMode(true)`（隐藏顶部文件选择栏，仅保留结果显示）。可选 API：`setCurrentTab(0..3)`、`setDisplay(componentIndex, viewIndex, paletteIndex)`、`exportContourPng(path)`、`exportDeflectionCsv(path)`、`exportPressureCsv(path)`、`exportLinearizationCsv(path)`。
3. **7 号报告导出**：报告 v2.0 已接入云图 PNG（`PVReportWriter` 按相对路径嵌入 2 张离屏导出的 `<job>_contour_sigma_eq.png` / `<job>_contour_disp.png`，缺失时写说明）；`PVPostWindow::exportContourPng()`（内部走 `PVVtkWidget::savePng()`）仍为通用离屏导出接口。
4. **顶层总装**：`src/CMakeLists.txt` 的 `PV_MODULES` 已包含 `PVPostView`；总装时需传入 `PVPOST_VTK_DIR`（或 `CMAKE_PREFIX_PATH` 含 VTK 9.4 的 `lib/cmake/vtk-9.4`），并启用 C 语言（VTK MPI 配置需要）。

## 7. 已知限制

- **云图适用范围**：VTK 三维表面云图对直管、弯管、三通及组合网格通用（随默认算例已实测单弯管）；直管二维展开类图表仍只适用于直管。
- **已移除 `PVStress3DView`（QPainter 自绘三维视图）**：原 `develop` 上的 `PVStress3DView.*` 已被本 VTK 场景（`PVVtkWidget/PVVtkScene`）替代并删除；同时保留 `PVContourWidget`（旧二维展开图控件）源码作兼容，主窗口不再使用。
- **三维云图渲染使用 FastCAE 随附 VTK 9.4，但未编译为 FastCAE 插件框架内的模块**：FastCAE 源码中 `FITK_Component/FITKRenderWindowVTK`、`FITK_Interface/FITKInterfaceStructuralPost` 子模块目录当前为空，`APPGeomOCC` 仅几何应用；因此本模块以独立 Qt 组件链接同一套 VTK 9.4 与 `QVTKOpenGLNativeWidget` 实现，接口上可被 PVUI 嵌入。若后续要求必须从 FastCAE 主界面启动/作为 FastCAE 后处理插件，需要补拉 `FITKRenderWindowVTK` 子模块并按 FastCAE 插件机制再封装一层。
- **自动直管网格回退仅适用于规则结构化直管节点云**：`buildAutoPipeMesh` 需要结果节点可按半径层 × z 层 × 周向数聚类为规则网格；弯头/支管/非结构化 gmsh 网格请显式提供 `.msh` / `.inp`（`PVMesh` 的通用读取与表面云图已不依赖直管假设）。
- **网格格式**：主目标是 4 节点/10 节点四面体；六面体/20 节点六面体按 Abaqus/CalculiX 节点顺序映射，若第三方软件写出顺序不同可能出现单元畸变。
- **FR-09 结果随时间 XY 曲线未实现**：CalculiX 静力分析无时间步输出，`.frd` 只取最后一个增量。
- **已集成到 PVUI**：自 V1.1 集成起，`PVPostWindow` 以工作台内嵌页签的方式接入（`src/PVCase/PipeWizardDialog.cpp`，见 §6）；`PVPostViewDemo` 保留用于独立演示与离屏导出。
- **压降曲线**：已接入 5 号 PVFluid 输出的真实 `pressure_<job>.csv`（早期 C3D4 默认算例 2047 节点；现默认单弯管为结构化 C3D8 11040 节点）；单元测试仍保留构造数据的用例。
- **多增量 / 多工况 `.frd`**：只取最后一个增量步；若 4 号输出多步结果需要切换步号，再扩展读取接口。
- **弯头/三通几何的内外拱取值、二维展开**：旧版展开/剖面云图按轴对称直管假设，不适用于弯头；三维 VTK 表面云图对任意网格通用，但直管展开类图表未扩展到弯头。
- **顶层总装**：6 号本机只做模块独立构建与 123 项测试（V2.0）；顶层 `src/CMakeLists.txt` 总装由 7 号按真实 `HDF5_ROOT_DIR` 与 `PVPOST_VTK_DIR` 执行，详见 `src/README.md`。
- **B-022 验收数据说明**：本机未找到默认单弯管算例的真实 `result_*.csv`，因此探针/任意路径/云图 CSV 的实测在真实 DN500 直管（`dn500.frd` + `dn500_tet.msh`）与合成三维斜线路径上完成（J08 合成解析精确分类、J10 DN500 真实内外壁路径与截面线性化一致）；`sigma_theta_applicable=0` 的弯管场景由 J04 构造 CSV 验证。获得默认弯管真实结果后可直接用同一界面/CLI 复测，无需改代码。
- **新 CSV 字段生产端（V2.0 已落地）**：`src/OperatorsModel/calculix_solver.py` 结果 CSV 现写出 23 列（含应力张量，并含主应力 `sigma_1/2/3_MPa`、反力 `RF_x/y/z_N`、`sigma_theta_status`）；报告与界面使用的 `result_<job>.csv` 定稿 17 列（B-017/B-018），`RF` 与 σ_θ 状态列已在界面与报告中显示。

## 8. 交付证据

- 交付记录：[成员6-后处理与可视化提交记录](../../05_软件开发成果/DevelopmentRecord/成员6-后处理与可视化提交记录.md)
- 异常测试 / 回归测试执行记录：[异常与回归测试执行记录](../../tests/PVPostView/异常与回归测试执行记录.md)
- 单元测试原始输出：[unit-test-run.txt](../../tests/PVPostView/unit-test-run.txt)（`PASS: 120 FAIL: 0 total: 120`）
- 截图：[screenshots/](../../tests/PVPostView/screenshots)（含 B-022 `ui_v2_warp_slice.png`、`ui_v2_sigma1_probe.png`）；导出样例：[exports/](../../tests/PVPostView/exports)（含 `dn500_contour_sigma_theta.csv`、`dn500_path_sigma_theta.csv`、`dn500_contour3d_sigma_1.png`、`b022_cli_run.txt`）；旧版 QPainter 证据：[archive_qpainter_v1/](../../tests/PVPostView/archive_qpainter_v1/)
