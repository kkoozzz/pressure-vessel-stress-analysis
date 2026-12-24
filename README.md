# PVStress — 压力管道应力分析软件

> 压力管道内压应力与变形分析 — 管内压力由流体工况自动算出，而不是手填一个数字。

![版本](https://img.shields.io/badge/version-V1.0-blue) ![测试](https://img.shields.io/badge/tests-542%20passed-brightgreen) ![平台](https://img.shields.io/badge/platform-Windows%2011%20x64-lightgrey)

PVStress 是面向工业压力管道的专用软件原型（**FastCAE 开源版二次开发**，课程设计推荐题目 5）。它回答三个问题：管道在内压下的环向/轴向应力是否低于许用应力、变形是否超限、管内压力沿程怎么变化。与通用 CAE 不同，**界面不提供"管内设计压力"输入框**——压力由压力来源（泵扬程 / 高位槽 / 入口压力 / 出口接外部环境）结合流量、介质、管径与局部阻力，按流体力学逐段算出，结构求解只接受净压 Δp = p_abs − p_ext；**外部环境压力默认标准大气压 101.325 kPa，用户可改**。

## ✨ 功能特性

- **压力来自流体工况** — 四类压力来源任选，按 ρgH、v = 4Q/πD_i²、Re、λ、Σζ 逐段推进，输出逐段压力与压降分解（沿程 + 局部）（FR-13）
- **外部环境可设** — p_ext 默认 101.325 kPa，可改高原/负压厂房工况；汽蚀按全线最小**绝压**与饱和蒸气压判定（FR-14）
- **7 大功能模块** — 模型管理、参数设置、工况设置、求解计算、结果展示、数据管理、异常处理（对应任务书 4.2）
- **90° 单弯管全流程** — 参数化弯管 → gmsh C3D4 网格 → CalculiX 静力求解 → VTK 9.4 三维应力云图 → HDF5 / CSV / Markdown 报告
- **统一校验与错误码** — PV-E001~PV-E012，提示含"原因 + 处理建议"；输入缺失即拦截，求解失败自动回滚
- **开箱即用** — `dist/PV_UI_V1.2/` 自带 Qt / VTK / OCC / HDF5 / Python / CalculiX / gmsh 运行时，无需安装任何依赖

## 📸 截图

![工作台：参数、三维网格与压力结果](docs/presentation/figs/ui_工作台_1223.png)

*单页工作台：左侧参数区、中央三维网格视图、底部压力结果与计算日志*

![应力云图](docs/presentation/figs/ui_应力云图_1223.png)

*应力云图：VTK 9.4 三维云图，可切换等效应力 / 环向 / 轴向 / 位移与视角*

## 🚀 快速开始（零安装，30 秒）

1. 获取仓库（`git clone` 或下载压缩包）后进入 `dist/PV_UI_V1.2/` 目录；
2. 双击 `run.bat`（或直接双击 `PVUI.exe`）；
3. 依次点击顶部工具栏 **计算压力 → 运行求解 → 应力云图 → 导出报告**。

想先验证环境是否正常，可在命令行执行离屏自测（约 1 分钟）：

```bat
cd dist\PV_UI_V1.2
selftest.bat
```

通过标准：退出码 `0`，日志出现默认弯管算例 `max|u|=0.0061 mm`、`max σ_vm=0.60 MPa`。详细操作见 [可运行版 README](dist/PV_UI_V1.2/README.md)。

## 🧪 默认算例：输入 → 输出

启动后的默认工况（可改任意一项后重新点"计算压力"）：

| 输入 | 默认值 | 输入 | 默认值 |
|---|---|---|---|
| 外径 D | 508 mm | 介质 | 水（20 ℃） |
| 壁厚 t | 10 mm（DN500） | 材质 | 20# 钢（自动回填 E、ν、[σ]） |
| 计算长度 L | 5000 mm | 流量 Q | 3000 m³/h |
| 弯头 | 90° 单弯管，R_b = 762 mm | 压力来源 | 出口接外部环境 |
| gmsh 特征尺寸 h | 100 mm | 外部环境压力 p_ext | 101.325 kPa（可改） |

实测输出（`release/v1.0` 交付基线，隔离 PATH 自测）：

| 指标 | 实测值 | 指标 | 实测值 |
|---|---|---|---|
| 流速 v | 4.4554 m/s | 压降（沿程 + 局部） | 1.280 + 20.806 = 22.086 kPa |
| 雷诺数 Re | 2.166×10⁶（湍流） | 入口净压 / 出口净压 | 0.022086 / 0 MPa |
| 沿程阻力系数 λ | 0.01261 | 弯管网格 | C3D4，2047 节点 / 6066 单元 |
| max σ_vm | 0.60 MPa | max abs(u) | 0.0061 mm |
| 导出文件 | HDF5 工程 + 压力 CSV + 结果 CSV + Markdown 校核报告 | | |

> 换用泵扬程 / 高位槽 / 入口表压可做高内压算例（入口压力由压力源决定，不随 Q 变）。回归参考：直管 Q=2000 m³/h、L=50000 mm 时 σ_vm=0.33 MPa、σ_θ=0.38 MPa、max|u|=0.0172 mm；DN500 高压基准（V1.1）σ_vm=88.67 MPa、σ_θ=100.23 MPa、u=4.5485 mm。

## 📦 从源码构建（安装）

| 依赖 | 要求 | 说明 |
|---|---|---|
| 操作系统 | Windows 11 x64（Windows 10 64 位可运行发布包） | 开发与验收环境一致 |
| 编译器 | Visual Studio 2022 工具集 **MSVC 14.29**（`vcvars_ver=14.29`） | 14.50+ 移除了 Qt 5.14 依赖的接口，务必用 14.29 |
| 构建工具 | CMake + Ninja | Qt 5.14 moc 不支持中文路径，**源码须复制到纯 ASCII 路径**再构建 |
| Qt | 5.14.2 `msvc2017_64` | 界面与 `PVSolver`（AUTOMOC） |
| OpenCASCADE | 7.4（`FastCAETools/Win64/OCC`） | 弯管 OCC 建模 |
| HDF5 | 随 FastCAE 工具包 | 工程文件六组存取 |
| gmsh | 4.5.4 | 弯管 C3D4 网格（直管不需要） |
| CalculiX | `ccx.exe` 2.24 | 静力求解后端 |
| Python | 3.10+（源码运行需要） | 仅 `PVFluid` 与 `OperatorsModel` 两个 Python 模块使用；发布包已内置 |

```powershell
# 1) 复制到纯 ASCII 路径（Qt 5.14 moc 不支持中文路径）
xcopy /E /I "src" D:\pv_src

# 2) 配置并构建（路径按本机修改）
cmake -S D:/pv_src -B D:/pv_build -G Ninja -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_PREFIX_PATH="D:/Qt5142/5.14.2/msvc2017_64" `
  -DOCC_DIR="D:/FastCAETools/Win64/OCC" -DHDF5_ROOT_DIR="D:/FastCAETools/Win64/hdf5"
cmake --build D:/pv_build
```

构建产物在 `D:/pv_build/bin/`（可执行）与 `lib/`（静态库）。环境变量、单模块构建与问题排查见 [环境与构建](docs/management/环境与构建.md) 与 [源码说明](src/README.md)。

## 🧪 测试入口

| 入口 | 覆盖 | 项数 | V1.0 结果 |
|---|---|---|---|
| `PVValidationTests` | 输入校验、错误码、日志、求解守卫 | 32 | 32 / 32 |
| `PVGeometryTests` | 直管 / 弯头 / 三通 / 多弯头 / 组合建模、网格质量、导入导出 | 152 | 152 / 152 |
| `PVGeometryFITKMeshTests` | FITK 网格转换（Hex8 / Tet4 / Tet10） | 14 | 14 / 14 |
| `PVPostViewTests` | 云图、路径线性化、曲线、异常 | 100 | 100 / 100 |
| `PVProjectTests` | HDF5 六组、CSV、报告导出 | 61 | 61 / 61 |
| `pv_solver_tests` | CalculiX 进程封装（含真实 ccx） | 7 | 7 / 7 |
| `python -m unittest discover -s src/PVFluid/tests` | 介质库、Re、压降、逐段压力、汽蚀 | 69 | 69 / 69 |
| `python tests/CalculiX/run_tests.py` | CalculiX 求解与压力契约 | 107 | 107 / 107 |
| `PVUI.exe --selftest` | 5→3→4→6→7 整机全链路（直管 / 单弯管 / 流量敏感性 / 中文路径隔离） | — | exit=0 |

合计：自动化回归 435 项（C++ 366 + Python 69）+ CalculiX 107 项 = **542 项全部通过**。整机自测可加 `QT_QPA_PLATFORM=offscreen` 离屏运行。逐项证据见 [集成联调测试记录](tests/V1.0_集成联调测试记录_20261223.md)、[弯管与流量耦合测试记录](tests/V1.2_弯管与流量耦合测试记录_20261223.md) 与 [测试报告 V2.0](docs/test/软件测试报告-V2.0.md)。

## 🧭 使用说明

1. 修改左侧参数（几何、材料与许用应力、流体工况）→ 点击 **计算压力**，底部显示入口/出口净压、总压降、流速流态与逐段压力表；
2. 点击 **运行求解**，调用 CalculiX 完成静力求解（默认算例约 15 秒）；
3. 点击 **应力云图**，在工作台内嵌页签展开 VTK 三维云图，可切换等效应力 / 环向 / 轴向 / 位移、色带、视角与色标范围；页签内另有挠度沿管轴、压降沿程曲线与路径线性化；
4. 点击 **导出报告**，自选导出目录，得到 HDF5 工程文件 + 压力 CSV + 结果 CSV + Markdown 校核报告；
5. 取消几何页"含弯头（单弯管）"勾选即切回等直管（C3D8）路线；中间文件默认写入 `%TEMP%\PVSuite_UI`。

## 📂 目录结构

```text
PVStress/
├─ README.md                 本文件
├─ VERSION / CHANGELOG.md    版本标识与变更记录
├─ docs/                     文档中心（索引见 docs/README.md）
│  ├─ requirements/          需求规格 v1.6、需求说明-精简版、需求追踪
│  ├─ design/                设计说明、总体设计说明书、分析模型与图表、接口规范
│  ├─ review/                评审记录 RV-01 / RV-02、复评记录、软件评审报告
│  ├─ test/                  测试报告 V2.0 / V1.0、测试用例-T、缺陷清单-B、验证报告
│  ├─ quality/               软件质量改进报告（V1.0→V2.0）
│  ├─ management/            项目计划、质量计划、协作规范、环境与构建、课程要求符合性检查等
│  ├─ release/               V1.0 版本说明
│  ├─ records/               各成员工作记录与贡献记录
│  └─ presentation/          答辩 PPT 大纲、拍摄要点、界面截图（figs/）
├─ src/                      源码：一个模块一个目录（见 src/README.md）
│  ├─ PVCase/                2 号：单页工作台 PVUI（唯一程序入口）
│  ├─ PVGeometry/            3 号：参数化建模与 gmsh 网格（OCC + FITK 接入）
│  ├─ PVSolver/              4 号：CalculiX 进程封装（C++）
│  ├─ OperatorsModel/        4 号：CalculiX 求解适配（Python）
│  ├─ PVFluid/               5 号：流体工况与逐段压力（Python）
│  ├─ PVPostView/            6 号：VTK 9.4 云图、曲线、路径线性化
│  ├─ PVProject/             7 号：HDF5 存取、CSV / 报告导出
│  ├─ PVValidation/          1 号：错误码、输入校验、日志、求解守卫
│  └─ FastCAEIntegration/    FastCAE 宿主接入（插件与宿主构建配置）
├─ tests/                    测试记录、原始输出与截图（CalculiX / PVFluid / PVGeometry / PVPostView …）
├─ models/                   管道样例模型与算例（直管 INP、弯管 STEP / MSH、CalculiX 样例）
└─ dist/PV_UI_V1.2/          可运行版：PVUI.exe + 内置运行时 + run.bat / selftest.bat
```

## 📊 质量状态（V1.0）

| 指标 | 结果 |
|---|---|
| 自动化回归 | 435 / 435 通过（100%） |
| CalculiX 契约测试 | 107 / 107 通过 |
| 整机端到端自测 | 直管 / 单弯管 / 流量敏感性 / 中文路径隔离 均 exit=0 |
| 手工测试用例（T-001~T-019） | 19 条已执行：17 通过、2 部分通过、0 阻塞 |
| 缺陷台账（B-001~B-016） | 16 条登记，15 条关闭（修复率 93.75%），无致命 / 严重遗留；仅 B-009 开放 |
| 技术评审 | RV-01 需求评审（6 项问题，5 关 1 待复核）；RV-02 设计评审（6 项全部关闭并复评） |

尚未开展、如实标注：代码评审 RV-03、组间交叉测试（见 [课程要求符合性检查](docs/management/课程要求符合性检查.md) §4.2）。完整数据见 [测试报告 V2.0](docs/test/软件测试报告-V2.0.md)、[缺陷清单](docs/test/缺陷清单-B.md) 与 [质量改进报告](docs/quality/软件质量改进报告-V1.0至V2.0.md)。

## ⚠️ 已知限制（V1.0）

- **界面范围**：默认走 90° 单弯管全流程；多弯头、三通、弯头 + 支管组合建模已在 `PVGeometry` 实现，界面联动列入 V2.0（P-05）。
- **压力施加方式**：求解边界暂取入口净压单一值均匀施加；逐段压力已写入 HDF5/CSV，逐段映射到内壁面列入 V2.0（P-06）。
- **材料与温度**：界面无屈服强度字段，按 1.5×[σ] 估算（P-04）；温度固定 20 ℃（P-07）。
- **导出位置**：默认 `%TEMP%\PVSuite_UI`，可在"导出报告"时自选目录（P-08）。
- **介质库**：内置水、柴油、汽油、导热油、液压油、50% 乙二醇；海水 / 原油物性待补（B-009）。
- **支架与挠度**：界面暂未提供支架跨距输入与 δ ≤ L/500 自动判定，仅输出 max abs(u) 供人工对照（需求规格 §3.1）。

完整清单与处理说明见 [V1.0 版本说明](docs/release/V1.0_版本说明.md) §5 与 [课程要求符合性检查](docs/management/课程要求符合性检查.md) §4。

## 🗂️ 课程交付物对照（任务书 7.5）

| 任务书要求 | 仓库位置 |
|---|---|
| FastCAE 二次开发源代码及配置文件 | `src/`（8 个模块 + 顶层 `CMakeLists.txt`），说明见 [src/README.md](src/README.md) |
| 软件初始版本 V1.0 与最终版本 V2.0，或可区分的 Git 记录 | `main` 最新；V1.0 交付基线 `release/v1.0`（交付提交 `0fde856`，后同步至 `d86ac92`）；V2.0 里程碑内容已并入 `release/v1.0`（未单独打 `v2.0` tag）；演化见 [CHANGELOG](CHANGELOG.md) 与 [V1.0 版本说明](docs/release/V1.0_版本说明.md) §6 |
| 工程几何模型、网格文件及测试算例 | `models/`（直管 INP、弯管 STEP / MSH、CalculiX 样例）；默认算例见本文 §默认算例；可运行版 `dist/PV_UI_V1.2/` |
| 软件运行所需的依赖及求解器配置说明 | 本文 §从源码构建；[环境与构建](docs/management/环境与构建.md)；环境变量见 [V1.0 版本说明](docs/release/V1.0_版本说明.md) §3 |
| 简要的软件安装、运行及操作说明 | 本文 §快速开始、§使用说明；[可运行版 README](dist/PV_UI_V1.2/README.md) |
| 团队成员的开发贡献记录 | [docs/records/](docs/records/)（各成员工作记录与贡献记录模板） |

## 👥 团队分工（7 人，只分工、不设组长）

| 编号 | 开发职责 | 质量职责 |
|---|---|---|
| 1 号 | 项目规划、需求分析、进度管理、`PVValidation` | 质量计划、组织评审、交叉测试协调 |
| 2 号 | 总体设计、界面与工况面板（`PVCase` / `PVUI`） | 需求评审、设计评审主持 |
| 3 号 | 几何建模与网格（`PVGeometry`） | 功能测试、边界值测试 |
| 4 号 | CalculiX 封装与求解集成（`PVSolver` + `OperatorsModel`） | 工程计算正确性验证 |
| 5 号 | 流体工况与压力计算（`PVFluid`） | 接口集成测试 |
| 6 号 | 后处理与云图（`PVPostView`） | 异常测试、回归测试 |
| 7 号 | 集成、数据管理、打包（`PVProject`） | 缺陷管理、质量评价与改进 |

## 📚 文档

- [文档总索引](docs/README.md)
- 需求与设计：[需求说明-精简版](docs/requirements/需求说明-精简版.md) · [需求规格 v1.6](docs/requirements/需求规格-v1.0.md) · [分析模型与图表](docs/design/分析模型与图表.md) · [设计说明](docs/design/设计说明.md) · [总体设计说明书](docs/design/总体设计说明书.md) · [接口规范](docs/design/接口规范.md)
- 评审：[软件评审报告](docs/review/软件评审报告.md) · [RV-01 需求评审](docs/review/评审记录-RV01-需求评审.md) · [RV-02 设计评审](docs/review/评审记录-RV02-设计评审.md)
- 测试与质量：[测试报告 V2.0](docs/test/软件测试报告-V2.0.md) · [测试用例表](docs/test/测试用例-T.md) · [缺陷清单](docs/test/缺陷清单-B.md) · [质量改进报告](docs/quality/软件质量改进报告-V1.0至V2.0.md)
- 管理：[项目计划](docs/management/项目计划.md) · [质量计划](docs/management/质量计划.md) · [协作规范](docs/management/协作规范.md) · [课程要求符合性检查](docs/management/课程要求符合性检查.md) · [项目概览（原根 README 归档）](docs/management/项目概览-原README.md)
- 源码：[源码总装说明](src/README.md) · 各模块 README（`src/<模块>/README.md`）

## 📖 接下来？

- 想直接试用 → 按上文「🚀 快速开始」跑默认单弯管算例；
- 想读懂实现 → 先看 [需求说明-精简版](docs/requirements/需求说明-精简版.md) 与 [设计说明](docs/design/设计说明.md)，再看 [接口规范](docs/design/接口规范.md)；
- 想核对数据 → 看 [测试报告 V2.0](docs/test/软件测试报告-V2.0.md) 与 `tests/` 原始输出；
- 想参与协作 → 按 [协作规范](docs/management/协作规范.md)（只改自己模块目录、开 PR 合入）提交修改。

## 📄 版本与许可

- 当前版本：`PVStress 1.0`（见 [VERSION](VERSION)）；变更摘要见 [CHANGELOG](CHANGELOG.md)；历史 tag `v1.0` 指向早期提交，V1.0 交付以 `release/v1.0` 分支为准。
- 本项目为《工程软件过程与质量》课程设计作品；所用第三方开源组件（FastCAE、OpenCASCADE、VTK、Qt、HDF5、gmsh、CalculiX、Python）版权与许可证归各自作者所有。