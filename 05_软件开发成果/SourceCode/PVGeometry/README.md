# PVGeometry —— 几何与网格（3 号，v0.4 / V1.0 仅等直管）

| 项 | 内容 |
|---|---|
| 模块目录 | `05_软件开发成果/SourceCode/PVGeometry/`（文件夹表归位规则） |
| 负责人 | 3 号（工程模型准备、几何建模与网格划分；质量职责：功能测试、边界值测试） |
| 关键类 | `PVModelBuilder` |
| 对应需求 | FR-01（参数化几何）、FR-02（模型导入）、FR-03（网格）、IH-01/02/05/06；接口见 `docs/接口规范.md` v1.0 §5.4、Q-09/Q-10 |
| 对外接口 | `build(D,t,L)`、`build(const std::vector<Segment>&)`（仅接受单段等直管）、`suggestParams(D,t,L,h)`、`mesh(params)`、`importGeometry/importMeshInp/importMeshBdf`、`assessMeshQuality` |
| 模型样例 | `05_软件开发成果/Models/`（`.stp` / `.inp`，Git LFS） |
| 自测记录 | `05_软件开发成果/TestCases/PVGeometry/unit-test-run.txt`、`TestCases/T-002_网格质量_1223.txt` |

## 1. 版本能力

| 版本 | 能力 | 说明 |
|---|---|---|
| v0.1 | `build(D,t,L)` + `suggestParams(h)` + `mesh()` | 直管结构化 **C3D8** 网格（48×3×10 等），右手系、面号按 CalculiX（内壁=面 6、端面=面 1/2）；`exportMeshInp()` 调试导出 |
| v0.1.1 | `exportModelInp()` | 对接 4 号 CalculiX adapter 的模型片段：`ELSET=ALL_ELEMENTS`、`NSET left_end/right_end`（每行 ≤16 个）、`*SURFACE, TYPE=ELEMENT, NAME=inner_wall` |
| v0.3 | FR-02 模型导入 + Q-10 `h` 口径 + 网格质量检查 | `importGeometry()`（STEP/IGES）、`importMeshInp()`（C3D4/C3D8/C3D10，回读面组/端集）、`importMeshBdf()`（GRID+CTETRA/CHEXA 单行）；直管 `h` = **壁厚方向径向单元高度**（`0 < h ≤ t/2`，`suggestParams` 自动推导环/轴向密度，`≤5 万`单元）；`assessMeshQuality()` 输出 Jacobian/体积、长宽比、Skewness 指标（阈值见 §5） |
| **v0.4（V1.0 范围调整）** | **仅等直管** | 取消弯头（90°/45°）、三通/支管、多弯头路径建模与 gmsh 网格（移除 `PVModelBent.cpp`、`PVModelPath.cpp`、`PVModelPathInternal.h` 及 `buildBentPipe/buildTee/buildPipePath/meshByGmsh`）；`build` 只接受单段等直管，`exportModelInp` 不再写 `branch_end`；测试由 126 项收敛为 51 项 |

校验口径：D∈[60,2000] mm、t∈[1,50] mm、t<D/2、L>0；t>D/20 仅告警（薄壁假设）；网格 `radialLayers≥2`、`circumDiv≥12`；多段 `Segment` 传入被拒绝（V1.0 仅单段等直管）。

**尚未包含**：弯头/三通/多弯头与变径主管、斜支管（V1.0 范围外，留待 V2.0）；BDF 混合单元类型/续行；C3D20 网格生成（仅 INP 导入可按 20 节点解析）；gmsh 四面体网格生成。

## 2. 文件

| 文件 | 说明 |
|---|---|
| `PVModelTypes.h` | `Segment`、`MeshParams`（Q-10 `h` 口径）、`MeshData`（含 `hMm/elementType/innerFaces/endFaces`）、`MeshQualityReport`、`BuildResult` |
| `PVModelBuilder.h/.cpp` | 直管：校验、`suggestParams`、结构化 C3D8 `mesh()`、`exportMeshInp/exportModelInp`、`assessMeshQuality()`（C3D8/C3D4/C3D10 质量指标） |
| `PVModelIO.cpp` | FR-02 导入：OCC `STEPControl_Reader`/`IGESControl_Reader` 几何读取与体积/面积度量；INP 网格解析；BDF 解析 |
| `tests/main.cpp` | 51 项断言（T-001/T-002 直管 + DN500 基准 + 导出片段 + 非法输入/多段拒绝 + FR-02 导入） |
| `CMakeLists.txt` | 纯 C++17 + OCC（`OCC_DIR` 默认 `E:/APPRadioss/Tools/Win64/OCC`）；工程/测试程序名 `PVGeometry` / `PVGeometryTests` |

## 3. 构建与运行

