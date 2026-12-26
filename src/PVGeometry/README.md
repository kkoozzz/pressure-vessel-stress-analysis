# PVGeometry —— 几何与网格（3 号，v0.6）

| 项 | 内容 |
|---|---|
| 模块目录 | `src/PVGeometry/`（一模块一目录） |
| 负责人 | 3 号（工程模型准备、几何建模与网格划分；质量职责：功能测试、边界值测试） |
| 关键类 | `PVModelBuilder` |
| 对应需求 | FR-01（参数化几何）、FR-02（模型导入）、FR-03（网格）、IH-01/02/05/06；接口见 `docs/接口规范.md` v1.0 §5.4、Q-09/Q-10 |
| 对外接口 | `build(D,t,L,bends)`、`buildBentPipe/buildTee/buildPipePath/buildPipeWithTee/buildBentTee`、`suggestParams(D,t,L,h)`、`mesh(params)`、`meshByGmsh(params)`、`meshBentHex(params)`、`importGeometry/importMeshInp/importMeshBdf`、`assessMeshQuality` |
| FastCAE 接入 | `FITK/`：`PVGeometryFITKComponent`、`OperatorPVGeometryBuild`（FITK 组件 + 动作操作器，动作名 `actionPVGeometryBuild`） |
| 模型样例 | `models/`（`.stp` / `.msh` / `.inp`，Git LFS） |
| 自测记录 | `tests/PVGeometry/unit-test-run.txt`、`tests/PVGeometry/fitk-mesh-test-run.txt`、`tests/T-002_网格质量_1223.txt` |

## 1. 版本能力

