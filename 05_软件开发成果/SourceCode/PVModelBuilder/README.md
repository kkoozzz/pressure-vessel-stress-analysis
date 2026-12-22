# PVModelBuilder —— 参数化管道建模与网格划分（3 号，v0.2）

对应分工：**3 号 —— 工程模型准备、几何建模与网格划分**；质量职责：功能测试、边界值测试。
对应需求：FR-01（参数化几何）、FR-03（网格）、IH-01/02/05/06；接口见 `docs/接口规范.md` v0.3 §5.4。
设计说明落点：`PVModelBuilder::build(D,t,L,bends)` / `mesh(h)`（《设计说明》§2.2）。

## 1. 版本能力

| 版本 | 能力 | 说明 |
|---|---|---|
| v0.1 | `build(D,t,L,bends)` + `suggestParams(h)` + `mesh()` | 直管结构化 **C3D8** 网格（48×3×10 等），右手系、面号按 CalculiX（内壁=面 6、端面=面 1/2）；`exportMeshInp()` 调试导出 |
| v0.1.1 | `exportModelInp()` | 对接 4 号 CalculiX adapter（`*INCLUDE`）的模型片段：`ELSET=ALL_ELEMENTS`、`NSET left_end/right_end`（每行 ≤16 个）、`*SURFACE, TYPE=ELEMENT, NAME=inner_wall` |
| **v0.2** | **`buildBentPipe(D,t,L1,angleDeg,Rb,L2)` + `meshByGmsh()`** | **90°/45° 单弯头**：OCC 实体建模（直管+弯头+直管，中空）→ STEP → `gmsh.exe` 划分 **二阶四面体 C3D10**（或一阶 C3D4）→ 自动分类 `inner_faces`（S1..S4）、`left_end/right_end`（含 C3D10 中节点）、`end_faces`；`exportModelInp()` 支持 C3D10 |
| **v0.2** | **三通（支管）**：`buildTee(D,t,L1,L2,branchZ,Db,tb,Lb)` + `meshByGmsh()` | 主管沿 +Z（0..L1+L2）、支管沿 +X（0..Lb）在 z=branchZ 垂直引出；OCC 圆柱布尔并/差（等径/缩径支管，Db≤D，tb≤0 默认同主管）；gmsh C3D10/C3D4；自动分类 `inner_wall`/`left_end`/`right_end`/**`branch_end`**；`exportModelInp` 输出 `*NSET branch_end` |
| **v0.2** | **多弯头路径**：`buildPipePath(D,t,items)` + `meshByGmsh()` | `PathItem` 列表（直管 `length` / 弯头 `angleDeg` 45/90、`Rb`，0→1.5D）；首尾须为直管、弯头不相邻、相邻直管自动合并；OCC 一条中心线（线+弧）扫掠外壁/内腔并 Cut → STEP → gmsh C3D10/C3D4；按到路径（线/弧）距离分内/外壁，端面 → `left_end`/`right_end` |
| **v0.2** | **FR-02 模型导入**：`importGeometry()` / `importMeshInp()` / `importMeshBdf()` | STEP/IGES（OCC 读取：实体/面/边/点数量、体积、表面积、有效性；IGES 无实体拓扑按曲面片给出面数与面积）；INP 网格（C3D4/C3D8/C3D10，回读 `inner_wall` 面组与 `left_end/right_end` 节点集）；BDF 网格（`GRID` + `CTETRA`/`CHEXA`，自由格式单行） |

校验口径：D∈[60,2000] mm、t∈[1,50] mm、t<D/2、L1/L2>0；t>D/20 仅告警（薄壁假设）；弯头角度仅 90°/45°，Rb 默认 1.5D、<1.0D 拒绝（PV-E008）、1.0D~1.5D 告警。

**尚未包含**：变径主管、斜支管；BDF 混合单元类型/续行；C3D20 网格生成（仅 INP 导入可按 20 节点解析）；C3D10 与 4 号 `InpWriter` 的正式对接（模型片段已可用）；Q-09/Q-10 待确认后调整。

## 2. 文件

| 文件 | 说明 |
|---|---|
| `PVModelTypes.h` | `Segment`、`Fitting`、`MeshParams`、`MeshData`（含 `elementType/nodesPerElement/innerFaces/endFaces/leftEndNodes/rightEndNodes`）、`BuildResult` |
| `PVModelBuilder.h/.cpp` | 直管：校验、`suggestParams`、结构化 C3D8 `mesh()`、`exportMeshInp/exportModelInp`（通用化：支持 C3D8/C3D4/C3D10） |
| `PVModelIO.cpp` | FR-02 导入：OCC `STEPControl_Reader`/`IGESControl_Reader` 几何读取与体积/面积度量；INP 网格解析（节点/单元/面组/节点集）；BDF 解析（GRID/CTETRA/CHEXA） |
| `PVModelPath.cpp` + `PVModelPathInternal.h` | 多弯头路径：中心线 Wire 构建、`MakePipeShell` 扫掠、路径原语（线段/圆弧）距离函数、边界分类 |
| `PVModelBent.cpp` | v0.2：OCC 扫掠实体（`BRepOffsetAPI_MakePipeShell` 外壁/内腔 + `BRepAlgoAPI_Cut` + STEP 写出）、三通（`MakeCylinder` + `BRepAlgoAPI_Fuse`/`Cut`）、`_wspawnv` 调 `gmsh.exe`、解析 msh2、C3D10 中节点按 Abaqus 顺序自动重排、边界分类（端面平面判定 + 到中心线/轴线距离分内/外壁，三通三端面集） |
| `tests/main.cpp` | 114 项断言（T-001/T-002 直管 + v0.2 弯头/三通/多弯头路径 + FR-02 导入） |
| `CMakeLists.txt` | 纯 C++17 + OCC（`OCC_DIR` 默认 `E:/APPRadioss/Tools/Win64/OCC`）；测试运行需把 OCC `bin` 加入 PATH |

## 3. 构建与运行

```powershell
cmake -S "05_软件开发成果\SourceCode\PVModelBuilder" -B E:\PVModelBuilderBuild ^
  -G "Visual Studio 18 2026" -A x64 -T v143
cmake --build E:\PVModelBuilderBuild --config Release -- "-p:Utf8GlobalDisabled=true"
# 运行前把 E:\APPRadioss\Tools\Win64\OCC\bin 加入 PATH
cd E:\PVModelBuilderBuild\run
..\Release\PVModelBuilderTests.exe
```

- gmsh 路径默认 `E:/APPRadioss/FITK_Component/FITKGmshExeDriver/gmsh/gmsh.exe`，可用环境变量 `PV_GMSH_EXE` 覆盖；未找到 gmsh 时弯头网格测试记 FAIL（不静默跳过）。
- 说明：`-T v143` 用 MSVC 14.44 工具集；`-p:Utf8GlobalDisabled=true` 仅本机全局 `Directory.Build.props` 冲突时需要。

## 4. 实测记录（2026-12-22，MSVC 14.44 / CMake 4.3.1 / OCC 7.x / gmsh 4.5.4 / ccx 2.24）

**114/114 断言全 PASS**（`PVModelBuilderTests.exe`）：
- 直管 T-001（D=1000,t=10,L=3000）：48×3×10 → 2112 节点 / 1440 单元；外径误差 ≤0.1%、体积 −0.29%、全部单元中心 Jacobian>0；T-002（DN500,L=50m）h=20/5 推导满足径向 ≥2、≤50 000 单元；DN500 48×3×10 与 CalculiX 实测网格一致。
- **v0.2 弯头**（D=100,t=5,L1=150,90°,Rb=150,L2=150,h=18）：C3D10 **7987 节点 / 3964 单元**；包围盒 x[−50,300] y[−50,50] z[0,350] 精确；四面体体积和与解析 `π(Ro²−Ri²)(L1+Rb·π/2+L2)` 偏差 **<3%**；内壁面 `inner_faces` 面号 1..4 合法；`left_end/right_end` 非空；C3D10 中节点次序（5:1-2 … 10:3-4）与 Abaqus 一致（曲面边偏差 ≤12% 边长）；`exportModelInp` 生成 `pipe_bend_model_demo.inp` 含 `TYPE=C3D10 ELSET=ALL_ELEMENTS` 与 `inner_wall`（S1..S4）；一阶 C3D4 网格同样通过。
- 非法输入：角度 30°、Rb=0.8D 拒绝；1.2D 告警；弯头模型误用 `mesh()` 被拒（提示用 `meshByGmsh`）。
- **v0.2 三通**（D=100,t=5,L1=150,L2=150,branchZ=150,Db=100,tb=5,Lb=100,h=22 与缩径 Db=60）：OCC 布尔体 solids=1 有效；C3D10 网格 `inner_faces/left_end/right_end/branch_end` 非空；包围盒 x[−50,100] y[−50,50] z[0,300] 精确；全部四面体体积为正；网格体积与 OCC 实体体积偏差 <4%；非法（branchZ 距端部过近、Db>D、tb≥Db/2）被拒；`exportModelInp` 含 `branch_end`；`pipe_tee_model_demo.inp` 经 4 号 adapter + ccx 2.24 实跑成功（`.frd` 1.34 MB）。
- **v0.2 多弯头路径**（D=100,t=5；直管120→弯头90°(Rb=150)→直管100→弯头45°(Rb=150)→直管120，h=20）：C3D10 网格生成成功、sets 非空；四面体体积全正；网格体积与解析 `π(Ro²−Ri²)·总中心线长` 偏差 <4%；OCC 实体体积与解析偏差 **<0.5%**；`pipe_path_model_demo.inp` 导出并回读一致；首/尾为弯头、弯头相邻、30°、Rb=0.8D、零长直管均被拒；相邻直管 60+60 自动合并为 120。
- **FR-02 导入**：`pipe_model_demo.inp`（C3D8 直管）回读 2112 节点/1440 单元、480 内壁面、192+192 端节点集与原网格一致；`pipe_bend_model_demo.inp`（C3D10 弯头）回读单元/节点/面组/节点集与原网格一致；`pipe_bend_work/pipe_bend.step` 导入 solids=1、valid、体积与解析偏差 <0.1%；Nastran `BDF`（GRID+CTETRA）导入通过；IGES（10×20×30 盒，OCC 写出后回读）faces≥6、面积 2200 精确；缺失文件均被拒绝。

**与 4 号 adapter 联调**（`feature/solve-calculix`）：`pipe_bend_model_demo.inp` 作为 `model_file` + `calculix_solver.py` + `ccx.exe` 2.24 实跑成功（`.frd` 2.9 MB）；直管段中部内壁 σθ = **19.05 MPa**（薄壁 2·100/(2·5)=20 MPa，−4.8%），max|u| = 0.218 mm。注：4 号原型结果解析 bug 见 PR #5 评论（与本网格无关）。

## 5. 后续（v0.3）

1. 变径主管、斜支管（当前等径/缩径直交三通）。
2. BDF 续行/混合单元；C3D20 网格生成（当前二阶仅 C3D10）。
3. Q-10 定口径后统一 `h` 语义（T-002 要求二阶四面体：本模块 `-order 2` 默认即 C3D10）。
4. 与 4 号 `InpWriter` 对接 `elementType=C3D10` 的 `*DLOAD` / 面号（S1..S4）。
