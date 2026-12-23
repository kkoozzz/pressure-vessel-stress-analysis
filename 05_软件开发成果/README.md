# 05_软件开发成果 说明

## 1. 模块目录与负责人（`SourceCode/` 下）

> 下表按实际代码目录填写（3 号按 `文件夹表.csv` 使用 `PVGeometry/`，关键类仍为 `PVModelBuilder`；`PVPostView`/`PVProject` 为 6/7 号实际目录）。

| 目录 | 职责 | 关键类 / 对外接口 | 负责人 |
|---|---|---|---|
| `PVCase/` | 材料与工况、压力边界导入（只读）、约束；界面（目标 `PVUI`，V1.0 集成基线已联调下游模块） | `PipeWizardDialog`、`PVLoadCase`；`setPressureFromFluid(rows)` | 2 号（7 号联调） |
| `PVGeometry/` | 参数化建模（直管/弯头/三通/多弯头/弯头+支管组合，v0.4）、Gmsh 网格、质量检查、FITK 组件接入（v0.5） | `PVModelBuilder`；`build(...)`、`buildBentPipe/buildTee/buildPipePath/buildPipeWithTee/buildBentTee`、`suggestParams/mesh/meshByGmsh`、`exportGeometryStep`、`assessMeshQuality` | 3 号 |
| `PVSolver/`、`OperatorsModel/` | 生成 `.inp`、调 `ccx.exe`、解析 `.frd/.dat`（C++ 封装 + Python 求解链） | `CalculiXProcess`、`OperatorCalculiXSolve`、`calculix_solver.py`；`run(job)` | 4 号 |
| `PVFluid/` | 物性插值、Re 判别、损失、逐段推进、汽蚀/外压（Python） | `PressureSolver`、`FluidLibrary`；`solve(case) -> PressureResult` | 5 号 |
| `PVPostView/` | 云图、壁厚路径线性化、曲线 | `PVPostView`、`PVPostCalc`、`PVFrdReader`；`show(result)` | 6 号 |
| `PVProject/` | HDF5 存取、CSV/报告导出、集成打包 | `PVProjectIO`、`PVReportWriter`；`save/load`、`export` | 7 号 |
| `PVValidation/` | 输入校验、错误码、日志（纯库，可单测） | `PVValidator`；`validate(field, value) -> Code` | 1 号 |

每个模块目录内必须有 `README.md`（职责、负责人、接口、编译方法、提交范围）。
总装构建与各模块测试结果见 `SourceCode/README.md`、`TestCases/V1.0_集成联调测试记录_20261223.md`。

## 2. 其他子目录

| 子目录 | 放什么 | 命名建议 |
|---|---|---|
| `Models/` | 几何与网格模型、样例 `.inp/.stp/.msh`、求解日志（Git LFS） | `pipe_D508_t10_L3000.inp`、`pipe_bend_D100_t5_90deg_h20.stp/.msh` |
| `TestCases/` | 自测算例输入 + 期望结果 + 执行记录 | `T-0xx_模块_日期.txt`，如 `T-021_PVFluid_1223.txt` |
| `Version_V1.0/` | 版本说明：功能清单、已知缺陷、验证结果 | `V1.0_版本说明.md` |
| `DevelopmentRecord/` | 分工表、周报、贡献记录、会议纪要 | `贡献记录.md` |

## 3. 源码引入与提交

1. 上游 FastCAE 基座作为 `SourceCode/upstream/` 子模块或 vendored（注明 commit 与许可证）。
2. 自有功能**只写在自己的模块目录**，尽量不改上游文件；必须改时在 `SourceCode/UPSTREAM_CHANGES.md` 逐条登记「文件 - 行 - 原因」，便于代码评审与后续升级。
3. 构建脚本统一放 `SourceCode/build.ps1`，参数化 `-ToolsDir`、`-QtDir`，禁止硬编码本机路径。
4. 不提交 `build/`、`*.exe`、`*.dll`、`*.frd`；大文件走 Git LFS（见 `docs/协作规范.md` §5）。

## 4. 运行包（不入库）

可执行文件不入库（体积与许可证原因）。本机验收运行包在 `D:/PV_UI_V1.0/`（`run_v10.bat` 启动，含 `PVUI.exe`、`PVFluid/`、`OperatorsModel/`）；仓库内不再保留旧 `成品_可运行版/` 骨架包。如需发布到 GitHub Release，包内目录固定为：

```
PVStress-V1.0/
  PVStressApp.exe          # 主程序
  bin/                     # windeployqt 与 OCC/VTK/HDF5 运行时 dll
  Tools/Win64/             # FastCAE 运行时依赖（不满足时可从 FastCAE Tools 拷）
  models/pipe_D508_t10.stp # 示例几何
  case/DN500_water/        # 示例工况：pressure.csv、job.inp、期望结果
  README.md                # 安装、运行、复现一个完整算例的步骤
```

要求：解压后**双击 exe 即可运行**，不要求用户另装 Qt；示例算例能在 3 步内跑出结果（打开 → 选算例 → 求解）。