| 版本 | 能力 | 说明 |
|---|---|---|
| v0.1 | `build(D,t,L,bends)` + `suggestParams(h)` + `mesh()` | 直管结构化 **C3D8** 网格（48×3×10 等），右手系、面号按 CalculiX（内壁=面 6、端面=面 1/2）；`exportMeshInp()` 调试导出 |
| v0.1.1 | `exportModelInp()` | 对接 4 号 CalculiX adapter（`*INCLUDE`）的模型片段：`ELSET=ALL_ELEMENTS`、`NSET left_end/right_end`（每行 ≤16 个）、`*SURFACE, TYPE=ELEMENT, NAME=inner_wall` |
| v0.2 | `buildBentPipe(D,t,L1,angleDeg,Rb,L2)` + `meshByGmsh()` | **90°/45° 单弯头**：OCC 实体建模（直管+弯头+直管，中空）→ STEP → `gmsh.exe` 划分 **二阶四面体 C3D10**（或一阶 C3D4）→ 自动分类 `inner_faces`（S1..S4）、`left_end/right_end`（含 C3D10 中节点）、`end_faces` |
| v0.2 | 三通（支管）`buildTee(D,t,L1,L2,branchZ,Db,tb,Lb)` + `meshByGmsh()` | 主管沿 +Z（0..L1+L2）、支管沿 +X（0..Lb）在 z=branchZ 垂直引出；OCC 圆柱布尔并/差（等径/缩径支管，Db≤D，tb≤0 默认同主管）；C3D10/C3D4；输出 `inner_wall`/`left_end`/`right_end`/`branch_end` |
| v0.2 | 多弯头路径 `buildPipePath(D,t,items)` + `meshByGmsh()` | `PathItem`（直管 `length` / 弯头 `angleDeg` 45/90、`Rb`）；首尾须为直管、弯头不相邻、相邻直管自动合并；OCC 一条中心线扫掠外壁/内腔并 Cut → STEP → gmsh C3D10/C3D4 |
| v0.2 | FR-02 模型导入 | `importGeometry()`（STEP/IGES）、`importMeshInp()`（C3D4/C3D8/C3D10，回读面组/端集）、`importMeshBdf()`（GRID+CTETRA/CHEXA 单行） |
| **v0.3** | **Q-10 统一 `h` 口径 + 网格质量检查** | 直管 C3D8 的 `h` = **壁厚方向径向单元高度**（`0 < h ≤ t/2`，`suggestParams` 自动推导环/轴向密度，`≤5 万`单元）；弯头/三通/多弯头 gmsh 的 `h` 作**特征尺寸**（`hMm`/`hFeatureSize` 标志区分）；新增 `assessMeshQuality()`（Jacobian/体积、长宽比、Skewness 阈值见 §5） |
| **v0.6** | **V2.0 复核整改：C3D10 线性化 + 单弯头结构化 C3D8** | ① `meshByGmsh()` 二阶网格：gmsh `-order 2` 会把边中节点投影到 OCC 曲面（DN500 弯头 h=100 偏离直边中点最大 7.5mm，70/24248 子四面体体积为负 → CalculiX `e_c3d: nonpositive jacobian`），现按 Abaqus 顺序重排后把中节点坐标线性化到直边中点，C3D10 弯头/三通/组合均可用 `ccx` 求解；② 新增 `meshBentHex(params)`：单弯头沿中心线扫掠结构化 **C3D8** 六面体（环向 Nt、壁厚径向 Nr=4 层使 `t/Nr≤t/2`、入口固支端按 `0.3*sqrt(Rm*t)` 公比 1.2 渐变到 h、圆弧至少 24 段），界面默认单弯管与 FITK 操作器 kind=1 改用它，DN500 默认 h=100→50 网格无关性通过（12-25 当日 0.85%/2.19%；4 号逐面压力修正后最终 **0.02%/1.28%**，默认结果 **2.74 MPa / 0.2340 mm**） |
| **v0.5.1** | **FastCAE 网格视图接入（BDF 导出）** | 新增 `exportMeshBdf()`：导出固定 8 列 Nastran BDF（C3D8→CHEXA、C3D4/C3D10→CTETRA 一阶预览），FastCAE `Import Mesh` → `FITKRadiossMeshModel/FITKRadiossPart` → `GraphVTKObjectPartMesh` 三维网格显示；已在 AppRadioss 中实测显示组合网格（12720 节点/6336 单元，Part-1） |
| **v0.5** | **FastCAE / FITK 二次开发接入（几何 + 网格）** | 新增 `FITK/PVGeometryFITKComponent`（`FITKComponentInterface`，组件名 `PVGeometry`）与 `FITK/OperatorPVGeometryBuild`（`FITKActionOperator`，注册动作 `actionPVGeometryBuild`）：在 FastCAE 插件框架内调用 3 号建模内核；**几何**经 STEP 由 `FITKInterfaceGeometryFactory`（`FGTImport` 几何命令）写入 `FITKGeoCommandList`；**网格**由 `PVGeometryFITKMesh::toFITKMesh()` 转为 `Interface::FITKUnstructuredMesh`（C3D8→Hex8、C3D4→Tet4、C3D10→Tet10，保留节点/单元 ID）并存入 `PVGeometry` 组件数据对象 `"PVGeometryMesh"`；新增 `exportGeometryStep()` 统一 STEP 导出 |
| **v0.4** | **组合建模：同一根管同时含弯头（可多个）+ 支管（三通）** | `buildPipeWithTee(D,t,items,teeS,Db,tb,Lb)`：中心线路径（直管/弯头）的某个**直管段**上开孔引出支管（沿直管段右手法向，直管 +Z 时为 +X）；`buildBentTee(...)` 为单弯头+支管便捷入口；OCC 路径主管与支管布尔成中空实体 → STEP → gmsh C3D10/C3D4；自动识别 `inner_wall` / `left_end` / `right_end` / **`branch_end`**；铁律：支管只能开在直管段且距该段两端 ≥ Db/2（弯头处拒绝） |

校验口径：D∈[60,2000] mm、t∈[1,50] mm、t<D/2、L1/L2>0；t>D/20 仅告警（薄壁假设）；弯头角度仅 90°/45°，Rb 默认 1.5D、<1.0D 拒绝（PV-E008）、1.0D~1.5D 告警。

**尚未包含**：变径主管、斜支管；BDF 混合单元类型/续行；C3D20 网格生成（仅 INP 导入可按 20 节点解析）；多弯头路径/三通/弯头+支管组合默认仍为一阶 C3D4 四面体（单弯头已改为结构化 C3D8，三通/组合的网格无关性未单独验收）。

## 2. 文件

