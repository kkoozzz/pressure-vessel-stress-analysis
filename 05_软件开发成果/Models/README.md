# CalculiX 模型接口与来源

`pipe_dn500_508x10_L3000.inp` 来自 3 号同学 XMF 的提交 `f066a5ba9c1c1f23e390b9d545a69a4f8d1df6b1`，由 `PVModelBuilder::exportModelInp()` 导出。本分支通过 `cherry-pick -x` 引入并保留原作者，模型贡献归成员 3。

外径 508 mm、壁厚 10 mm、长度 3000 mm，轴为全局 +Z，起点为原点。网格包含 2112 节点、1440 个 C3D8 单元，环向 48、径向 3、轴向 10。

| 集合 | 类型 | 用途 |
|---|---|---|
| `ALL_ELEMENTS` | 单元集合 | 全部实体单元，材料截面与应力输出 |
| `inner_wall` | 单元面集合 | 内壁 S6，共 480 面 |
| `left_end` | 节点集合 | z=0，共 192 节点 |
| `right_end` | 节点集合 | z=3000，共 192 节点 |

输入片段必须自包含，节点、单元和集合引用完整。不能直接将 Gmsh MSH、STEP 或 IGES 作为 CalculiX 模型片段使用。直管基准自动识别 C3D8 环形端面，其他模型使用配置约束，尚无自动闭口载荷或数值验收。

可运行配置与边界条件见 [DN500 配置](../../TestCases/CalculiX/dn500_closed_end.json)和[求解器说明](../../SourceCode/OperatorsModel/README.md)。


## 3 号样例文件（按文件夹表命名）

| 文件 | 说明 |
|---|---|
| `pipe_D508_t10_L3000.inp` | DN500 直管模型片段（D=508,t=10,L=3000，C3D8 48×3×10），与 `CalculiX/pipe_dn500_508x10_L3000.inp` 为同一网格，供 4 号求解兼容保留旧路径 |
| `pipe_bend_D100_t5_90deg_h20.stp` | 90° 单弯头 OCC 实体（D=100,t=5,L1=150,Rb=150,L2=150），T-002 几何 |
| `pipe_bend_D100_t5_90deg_h20.msh` | 上述弯头 gmsh 4.5.4 C3D10 网格（h=20mm 特征尺寸，6609 节点/3273 单元，质量判定见 `TestCases/T-002_网格质量_1223.txt`） |
