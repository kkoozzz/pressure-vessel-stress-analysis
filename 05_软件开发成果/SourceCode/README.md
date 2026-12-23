# 软件总装目录（SourceCode · V1.0 全模块集成基线）

这里是压力管应力分析软件的总装目录（**V1.0 = 各模块已接入 2 号工作台界面、可一路跑到导出的集成基线**）。各成员的功能模块由顶层 `CMakeLists.txt` 统一发现并总装。

## 目录结构（与代码实际目录一致）

```
SourceCode/
├─ CMakeLists.txt       顶层总装脚本（7 号维护）
├─ PVCase/              2 号：界面壳 PVUI（唯一包含 main.cpp 的程序入口，CMake 目标名 PVUI）
├─ PVGeometry/          3 号：等直管参数化建模 + 结构化 C3D8 网格 + .inp 片段（OCC；关键类 PVModelBuilder；V1.0 仅等直管）
├─ PVProject/           7 号：HDF5 六组项目存取 + CSV/校核报告导出
├─ PVSolver/            4 号：C++ 侧 CalculiX 进程封装（CalculiXProcess 等，静态库）
├─ OperatorsModel/      4 号：Python 求解器适配（calculix_solver.py 等，不参与 CMake 编译）
├─ PVFluid/             5 号：液体库 / Re 判别 / 压降 / 逐段压力（Python，不参与 CMake 编译）
├─ PVPostView/          6 号：三维应力云图（FastCAE VTK 9.4 / 四面体网格，v0.2 PR #20 评审中）/ 路径曲线 / 路径线性化（静态库 + Demo/测试）
└─ PVValidation/        1 号：错误码 / 输入校验 / 日志 / 求解守卫（静态库 + 测试）
```

> 目录名说明：3 号已按 `文件夹表.csv` 将建模/网格模块迁至 `PVGeometry/`（关键类 `PVModelBuilder`、静态库目标仍为 `PVModelBuilder`，测试程序 `PVGeometryTests`）；其余实际目录为 `PVPostView/PVProject`；`PVCase` 按 2 号迁移后的目录名，但 CMake 目标仍叫 `PVUI`。

- `PVUI`（位于 `PVCase/`）是**唯一**的程序入口；其余 C++ 模块编成静态库，由界面 `PVUI` 链接使用。
- `OperatorsModel`、`PVFluid` 是 Python 模块，不参与 CMake 编译，按接口规范用「子进程 + JSON/CSV 文件」方式调用（统一用系统 Python 3.10+，不要用 FastCAE 自带的 Python 3.7）。
- 模块未合入时，顶层脚本会自动跳过并打印 `[PV] 跳过（尚未合入）: xxx`，不影响其它模块构建。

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
| `PVValidationTests.exe` | PVValidation | 29 / 29 通过 |
| `PVGeometryTests.exe` | PVGeometry（需 OCC DLL） | 51 / 51 通过（V1.0 仅等直管，Q-10 整改后） |
| `PVProjectTests.exe` | PVProject（需 HDF5 DLL） | 61 / 61 通过 |
| `PVPostViewTests.exe` | PVPostView（需 Qt + VTK DLL） | V1.0 基线 87 / 87；v0.2 VTK 版 100 / 100 通过 |
| `pv_solver_tests.exe` | PVSolver（QtTest；配好 `CCX_EXECUTABLE/PV_ADAPTER_SCRIPT/PV_BENCHMARK_CONFIG/PV_PYTHON_EXECUTABLE` 跑真实 CalculiX） | 7 / 7 通过（含真实 `ccx` 求解） |
| `PVUI.exe` | PVCase（2 号工作台）/ PVPostViewDemo | 离屏 `--selftest` 全链路通过（5→3→4→6→7，exit=0） |
| Python unittest（PVFluid） | PVFluid | 69 / 69 通过 |

C++ 合计 **235** 项（29+51+61+87+7）+ Python **69** 项 + CalculiX 压力结果契约 **18** 项 = **322** 项断言/用例全部通过。详细命令与日志摘要见
`05_软件开发成果/TestCases/V1.0_集成联调测试记录_20261223.md`。

