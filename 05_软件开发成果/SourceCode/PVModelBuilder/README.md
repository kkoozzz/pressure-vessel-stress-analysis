# PVModelBuilder —— 参数化管道建模与网格划分（3 号，初版 v0.1）

对应分工：**3 号 —— 工程模型准备、几何建模与网格划分**；质量职责：功能测试、边界值测试。
对应需求：FR-01（参数化几何）、FR-03（网格）、IH-01/02/05/06；接口见 `docs/接口规范.md` v0.3 §5.4。
设计说明落点：`PVModelBuilder::build(D,t,L,bends)` / `mesh(h)`（《设计说明》§2.2）。

## 1. 本版做了什么

| 能力 | 说明 |
|---|---|
| 几何参数校验 `build()` | D∈[60,2000] mm、t∈[1,50] mm、t<D/2、L>0；t>D/20 仅告警（薄壁假设）；弯头默认 Rb=1.5D 长半径，Rb<1.0D 拒绝（PV-E008）、1.0D≤Rb<1.5D 告警；登记 `SEGMENT` / `FITTING` |
| 网格参数推导 `suggestParams()` | 由目标尺寸 `h` 推 `circumDiv / radialLayers / axialDiv`：径向层数 ≥2，总单元 ≤50 000（NF-01 上限自动缩减轴向/环向） |
| 直管网格 `mesh()` | 结构化六面体 **C3D8**：节点按 `(z 层, 径向层, 环向)` 编号（1 起）；右手系节点序；输出 `/mesh` 所需全部数据：`nodes/node_ids/elements/element_ids` + 面组 `inner_faces`（面 6 内壁）、`end_faces`（面 1/2 管端） |
| 调试导出 `exportMeshInp()` | 只写 `*NODE` / `*ELEMENT`（完整 `.inp` 的材料/载荷/步由 4 号 `InpWriter` 生成） |
| 模型片段导出 `exportModelInp()` | 对接 4 号 CalculiX adapter（`*INCLUDE` 读取）：`*ELEMENT, ELSET=ALL_ELEMENTS`、`*NSET left_end/right_end`、`*SURFACE, TYPE=ELEMENT, NAME=inner_wall`（`elem, S6` 内壁面） |

**简化与待办（v0.2）**：弯头（90°/45°）/ 支管实体建模（OCC）与 **Gmsh** 调用尚未实现；多段 `SEGMENT` 暂拒绝（只支持单段直管）；FR-02 模型导入（STEP/IGES/BDF/INP）不在本模块 v0.1。

## 2. 文件

| 文件 | 说明 |
|---|---|
| `PVModelTypes.h` | `Segment`、`Fitting`、`MeshParams`、`MeshData`、`BuildResult` |
| `PVModelBuilder.h/.cpp` | 校验、参数推导、C3D8 网格生成、mesh-only `.inp` 导出 |
| `tests/main.cpp` | 39 项断言：T-001 几何/网格尺寸与体积、Jacobian>0、面组有效、h=20/5 参数推导、非法输入与告警、弯头边界、模型片段内容检查 |
| `CMakeLists.txt` | 纯 C++17 静态库 + 测试，无 Qt/第三方依赖 |

## 3. 构建与运行

```powershell
cmake -S "05_软件开发成果\SourceCode\PVModelBuilder" -B E:\PVModelBuilderBuild `
  -G "Visual Studio 18 2026" -A x64 -T v143
cmake --build E:\PVModelBuilderBuild --config Release -- "-p:Utf8GlobalDisabled=true"
cd E:\PVModelBuilderBuild\run; ..\Release\PVModelBuilderTests.exe
```

> 说明：`-T v143` 用 MSVC 14.44 工具集（与小组既有环境一致）；`-p:Utf8GlobalDisabled=true` 仅本机全局 `Directory.Build.props` 冲突时需要。

## 4. 实测记录（2026-12-22，本机 MSVC 14.44 / CMake 4.3.1）

- **39/39 断言全 PASS**（`PVModelBuilderTests.exe`）：
  - T-001（D=1000, t=10, L=3000）：48×3×10 → 节点 2112、单元 1440、内壁面 480、端面 288；外径误差 ≤0.1%、壁厚 10 mm、长 3000 mm；体积与解析体积偏差 −0.29%（48 边形近似圆）；全部单元体积 >0、中心 Jacobian det >0。
  - T-002（DN500, L=50 m）：h=20 mm → 径向 2 层、单元 ≤50 000；h=5 mm 自动限幅后仍满足径向 ≥2 与 ≤50 000。
  - DN500 短管 48×3×10 = 2112 节点 / 1440 单元，与 CalculiX 2.24 实测通过的网格拓扑一致（内壁面 = 面 6）；`pipe_mesh_demo.inp` 148 KB 导出成功。
  - 非法输入：D=50、t=0.5、t=60、t≥D/2、L=0 全部拒绝；t=30（>D/20）告警不阻断；弯头 Rb=0.8D 拒绝、1.2D 告警、默认 1.5D 通过；径向 1 层 / 环向 8 段拒绝。
  - 模型片段 `pipe_model_demo.inp`（155 KB）含 `ELSET=ALL_ELEMENTS`、`NSET left_end/right_end`、`SURFACE inner_wall`（`1, S6`），满足 4 号 adapter 的 `*INCLUDE` 契约。

### 4.1 与 4 号 adapter 联调（2026-12-22，`origin/feature/solve-calculix` @ `67fe49d`）

用 `exportModelInp()` 生成的 `pipe_model.inp` + 4 号 `calculix_solver.py`（配置 D=508/t=10/L=3000、p=4 MPa）+ `ccx.exe` 2.24 实跑成功（`pipe_pressure.frd` 794 KB）。用本项目可信解析读真实 `.frd` 中截面（z=1500，周向平均）：

| 量 | 实跑结果 | 对照 |
|---|---|---|
| σθ 内壁 / 外壁 | **100.33 / 95.34 MPa** | Lamé 99.64 / 95.64（+0.7% / −0.3%） |
| σz | 27.8 MPa | 4 号当前 deck 两端 `uz=0`（平面应变型约束）≈ ν(σθ+σr)≈29；非闭口端 47.8 |
| ur 外壁 | 0.106 mm | Lamé 闭口 0.0983；两端约束下偏大合理 |
| max 位移 | 0.197 mm | — |

> 4 号 adapter 自报 `hoop 26.29 / axial 5.13 / max_vm 19.22 / max_disp 3630 mm` 与真实结果不符：`parse_calculix_results()` 取 `.dat` 第一条数据行（1 号单元第 1 积分点，位于左端全固定处）并把 `max/min(abs(法向分量))` 当 hoop/axial；位移分支误读。已在 PR #5 留言说明，网格与面组本身工作正常。

## 5. 后续（v0.2 / D3 前）

1. 与 2 号确认 PVUI 第 1 页补弯头角度/R_b、支管字段（接口规范 Q-09）；与 4 号确认 `/mesh` + 面组 → `InpWriter` 分工（Q-06）。
2. 弯头/支管：OCC 建模（`FITKGeoCompOCC` 或 `Tools/Win64/OCC`）+ Gmsh（`FITK_Component/FITKGmshExeDriver/gmsh/gmsh.exe`）划分，保持 `/mesh` 与面组接口不变。
3. Q-10（IH-06 的 `h ≤ min(t)/2` 与 T-002 的 h=20 mm 冲突）待与 1 号/4 号定口径后调整 `suggestParams`。
