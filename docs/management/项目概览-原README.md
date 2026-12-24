> 归档：本文件为目录重构前的仓库根 README（原文保留，路径已按新目录结构更新）。当前版本说明见仓库根 [README.md](../../README.md)。

# 压力管道应力分析软件（FastCAE 二次开发）

> 工程软件开发与质量保证 课程设计 · 第 XX 组
> 选题：任务书推荐题目 **5「压力管道应力分析软件开发与质量保障」**
> 基座：FastCAE 开源版（FITK 架构）+ OpenCASCADE 参数化建模（直管/弯头/三通/多弯头/弯头+支管组合，结构化 C3D8 与 gmsh C3D10 网格）+ **CalculiX 求解（`ccx.exe`，封装调用）** + VTK 后处理；自研流体工况模块（`PVFluid`）负责介质库、Re 判别与压降。
> 当前交付版本：**V1.0**（`v1.0` 标签，`main`=`develop`，全模块集成基线，含弯头/三通模块能力）。

## 1. 选题与工程背景

工业压力管道在内压、端部盲板力与支架约束下的应力与变形分析。校核两项：直管环向/轴向应力与等效应力是否低于
许用应力、管道挠度是否满足支架间距要求。

**有解析解可验证**（厚壁圆筒 Lamé 解为基准，薄壁式为辅助对照；DN500 直管 D=508 mm、t=10 mm）：
σ_θ = p(r_i²+r_o²)/(r_o²−r_i²)·r_o²/r²（内壁最大）、σ_z = A = p·r_i²/(r_o²−r_i²)、u_r 按闭口圆筒公式计算；
悬臂管横向挠度 δ = FL³/(3EI)。直接用于 V-001～V-003 的数值正确性验证。
V1.0 范围说明：**直管 + 弯头/三通**——3 号 PVGeometry 支持等直管、单弯头、三通、多弯头路径、弯头+支管组合建模（v0.4）及 FITK 组件接入（v0.5）；流体与校核含弯头/三通局部阻力（DN500 基准 2×90° 弯头 + 进出口 Σζ=2.1），校验保留 PV-E008。界面工作台 3D 网格当前默认直管 C3D8；弯头/三通等非直管网格由 PVGeometry 的 gmsh C3D10 接口提供，界面接入与求解逐段压力留待 V2.0（P-05）。

## 2. 软件功能范围（对应任务书 4.2）

| 模块 | 本项目实现（V1.0） | 相对 FastCAE 原生功能的改造点 | 负责人 |
|---|---|---|---|
| 总体与界面 | FastCAE 风格单页工作台 `PVUI`（左侧参数、中央三维模型/网格视图、底部压力结果/日志、顶部流程工具栏） | 管道专用交互，界面不设内压输入框 | 2 号 |
| 模型管理 | 参数化管道建模（OCC：直管/弯头/三通/多弯头/弯头+支管组合，v0.4；FITK 组件可选接入 v0.5）、STEP/IGES/BDF/INP 导入、结构化 C3D8 与 gmsh C3D10 网格及质量检查 | 工程模型准备与网格质量判定 | 3 号 |
| 求解计算 | 封装 CalculiX（生成 `.inp`、调 `ccx.exe`、读 `.frd/.dat`） | 求解器封装与状态回传 | 4 号 |
| 流体工况 | **压力计算**：压力来源（泵扬程/高位槽/入口压力/出口接环境）+ 介质库 + 流量 → 算流速、Re、流态、沿程与局部损失（Σζ）→ 输出沿程压力分布；**外部环境压力默认 101.325 kPa（标准大气压），用户可设**；**用户不可直接填内压** | 流体→结构净压传递（Δp = p_abs − p_ext） | 5 号 |
| 结果展示 | 环向/轴向/等效应力云图、三维应力云图、路径曲线、压降曲线 | 沿壁厚线性化、挠度/压降曲线 | 6 号 |
| 数据管理 | HDF5 工程 + 压力/结果 CSV + Markdown 校核报告导出 | 校核报告自动生成 | 7 号 |
| 异常处理 | 输入校验、参数缺失提示、求解失败回滚、汽蚀/外压告警 | 统一错误码 PV-E001~PV-E010（含 PV-E008 弯头半径）+ 日志 | 1 号（`PVValidation`，已实现） |

## 3. 目录约定

