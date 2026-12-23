# 变更记录

## V1.0 — 2026-12-23（全模块集成基线）

- 界面工作台 `PVUI` 打通 **PVFluid → PVGeometry → PVSolver/CalculiX → PVPostView → PVProject** 全链路，支持压力计算、模型/网格预览、求解、应力云图与报告导出。
- `PVGeometry` v0.4/v0.5：等直管、45°/90° 弯头、三通、多弯头路径、弯头+支管组合建模（`buildPipeWithTee`/`buildBentTee`）、STEP 导出与 FITK 组件接入；网格支持结构化 C3D8 与 gmsh 二阶四面体 C3D10。
- `OperatorsModel`：弯头/三通压力端面规则（`pressure_end_faces`/`pressure_end_sections`）与逐端口端盖推力计算，CalculiX 测试/契约 107 项通过。
- `PVFluid`：介质库、Re 判别、沿程/局部压降与汽蚀检查；DN500 基准（2×90° 弯头 + 进出口，Σζ=2.1）10 项指标通过。
- `PVValidation`：错误码 PV-E001~PV-E009（含 PV-E008 弯头半径）与 32 项断言；`PVProject`：HDF5 六组、CSV 与 Markdown 报告导出。
- 测试汇总：C++ 337 + PVFluid 69 + CalculiX 107 = **513 项全部通过**；`PVUI --selftest` exit=0。
- 已知限制：界面网格默认直管 C3D8（P-05）、压力边界取入口净压单值（P-06）、屈服强度按 `1.5×[σ]` 估算（P-04）、海水/原油介质库缺项（B-009）。

详细版本说明见 [docs/release/V1.0_版本说明.md](docs/release/V1.0_版本说明.md)。
