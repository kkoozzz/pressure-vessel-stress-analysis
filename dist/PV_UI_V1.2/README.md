# PipeStress V1.2 可运行版（压力管道应力分析单页工作台）

## 1. 直接运行

- 系统：Windows 10/11 64 位。
- **双击本目录下的 `PVUI.exe` 即可启动**，无需安装 Qt、Python、CalculiX，也无需配置环境变量。
- 启动后默认算例（DN500、水、Q=200 m³/h、泵扬程 H=408 m）会自动完成压力计算并显示直管三维网格。

## 2. 本目录已内置的运行时

| 目录 / 文件 | 用途 |
|---|---|
| `PVUI.exe` | V1.2 主程序（FastCAE 风格单页工作台，由 2 号 PVCase 编译） |
| `Qt5Core/Gui/Svg/Widgets.dll`、`platforms/`、`imageformats/`、`iconengines/`、`styles/` | Qt 5.14.2 界面运行库 |
| `vtk*.dll`、`msmpi.dll`、`freetype.dll` 等 | FastCAE 随附 VTK 9.4 运行库（6 号三维云图 VTK 渲染窗口） |
| `FITK*.dll`、`TK*.dll`、`dime0.dll` | FastCAE/FITK 与 OpenCASCADE 运行库（3 号 FastCAE/FITK 建模网格接口） |
| `hdf5.dll`、`hdf5_cpp.dll`、`msvcp140*.dll`、`vcruntime140*.dll` | HDF5 工程文件导出与 MSVC 运行库 |
| `runtime/Python/` | Python 3.11 嵌入式解释器（5 号 PVFluid 计算、4 号求解适配器调用） |
| `runtime/PVFluid/` | 5 号 PVFluid 流体压力计算模块 |
| `runtime/OperatorsModel/` | 4 号 CalculiX 求解适配器与网格/结果解析脚本 |
| `runtime/CalculiX/ccx.exe` | CalculiX 2.22 求解器（静力分析） |

## 3. 界面与操作流程

单页工作台采用 FastCAE 风格布局：

- **左侧参数区**：管道几何（外径、壁厚、计算长度）、材料与许用应力、流体工况同屏编辑；当前三维建模与结构求解按等直管 C3D8 进行，因此不展示未参与建模的弯头/支管几何字段（弯头数量仅用于压降计算）；
- **中央三维视图**：显示 3 号 `PVGeometry` 生成的直管 C3D8 网格，可左键旋转、滚轮缩放、双击复位；建模时同时通过 FastCAE/FITK 操作器把 `FITKUnstructuredMesh` 写入 `PVGeometry` 组件；
- **底部结果区**：压力结果 4 张指标卡（入口/出口净压、总压降、流速流态）+ 通俗中文结构化结果表（仅保留文字表格，不再放置压降折线图）；另有“计算日志”页签；
- **顶部工具栏**：`计算压力` → `生成网格` → `运行求解` → `应力云图`（打开后变为 `← 返回建模`）→ `导出报告`。

操作顺序：

1. 按需修改左侧参数，点击 **计算压力**，底部显示流体计算结果；
2. 点击 **运行求解**，调用 CalculiX 完成静力求解（默认算例约 15 秒）；
3. 点击 **应力云图**，云图以**内嵌页签**方式在工作台内展开（不弹独立窗口）。默认页签为**三维云图**：6 号 `PVPostView` 使用 FastCAE 随附 VTK 9.4 渲染窗口把应力颜色直接映射到直管 C3D8 网格表面，叠加 VTK 色标，支持切换等效应力/环向/轴向/位移、色带、视角、网格边线、色标范围；模型支持鼠标旋转/缩放/平移；
4. 云图页签内还提供挠度沿管轴、压降沿程、路径线性化结果与导出；点击页签左上角 **← 返回建模工作台**（或工具栏 **← 返回建模**）即可恢复左侧参数、三维网格和压力结果；
5. 点击 **导出报告**，系统弹出“选择导出文件夹”对话框，由用户自选目录，导出 HDF5 工程文件 + 压力/结果 CSV + Markdown 校核报告；
6. 主窗口支持最小化/最大化/拖拽缩放（最小 1100×700）。

## 4. 默认算例实测结果（本机隔离 PATH 自测通过）

| 项目 | 结果 |
|---|---|
| 流体计算 | 5 号 PVFluid 正式结果（Python solve）：v=0.2970 m/s，Re=144400（湍流），λ=0.01728 |
| 压力 | 入口净压 3.9939 MPa（绝压 4.0952），出口净压 3.9937 MPa（绝压 4.0951），总压降 0.170 kPa（沿程 0.078 + 局部 0.092） |
| 网格 | 直管 C3D8：57888 节点 / 38400 单元，h=5.000 mm，网格质量通过 |
| 求解 | max σ_vm = 88.67 MPa，max σ_θ = 100.23 MPa，max \|u\| = 4.5485 mm，参考校核通过 |
| 后处理 | 6 号 PVPostView 读取 57888 节点，max σ_eq=88.67 MPa，max \|u\|=4.5485 mm |
| 导出 | HDF5 工程文件、压力 CSV、结果 CSV、Markdown 报告全部导出成功 |

## 5. 说明与已知边界

- 默认直管算例不需要 gmsh；弯头/三通的 gmsh 网格路线尚未随包附带 gmsh，如需该路线请将 `gmsh.exe` 加入 PATH 或设置环境变量 `PV_GMSH_EXE`。
- 若运行环境缺少内置 Python 或 CalculiX，压力计算会自动回退为 2 号界面预览算法（结果表中会标明“界面预览算法”），并提示求解器缺失。
- 计算过程临时文件写入 `%TEMP%\PVSuite_UI`，不影响程序目录；导出位置完全由用户在对话框中选择。
- 本可运行版对应 `feature/fastcae-integration` 分支：3 号最新 FastCAE/FITK 网格（`PVGeometryFITKMesh`）、6 号最新 FastCAE/VTK 9.4 后处理（`PVVtkScene/PVVtkWidget`）与 5 号 PVFluid 最新整改版；源码在 `05_软件开发成果/SourceCode/`。

## 6. 本次更新内容

- 6 号后处理从旧 QPainter 自绘云图迁移为 FastCAE 随附 VTK 9.4 渲染窗口（`QVTKOpenGLNativeWidget`），内嵌在工作台“应力云图”页签中，支持直管 C3D8 网格表面云图、色标、视角切换与 PNG 导出；
- 3 号建模通过 FastCAE/FITK 操作器 `actionPVGeometryBuild` 执行，并把 `FITKUnstructuredMesh` 写入 `PVGeometry` 组件（日志显示“FITKUnstructuredMesh 已创建=是，已写入 PVGeometry 组件=是”）；
- 合入 5 号 PVFluid 最新 CSV 契约与 DN500 基准修正、6 号 VTK 迁移，并消除 3 号与 6 号同名 `MeshData` 冲突（6 号网格数据改名为 `PostMeshData`）。