```
docs/     # 需求规格、精简版、分析模型与图表、设计说明、总体设计说明书
docs/review/             # RV-01 需求评审、复评记录、RV-02 设计评审
docs/test/             # 测试报告（1 号汇总）、成员4 验证报告与自动化执行表
docs/quality/         # 质量改进报告（1 号汇总）、成员4 改进记录
05_软件开发成果/
  src/                # 一个模块一个目录，目录内自带 README.md
    PVValidation/            # 输入校验与错误码（1 号）
    PVGeometry/              # 参数化建模（直管/弯头/三通/组合）+ C3D8/gmsh 网格（3 号）
    PVProject/               # HDF5 存取与报告导出（7 号）
    PVSolver/                # CalculiX C++ 进程封装（4 号）
    OperatorsModel/          # Python 求解器适配（4 号）
    PVFluid/                 # 流体工况与压力计算（5 号）
    PVPostView/              # 后处理与云图（6 号）
    PVCase/                  # 界面工作台 PVUI（2 号）
  models/                    # 管道样例 .inp/.stp/.msh（Git LFS）
  tests/                 # 自测算例与执行记录，命名 T-0xx_模块_日期
  docs/release/              # tag v1.0 对应版本说明
  docs/records/         # 分工、贡献、各成员工作记录
docs/presentation/         # 答辩 PPT 大纲与实测截图（figs/）
docs/presentation/     # 演示视频拍摄要点
docs/                        # 协作规范、计划、接口规范、用例、缺陷清单、环境说明等全组共用文档
```

**归位规则**：代码只进 `src/<自己的模块>/`；自测记录进 `tests/`；正式报告进 `02`~`04`；根目录不新建文件夹。

## 4. 开发环境

- Windows 11 / MSVC（实测 **VS2026 / MSVC 14.52**，V2.0 开发机；VS2022 的 14.29/14.44 亦验证通过；工具集 ≥14.29 的 v14x 均可，须保持 v14x 运行库）/ Ninja + CMake / Qt 5.14.2 msvc2017_64
- FastCAE 基座运行时依赖：**Microsoft MPI（`msmpi.dll`，VTK 9.4 的 MPI 版本强制要求）**
- 第三方库：OpenCASCADE 7.4（`D:/FastCAETools/Win64/OCC`）、HDF5（`D:/FastCAETools/Win64/hdf5`）、Python 3.13（`PVFluid`/`OperatorsModel` 脚本，纯标准库 + 系统 Python 3.10+）
- 求解器：CalculiX `ccx.exe` 2.24（`D:/FastCAETools/CalculiX/ccx.exe`，已部署并实跑通过）
- gmsh：弯头/三通/组合建模的 C3D10 网格（`PVGeometry` v0.2/v0.4/v0.5；PVGeometryTests 需 `PV_GMSH_EXE=D:/FastCAETools/Win64/gmsh/gmsh.exe`）；直管 C3D8 不依赖 gmsh
- 构建须在纯 ASCII 路径进行（Qt 5.14 moc 不支持中文路径；可用 `subst X:` 映射，临时构建目录 `X:\_build_tmp`）；详见 [docs/management/环境与构建.md](环境与构建.md) 与 [src/README.md](../../src/README.md)。

## 5. 团队分工（7 人）

> 组内只分工、不设组长，无个人决策权；事项由全组议定，1 号按分工负责召集、记录与跟踪。

| 编号 | 主开发职责 | 质量管理职责 |
|---|---|---|
| 1 号（王鸿运） | 项目规划、需求分析、进度管理；异常处理模块 `PVValidation` 维护 | 质量计划制定、组织技术评审、组间交叉测试协调 |
| 2 号 | 软件总体设计、界面及交互开发（`PVCase`/`PVUI`） | 需求评审、设计评审 |
| 3 号 | 工程模型准备、几何建模与网格划分（`PVGeometry`） | 功能测试、边界值测试 |
| 4 号 | 求解器集成及计算功能开发（`PVSolver`/`OperatorsModel`，CalculiX 封装） | 工程计算正确性验证（理论解对比） |
| 5 号 | 流体工况模块（`PVFluid`：液体库、Re 判别、压降计算） | 接口集成测试（流体→结构压力传递） |
| 6 号 | 后处理、可视化及应力云图展示（`PVPostView`） | 异常测试、回归测试 |
| 7 号（刘焱续） | 软件功能集成、数据管理（`PVProject`，结果导出） | 缺陷管理、质量评价及改进 |

贡献度可用 `git shortlog -sn --all` 与 `git log --author=<姓名> --oneline` 佐证。

## 6. 快速开始

```powershell
# 1) 复制源码到纯 ASCII 路径（Qt 5.14 moc 不支持中文目录）
xcopy /E /I "05_软件开发成果\SourceCode" D:\pv_src
# 2) 配置 + 构建（环境变量按本机修改；先在 vcvars64.bat -vcvars_ver=14.29 环境中）
cmake -S D:/pv_src -B D:/pv_build -G Ninja -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_PREFIX_PATH="D:/Qt5142/5.14.2/msvc2017_64" `
  -DOCC_DIR="D:/FastCAETools/Win64/OCC" -DHDF5_ROOT_DIR="D:/FastCAETools/Win64/hdf5"
