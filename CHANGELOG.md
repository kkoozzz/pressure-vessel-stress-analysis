# 变更记录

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
