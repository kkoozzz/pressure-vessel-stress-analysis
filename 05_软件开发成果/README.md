# 05_软件开发成果（交付索引）

> 本目录对应课程设计提交清单 7.5「软件开发成果」。源码、测试、模型与可运行包保留在仓库根目录（便于编译、脚本与链接引用），本页给出统一入口；过程记录与版本说明直接归入本目录。

## 交付项入口

| 交付项 | 位置 | 说明 |
|---|---|---|
| 源码（8 个模块） | [src/](../src/README.md) | `PVCase`、`PVGeometry`、`PVSolver`、`OperatorsModel`、`PVFluid`、`PVPostView`、`PVProject`、`PVValidation`；模块负责人与构建方式见 [src/README.md](../src/README.md) |
| 测试用例、执行记录与证据 | [tests/](../tests/) | `CalculiX/`、`PVFluid/`、`PVGeometry/`、`PVPostView/`、`benchmarks/` 及集成联调与 V2.0 各专项测试记录 |
| 样例模型与算例 | [models/](../models/) | 直管/弯管 `.inp`、`.stp`、`.msh` 等 |
| 可运行版（V1.2） | [dist/PV_UI_V1.2/](../dist/PV_UI_V1.2/) | `PVUI.exe` + 内置运行时；双击 `run.bat` 启动，`selftest.bat` 自动自测；使用说明见 [README](../dist/PV_UI_V1.2/README.md) |
| 版本说明 | [Version_V1.0/V1.0_版本说明.md](Version_V1.0/V1.0_版本说明.md) | V1.0 范围、实测结果、已知限制与遗留缺陷 |
| 成员开发与提交记录 | `DevelopmentRecord/` | 见下表（7 名成员各 1 份记录 + 1 份模板） |
| 交付总览与构建说明 | [根 README.md](../README.md) | 目录结构、构建/运行、文档导航 |

## 成员开发记录（DevelopmentRecord/）

| 文件 | 对应成员 / 内容 |
|---|---|
| [成员1-规划需求质量与校验记录.md](DevelopmentRecord/成员1-规划需求质量与校验记录.md) | 1 号 · 项目规划、需求、质量保证与 PVValidation 校验 |
| [成员2-界面开发与质量评审记录.md](DevelopmentRecord/成员2-界面开发与质量评审记录.md) | 2 号 · PVCase/PVUI 界面、参数扫描、需求/设计评审与质量文档 |
| [成员3-建模与网格提交记录.md](DevelopmentRecord/成员3-建模与网格提交记录.md) | 3 号 · PVGeometry 建模与网格 |
| [成员4-求解器联调开发记录.md](DevelopmentRecord/成员4-求解器联调开发记录.md) | 4 号 · PVSolver / OperatorsModel 求解器集成、压力与端部载荷、结果解析、理论校核、回归测试及[脚本部署验证](../src/PVSolver/README.md) |
| [成员5-流体压力模块开发记录.md](DevelopmentRecord/成员5-流体压力模块开发记录.md) | 5 号 · PVFluid 流体与压力 |
| [成员6-后处理与可视化提交记录.md](DevelopmentRecord/成员6-后处理与可视化提交记录.md) | 6 号 · PVPostView 后处理与云图 |
| [成员7-集成与数据管理工作记录.md](DevelopmentRecord/成员7-集成与数据管理工作记录.md) | 7 号（刘焱续）· 个人工作汇报：PVProject、顶层集成、接口规范、缺陷台账、版本与交付管理 |
| [贡献记录-模板.md](DevelopmentRecord/贡献记录-模板.md) | 贡献记录模板 |

## 快速体验

```bat
:: 双击或在终端执行（无需安装环境，包内含运行时）
dist\PV_UI_V1.2\run.bat        :: 启动界面
dist\PV_UI_V1.2\selftest.bat   :: 离屏自测（压力→网格→求解→云图→导出全链路，exit=0 通过）
```

测试与质量结论见 [03_软件测试报告](../03_软件测试报告/软件测试报告-V2.0.md) 与 [04_软件质量改进报告](../04_软件质量改进报告/软件质量改进报告-V1.0至V2.0.md)。
