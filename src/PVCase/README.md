# PVCase　材料与工况（压力管道应力分析界面，2 号）

| 项 | 内容 |
|---|---|
| 负责人 | 2 号 |
| 设计说明 | §2.2「材料与工况」、§4.3 界面设计要点（另见 `01_软件需求与设计说明书/总体设计说明书.md`） |
| 关键类 | `PV::PipeWizardDialog`（FastCAE 风格单页工作台）、`PV::PVModelView`、`PV::PVFluidBridge`、`PV::PVProjectExport` |
| 对外接口 | 逐段压力取自 5 号 `PVFluid`；结构侧只传递**净压 Δp = p_abs − p_ext**；配置 JSON 交 4 号 `CalculiX` |
| 提交范围 | 界面、参数校验与工况组织、模型/网格预览、模块调用桥接；不含流体、网格、求解与后处理算法 |

对应需求：《需求规格 v1.4》FR-04、FR-05、FR-13（界面部分）、§6/§7.2；接口约定见 [`接口规范.md`](../../01_软件需求与设计说明书/接口规范.md)。

## 1. 当前实现：FastCAE 风格单页工作台

`PVUI` 在一个窗口内完成全流程（左侧参数 + 中央三维模型/网格 + 底部结果 + 顶部工具栏）：

| 区域 | 内容 |
|---|---|
| 顶部工具栏 | 打开工程 · 计算压力 · 生成网格 · 加密重划 · 无关性对照 · 运行求解 · 应力云图（打开后为“← 返回建模”）· 导出报告 |
| 左侧参数：管道几何 | 外径 D、壁厚 t、计算长度 L；勾选“含弯头（弯管）”后可选 1~3 个弯头、45°/90°、曲率半径 Rb、弯头间直管长度、gmsh 特征尺寸 h；勾选“含支管（三通）”后可选 Db、tb、Lb、branchZ（组合几何时 branchZ 为沿中心线弧长，须位于直管段且距两端 ≥ Db/2） |
| 左侧参数：材料与许用应力 | 牌号（20# / Q235B / Q345R / 304 / 自定义）自动回填 E、ν、[σ]；许用应力依据可选 ASME B31.3 / GB/T 150 / 用户输入 |
| 左侧参数：流体工况 | 介质库（水、海水、柴油、原油、乙二醇、液压油等 8 种）、体积流量 Q、压力来源（泵扬程 / 高位槽 / 入口表压 / 出口接外部环境）、外部环境压力 p_ext、温度、管壁粗糙度、出口相对入口标高差 Δz |
| 中央三维视图 | 3 号 `PVGeometry` 生成的直管、弯管、多弯头、三通、弯头+支管组合网格；左键拖动旋转、滚轮缩放、双击复位、径向放大示意/真实比例切换 |
| 底部：压力结果 | 指标卡（入口/出口净压、总压降、流速流态）+ 结构化结果表（计算条件、流动与压力损失）+ 计算日志页签 |
| 应力云图 | 点击工具栏“应力云图”后在**工作台内嵌页签**展开（不弹独立窗口）：6 号 `PVPostWindow`（VTK 9.4）三维云图、挠度沿管轴、压降沿程、路径线性化，支持分量/视角/色带/色标调整与 PNG、CSV 导出 |
| 导出报告 | 弹出文件夹选择框，由用户自选目录导出 HDF5 工程文件 + 压力/结果 CSV + Markdown 校核报告 + `_ui_state.json` |
| 交互约束 | 主窗口可最小化/最大化/缩放；全角数字入口归一化（`normalizeNumberText()`，R-004）；**界面没有“管内压力/内压”输入框**，压力只能由流体工况派生 |

默认算例（90° 单弯管）：D=508 mm、t=10 mm、L=5000 mm、Rb=762 mm、h=100 mm、Q=3000 m³/h、出口接外部环境；实测总压降 17.806 kPa，网格为 3 号结构化 C3D8 六面体（壁厚径向 4 层）11040 节点 / 8704 单元，`max σ_vm = 2.70 MPa`，`max |u| = 0.2293 mm`；h=100→50 网格无关性通过（全局差 0.85%、有效区 2.19%）。

## 2. 文件说明

| 文件 | 说明 |
|---|---|
| `PipeWizardDialog.h/.cpp` | 单页工作台主窗口：参数区、三维视图、压力结果、日志、云图页签、打开/导出工程、求解流程调度 |
| `PVModelView.h/.cpp` | 三维模型/网格预览控件（边界表面提取 + 软渲染 + 旋转缩放） |
| `PVFluidBridge.h/.cpp` | 调用 5 号 `PVFluid` 的 JSON 桥（经嵌入式 Python；介质映射表 8 种，含海水/原油） |
| `PVFluidPreview.h/.cpp` | 界面内置简易预览（仅在 5 号不可用时提示，不作正式结果） |
| `FastCAEHost.h/.cpp` | FastCAE/FITK 建模操作器封装（调用 `PVGeometry`，写 FITK 网格与 BDF 视图） |
| `PVProjectExport.h/.cpp` | 调用 7 号 `PVProject` 导出 HDF5、CSV 与报告 |
| `PVUiTypes.h` | 界面层数据结构（几何、材料、流体工况、介质库示例） |
| `main.cpp` | 程序入口；支持 `--selftest` 离屏全链路自测 |
| `CMakeLists.txt` / `PVCase.pro` | 构建脚本（总装从顶层 `src/CMakeLists.txt` 构建） |

