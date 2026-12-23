# 第一版软件总装目录（SourceCode · V1.0）

这里是压力管应力分析软件 **V1.0 的唯一总装目录**。各成员的功能模块由顶层 `CMakeLists.txt` 统一发现并总装。

## 目录结构（与代码实际目录一致）

```
SourceCode/
├─ CMakeLists.txt       顶层总装脚本（7 号维护）
├─ PVCase/              2 号：界面壳 PVUI（唯一包含 main.cpp 的程序入口，CMake 目标名 PVUI）
├─ PVGeometry/          3 号：参数化几何建模 + Gmsh 网格 + .inp 片段（OCC；关键类 PVModelBuilder）
├─ PVProject/           7 号：HDF5 六组项目存取 + CSV/校核报告导出
├─ PVSolver/            4 号：C++ 侧 CalculiX 进程封装（CalculiXProcess 等，静态库）
├─ OperatorsModel/      4 号：Python 求解器适配（calculix_solver.py 等，不参与 CMake 编译）
├─ PVFluid/             5 号：液体库 / Re 判别 / 压降 / 逐段压力（Python，不参与 CMake 编译）
├─ PVPostView/          6 号：应力云图 / 路径曲线 / 路径线性化（静态库 + Demo/测试）
└─ PVValidation/        1 号：错误码 / 输入校验 / 日志 / 求解守卫（静态库 + 测试）
```

> 目录名说明：3 号已按 `文件夹表.csv` 将建模/网格模块迁至 `PVGeometry/`（关键类 `PVModelBuilder`、静态库目标仍为 `PVModelBuilder`，测试程序 `PVGeometryTests`）；其余实际目录为 `PVPostView/PVProject`；`PVCase` 按 2 号迁移后的目录名，但 CMake 目标仍叫 `PVUI`。

- `PVUI`（位于 `PVCase/`）是**唯一**的程序入口；其余 C++ 模块编成静态库供后续界面接入。
- `OperatorsModel`、`PVFluid` 是 Python 模块，不参与 CMake 编译，按接口规范用「子进程 + JSON/CSV 文件」方式调用（统一用系统 Python 3.10+，不要用 FastCAE 自带的 Python 3.7）。
- 模块未合入时，顶层脚本会自动跳过并打印 `[PV] 跳过（尚未合入）: xxx`，不影响其它模块构建。
- **FastCAE/FITK 接入（可选）**：配置时加 `-DPV_FASTCAE_SOURCE_DIR=<FastCAE 根目录>`（含 `FITK_Kernel/FITK_Interface/FITK_Component`，如 `E:/APPRadioss`），3 号 `PVGeometry` 会额外编译 `PVGeometryFITK`（`FITKComponentInterface` 组件 `PVGeometry` + `FITKActionOperator` 动作 `actionPVGeometryBuild`，经 FastCAE `FGTImport` 几何命令写入 `FITKGeoCommandList`，并把网格转为 `Interface::FITKUnstructuredMesh` 存入组件数据对象）与 `PVGeometryFITKMeshTests`；不加该参数时只构建独立模块与测试。详见 `PVGeometry/README.md §6`。

## 提交规则

1. **只改自己的模块目录**，不要改别人目录和顶层 `CMakeLists.txt`；需要改顶层或接口时找 7 号。
2. 模块之间**不要互相 include 内部实现**，一律按 `docs/接口规范.md` 的数据结构/文件交换：
   HDF5 六组 `/geometry /mesh /material /fluidcase /pressure /result` + `pressure_<job>.csv` / `result_<job>.csv`。
3. 不提交 `build/`、`out/`、`.exe`、`.dll`、`.obj`、`.pdb` 等编译产物（见 `.gitignore`）。
4. 合并方式：各自分支只动自己目录 → 开 PR → 7 号 review 并跑总装构建 → 合并。

## 总装构建（V1.0 实测通过）

环境：Windows 11 + MSVC 14.29.30133（v142，VS2022 自带旧工具集）+ Qt 5.14.2 msvc2017_64 + CMake/Ninja。

