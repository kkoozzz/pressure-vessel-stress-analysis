# 变更记录

## PR #30 合入 `main` 与状态补记 — 2026-12-26

- PR #30（`develop` → `main`，标题“release: V2.0 收尾合入 main”）已由 `kkoozzz` 于 2026-12-26 合并，方式 `Create a merge commit`，合并提交 `ac31860`（`Merge pull request #30 from kkoozzz/develop`）；`main` 内容与 `develop` @ `aa7479c` 逐字节一致，含 `v2.0`（`f79f9a4`）/`v2.0.1`（`6ccd5ab`）全部代码、文档与运行包（SHA256 `b9a889bc…`），仅多一个 PR 合并提交。
- `aa7479c`：清理残余过时表述并补齐 `main` 对齐状态（成员 5/7 记录、PVFluid README 等 V1.0 时点旧口径改为当前口径）；`release/v1.0`（`d86ac92`）保持 V1.0 交付基线不动。
- `6b7ed0a`（3 号）：`PVGeometry` 材料与成员 3 记录对齐 v2.0.1 最终口径（2.74 MPa / 0.2340 mm，0.02%/1.28%），纯文档。
- 本轮补记（1 号）：同步本地 `main`（`b231a42` → `ac31860`），在交接清单、符合性检查（v1.8）、测试报告、改进报告、项目计划、质量计划、docs/README、项目概览与成员 7 记录中补记 PR #30 与合并提交，并把各文档 `develop` 当前指针统一到 `6b7ed0a`；其后 `develop` 上的提交均为纯文档，`main` 待后续 PR 同步。

## 报告口径统一与 `main` 对齐 — 2026-12-26

- `042a566`：21 份文档统一为最终口径——默认单弯管 2.74 MPa / 0.2340 mm、网格无关性 0.02%/1.28%、自动化 638 项通过、缺陷 25/25 关闭、解析解基准 37/37；清除“第 8 组测我方不属本组待办”“T-011/T-012 仍待执行”等过期表述，历史数值统一标注“修正前/历史快照”。
- `aa7479c`（文档收尾）：`main` 按团队约定走 PR 从 `develop` 合入对齐（合并前 `main` 为 `2bda9fe`，未含 V2.0 收尾；实际合并见上条 PR #30；`develop` 为最新文档提交，运行包仍为 SHA256 `b9a889bc…` 的 `6ccd5ab` 版本）；补充 `V2.0`/`main` 状态说明，并把成员 5/7 记录、PVFluid README 中 V1.0 时点的“未联调/接口规范 v0.8”等旧口径改为当前口径；`release/v1.0` 保持 V1.0 交付基线不动。

## 文档收口与评审报告归档（V2.0.1 之后）— 2026-12-26

- `554441b`：同步解析解基准与 `v2.0.1` 复核口径的 13 份文档，补全成员 7 个人工作汇报（第一人称，学号 202400202018），合并 `origin/develop` 上 2 号提交（`0d6479e`、`c3736c9`）。
- `ac95622`：恢复变基时丢失的评审报告 v1.3 版本标注、§7 附录“补充验证与整改”行与 RV-04B 记录链接。
- 口径统一：各报告默认单弯管 2.74 MPa / 0.2340 mm、网格无关性 0.02%/1.28%、自动化 638 项通过、缺陷 25/25 关闭、`develop` @ `ac95622`（代码与运行包提交 `6ccd5ab`，运行包 SHA256 `b9a889bc…` 未变）；清除“第 8 组测我方不属本组待办”“T-011/T-012 待执行”等过期表述，`main`、`release/v1.0` 未动。

## 解析解基准验证（V2.0.1 之后）— 2026-12-26