| 文件 | 说明 |
|---|---|
| `PVModelTypes.h` | `Segment`、`Fitting`、`MeshParams`（Q-10 `h` 口径）、`MeshData`（含 `hMm/hFeatureSize/elementType/innerFaces/endFaces`）、`MeshQualityReport`、`BuildResult` |
| `PVModelBuilder.h/.cpp` | 直管：校验、`suggestParams`、结构化 C3D8 `mesh()`、`exportMeshInp/exportModelInp/exportMeshBdf`、`exportGeometryStep()`、`assessMeshQuality()`（C3D8/C3D4/C3D10 质量指标） |
| `FITK/OperatorPVGeometryBuild.h/.cpp` | FastCAE 动作操作器：参数读取 → 调用 PVModelBuilder → gmsh/质量检查 → 导出模型片段与 STEP → 以 FastCAE `FGTImport` 几何命令写入 `FITKGeoCommandList`；结果 setArgs + 信号回传 |
| `FITK/PVGeometryFITKComponent.h/.cpp` | FastCAE 组件接口（组件名 `PVGeometry`），挂载到 ComponentFactory 后加载本模块操作器；组件持有 `PVGeometryMesh`（FITK 网格数据对象） |
| `FITK/PVGeometryFITKMesh.h/.cpp` | `PV::MeshData → Interface::FITKUnstructuredMesh` 转换（节点保留原 ID；C3D8→Hex8、C3D4→Tet4、C3D10→Tet10）；`storeInComponent()` 存入 FastCAE 组件数据对象 |
| `PVModelIO.cpp` | FR-02 导入：OCC `STEPControl_Reader`/`IGESControl_Reader` 几何读取与体积/面积度量；INP 网格解析；BDF 解析 |
| `PVModelPath.cpp` + `PVModelPathInternal.h` | 多弯头路径与组合建模：中心线 Wire 构建、`MakePipeShell` 扫掠、路径原语距离函数、`locateOnPath` 弧长定位、`writePathWithTeeStep`（路径+支管布尔）、`buildPipeWithTee/buildBentTee` |
| `PVModelBent.cpp` | OCC 扫掠实体、三通/组合布尔、调用 `gmsh.exe`（`484c34a` 起改用 `CreateProcessW` 并加固解析）、msh2 解析、C3D10 中节点按 Abaqus 顺序重排并线性化到直边中点（CalculiX `e_c3d` 要求）、边界分类（组合模型含 `branch_end`） |
| `PVGeometryPath.h` | `6ccd5ab` 集成收尾新增：非 ASCII 路径辅助（UTF-8→宽路径读写 `.inp/.bdf`，OCC STEP 先写 ASCII 临时文件再复制到目标） |
| `PVModelBentHex.cpp` | V2.0 新增：单弯头结构化 C3D8 六面体（中心线扫掠、壁厚径向多层、固支端渐变、圆弧≥24 段），面号 1/2 端面、3 内壁、6 外壁 |
| `tests/main.cpp` | 163 项断言（T-001/T-002 + v0.2 弯头/三通/多弯头路径 + v0.4 弯头+支管组合 + v0.5 STEP/BDF 导出 + v0.6 单弯头结构化六面体 + FR-02 导入 + 质量/边界验证） |
| `tests/fitk_mesh_test.cpp` | 14 项断言（PV::MeshData → FITKUnstructuredMesh：Hex8/Tet4/Tet10、节点/单元 ID 保留） |
| `CMakeLists.txt` | 纯 C++17 + OCC（`OCC_DIR` 默认 `E:/APPRadioss/Tools/Win64/OCC`）；测试程序 `PVGeometryTests`；`-DPV_FASTCAE_SOURCE_DIR=<FastCAE根目录>` 时额外编译 `PVGeometryFITK`（FITK 操作器/组件 OBJECT 库） |

## 3. 构建与运行

```powershell
cmake -S "src/PVGeometry" -B E:/PVGeometryBuild ^
  -G "Visual Studio 18 2026" -A x64 -T v143
cmake --build E:\PVGeometryBuild --config Release -- "-p:Utf8GlobalDisabled=true"
# 运行前把 E:\APPRadioss\Tools\Win64\OCC\bin 加入 PATH
cd E:\PVGeometryBuild\run
..\Release\PVGeometryTests.exe
```

- gmsh 路径默认 `E:/APPRadioss/FITK_Component/FITKGmshExeDriver/gmsh/gmsh.exe`，可用环境变量 `PV_GMSH_EXE` 覆盖；未找到 gmsh 时弯头网格测试记 FAIL（不静默跳过）。
- `-T v143` 用 MSVC 14.44 工具集；`-p:Utf8GlobalDisabled=true` 仅本机全局 `Directory.Build.props` 冲突时需要。

