# PVCase　材料与工况（压力管道应力分析界面骨架，2 号）

| 项 | 内容 |
|---|---|
| 负责人 | 2 号 |
| 设计说明 | §2.2「材料与工况」、§4.3 界面设计要点 |
| 关键类 | `PVCasePanel`、`PVLoadCase`；当前骨架实现为 `PV::PipeWizardDialog` |
| 对外接口 | `setPressureFromFluid(rows)`（接 IF-01 逐段压力）；内压字段只读 |
| 提交范围 | 素材库、工况组织、压力/约束界面；不含流体计算（见 `PVFluid/`） |

对应分工（新版）：**2 号 张质彬 —— 软件总体设计、界面及交互开发**；质量职责：需求评审、设计评审。
对应需求：《需求规格 v1.4》FR-04、FR-05、FR-13（界面部分）、§6 异常处理；接口约定见 `docs/接口规范.md v1.0`（定稿，已合入 main）。

## 1. 本模块做了什么

按小组路线（**CalculiX 求解 + 5 号 PVFluid 由流体工况算压力**），实现 FastCAE 风格的**单页工作台** `PVUI`（源码目录 `SourceCode/PVCase/`）：左侧统一参数面板（几何、材料、流体工况同屏可编辑）、中央三维模型/网格视图、底部「压力结果 / 求解与日志」页签、顶部流程工具栏（计算压力 → 生成网格 → 运行求解 → 应力云图 → 导出报告）。V1.0 已接入 3/4/5/6/7 号模块。

| 区域 | 内容 | 对应需求/约束 |
|---|---|---|
| 左侧参数：管道几何 | D、t、L（V1.0 仅等直管，12-23 取消弯头角度/R_b、支管与支管载荷字段）；复用 `PVValidation` 校验（60≤D≤2000，1≤t≤50，t>D/20 仅告警，另拦 t≥D/2） | FR-01、IH-01/02、Q-09 |
| 左侧参数：材料与许用应力 | 牌号（20#/Q235B/Q345R/304/自定义）自动回填 E、ν、[σ]；许用应力依据可选 ASME B31.3 / GB/T 150 / 用户输入 | FR-04、Q-04 |
| 左侧参数：流体工况 | **外部环境压力 p_ext（默认 101.325 kPa，可改）**；压力来源四选一（泵扬程/高位槽液位/入口表压/出口接环境）；介质库（ρ、μ、p_v）；流量 Q；局部阻力系数合计 Σζ（默认 1.5，原弯头数量/弯头 ζ 已删除）、标高差 Δz | FR-13、IH-13/15、Q-07 |
| 中央三维视图 | 3 号 `PVGeometry` 生成的直管 C3D8 网格实时显示；深色工程视图底纹、左键拖动旋转、滚轮缩放、双击/「复位视图」、可切换径向放大示意 | V1.0 联调 |
| 底部：压力结果 | 顶部 4 张指标卡（入口/出口净压、总压降、流速流态）+ 结构化结果表（工况与压力来源 / 流动与压降 / 压力口径与校核）与沿程净压曲线；包含 v、Re、流态、λ、Δp_f、Δp_m、p_abs、**净压 Δp = p_abs − p_ext**、汽蚀余量（30 kPa 判据）、PV-E009/PV-E010 告警；数据来自 5 号 `PVFluid`（无该介质时回退界面预览并标注） | FR-13/14、§7.2 |
| 底部：求解与日志 | 显示下游数据交接摘要和 3→4→6→7 号流水线日志；工具栏按钮分别接入建模、CalculiX、后处理与导出 | 接口规范 v1.0 |
| 应力云图（内嵌页签） | 点击工具栏“应力云图”后在工作台内展开为页签，不弹独立窗口；左侧参数区自动让位给 6 号 `PVPostWindow`（等效应力/环向/轴向/位移、外壁/内壁/剖面、色带/色标、挠度/压降曲线、路径线性化及 PNG/CSV 导出），右上“关闭云图”返回三维视图 | FR-07/08/09 |
| 导出报告 | 点击“导出报告”弹出系统文件夹选择框，导出到用户指定目录（HDF5 工程文件 + 压力/结果 CSV + Markdown 校核报告） | FR-10、PVProject |
| 交互约束 | 主窗口可最小化/最大化/拖拽缩放；参数修改后旧压力结果自动失效并提示重新点“计算压力”；全角数字入口归一化；界面不提供管内压力输入框，结构侧只接收净压 Δp | R-004、需求 §7.2 |

