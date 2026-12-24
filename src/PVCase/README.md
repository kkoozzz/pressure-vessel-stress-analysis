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

按小组路线（**CalculiX 求解 + 5 号 PVFluid 由流体工况算压力**），实现 FastCAE 风格的**单页工作台** `PVUI`（源码目录 `src/PVCase/`）：左侧统一参数面板（几何、材料、流体工况同屏可编辑）、中央三维模型/网格视图、底部「压力结果 / 求解与日志」页签、顶部流程工具栏（计算压力 → 生成网格 → 运行求解 → 应力云图 → 导出报告）。V1.1 起已接入 3/4/5/6/7 号模块。

| 区域 | 内容 | 对应需求/约束 |
|---|---|---|
| 左侧参数：管道几何 | D、t、L；弯头角度（45°/90°）与曲率半径 R_b；可选支管（D_b/t_b/L_b/z_b，勾选“含支管（三通）”启用）；复用 `PVValidation` 校验（60≤D≤2000，1≤t≤50，t>D/20 仅告警，另拦 t≥D/2；弯头/支管范围与 `validateElbow`） | FR-01、IH-01/02/05、Q-09 |
| 左侧参数：材料与许用应力 | 牌号（20#/Q235B/Q345R/304/自定义）自动回填 E、ν、[σ]；许用应力依据可选 ASME B31.3 / GB/T 150 / 用户输入 | FR-04、Q-04 |
| 左侧参数：流体工况 | **外部环境压力 p_ext（默认 101.325 kPa，可改）**；压力来源四选一（泵扬程/高位槽液位/入口表压/出口接环境）；介质库（ρ、μ、p_v）；流量 Q；弯头数量与 ζ、其他 Σζ、标高差 Δz | FR-13、IH-13/15、Q-07 |
| 中央三维视图 | 3 号 `PVGeometry` 生成的直管 C3D8 网格实时显示；深色工程视图底纹、左键拖动旋转、滚轮缩放、双击/「复位视图」、可切换径向放大示意 | V1.1 联调 |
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
| `PVFluidBridge.h/.cpp` | V1.1 与 5 号 Python `PVFluid` 的 JSON 桥接 |
| `PVModelView.h/.cpp` | V1.1 三维模型/网格预览控件（边界表面提取 + 软渲染 + 旋转缩放） |
| `main.cpp` | 独立演示入口（支持 `--selftest` 离屏自测） |
| `PVCase.pro` / `CMakeLists.txt` | 构建脚本（qmake / CMake 同源；可执行名 `PVUI`） |
| `../../../06_课程设计成果汇报/figs/` | 实测截图：`ui_工作台_1223.png`（V1.1 工作台）及 `ui_工况面板_1222.png` 等 V1.0 留档 |

## 3. 约定

- 本目录只放本模块源码与自己的 `CMakeLists.txt`，构建目录不提交。
- 样例工程放 `models/`，自测记录放 `tests/`，命名见 `README.md`。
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
| 基准算例预览 | 默认值：D=508、t=10、L=50000 mm、水 998 kg/m³、Q=200 m³/h、H=408 m、2 个 90° 长半径弯头（ζ=0.3）+ 其他 Σζ=1.5、p_ext=101.325 kPa | v=0.2970 m/s；Re=144660（湍流）；λ=0.01622；Δp_f=73.18 Pa；Δp_m=92.45 Pa；入口绝压 4.095800 MPa、出口绝压 4.095634 MPa；入口净压 3.994475 MPa、出口净压 3.994309 MPa；汽蚀余量 4.063294 MPa → 通过；与需求 V-004/V-005 基准（v≈0.297、Re≈1.45e5、λ≈0.0162、Δp_f≈73 Pa、Δp_m≈93 Pa）一致 |
| 全角数字归一化（R-004） | 外部环境压力输入 `１０１．３２５` 后点击“校验并计算压力预览” | 自动归一化为 `101.325`，校验通过并正常出预览 |
| 非法字符 | 外部环境压力输入 `abc` 后点击“校验并计算压力预览” | 弹窗“输入校验未通过”：`[PV-E002] 外部环境压力 只能输入数字（单位 kPa），当前内容 'abc' 无效`，不进入预览（截图 `06_课程设计成果汇报/figs/ui_输入校验_1222.png`） |

