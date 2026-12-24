# PVStress · 压力管道应力分析软件

> **版本：V1.0**（2026-12-23）　|　适用平台：Windows 11 x64　|　求解后端：CalculiX 2.24
>
> 本仓库根目录按成品软件结构组织（`docs/` `src/` `tests/` `models/` `dist/`）；`release/v1.0` 为 V1.0 发布基线，含 `dist/PV_UI_V1.2/` 可运行版（双击 `run.bat` 启动，`selftest.bat` 自测）。

PVStress 面向工业压力管道在内压、端部盲板力与支架约束下的**应力、变形与流体压降**分析。软件由流体工况计算（`PVFluid`）自动推算管道沿程压力，经参数化建模与网格划分（`PVGeometry`）、CalculiX 求解（`PVSolver` / `OperatorsModel`）、后处理云图（`PVPostView`）到数据管理与报告导出（`PVProject`）形成完整链路；界面为 FastCAE 风格单页工作台（`PVCase` / `PVUI`），校验与错误码由 `PVValidation` 统一管理。

**V1.0 范围**：界面默认 **90° 单弯管全流程**（参数化弯管 → PVGeometry 网格 → CalculiX → VTK 三维应力云图 → HDF5/CSV/报告导出，含单弯管默认算例）；`PVGeometry` 另提供等直管、45°/90° 弯头、三通、多弯头路径、弯头 + 支管组合建模与 FITK 组件接入接口（详见 [V1.2 弯管与流量耦合测试记录](tests/V1.2_弯管与流量耦合测试记录_20261223.md) 与 [版本说明](docs/release/V1.0_版本说明.md)）。

## 目录结构

```
PVStress/
├─ README.md                 本文件
├─ VERSION                   版本标识
├─ CHANGELOG.md              版本变更摘要
├─ docs/                     文档中心（索引见 docs/README.md）
│  ├─ requirements/          需求规格、精简版、需求追踪
│  ├─ design/                总体设计、设计说明、分析模型与图表、接口规范
│  ├─ review/                评审记录（RV-01/RV-02、复评、评审模板）
│  ├─ test/                  测试报告、验证报告、测试用例表、缺陷清单
│  ├─ quality/               质量改进报告与改进记录
│  ├─ management/            项目计划、质量计划、协作规范、环境与构建、交叉测试方案等
│  ├─ release/               V1.0 版本说明
│  ├─ records/               各成员开发/提交记录
│  └─ presentation/          答辩 PPT 大纲、演示视频拍摄要点、界面截图
├─ src/                      源码（一个模块一个目录，见 src/README.md）
│  ├─ CMakeLists.txt         顶层总装构建
│  ├─ PVCase/                界面工作台（2 号）
│  ├─ PVGeometry/            参数化建模与网格（3 号）
│  ├─ PVSolver/              求解器 C++ 封装（4 号）
│  ├─ OperatorsModel/        Python 求解适配与 CalculiX 接口（4 号）
│  ├─ PVFluid/               流体工况与压力计算（5 号）
│  ├─ PVPostView/            后处理与应力云图（6 号）
│  ├─ PVProject/             HDF5 存取、CSV/报告导出（7 号）
│  └─ PVValidation/          输入校验与错误码（1 号）
├─ tests/                    测试用例、验证证据与执行记录
│  ├─ CalculiX/              CalculiX 求解/压力契约测试与证据
│  ├─ PVFluid/               PVFluid 基准与单元测试记录
│  ├─ PVGeometry/            几何/网格模块测试记录
│  ├─ PVPostView/            后处理测试记录
│  └─ *.md / *.txt / *.png   集成联调记录、T-001/T-002/T-010 等记录与截图
├─ models/                   管道样例模型与样例计算文件
└─ dist/                     可运行版发行包（PV_UI_V1.2：PVUI.exe + 内置 Qt/VTK/OCC/HDF5/Python/CalculiX/gmsh 运行时）
```

## 构建与运行