**硬约束已贯彻：界面没有“管内压力/内压”输入框**，`FluidCaseInput` 中也不含该字段，压力只能由流体工况派生，结构侧只输出净压 Δp。

## 2. 文件说明

| 文件 | 说明 |
|---|---|
| `PVUiTypes.h` | 界面层数据结构：`PipeGeometry`、`MaterialInput`、`FluidCaseInput`、示例介质库 |
| `PVFluidPreview.h/.cpp` | 界面回退预览实现（单段直管，按需求 §7.2 公式）；正式计算优先调用 5 号 `PVFluid` |
| `PipeWizardDialog.h/.cpp` | FastCAE 风格单页工作台（左侧参数 + 中央三维视图 + 底部结果/日志 + 顶部工具栏 + 校验 + 净压曲线自绘） |
| `PVFluidBridge.h/.cpp` | V1.0 与 5 号 Python `PVFluid` 的 JSON 桥接 |
| `PVModelView.h/.cpp` | V1.0 三维模型/网格预览控件（边界表面提取 + 软渲染 + 旋转缩放） |
| `main.cpp` | 独立演示入口（支持 `--selftest` 离屏自测） |
| `PVCase.pro` / `CMakeLists.txt` | 构建脚本（qmake / CMake 同源；可执行名 `PVUI`） |
| `../../../06_课程设计成果汇报/figs/` | 实测截图：`ui_工作台_1223.png`（V1.0 工作台）及 `ui_工况面板_1222.png` 等 V1.0 留档 |

## 3. 约定

- 本目录只放本模块源码与自己的 `CMakeLists.txt`，构建目录不提交。
- 样例工程放 `../Models/`，自测记录放 `../TestCases/`，命名见 `05_软件开发成果/README.md`。
- 对外字段以 `docs/接口规范.md` 为准，改字段先改规范再改代码。

## 4. 构建与运行（Windows / MSVC 14.52 / Qt 5.14.2）

> 注意：qmake 对中文路径支持不佳，建议把 `PVValidation` 与 `PVCase` 两个目录复制到英文路径（如 `C:\tmp\pvs\`）再构建。

```powershell
# 环境：MSVC x64 + Qt 5.14.2 msvc2017_64
qmake PVCase.pro "CONFIG+=release" "CONFIG-=debug"
nmake /NOLOGO
# 运行时把 D:\Qt\5.14.2\msvc2017_64\bin 加入 PATH；或执行 windeployqt PVUI.exe
.\build\bin\PVUI.exe
```

或使用 CMake（Qt5 Widgets）：

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_PREFIX_PATH=D:/Qt/5.14.2/msvc2017_64
cmake --build build --config Release
```

## 5. 实测记录（2026-12-21，2 号）

环境：MSVC 14.52.37025 + Qt 5.14.2 msvc2017_64；`PVUI.exe` 140,800 字节，0 error（仅有 Qt 头文件 C5240 警告）。

| 项目 | 操作 | 结果 |
|---|---|---|
| 基准算例（12-23 更新） | 默认值：D=508、t=10、L=50000 mm、水 998 kg/m³、Q=200 m³/h、H=408 m、等直管（仅进出口 Σζ=1.5，无弯头）、p_ext=101.325 kPa、粗糙度 0.045 mm | v=0.2970 m/s；Re=144400（湍流）；λ=0.01728（Colebrook，5 号桥正式结果）/ 0.01623（基准 Blasius 口径）；Δp_f=77.96 Pa（基准 73.2）；Δp_m=66.05 Pa；入口净压 3.993911 MPa（表压）、出口净压≈3.9938 MPa；汽蚀余量 4.0633 MPa → 通过；与需求 V-004/V-005 基准（Σζ=1.5，Δp_f=73.2、Δp_m=66.1、总 139.3 Pa）一致（界面默认粗糙度下压降略高，属模型口径差异） |
| 全角数字归一化（R-004） | 外部环境压力输入 `１０１．３２５` 后点击“校验并计算压力预览” | 自动归一化为 `101.325`，校验通过并正常出预览 |
| 非法字符 | 外部环境压力输入 `abc` 后点击“校验并计算压力预览” | 弹窗“输入校验未通过”：`[PV-E002] 外部环境压力 只能输入数字（单位 kPa），当前内容 'abc' 无效`，不进入预览（截图 `06_课程设计成果汇报/figs/ui_输入校验_1222.png`） |