> **路径注意（Qt5 moc 中文路径缺陷）**：模块 `PVSolver` 使用 `AUTOMOC`，Qt 5.14 的 moc 生成文件会把中文目录
> `05_软件开发成果` 写成 `??????` 导致 C1083。因此在仓库根目录构建前，先把 `SourceCode` 复制（或建立目录联接）到
> **纯 ASCII 路径**（如 `D:/pv_src`）再配置；构建产物放在仓库之外的 `build/`，不提交。
> 另：MSVC 14.50+ 移除了 Qt 5.14 `qvector.h` 依赖的 `stdext::make_checked_array_iterator`，请用 14.29 工具集
> （`vcvars64.bat -vcvars_ver=14.29`）。

```powershell
# 1) 复制到 ASCII 路径（示例）
xcopy /E /I "05_软件开发成果\SourceCode" D:\pv_src

# 2) 配置 + 构建（环境变量按本机修改）
cmake -S D:/pv_src -B build -G Ninja -DCMAKE_BUILD_TYPE=Release ^
      -DCMAKE_PREFIX_PATH="D:/Qt5142/5.14.2/msvc2017_64" ^
      -DOCC_DIR="D:/FastCAETools/Win64/OCC" ^
      -DHDF5_ROOT_DIR="D:/FastCAETools/Win64/hdf5"
cmake --build build
```

- 产物统一输出到 `build/bin/`（exe）与 `build/lib/`（静态库）。
- 单个模块也可直接构建，但最终验收以顶层总装构建为准。

## V1.0 总装结果（2026-12-23）

6 个 C++ 模块全部纳入（`[PV] 纳入模块` 6 项，0 error），产出 7 个可执行文件：

| 可执行文件 | 来源 | 测试结果 |
|---|---|---|
| `PVValidationTests.exe` | PVValidation | 32 / 32 通过 |
| `PVGeometryTests.exe` | PVGeometry（需 OCC DLL + `PV_GMSH_EXE`） | 152 / 152 通过（v0.5.1 FastCAE 网格视图/BDF 导出） |
| `PVProjectTests.exe` | PVProject（需 HDF5 DLL） | 61 / 61 通过 |
| `PVPostViewTests.exe` | PVPostView（需 Qt DLL） | 87 / 87 通过 |
| `pv_solver_tests.exe` | PVSolver（QtTest；配好 `CCX_EXECUTABLE/PV_ADAPTER_SCRIPT/PV_BENCHMARK_CONFIG/PV_PYTHON_EXECUTABLE` 跑真实 CalculiX） | 7 / 7 通过（含真实 `ccx` 求解） |
| `PVUI.exe` / `PVPostViewDemo.exe` | PVCase / PVPostView | 离屏启动正常（界面骨架独立运行） |
| Python unittest（PVFluid） | PVFluid | 52 / 52 通过 |

C++ 合计 **339** 项 + Python **52** 项 = **391** 项断言/用例全部通过（PVGeometry v0.5.1：152 项 + FITK 网格转换 14 项；V1.0 总装记录为 301+52）。详细命令与日志摘要见
`05_软件开发成果/TestCases/V1.0_总装构建与测试记录_20261223.md`。

## 模块现状（V1.0）

| 模块目录 | 负责人 | 状态 | 说明 |
|---|---|---|---|
| PVValidation | 1 号 | ✅ 已合入 | 错误码 / 校验 / 日志 / SolverGuard，32 项测试 |
| PVGeometry | 3 号 | ✅ 已合入 | 直管/弯头/三通/弯头+支管组合 OCC 建模 + gmsh C3D10 + 导入；**FastCAE/FITK 组件与操作器（actionPVGeometryBuild，几何 FGTImport + 网格 FITKUnstructuredMesh）**、Q-10 h 口径与质量检查，152 项测试 + FITK 网格转换 14 项 |
| PVCase（PVUI） | 2 号 | ✅ 已合入 | 5 页向导式界面骨架；**尚未链接其他模块**（内置预览算法） |
| PVSolver / OperatorsModel | 4 号 | ✅ 已合入 | Python 求解链 + Qt 进程封装，真实 DN500 算例跑通，7 项 QtTest |
| PVFluid | 5 号 | ✅ 已迁入并合入 | Python 纯标准库，逐段压力/汽蚀/外压，52 项 unittest |
| PVPostView | 6 号 | ✅ 已合入 | FRD/CSV 读取、云图、路径线性化、曲线，87 项测试 |
| PVProject | 7 号 | ✅ 已合入 | HDF5 六组 + CSV/报告导出，61 项测试 |