- 新增 `tests/benchmarks/test_analytical_benchmarks.py`（独立实现闭式解析解，不调用被校模块公式）：结构 6 组（闭端 / 开端平面应力 / 平面应变 Lamé、薄壁中径薄膜解、t/D=0.15 厚壁 Lamé、端盖轴向推力平衡）+ 流体 3 组（Hagen–Poiseuille 层流、ρgΔz 静压头、Darcy–Weisbach 沿程/局部损失），共 37 项指标，37/37 通过、0 失败，耗时约 4 s。
- 关键结果：DN500 闭端/开端/平面应变 16 项 Lamé 指标误差 ≤0.83%（位移 ≤0.12%）；厚壁 20 层网格（D=200、t=30、p=10 MPa）误差 ≤1.15%，同期薄壁外径公式偏差 14.1%~73.5%、程序内置薄壁检查自动判不适用；端盖轴向反力与 48 边形端环面积理论值 0.000%、与 π 精确面积差 0.285%（即多边形面积折减）；流体 10 项 0.000%。薄壁外径口径轴向偏差 5.86% 超 5% 容差（属口径偏差，精确基线取 Lamé）。
- 文档：新增 [解析解基准验证记录](03_软件测试报告/解析解基准验证记录-20261226.md) 与证据 `tests/benchmarks/analytical_benchmark_results_20261226.json`；根 README 测试表补解析解基准入口。

## V2.0.1 第 8 组交叉测试整改 — 2026-12-25（已合入 `develop` `6ccd5ab` 并打 `v2.0.1` tag；整改分支 `fix/v2.0.1-crosstest` 基于 `f79f9a4`）

- 非 ASCII 路径（BUG-01/02）：`calculix_solver.py` 增加纯 ASCII 暂存目录回退（`PV_ASCII_TEMP` → `%TEMP%`（含 8.3 短路径）→ `%ProgramData%/PVStress/tmp` → `%PUBLIC%/PVStress/tmp` → `%SystemDrive%/PVStress/tmp`）；`PipeWizardDialog::ensureWorkDir()` 在 `%TEMP%` 非 ASCII 时按可写 ASCII 目录回退（`PV_WORK_DIR` / `%ProgramData%/PVStress/UI` / `%PUBLIC%/PVStress/UI` / 程序目录 `work`），不再写 `C:/PVSuite_UI`；新增 `src/PVGeometry/PVGeometryPath.h`，几何导出（`.inp/.bdf/.step`）统一 `std::filesystem::u8path` 宽路径，OCC STEP 先写 ASCII 临时文件再复制到目标。
- CLI（BUG-05）：`main.cpp` 在进入 FITK 前拦截 `--help/-h/-?//?/--version/-libinfo` 并返回 0；主窗口标题改为 `PipeStress V2.0`；根 README 与 `dist` README 补充 `--selftest/--batch` 用法、版本口径（`PVStress 2.0` / `PipeStress V2.0` / 目录 `PV_UI_V1.2` 沿用）与非 ASCII 路径说明。
- 自测校验（BUG-04）：`runSelfTest()` 校验失败时把几何/材料/流体的字段、范围与当前值写入摘要（`自测输入校验未通过：...`），exit 2 不再静默。
- 文档（BUG-03）：三通数值补充环境说明（节点/单元数随机器与线程调度小幅浮动），记录第 8 组环境 21880/66425/0.0047 与本机 21859/65952/0.0048；新增 `tests/V2.0.1_第8组交叉测试整改_20261225.md`。
- 最终包：`dist/PV_UI_V1.2/PVUI.exe` 1,179,648 字节，SHA256 `b9a889bca4d139d6995380e4df0bfd542c7a615f0d9e9634a57bff506f995134`；回归 PVProject 76/76、PVPostView 123/123、PVGeometry 163/163、PVValidation 59/59、FITK 14/14、PVFluid 81/81、CalculiX 125/125；中文 `TEMP` 默认自测 exit 0、中文 `output_dir` 批量 2/2 OK。
- 分支与标签：`fix/v2.0.1-crosstest` 已快进合入 `develop`（`6ccd5ab`，无合并冲突）并推送；注释标签 `v2.0.1` 打在 `6ccd5ab` 并推送，`fix/v2.0.1-crosstest` 同步推送；`v2.0` 仍指向 `f79f9a4`，`VERSION` 保持 `PVStress 2.0`（2.0.1 为交叉测试整改补丁标签）；`main`、`release/v1.0` 未动。

## V2.0 开发线收尾 — 2026-12-25（合并 2 号 `0188032`/`8192016`、重编最终包、打 `v2.0` tag）