截图见 `06_课程设计成果汇报/figs/`：`ui_工况面板_1222.png`、`ui_压力预览_1222.png`、`ui_输入校验_1222.png`、`ui_下游接口交接_1222.png`。

## 6. 与 FastCAE 宿主 / 下游模块的接入方式

1. **宿主入口（2 号负责）**：在 FastCAE（FITK）中注册 `QAction`（如 Analysis 页“Pipe Stress”），槽函数创建 `PV::PipeWizardDialog` 并 `show()`；该对话框不依赖具体求解器，可直接嵌入 `GUIDialog/` 或 `OperatorsModel/`。
2. **校验（1 号 PVValidation）**：本骨架已链接 `../PVValidation` 静态源并调用 `PV::Validator::validateNumber / validateGeometry / validateMaterial`；全角归一化在界面入口先做（R-004）。后续如需新增流体字段校验规则（IH-13~IH-15）可直接调用 `PV::CheckResult`。
3. **流体计算（5 号 PVFluid）**：已接入。`PVFluidBridge` 调 `PVFluid/pvfluid_bridge.py`；仅当 5 号液体库无该介质（海水/原油，B-009）时回退 `PVFluidPreview` 并告警。
4. **求解（4 号 CalculiX）**：已接入。`CalculiXProcess` 调 `OperatorsModel/calculix_solver.py` + `ccx.exe`，解析 `result_pipe_ui.csv`。
5. **后处理（6 号）/ 集成导出（7 号）**：已接入。`PVPostWindow` 显示应力云图；`PVProjectExport` 调 `PVProject` 导出 HDF5/CSV/Markdown 报告。

## 7. 集成联调变更（7 号，2026-12-23）

- 界面基线：以 2 号 FastCAE 风格单页工作台（`feature/ui-workbench`）为准，早期五页向导布局不再维护。
- “计算压力”：`PVFluidBridge` 调 5 号 `PVFluid/pvfluid_bridge.py`（水/柴油/乙二醇正式结果；海水/原油回退 `PVFluidPreview` 并告警，B-009），刷新“压力结果”页签与沿程净压曲线。
- “生成网格”：3 号 `PVGeometry` 直管 `build → suggestParams(h=t/2) → mesh(C3D8) → assessMeshQuality → exportModelInp`。
- “运行求解”：`CalculiXProcess` 调 `OperatorsModel/calculix_solver.py` + `ccx.exe`，解析 `result_pipe_ui.csv`。
- “应力云图”：`PVPostWindow` 加载结果 CSV；“导出报告”：`PVProjectExport` → `PVProject`（HDF5/CSV/Markdown）。
- 中央三维视图：`PVModelView`（边界表面面片 + QPainter 软渲染；左键旋转、滚轮缩放、双击复位、径向放大开关）；`--selftest` 保存 `model_view.png`，`PV_SELFTEST_SHOT` 输出整窗截图。
- `CMakeLists.txt` 改为链接 `PVGeometry/PVSolver/PVPostView/PVProject`（须从顶层 `SourceCode/CMakeLists.txt` 总装构建，不能再单独 qmake）；`main.cpp` 增加 `--selftest`。
- 界面版本文字统一为 V1.0（窗口标题、顶部徽标、日志）。

## 8. 已知限制（V1.0）

- V1.0 仅等直管（结构化 C3D8，Q-10 `h=t/2`）；弯头/三通/多弯头已取消（P-05 转为范围外）；压力边界取入口净压单一值（P-06）；
- 材料页缺屈服强度字段（按 1.5×[σ] 估算，P-04）；无温度字段固定 20 ℃（P-07）；导出目录固定 `%TEMP%/PVSuite_UI/export`（P-08）；
- 海水/原油物性缺失时回退 2 号预览并告警（B-009）；
- 详细说明见 `Version_V1.0/V1.0_版本说明.md` §5 与 `DevelopmentRecord/成员7-集成与数据管理工作记录.md`。