截图见 `06_课程设计成果汇报/figs/`：`ui_工况面板_1222.png`、`ui_压力预览_1222.png`、`ui_输入校验_1222.png`、`ui_下游接口交接_1222.png`。

## 6. 与 FastCAE 宿主 / 下游模块的接入方式

1. **宿主入口（2 号负责）**：在 FastCAE（FITK）中注册 `QAction`（如 Analysis 页“Pipe Stress”），槽函数创建 `PV::PipeWizardDialog` 并 `show()`；该对话框不依赖具体求解器，可直接嵌入 `GUIDialog/` 或 `OperatorsModel/`。
2. **校验（1 号 PVValidation）**：本骨架已链接 `../PVValidation` 静态源并调用 `PV::Validator::validateNumber / validateGeometry / validateMaterial`；全角归一化在界面入口先做（R-004）。后续如需新增流体字段校验规则（IH-13~IH-15）可直接调用 `PV::CheckResult`。
3. **流体计算（5 号 PVFluid）**：当前 `PreviewFluidCalculator::compute()` 是联调用单段预览实现（固定 5 种介质物性、单段直管）；`PVFluid` 就绪后，在 `refreshPreviewView()` / `validateStep(2)` 中用 `PVFluid` 结果替换 `PreviewFluidCalculator`，界面数据结构 `FluidCaseInput` 与接口规范 §4.1 字段一一对应，输出净压 Δp 按 §4.3。
4. **求解（4 号 CalculiX）**：`handoffText` 已按接口规范 v1.0 生成摘要；4 号算子就绪后，把“生成 .inp / 运行 CalculiX”按钮接入 `OperatorCalculiXSolve`。
5. **后处理（6 号）/ 集成导出（7 号）**：占位按钮已预留，接入 `GraphVTKViewAdaptorField` 与 HDF5/CSV/报告导出。

## 7. 已知限制（V1.0 前待办）

- 流体预览仅单段直管、单点压力（入口/出口），未按弯头/支管分段，**不是 5 号 PVFluid 的正式实现**；
- 介质库为 5 种液体的 20 ℃ 示例物性，无温度插值，不支持手工输入 ρ/μ/p_v；
- 弯头几何已补角度/R_b（调用 `Validator::validateElbow`），支管已补 D_b/t_b/L_b/z_b 字段（Q-09）；但水力预览仍按“数量 × ζ”单段简化、未按弯头/支管分段，待接入 5 号 `PVFluid` 正式逐段计算；
- 输出/保存/求解按钮为占位（等待 4/6/7 号接口）；
- `PVValidation` 错误码枚举目前只到 PV-E008；PV-E009/E010 告警暂以 `QStringList warnings` 承载（文案已按需求 v1.3），待 1 号扩充枚举；
- 许用应力牌号默认值为示例（20#=137 MPa 按 ASME B31.3），Q-04 需与 4 号在 RV-02 前确认最终取值依据。

## 7. V1.1 联调变更（7 号，2026-12-23）

- 第 4 页压力预览改由 `PVFluidBridge` 调 5 号 `PVFluid/pvfluid_bridge.py`（水/柴油/乙二醇走 5 号，海水/原油回退界面预览并告警）。
- 第 5 页按钮接入：`PVModelBuilder`（直管 C3D8 网格 + 导出 model.inp）、`CalculiXProcess`（4 号适配器 + ccx）、
  `PVPostWindow`（云图）、`PVProject`（HDF5/CSV/报告，经 `PVProjectExport.cpp`）。
- `CMakeLists.txt` 改为链接上述模块（须从顶层 `src/CMakeLists.txt` 总装构建）；`main.cpp` 增加 `--selftest` 离屏自测。
- 已知边界：单弯管（45°/90°）gmsh C3D4 全流程已接入界面（几何页“含弯头（单弯管）”）；支管（三通）界面与求解未纳入本次基线；逐段压力边界、屈服强度字段、温度字段未接入界面。


## 7. V1.1 联调变更（7 号，2026-12-23）

- 第 4 页压力预览改由 `PVFluidBridge` 调 5 号 `PVFluid/pvfluid_bridge.py`（水/柴油/乙二醇走 5 号，海水/原油回退界面预览并告警）。
- 第 5 页按钮接入：`PVModelBuilder`（直管 C3D8 网格 + 导出 model.inp）、`CalculiXProcess`（4 号适配器 + ccx）、
  `PVPostWindow`（云图）、`PVProject`（HDF5/CSV/报告，经 `PVProjectExport.cpp`）。