- 集成：`feature/member7-b017-b021-b023` 合并 `origin/develop` `8192016`（2 号参考校核提示修正 `0188032` 及文档、4 号逐面压力修正 `b3f75a8`/`dc6ea33`、1 号校验扩展）；代码无冲突，文档冲突（RV-03、缺陷清单-B、测试报告 V2.0、质量改进报告、`dist` 与 `PVCase` README、`PVUI.exe`）按双方内容并存处理。
- 运行包：启用 FastCAE/FITK 宿主重编 `dist/PV_UI_V1.2/PVUI.exe`（1,163,264 字节，SHA256 `6266c1b81ef5e9bef06e80ec75a7ce53d42478ea9c3dc10e7b2f22818b114c6b`，即 `v2.0` 包；后续 v2.0.1 交叉测试整改重建为 1,179,648 字节 / `b9a889bc…`）；默认离屏自测 exit 0（2.74 MPa / 0.2340 mm，日志显示“参考校核=不适用（非均匀压力分布，不适用均压圆筒理论解）”，31 截面 σ_m=1.26 MPa、σ_m+σ_b=1.55 MPa），三通 `PV_SELFTEST_TEE=1` exit 0（21859 节点、0.45 MPa）。
- 版本：在 `develop` 最终提交上打注释标签 `v2.0` 并推送；`VERSION` 更新为 `PVStress 2.0`；`main`、`release/v1.0` 未动。
- 文档：`课程要求符合性检查` 同步最终包哈希并关闭 G-11；测试报告 §19、质量改进报告 §19、RV-03、`dist` 与 `PVCase` README、`docs/README`、最终交付交接清单、项目计划、成员 2/7 记录同步。

## V2.0 开发线更新 — 2026-12-25（同步 develop 最终集成、gmsh 启动加固与最终包重建）

- 集成：`feature/member7-b017-b021-b023` 合并 `origin/develop` `47464ef`（1 号 PVValidation 校验扩展与 T-011b、2 号界面参数扫描修复 / E006/E007 提示 / 临时目录按进程 PID 隔离 / RV-03 整改 `c6bd286` 及多份记录）；代码自动合并，`PipeWizardDialog` 中 2 号界面扫描（`m_sweep*`）与 7 号 `--batch`（`m_batch*`）并存；冲突仅 3 份文档与 `PVUI.exe`，文档取 `develop` 最新版并删除 `docs/README.md` 重复索引段。
- `PVGeometry`：`PVModelBent.cpp` 的 gmsh 调用由 `_wspawnv` 改为 `CreateProcessW`（`CREATE_NO_WINDOW`，参数按 Windows 规则加引号）；stdout/stderr 重定向到工作目录 `gmsh_run.log`，不再继承父进程句柄；失败提示区分启动失败 `error=N` 与执行失败 `exit=N` 并附 gmsh 输出末 3 行，成功时删除日志。解决界面三通/弯头+支管偶发“gmsh.exe 执行失败（exit=5）”。
- 测试：`PVProjectTests` 76/76、`PVPostViewTests` 123/123、`PVGeometryTests` 163/163、`PVGeometryFITKMeshTests` 14/14；离屏自测默认 / 打开工程 / 三通 / 弯头+支管 / 网格无关性 / 参数扫描 / 批量导出 7 项 exit 0。
- 运行包：启用 FastCAE/FITK 宿主重编 `dist/PV_UI_V1.2/PVUI.exe`（21:00，1,161,728 字节，SHA256 `1da87bde…`）。
- 求解器：合并 `origin/develop` `f1997d1`（4 号：`b3f75a8` 逐段净压按受压面中心/管道弧长映射、`dc6ea33` 按输入卡净压校核、`7507890` 脚本路径修复），`src/OperatorsModel` 与 `dist/PV_UI_V1.2/runtime/OperatorsModel` 脚本一致并保留 `sigma_theta_status` 列；最终脚本下默认算例 2.74 MPa / 0.2340 mm（η 2.01%）、三通 0.45 MPa、弯头+支管 2.43 MPa、批量 Q 两工况 2.7420 MPa（2.01%）/ 1.2210 MPa（0.89%）。
- 记录：新增 `tests/V2.0_gmsh启动加固与最终包重建_20261225.md`，测试报告与质量改进报告各增 §19。