## 4. 实测记录（2026-12-25 V2.0 整改复测；2026-12-23 基线，MSVC 14.44 / CMake 4.3.1 / OCC 7.x / gmsh 4.5.4 / ccx 2.24）

**163/163 断言全 PASS**（`PVGeometryTests.exe`，原始输出见 `tests/PVGeometry/unit-test-run.txt`）；**`PVGeometryFITKMeshTests` 14/14 PASS**（`tests/PVGeometry/fitk-mesh-test-run.txt`）：

- 直管 T-001（D=1000,t=10,L=3000）：48×3×10 → 2112 节点 / 1440 单元；外径误差 ≤0.1%、体积 −0.29%、全部单元中心 Jacobian>0；`hMm=10/3=3.333mm`（=t/Nr，Q-10）；质量检查通过（最大长宽比 90.00 ≤200，退化单元 0）。
- T-002 / **Q-10 边界**：直管 `suggestParams(508,10,50000,20)` 返回 `valid=false`（h=20>t/2=5）；`h=5mm` → `radialLayers=2`、环/轴向自动推导、≤50000 单元、C3D8 生成成功且 `hMm=5`；`h=2.5mm` → `radialLayers=4`；`mesh()` 拒绝直管 h=20（PV-E001）与径向实际高度 5mm > 目标 h=2mm。
- **弯头 gmsh T-002**（D=100,t=5,L1=150,90°,Rb=150,L2=150，**h=20mm 特征尺寸**）：C3D10 **6609 节点 / 3273 单元**；体积与解析偏差 <3%；最大长宽比 4.833、最大 Skewness 0.8503、最小 Jacobian 205.5、退化单元 0 → 质量通过。加密对比 h=10mm：12106 单元、长宽比 2.648、Skewness 0.6992 → 通过（详见 `tests/T-002_网格质量_1223.txt`）。
- 弯头一阶 C3D4（h=10）：12106 单元，质量通过（长宽比 2.648、Skewness 0.6992）。
- **V2.0 整改① C3D10 中节点线性化（2026-12-25）**：DN500 单弯头（D=508,t=10,L=5000,Rb=762）h=100 gmsh C3D10 中节点偏离直边中点最大 7.51mm、70/24248 个子四面体体积为负 → `ccx` 报 `*ERROR in e_c3d: nonpositive jacobian`；线性化后偏离 0、子四面体全正，`ccx 2.24` 求解 exit=0。单弯头/三通/组合小模型（D=100,t=5）C3D10 经 4 号 adapter + ccx 均 exit=0；测试 `midOk` 改为全部单元中节点严格位于直边中点（1e-18 相对误差）。
- **V2.0 整改② 单弯头结构化 C3D8 `meshBentHex`（2026-12-25）**：测试样例 D=100,t=5,L1=150,90°,Rb=150,L2=150,h=20 → 环向 32 × 径向 4 层 × 轴向 44 站，**5632 单元 / 7200 节点**，最大长宽比 16.00、最小 Jacobian 6.43、退化 0 → 质量通过；导出/回读一致。DN500 默认单弯管（D=508,t=10,L=5000,Rb=762,h=100 界面默认）h=100：11040 节点/8704 单元、max σ_vm=2.70 MPa（有效区 2.18）、max|u|=0.2293 mm；h=50：16640 节点/13184 单元、max σ_vm=2.72 MPa（有效区 2.23）、max|u|=0.2328 mm；相对差全局 **0.85%**、有效区 **2.19%**（判据 ≤5%）→ **网格无关性通过**（PVUI 默认单弯管离屏自测 `PV_SELFTEST_INDEP=1` exit=0；详见 `tests/V2.0_3号整改_C3D10与网格无关性_20261225.md`）。**最终口径（4 号逐面压力修正 `b3f75a8`/`dc6ea33` 后）**：默认单弯管 max σ_vm=**2.74 MPa**、max\|u\|=**0.2340 mm**，h=100→50 相对差全局 **0.02%**、有效区 **1.28%**，网格仍为 11040 节点/8704 单元。
- **v2.0.1 集成收尾（他人合入，3 号复测）**：`PVGeometryPath.h`（`6ccd5ab`）适配非 ASCII 路径（OCC STEP 经 ASCII 临时文件转存），`484c34a` gmsh 启动改 `CreateProcessW` 并加固解析，`5a23f65` 将 `fitk_mesh_test.cpp` 硬编码 gmsh 路径改为优先读 `PV_GMSH_EXE`；2026-12-26 基于 `develop` `aa7479c` 重编复测 `PVGeometryTests` **163/163**、`PVGeometryFITKMeshTests` **14/14**。
- 非法输入：角度 30°、Rb=0.8D 拒绝；1.2D 告警；弯头模型误用 `mesh()` 被拒（提示用 `meshByGmsh`）。
- 三通（D=100,t=5,L1=150,L2=150,branchZ=150,Db=100,tb=5,Lb=100,h=22）：C3D10（中节点已线性化）；`inner_faces/left_end/right_end/branch_end` 非空；包围盒 x[−50,100] y[−50,50] z[0,300] 精确；网格体积与 OCC 实体偏差 <4%；`exportModelInp` 含 `branch_end`；`pipe_tee_model_demo.inp` 经 4 号 adapter + ccx 2.24 实跑成功。
- 多弯头路径（D=100,t=5；120→90°→100→45°→120，h=20）：C3D10；OCC 实体体积与解析 <0.5%；网格体积偏差 <4%；导出/回读一致；非法路径均被拒。
- FR-02 导入：直管 C3D8 回读 2112/1440、480 内壁面、192+192 端节点集；弯头 C3D10 回读与导出前一致；STEP 体积 <0.1%；BDF 单四面体、IGES 盒面积 2200 精确；缺失文件被拒。
- **v0.5 STEP 导出与 FastCAE 接入**：直管 `exportGeometryStep()` 输出 STEP 回读 solids=1、体积与解析偏差 <0.01%；`-DPV_FASTCAE_SOURCE_DIR=E:/APPRadioss` 配置后 `PVGeometryFITK`（FITK 组件/操作器）用真实 FastCAE/FITK 头文件编译通过（`PVGeometryFITK.vcxproj -> PVGeometryFITK.lib`），详见 `tests/T-001_FastCAE接入_1223.txt`。
- **v0.5.1 FastCAE 网格视图**：`exportMeshBdf()` 导出固定 8 列 BDF（`BEGIN BULK/GRID/CTETRA|CHEXA/ENDDATA`）；FastCAE AppRadioss `Import Mesh` 实测导入组合网格（12720 节点/6336 单元 → `Part-1` 表面网格显示），截图 `fastcae_mesh_showcase.png`；详见 `tests/T-001_FastCAE接入_1223.txt`。
- **v0.4 弯头+支管组合**（`buildBentTee(100,5,200,90°,150,150, teeS=80, Db=60,tb=5,Lb=100)`）：OCC 实体 solids=1 有效；gmsh C3D10（h=15mm 特征尺寸）**12720 节点/6336 单元**，包围盒 x[−50,300] y[−50,50] z[0,400] 精确；`inner_faces/left_end/right_end/branch_end` 全非空；最大长宽比 3.519、Skewness 0.8245、最小 Jacobian 142.5、退化单元 0 → 质量通过；网格体积与 OCC 实体偏差 <5%；导出 `pipe_combined_model_demo.inp` 含 `branch_end` 与 `inner_wall`；多弯头路径+第二直管段开孔亦通过参数校验（详见 `tests/T-002_组合建模_1223.txt`）。