## 模块现状（V1.0）

| 模块目录 | 负责人 | 状态 | 说明 |
|---|---|---|---|
| PVValidation | 1 号 | ✅ 已合入 | 错误码 / 校验 / 日志 / SolverGuard，29 项测试（V1.0 已删弯头 PV-E008） |
| PVGeometry | 3 号 | ✅ 已合入 | 等直管参数化 OCC 建模 + 结构化 C3D8 网格 + 导入；Q-10 h 口径与网格质量检查，51 项测试（V1.0 仅直管） |
| PVCase（PVUI） | 2 号 / 7 号联调 | ✅ V1.0 已联调 | 2 号 FastCAE 单页工作台；已链接 PVFluid（Python 桥）、PVGeometry、PVSolver、PVPostView、PVProject，详见 `Version_V1.0/V1.0_版本说明.md` |
| PVSolver / OperatorsModel | 4 号 | ✅ 已合入 | Python 求解链 + Qt 进程封装，真实 DN500 算例跑通，7 项 QtTest |
| PVFluid | 5 号 | ✅ 已迁入并合入 | Python 纯标准库，逐段压力/汽蚀/外压，69 项 unittest |
| PVPostView | 6 号 | ⏳ v0.2 PR #20 评审中 | v0.1 已合入（FRD/CSV 读取、二维云图、路径线性化、曲线，87 项测试）；v0.2 按分工表改用 FastCAE 随附 VTK 9.4（`QVTKOpenGLNativeWidget`）三维表面云图，支持通用 `.msh`/`.inp` 四面体网格，`PVPostViewTests` 100/100 通过 |
| PVProject | 7 号 | ✅ 已合入 | HDF5 六组 + CSV/报告导出，61 项测试 |

## V1.0 集成联调补充（2026-12-23，7 号）

- 界面基线以 2 号 `feature/ui-workbench` 单页工作台为准（顶部：计算压力 / 生成网格 / 运行求解 / 应力云图 / 导出报告）。
- `PVPostView` 在顶层模块表中排在 `PVCase` 之前（PVUI 需链接 PVPostView）；`PVCase/CMakeLists.txt` 现在
  `target_link_libraries(PVUI ... PVModelBuilder PVSolver PVPostView PVProject)`，不再支持脱离顶层单独构建。
- `PVPostView` v0.2（PR #20）需要 FastCAE 随附 VTK 9.4：顶层 configure 传入 `-DPVPOST_VTK_DIR=<FastCAE>/FITK_Apps/APPGeomOCC/Tools/Win64/VTK942`（未指定时模块会自动尝试 `FASTCAE_VTK_DIR` 与仓库同级 `FastCAECodeBase` 默认路径）；并需启用 C 语言（顶层若仅 CXX 需 7 号在 `project()` 补 C）。
- 运行 PVUI 联调功能需要系统 Python 3.10+，可选环境变量：`PV_PYTHON_EXECUTABLE`、`PV_FLUID_BRIDGE`、
  `PV_ADAPTER_SCRIPT`、`CCX_EXECUTABLE`（默认值见 `Version_V1.0/V1.0_版本说明.md` §3）。
- 无界面自测：`QT_QPA_PLATFORM=offscreen PVUI.exe --selftest`（走完 5→3→4→6→7 全链路，exit=0 为通过）。
- `PVProject` 的命名空间由 `PV` 改为 `PVProj`（避免与 `PVGeometry`/`PVPostView` 的 `PV::MeshData`、
  `PV::PressureRow` 同名冲突导致整机链接后启动段错误，详见 7 号工作记录 P-01）。
- 界面联调测试记录：`05_软件开发成果/TestCases/V1.0_集成联调测试记录_20261223.md`。
- 中央三维模型/网格视图（`PVCase/PVModelView.*`）：显示 3 号直管 C3D8 网格边界表面（可旋转/缩放/复位），支持“径向放大显示”开关。
- 仓库清理：移除根目录临时建模文件（`pipe_*_work/`、`*_demo.inp`、`tet_box.bdf`）与旧 `成品_可运行版/` 骨架包；版本目录只保留 `Version_V1.0/`。