## V2.0 开发线更新 — 2026-12-25（2 号 B-023 参数扫描、导出桥补全）

- `PVCase`：`PVUI` 工具栏新增“参数扫描”（Q / t / 弯头角度 / Rb，2~8 工况线性扫描，逐工况导出到 `case_NN/` 并生成 `sweep_summary.csv/.md`，支持 `PV_SELFTEST_SWEEP=1` 离屏自测）；`PVProjectExport` 导出桥透传 σ1/σ2/σ3 与 RF_x/y/z 到 `ResultData`。
- 文档：`tests/V2.0_B-023_参数扫描与结果桥接记录_20261225.md`，缺陷台账记 25 / 23 / 2（92.00%）。
- 后续 7 号分支 rebase 到 `ccb1aa6` 时与 7 号 `--batch` 批量导出、导出桥字段合并为一份实现（详见下方条目）。

## V2.0 开发线更新 — 2026-12-25（B-017/B-021/B-023 补闭环、接口规范 v0.8、批量导出）

- 集成：分支 `feature/member7-b017-b021-b023` 已 rebase 到 `origin/develop` `ccb1aa6`（含 2 号 B-023），`PipeWizardDialog` 中 2 号界面扫描（`m_sweep*`）与 7 号 CLI 批量（`m_batch*`）并存，导出桥 σ1/σ2/σ3/RF 保留一份实现；整合后缺陷口径 25 / 25 / 0。
- `OperatorsModel`：`calculix_solver.py` 结果 CSV 增 `sigma_theta_status` 列（直管 `available`，弯管/三通/组合 `not_applicable`）；`dist` 运行包同步 `calculix_solver.py`、`calculix_results.py`、`analysis_config.json`。
- `PVPostView`：`PVFrdReader` 兼容 `sigma_theta_status`/`sigma_theta_applicable`；`PVPostCalc` 新增 `linearizeWorstSections`（至多 48 截面，输出 σ_m 与 σ_m+σ_b 最不利值）。
- `PVProject`：`ResultData`/HDF5 `/result` 新增 `hoop_stress_applicable`、`membrane_bending_available`、`linearization_sections`、`max_membrane_MPa`、`max_membrane_bending_MPa`；结果 CSV 定稿 17 列（补 `sigma_theta_status`、`sigma_1/2/3`、`RF_x/y/z`）；报告 §4.4 输出真实反力、§5 输出薄膜+弯曲分类利用率与依据/范围说明。
- `PVCase`：新增 `PVUI.exe --batch <spec.json>` 批量导出（`base`+`scan` 笛卡尔积、`max_cases`、逐工况导出、`batch_summary.csv/.md`、退出码 0/2/3）；`main.cpp` 解析 `--batch`。
- 测试：`PVProjectTests` 76/76（17 列 CSV 断言、`rich` 用例）、`PVPostViewTests` 123/123（K01/K02 适用性、K03 线性化）；离屏自测五模式（默认/打开工程/三通/网格无关性/参数扫描 `PV_SELFTEST_SWEEP=1`）exit 0；批量导出三组实测通过。
- 规范与记录：接口规范升 **v0.8**（`/result` 新字段、σ_θ 状态列、结果 CSV 17 列、§5.6 批量接口、Q-14 确认、Q-18）；缺陷清单 B-017/B-021/B-023 关闭，口径 25 登记 / 25 关闭 / 0 开放（100%）；新增 `tests/V2.0_B017_B021_B023闭环与接口规范v0.8_20261225.md`。
- 运行包：`dist/PV_UI_V1.2/PVUI.exe` 整合 2 号 B-023 后重编替换（18:24，1 049 088 字节，SHA256 `4a4c2bf0…`）。

## V2.0 开发线更新 — 2026-12-25（报告 v2.0、基础利用率与测试修复）