**与 4 号 adapter 联调**（`feature/solve-calculix`，`ccx.exe` 2.24）：直管模型片段 `Models/pipe_D508_t10_L3000.inp` 实跑成功；中截面内壁 σθ 100.33 / 95.34 MPa（Lamé 99.64 / 95.64，偏差 ≤0.6%），max|u| = 0.197 mm。注：4 号原型解析 bug 见 PR #5 评论（与本网格无关）。

## 5. 网格质量判定标准（供 6 号后处理与测试引用）

`assessMeshQuality()` 输出 `MeshQualityReport`（`elementCount/degenerate/minVolume/maxVolume/maxAspectRatio/maxSkewness/minJacobian/issues/passed`）：

| 单元类型 | Jacobian / 体积（硬条件） | 长宽比阈值 | Skewness 阈值 | 说明 |
|---|---|---|---|---|
| C3D10 / C3D4（gmsh 四面体） | 顶点 Jacobian `6V > 0`，无翻转/退化单元 | 顶点边 max/min ≤ **20**（V2.0 硬门槛复核） | `1 − 3r/R` ≤ **0.9999**（V2.0：近退化判据；默认弯管 h=100 实测 Skewness 0.9976） | `r=3V/S` 内切球半径，`R` 外接球半径 | 
| C3D8（结构化直管 / 单弯头六面体） | 中心 Jacobian > 0，6 分四面体体积和 > 0 | 12 条边 max/min ≤ **200** | 不适用（记 0） | 长管轴向/径向比可到 90（T-001 网格），单弯头 h=100 最大长宽比 48.09、h=50 为 26.59（轴向特征尺寸/径向 2.5mm），故阈值 200 |