环境要求：Windows 11 x64、Visual Studio 2022 工具集 **MSVC 14.29**（`vcvars64.bat -vcvars_ver=14.29`）、Ninja + CMake、Qt 5.14.2 msvc2017_64、OpenCASCADE 7.4、HDF5、gmsh、CalculiX `ccx.exe` 2.24、Python 3.10+。详细说明见 [环境与构建](docs/management/环境与构建.md) 与 [源码说明](src/README.md)。

```powershell
# 复制到纯 ASCII 路径后构建（Qt 5.14 moc 不支持中文路径）
xcopy /E /I "src" D:\pv_src
cmake -S D:/pv_src -B D:/pv_build -G Ninja -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_PREFIX_PATH="D:/Qt5142/5.14.2/msvc2017_64" `
  -DOCC_DIR="D:/FastCAETools/Win64/OCC" -DHDF5_ROOT_DIR="D:/FastCAETools/Win64/hdf5"
cmake --build D:/pv_build
```

测试入口（详见 `src/README.md`）：
- C++：`PVValidationTests`、`PVGeometryTests`、`PVProjectTests`、`PVPostViewTests`、`pv_solver_tests`
- Python：`python -m unittest discover -s src/PVFluid/tests`
- CalculiX：`tests/CalculiX/run_tests.py`

V1.0 实测汇总：自动化回归 435 项（C++ 366：PVValidation 32、PVGeometry 152、FITK 14、PVPostView 100、PVProject 61、PVSolver 7；PVFluid 69）+ CalculiX 107 项 = **542 项全部通过**；`PVUI.exe --selftest` 全链路 exit=0（详见 [版本说明](docs/release/V1.0_版本说明.md) §4 与 [集成联调测试记录](tests/V1.0_集成联调测试记录_20261223.md)）。
单弯管基线（`release/v1.0`）：`dist/PV_UI_V1.2/selftest.bat` 离屏自测 exit=0，默认弯管算例 max|u|=0.0061 mm、max σ_vm=0.60 MPa（详见 [V1.2 弯管与流量耦合测试记录](tests/V1.2_弯管与流量耦合测试记录_20261223.md)）。

## 文档导航

- [文档总索引](docs/README.md)
- [需求规格说明书](docs/requirements/需求规格-v1.0.md) · [需求说明（精简版）](docs/requirements/需求说明-精简版.md) · [分析模型与图表](docs/design/分析模型与图表.md)
- [总体设计说明书](docs/design/总体设计说明书.md) · [设计说明](docs/design/设计说明.md) · [接口规范](docs/design/接口规范.md)
- [V1.0 版本说明](docs/release/V1.0_版本说明.md) · [测试用例表](docs/test/测试用例-T.md) · [缺陷清单](docs/test/缺陷清单-B.md)
- [软件测试报告 V1.0](docs/test/软件测试报告-V1.0.md) · [质量改进报告](docs/quality/软件质量改进报告-V1.0至V2.0.md)
- [源码说明](src/README.md)
- [项目概览（原根 README 归档：分工表与课程提交清单）](docs/management/项目概览-原README.md)

## 版本与已知限制（摘要）

- V1.0 为全模块集成基线（`release/v1.0` 发布分支；`develop` 为集成分支；`main` 为早期主线）；后续版本在 V2.0 规划中。
- 界面默认走**单弯管**全流程（`PVCase` 90° 弯管默认算例）；`PVGeometry` 的直管/弯头/三通/组合建模与 FITK 接口保留供后续界面扩展；`docs/release/V1.0_版本说明.md` 仍按早期直管基线撰写，单弯管变更以 [V1.2 弯管与流量耦合测试记录](tests/V1.2_弯管与流量耦合测试记录_20261223.md) 与 `src/` 各模块 README 为准。
- 求解压力边界目前取入口净压单一值（P-06）；界面无屈服强度输入，按 `1.5×[σ]` 估算（P-04）；液体库暂缺海水/原油（B-009）。
- 完整限制与处理说明见 [版本说明 §5](docs/release/V1.0_版本说明.md) 与 [成员7 工作记录](docs/records/成员7-集成与数据管理工作记录.md)。
