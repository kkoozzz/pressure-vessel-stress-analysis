# 第一版软件总装目录（SourceCode）

这里是压力管应力分析软件 **V1.0 的唯一总装目录**。所有成员的功能模块最终合入 `develop` 分支的本目录，再由顶层 `CMakeLists.txt` 一条命令编成整套软件。

## 目录结构

```
SourceCode/
├─ CMakeLists.txt       顶层总装脚本（只有 7 号 / 组长修改）
├─ PVUI/                2 号：界面壳，唯一包含 main.cpp 的程序入口
├─ PVModelBuilder/      3 号：参数化几何建模 + Gmsh 网格 + .inp 片段
├─ PVProject/           7 号：HDF5 六组项目存取 + CSV/校核报告导出
├─ PVSolver/            4 号：C++ 侧 CalculiX 进程封装（CalculiXProcess 等）
├─ OperatorsModel/      4 号：Python 求解器原型（calculix_solver.py 等）
├─ PVFluid/             5 号：液体库 / Re 判别 / 压降 / 压力载荷
├─ PVPostView/          6 号：VTK 三维应力云图（FastCAE VTK 9.4 / 四面体网格）/ 路径曲线 / 路径线性化（分支 feature/post-view，PR #10 评审中）
└─ PVValidation/        公共：错误码、输入校验、日志、求解守卫
```

- `PVUI` 是**唯一**的程序入口；其余 C++ 模块编成静态库或对象库供其链接。
- `OperatorsModel`、`PVFluid` 是 Python 模块，不参与 CMake 编译，按接口规范用「子进程 + JSON/CSV 文件」方式调用（统一用系统 Python 3.10+，不要用 FastCAE 自带的 Python 3.7）。
- 模块未合入时，顶层脚本会自动跳过并打印 `[PV] 跳过（尚未合入 develop）: xxx`，不影响其它模块构建。

## 每个人的填写规则

1. **只改自己的模块目录**，不要改别人目录和顶层 `CMakeLists.txt`；需要改顶层或接口时找 7 号。
2. 模块之间**不要互相 include 内部实现**，一律按 `docs/接口规范.md` 的数据结构/文件交换：
   HDF5 六组 `/geometry /mesh /material /fluidcase /pressure /result` + `pressure_<job>.csv` / `result_<job>.csv`。
3. 不提交 `build/`、`out/`、`.exe`、`.dll`、`.obj`、`.pdb` 等编译产物（见 `.gitignore`）。
4. 合并方式：各自分支只动自己目录 → 开 PR 到 `develop` → 7 号 review 并跑总装构建 → 合并。
   合并顺序：`PVValidation → PVModelBuilder → PVUI → PVSolver / OperatorsModel → PVFluid → PVPostView → PVProject`。

## 总装构建

在仓库根目录执行（示例以本机 Qt 5.14.2 路径为准，换机器时改 `-DCMAKE_PREFIX_PATH`）：

```bash
cmake -S "05_软件开发成果/SourceCode" -B build -G Ninja ^
      -DCMAKE_BUILD_TYPE=Release ^
      -DCMAKE_PREFIX_PATH="D:/Qt5142/5.14.2/msvc2017_64" ^
      -DOCC_DIR="D:/FastCAETools/Win64/OCC" ^
      -DHDF5_ROOT_DIR="D:/FastCAETools/Win64/hdf5"
cmake --build build
```

- 产物统一输出到 `build/bin/`（exe）与 `build/lib/`（静态库）。
- 单独构建某个模块也可以直接对模块目录执行同样命令，但最终验收以顶层总装构建为准。

## 模块现状（随合并更新）

| 模块 | 负责人 | 状态 | 说明 |
|---|---|---|---|
| PVValidation | 1 号 | ✅ 已在 develop | 错误码 / 校验 / 日志 / SolverGuard，测试 `PVValidationTests` |
| PVModelBuilder | 3 号 | ⏳ 待 PR | 分支 `feature/model-builder` |
| PVUI | 2 号 | ⏳ 待 PR | 分支 `feature/ui-skeleton` |
| PVSolver / OperatorsModel | 4 号 | ⏳ 待 PR | 分支 `feature/solve-calculix` |
| PVFluid | 5 号 | ⏳ 待 PR | 分支 `origin/feature/fluid-condition`（需挪入 `SourceCode/PVFluid`、修正分支名） |
| PVProject | 7 号 | ⏳ 本地开发中 | 分支 `feature/project-io` |
| PVPostView | 6 号 | ⏳ PR #10 评审中 | 分支 `feature/post-view`；FR-07/08/09，v0.2 已改用 FastCAE 随附 VTK 9.4（`QVTKOpenGLNativeWidget`）三维表面云图并支持通用 `.msh`/`.inp` 四面体网格，`PVPostViewTests` 100/100 通过，交付记录与测试记录见 `TestCases/PVPostView/` |