判定：所有单元无退化/翻转，且超阈值问题数 = 0 → `passed=true`；否则 issues 列出首项原因。阈值与判定记录：`tests/T-002_网格质量_1223.txt`。

## 6. FastCAE / FITK 二次开发接入（3 号）

建模内核在 FastCAE 插件框架内运行，不再只是"借用 FastCAE 目录里的 OCC/gmsh"：

1. **组件注册**：`PVFITK::PVGeometryFITKComponent`（`AppFrame::FITKComponentInterface`，组件名 `PVGeometry`）加入 FastCAE `ComponentFactory` 组件列表（与 `OpersModelInterface` 同层）。
2. **动作操作器**：`PVFITK::OperatorPVGeometryBuild`（`Core::FITKActionOperator`）通过 `Register2FITKOperatorRepo(actionPVGeometryBuild, ...)` 注入 `FITKOperatorRepo`；FastCAE Ribbon/菜单或 2 号工作台用 `FITKOPERREPO->getOperator("actionPVGeometryBuild")` 获取，`setArgs(...)` 后 `execProfession()`。
3. **建模接口（几何）**：操作器调用 `PV::PVModelBuilder`（直管/弯头/三通/多弯头/弯头+支管组合）→ `exportGeometryStep()` 生成中空 STEP → 通过 `Interface::FITKInterfaceGeometryFactory` 创建 `FITKAbsGeoImportBase`（`FGTImport`）几何命令，`FITKGeoCommandList::addAndUpdate()` 写入 FastCAE 几何数据管理器，由 FastCAE 视图/树管理显示。
4. **网格接口（FITK 网格数据）**：同一操作器把生成的 `PV::MeshData` 转为 `Interface::FITKUnstructuredMesh`（节点按原 ID 加入，单元用 `FITKElementFactory` 创建 Hex8/Tet4/Tet10，单元连接/编号保留），存入 `PVGeometry` 组件数据对象 `"PVGeometryMesh"`，并通过 `setArgs("fitkMesh", ...)` 回传指针；不再只是导出 INP。直管 C3D8 → `Hex8`（2112 节点/1440 单元），弯头 gmsh C3D10 → `Tet10`，三通/组合/路径同理。
5. **网格视图（FastCAE 现有主程序）**：操作器同时写固定 8 列 Nastran BDF（`modelBdfPath`，结果字段同名）；FastCAE AppRadioss 通过 `Import Mesh` → `FITKNastranBDFIO` → `Radioss::FITKRadiossMeshModel/FITKRadiossPart` → `GraphVTKObjectPartMesh` 显示网格（已实测 Part-1 表面网格，截图 `fastcae_mesh_showcase.png`）。通用 PV 宿主若要直接渲染 FITK 数据对象，可按 `FITKUnstructuredMeshVTK → GraphVTKViewAdaptor → GraphVTKObjectModelBase → GraphModelProvider/GraphPreprocess.updateGraph` 增加适配器（见 README 说明）。
6. **结果回传**：操作器 `setArgs("result", QJsonObject)` 并 `emit operatorAbstractSig2(...)`，包含 `nodeCount/elementCount/elementType/hMm/qualityPassed/maxAspectRatio/maxSkewness/modelInpPath/geometryStepPath/fastcaeGeometryRegistered/fitkMeshCreated/fastcaeMeshRegistered/fitkMeshName/fitkMeshNodeCount/fitkMeshElementCount/fitkMeshElementType`。

操作器参数（`setArgs`）：