## 3. 构建与运行

顶层总装构建（MSVC + Qt 5.14.2；VTK 9.4 / FastCAE 随附库）：

```powershell
cmake -S src -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="D:/Qt/5.14.2/msvc2017_64"
cmake --build build
```

日常使用直接运行可运行版 `dist/PV_UI_V1.2/run.bat`（双击 `PVUI.exe` 亦可）。

离屏全链路自测：

```powershell
$env:QT_QPA_PLATFORM = "offscreen"
.\PVUI.exe --selftest
```

可配合环境变量：`PV_SELFTEST_SHOT=<png>` 保存整窗截图；`PV_SELFTEST_INDEP=1` 追加网格无关性对照；`PV_SELFTEST_OPEN=1` 追加“导出 → 重新打开工程”往返校验。

## 4. 联调接口

1. **校验（1 号 PVValidation）**：界面先做全角归一化，再调用 `Validator::validateNumber / validateGeometry / validateMaterial`（补弯头/支管规则），错误以 `PV-E001`~`PV-E012` 提示。
2. **流体（5 号 PVFluid）**：`PVFluidBridge` 把界面输入转 JSON，经 `runtime/Python/python.exe` 调 `PVFluid`，输出逐段压力、流速、Re、λ、汽蚀余量及 PV-E009/E010 告警。
3. **建模与网格（3 号 PVGeometry）**：按几何类型走 `build` / `buildBentPipe` / `buildPipePath` / `buildTee` / `buildPipeWithTee`；单弯管走结构化 C3D8 `meshBentHex()`，多弯头/三通/组合经 gmsh 划一阶 C3D4；并写入 FastCAE/FITK 网格与视图。
4. **求解（4 号 PVSolver / OperatorsModel）**：生成 `pipe_ui_config.json`，由 `CalculiXProcess` 启动 `runtime/OperatorsModel/pipe_solver.py` + `runtime/CalculiX/ccx.exe`，解析 `result_<job>.csv`。
5. **后处理（6 号 PVPostView）**：`PVPostWindow` 以页签形式嵌入，加载结果 CSV、网格与压力文件。
6. **导出（7 号 PVProject）**：`PVProjectExport` 调 `PVProject` 输出 HDF5 工程文件、压力/结果 CSV 与 Markdown 校核报告。

## 5. 实测与截图

- 默认单弯管全流程（`--selftest`，exit=0）：压力 17.806 kPa → 结构化 C3D8 网格 11040 节点 / 8704 单元（质量通过 AR=48.09、退化 0）→ `max σ_vm = 2.70 MPa`、`max |u| = 0.2293 mm` → VTK 云图 11040 节点 → 导出 HDF5 + 2 CSV + 报告齐全；h=100→50 网格无关性通过（全局 0.85%/有效区 2.19%）。详见 `tests/V2.0_3号整改_C3D10与网格无关性_20261225.md`。
- 界面截图：`06_课程设计成果汇报/figs/ui_工作台_单弯管.png`（单页工作台）、`ui_三维云图.png`（VTK 应力云图）。

## 6. 已知边界

- 结构物理保持“内压 + 左端固支 + 右端（及支管端）封闭端盖推力 + 线弹性单工况”，不含重力、热载荷、支座与非线性。
- 弯管/三通工况不定义直管 σ_θ（CSV 中按占位输出），直管封闭端参考校核不适用于弯头工况。
- 材料仅 E、ν、[σ]，屈服强度按 `1.5×[σ]` 估算，尚无规范自动取值与校核结论表。
- 多弯头为同平面、同角度、同 Rb；支管位置须在直管段。
- 后处理暂无变形放大、探针、剖切、多工况对比等交互。

## 7. 版本变更摘要

- **V1.0（2026-12-23）**：单页工作台接入 3/4/5/6/7 号模块，默认 90° 单弯管全流程打通。
- **V1.2（2026-12-24）**：6 号云图升级为 VTK 9.4 内嵌页签；随包附带 gmsh；默认工况改为“出口接外部环境”，应力随流量 Q 变化；进入 `release/v1.0` 交付基线。
- **V2.0 开发线**：弯头数量扩展到 1~3、支持三通与弯头+支管组合；流体补温度/粗糙度/Δz 与 8 种介质；增加网格质量门槛与“加密重划/无关性对照”、打开工程与逐段压力映射。