- `CMakeLists.txt` 改为链接上述模块（须从顶层 `src/CMakeLists.txt` 总装构建）；`main.cpp` 增加 `--selftest` 离屏自测。
- 已知边界：单弯管（45°/90°）gmsh C3D4 全流程已接入界面（几何页“含弯头（单弯管）”）；支管（三通）界面与求解未纳入本次基线；逐段压力边界、屈服强度字段、温度字段未接入界面。


## 8. V1.1 模型预览补充（7 号）

- 新增 `PVModelView.h/.cpp`：第 5 页右侧三维模型/网格预览（输入 `PVGeometry::MeshData` 边界表面面片；QPainter 软渲染）。
- 交互：左键拖动旋转、滚轮缩放、双击复位；底部“径向放大显示”勾选框控制示意放大/真实 1:1。
- 进入第 5 页时若尚未生成网格会自动调用 `onBuildMesh()`；`--selftest` 保存 `%TEMP%/PVSuite_UI/model_view.png`，并支持 `PV_SELFTEST_SHOT=<png>` 整窗截图。
- 预览 3 号实际生成的网格：直管 C3D8 与单弯管 gmsh C3D4；支管（三通）gmsh 网格仍属遗留项。

## 9. V1.0 基线合并（2026-12-23，2 号）

- 将 `feature/fastcae-integration` 的最新界面与单弯管全流程并入 `release/v1.0` 基线（源码目录 `src/PVCase/`）。
- 几何页新增“含弯头（单弯管）”：角度 45°/90°、曲率半径 Rb、gmsh 特征尺寸 h；3 号 OCC 建弯管 + gmsh C3D4/4 号 `elbow/configured` 求解/6 号 VTK 云图/7 号导出。
- 默认算例固定为 90° 单弯管（D=508、t=10、L=5000、Rb=762、h=100、Q=3000 m³/h、出口接外部环境），入口压力随流量变化，应力云图随 Q 变化。
- 仅豁免出口接外部环境工况下出口端 dp=0 的 PV-E010 边界告警；上游负压仍告警。
- 实测：max σ_vm=0.60 MPa、max|u|=0.0061 mm（2047 节点 / 6066 单元 C3D4），界面版本标识统一为 V1.0。

## 10. V2.0 几何扩展（V2-P1-01，2026-12-24，2 号）

- 几何页“含弯头（弯管）”支持 **1~3 个弯头**：新增 `弯头数量` 下拉与 `弯头间直管长度`；各弯头同角度（45°/90°）、同 Rb、同平面，中心线总长 `L = 2×端直管 + (n−1)×弯间直管 + n×Rb×θ`。
- “含弯头”与“含支管（三通）”可同时勾选为弯头+支管组合；组合模式下 `branchZ` 为沿中心线弧长 s，须落在直管段并距两端 ≥ Db/2，界面切换时自动吸附到合法直管段。
- 3 号建模：`buildBentPipe` / `buildPipePath` / `buildTee` / `buildPipeWithTee` + gmsh C3D4；`FastCAEHost` 新增 `fastCaeBuildBentTee`（kind=3）、`fastCaeBuildPath`（kind=4）、`fastCaeBuildPathTee`（kind=5）。
- 4 号求解：弯头/多弯头路径走 `elbow/configured`，含支管（三通/组合）走 `tee/configured`；压力面为内壁 + 左右端（+支管端），左端固支，右端/支管端封闭端盖。
- 7 号导出仅在勾选弯头时写入弯头管件（数量 1~3），支管追加 tee；修正直管/三通误写 elbow。
- 离屏自测（`--selftest`）：单弯管 0.60 MPa、直管三通 0.81 MPa、双弯头路径 0.63 MPa、单弯头+支管 0.89 MPa、双弯头+支管 0.82 MPa，全部 exit=0；详见 `tests/V2.0_多弯头与弯头支管组合界面接入测试记录_20261224.md`。
- 已知边界：多弯头各段参数相同、同平面；逐段压力映射（P0-01）、非直管 σ_θ 真实值（P0-02）、网格质量硬门槛（P0-04）、工程重开（P0-05）仍待后续。