| 参数 | 类型 | 说明 |
|---|---|---|
| `kind` | int | 0 直管、1 单弯头、2 三通、3 单弯头+支管、4 多弯头路径、5 路径+支管 |
| `D`, `t`, `L` | double | 外径/壁厚/直管长（mm） |
| `L1`, `L2`, `angleDeg`, `Rb` | double | 弯头/三通/组合的直管段与弯头参数 |
| `branchZ`, `Db`, `tb`, `Lb` | double | 三通支管位置/外径/壁厚/长度 |
| `teeS` | double | 组合建模支管中心沿中心线弧长（mm，须在直管段且距段端 ≥Db/2） |
| `pathItems` | QVariantList of QVariantMap | 多弯头路径项（`isBend/length/angleDeg/Rb`） |
| `h` | double | Q-10：直管=径向高度（默认 t/2，0<h≤t/2）；gmsh=特征尺寸（>0） |
| `secondOrder` | bool | gmsh 网格（kind=2~5）true=C3D10，false=C3D4；kind=1 单弯头固定为结构化 C3D8（`meshBentHex`，不使用 gmsh，本参数忽略） |
| `workDir`, `gmshExe`, `modelInpPath`, `geometryStepPath` | QString | 工作目录/输出路径；`gmshExe` 空时按 §7 自动查找 |
| `registerFastCAEGeometry` | bool | 默认 true：写入 FastCAE 几何命令管理器 |

宿主接入方式（2 号/7 号）：

```cmake
# 顶层总装（ASCII 路径）增加可选参数：
cmake -S ... -DPV_FASTCAE_SOURCE_DIR=<FastCAE 应用根目录，如 E:/APPRadioss>
# 将 PVGeometryFITK OBJECT 库链接进 FastCAE 应用/操作器组件，并在 ComponentFactory 中：
componentList << new PVFITK::PVGeometryFITKComponent;
```

验证：`-DPV_FASTCAE_SOURCE_DIR=E:/APPRadioss` 时 `PVGeometryFITK` 用真实 FastCAE/FITK 头文件编译通过；`PVGeometryFITKMeshTests` 运行测试 **14/14 PASS**（真实直管 C3D8→FITK Hex8 2112/1440、gmsh 弯头 C3D10→FITK Tet10 数量/类型一致、节点/单元 ID 与连接保留；详见 `tests/T-001_FastCAE接入_1223.txt`）。未设置该变量时仅构建独立模块与 163 项测试，不影响原有构建。

## 7. gmsh 运行时分发约定（3 号，2026-12-23 议定）

**结论：不随包内置**（gmsh 4.5.4 约 265 MB，超 GitHub 仓库/发布包体积预算，且与仓库 LFS 策略冲突）。采用「本机路径或单独下载」：

1. 优先读环境变量 `PV_GMSH_EXE`（调用方显式传入 `meshByGmsh(..., gmshExe)` 的路径最优先）；
2. 其次找应用目录 `Tools/gmsh/gmsh.exe`（发布包可让用户把单独下载的 gmsh 解压到此）；
3. 再回退本机常见路径（`E:/APPRadioss/FITK_Component/FITKGmshExeDriver/gmsh/gmsh.exe`、`D:/FastCAETools/Win64/gmsh/gmsh.exe`、`C:/Program Files/gmsh/bin/gmsh.exe`）。
4. `V1.1_版本说明.md`/发布说明中给出 gmsh 4.5.4 官方下载地址与 SHA256；未找到 gmsh 时 `meshByGmsh` 明确报错并提示配置 `PV_GMSH_EXE`，不静默失败。
5. 无 gmsh 时用户仍可用直管 C3D8 建模/网格（不依赖 gmsh）；弯头/三通/组合模型需要 gmsh。

## 8. 后续（v0.4+）

1. 变径主管、斜支管（当前组合支管为直交 90°、Db≤D）。
2. BDF 续行/混合单元；C3D20 网格生成。
3. 与 4 号 `InpWriter` 对接 `elementType=C3D10` 的 `*DLOAD` / 面号（S1..S4）。
4. T-015 网格无关性：单弯头结构化 C3D8 已通过 h=100→50 对照（4 号逐面压力修正后全局差 0.02%、有效区 1.28%；修正前为 0.85%/2.19%）；多弯头路径/三通/弯头+支管组合后续可复用壁厚结构化网格或二阶单元做同样对照。