```powershell
cmake -S "05_软件开发成果\SourceCode\PVGeometry" -B E:\PVGeometryBuild ^
  -G "Visual Studio 18 2026" -A x64 -T v143
cmake --build E:\PVGeometryBuild --config Release -- "-p:Utf8GlobalDisabled=true"
# 运行前把 E:\APPRadioss\Tools\Win64\OCC\bin 加入 PATH
cd E:\PVGeometryBuild\run
..\Release\PVGeometryTests.exe
```

- 也可从顶层 `05_软件开发成果/SourceCode/CMakeLists.txt` 总装构建（产出 `PVGeometryTests.exe` 到统一 `bin/`）。
- `-T v143` 用 MSVC 14.44 工具集；`-p:Utf8GlobalDisabled=true` 仅本机全局 `Directory.Build.props` 冲突时需要。
- V1.0 不再依赖 gmsh（无 `PV_GMSH_EXE` 环境变量）。

## 4. 实测记录（2026-12-23 复测，MSVC 14.29 / CMake / OCC 7.x）

**51/51 断言全 PASS**（`PVGeometryTests.exe`，原始输出见 `TestCases/PVGeometry/unit-test-run.txt`）：

- 直管 T-001（D=1000,t=10,L=3000）：48×3×10 → 2112 节点 / 1440 单元；外径误差 ≤0.1%、体积偏差 −0.29%、全部单元中心 Jacobian>0；`hMm=10/3=3.333mm`（=t/Nr，Q-10）；质量检查通过（最大长宽比 90.00 ≤200，最小中心 Jacobian 8022，退化单元 0）。
- T-002 / **Q-10 边界**：直管 `suggestParams(508,10,50000,20)` 返回 `valid=false`（h=20>t/2=5）；`h=5mm` → `radialLayers=2`、≤50000 单元、C3D8 生成成功；`h=2.5mm` → `radialLayers=4`；`mesh()` 拒绝直管 h=20（PV-E001）与径向实际高度 5mm > 目标 h=2mm。
- DN500 基准（D=508,t=10,L=3000）：2112 节点 / 1440 单元，`inner_faces`(480 面) 与端节点集(192+192) 编号有效；`exportModelInp` 含 `ELSET=ALL_ELEMENTS`、`NSET left_end/right_end`、`SURFACE inner_wall`（C3D8 S6），**不含 `branch_end`**。
- 非法输入：D=50、t=0.5、t=60、t≥D/2、L=0 均被拒；t>D/20 仅告警；多段 `build({seg1,seg2})` 被拒（V1.0 仅支持单段等直管）。
- FR-02 导入：直管 C3D8 回读 2112/1440、480 内壁面、192+192 端节点集；BDF 单四面体、IGES 盒面积 2200 精确；缺失文件被拒。

**与 4 号 adapter 联调**：直管模型片段 `Models/pipe_D508_t10_L3000.inp` 经 `OperatorsModel/calculix_solver.py` + `ccx.exe` 2.24 实跑成功；DN500 集成基准中截面内壁 σθ≈100.2 MPa、max|u|≈4.55 mm（L=50 m，`PVUI --selftest`）。

## 5. 网格质量判定标准（供 6 号后处理与测试引用）

`assessMeshQuality()` 输出 `MeshQualityReport`（`elementCount/degenerate/minVolume/maxVolume/maxAspectRatio/maxSkewness/minJacobian/issues/passed`）：

| 单元类型 | Jacobian / 体积（硬条件） | 长宽比阈值 | Skewness 阈值 | 说明 |
|---|---|---|---|---|
| C3D8（结构化直管） | 中心 Jacobian > 0，6 分四面体体积和 > 0 | 12 条边 max/min ≤ **200** | 不适用（记 0） | 长管轴向/径向比可到 90（T-001 网格），故阈值放宽 |
| C3D4 / C3D10（仅导入外部网格时检查） | 顶点 Jacobian `6V > 0`，无翻转/退化单元 | 顶点边 max/min ≤ **10** | `1 − 3r/R` ≤ **0.90** | `r=3V/S` 内切球半径，`R` 外接球半径；V1.0 不再生成四面体网格 |

判定：所有单元无退化/翻转，且超阈值问题数 = 0 → `passed=true`；否则 issues 列出首项原因。阈值与判定记录：`TestCases/T-002_网格质量_1223.txt`。

## 6. 后续（V2.0 方向）

1. 弯头（90°/45°）、三通/支管、多弯头路径的 OCC 建模与 gmsh 四面体网格（需配合 `PVValidation` 恢复 PV-E008 与界面字段）。
2. BDF 续行/混合单元；C3D20 网格生成。
3. T-015 网格无关性：以本模块 h 口径复算 2/3/4 层径向网格应力收敛。