- `PVProject`：报告升 2.0（7 节：逐段压力表、云图嵌入、网格质量表、利用率结论表、导出文件清单；非直管 σ_θ 写“不适用”；约束反力表占位）；`/mesh` 新增 `quality_*` 属性并在旧工程读回时回退为未记录。
- `PVCase`：导出改为 7 件，新增 `_contour_sigma_eq.png`、`_contour_disp.png`（离屏优先 VTK，失败回退 X-Z 平面投影；缺 qpng 时用内置 PNG 编码器）；`ExportRequest` 携带界面弯头/三通 ζ 与网格质量。
- `PVPostView`：新增 `buildPlanarProjectionMap`、`exportContourPng2D`，与 6 号 `exportContourCsv` 并存。
- 测试：新增 `src/qt_msvc_compat.h`（Qt 5.14 在 VS 2026 工具集下补 `stdext` 数组迭代器，仅测试目标预包含）；`PVProjectTests` 69/69、`PVPostViewTests` 120/120 通过。
- 规范与记录：接口规范升 v0.7（Q-17，Q-14 顺延 v0.8）；`tests/` 增补两份记录；缺陷统计保持 25 登记 / 19 关闭 / 6 开放（B-020、B-021 记进展，反力表与分类利用率待 4/6 号）。
- 运行包：`dist/PV_UI_V1.2/PVUI.exe` 以当前 `develop` 源码重编替换，4 个离屏自测 exit 0（默认单弯管 2.70 MPa、η=1.97%；三通 0.46 MPa、η=0.33%）。

## V1.0 基线更新 — 2026-12-24（单弯管全流程并入 release/v1.0）

- `PVCase`：界面新增单弯管默认算例（90° 弯管）、PV-E010 出口边界豁免与 FastCAE 宿主接入（`FastCAEHost`）。
- `PVGeometry`：同步弯管内外壁判定、端面 `*SURFACE` 与 FITK 网格（`PVGeometryFITKMesh`），`fitk_mesh_test` 增补弯管用例。
- `PVPostView`：切换 VTK 9.4 三维云图（`PVVtkScene`/`PVVtkWidget`/`PVMesh`），移除旧 `PVStress3DView`。
- `OperatorsModel`：弯管 σ_θ 0.0 占位；`dist/PV_UI_V1.2` 更新 `PVUI.exe` 并随包 `runtime/gmsh/gmsh.exe`。
- 资料：补 RV-02 复评记录与 `03_软件测试报告/软件测试报告-V2.0.md`，新增 `tests/V1.2_弯管与流量耦合测试记录_20261223.md`。
- 实测：默认弯管离屏自测 exit=0，max|u|=0.0061 mm，max σ_vm=0.60 MPa。

## V1.0 — 2026-12-23（全模块集成基线）

- 界面工作台 `PVUI` 打通 **PVFluid → PVGeometry → PVSolver/CalculiX → PVPostView → PVProject** 全链路，支持压力计算、模型/网格预览、求解、应力云图与报告导出。
- `PVGeometry` v0.4/v0.5：等直管、45°/90° 弯头、三通、多弯头路径、弯头+支管组合建模（`buildPipeWithTee`/`buildBentTee`）、STEP 导出与 FITK 组件接入；网格支持结构化 C3D8 与 gmsh 二阶四面体 C3D10。
- `OperatorsModel`：弯头/三通压力端面规则（`pressure_end_faces`/`pressure_end_sections`）与逐端口端盖推力计算，CalculiX 测试/契约 107 项通过。
- `PVFluid`：介质库、Re 判别、沿程/局部压降与汽蚀检查；DN500 基准（2×90° 弯头 + 进出口，Σζ=2.1）10 项指标通过。
- `PVValidation`：错误码 PV-E001~PV-E009（含 PV-E008 弯头半径）与 32 项断言；`PVProject`：HDF5 六组、CSV 与 Markdown 报告导出。
- 测试汇总：C++ 337 + PVFluid 69 + CalculiX 107 = **513 项全部通过**；`PVUI --selftest` exit=0。
- 已知限制：界面网格默认直管 C3D8（P-05）、压力边界取入口净压单值（P-06）、屈服强度按 `1.5×[σ]` 估算（P-04）、海水/原油介质库缺项（B-009）。

详细版本说明见 [05_软件开发成果/Version_V1.0/V1.0_版本说明.md](05_软件开发成果/Version_V1.0/V1.0_版本说明.md)。