cmake --build D:/pv_build
# 3) 离屏自测（5→3→4→6→7 全链路，exit=0 通过；需设置 PV_PYTHON_EXECUTABLE 等环境变量）
set QT_QPA_PLATFORM=offscreen
D:\pv_build\bin\PVUI.exe --selftest
```

运行包（不入库）：本机 `D:/PV_UI_V1.0/`（`run_v10.bat` 启动，含 `PVUI.exe`、`PVFluid/`、`OperatorsModel/`；`selftest.bat` 一键自测）。

## 7. 文档与协作文档
- [需求说明（精简版，01 文档正文底稿）](../requirements/需求说明-精简版.md)
- [需求规格说明书（详细规则，内容 v1.6）](../requirements/需求规格-v1.0.md)
- [分析模型与图表（图 + 数据字典 + 用例描述）](../design/分析模型与图表.md)
- [设计说明（体系结构 / 接口四要素 / 详细设计 / 界面）](../design/设计说明.md)
- [总体设计说明书](../design/总体设计说明书.md)
- [接口规范（数据结构、HDF5、CSV、报告、错误码）](../design/接口规范.md)
- [项目计划（编制：1 号）](项目计划.md)
- [软件质量计划 v1.0](质量计划.md)
- [课程要求符合性检查](课程要求符合性检查.md)
- [组间交叉测试方案](交叉测试方案.md)
- [协作规范（分支/提交/评审/版本）](协作规范.md)
- [环境与构建说明](环境与构建.md)
- [评审记录 RV-01（需求与设计评审）](../review/评审记录-RV01-需求评审.md)
- [评审记录 RV-02（设计评审）](../review/评审记录-RV02-设计评审.md)
- [评审记录模板](../review/评审记录-R.md)
- [测试用例表（19 例）](../test/测试用例-T.md)
- [缺陷清单](../test/缺陷清单-B.md)
- [软件测试报告 V1.0](../test/软件测试报告-V1.0.md)
- [质量改进报告（V1.0 → V2.0）](../quality/软件质量改进报告-V1.0至V2.0.md)
- [V1.0 版本说明](../release/V1.0_版本说明.md)
- [源码总装说明](../../src/README.md)
- [PVGeometry 几何/网格模块（3 号，v0.5：直管/弯头/三通/组合建模 + FITK）](../../src/PVGeometry/README.md)
- [PVValidation 异常处理模块（1 号）](../../src/PVValidation/README.md)
- [T-010~T-012 异常测试执行记录](../../tests/T-010-T-012_异常测试执行记录.txt)
- [V1.0 集成联调测试记录](../../tests/V1.0_集成联调测试记录_20261223.md)

## 8. 课程设计提交清单（任务书第 7 章）

> 状态已按 2026-12-24 交付基线（`release/v1.0` @ `0fde856`）与 V2.0 开发线（`develop` @ `6d0ddc5` + 1 号同步）复核更新；明细见 [课程要求符合性检查](课程要求符合性检查.md)。

| 项 | 要求篇数 | 仓库文件 | 状态 |
|---|---|---|---|
| 7.1 软件需求与设计说明书 | 3~5 页 | `docs/requirements/`（需求规格 v1.7、需求说明-精简版 v1.6）+ `docs/design/`（分析模型与图表、设计说明 v1.2、总体设计说明书、接口规范 v1.0、V2.0 优化范围） | 内容齐备（Markdown 源，PDF 按课程模板导出待做） |
| 7.2 软件评审报告 | 3~5 页 | `docs/review/`（软件评审报告、RV-01、RV-02、两份复评记录） | 需求评审 + 设计评审 2 次正式评审且复评闭环；代码评审 RV-03 未开展 |
| 7.3 软件测试报告 | 5~8 页 | `docs/test/`（软件测试报告 V2.0/V1.0、成员4 验证报告、自动化执行表、测试用例-T、缺陷清单-B） | 已完成（V2.0 开发线：自动化回归 443 项（C++ 366 + PVFluid 77）+ CalculiX 107 项 = 550 项通过；19 条用例 17 通过、2 部分通过；组间交叉测试未开展；V1.0 基线时为 435 + 107 = 542 项） |
| 7.4 软件质量改进报告 | 3~5 页 | `docs/quality/`（V1.0 → V2.0 改进报告、成员4 改进记录） | 已出稿（指标对比表；V2.0 开发线缺陷 16/16 关闭、修复率 100%，V1.0 基线 15/16 = 93.75%） |
| 7.5 软件开发成果 | — | `src/`（7 个模块 + `OperatorsModel`、`FastCAEIntegration`）、`tests/`、`models/`、`dist/PV_UI_V1.2/` | 完成（V1.0 可运行 + 端到端自测 exit=0；V2.0 开发线多弯头/三通/组合/逐段压力已接入） |
| 7.6 答辩 PPT | 10~15 页 | `docs/presentation/`（PPT 大纲、实测截图 figs/） | 大纲与截图素材齐备，PPT 成品待制作 |
| 演示视频 | — | `docs/presentation/`（拍摄要点） | 拍摄要点齐备，视频待录制 |
